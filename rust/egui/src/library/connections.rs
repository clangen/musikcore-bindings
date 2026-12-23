use super::*;
use crate::profiles::{LOCAL, Profiles, Server};
use ::musikcore::{PlaybackDestination, RemoteSession, RemoteState};

pub(super) struct Remote {
    ticket: u64,
    _subscription: ::musikcore::RemoteSubscription,
    opening: ::musikcore::Request,
    view: Option<::musikcore::Library>,
    session: RemoteSession,
    disconnected_by_user: bool,
    failure: Option<String>,
    pub(super) key: String,
}

impl Remote {
    fn start(owner: &mut Library, server: &Server) -> Result<Self> {
        let endpoint = server.endpoint(owner.core())?;
        let mut session = RemoteSession::new(::musikcore::RemoteOptions {
            host: endpoint.host.trim(),
            password: &endpoint.password,
            websocket_port: endpoint.metadata_port,
            http_port: endpoint.audio_port,
            websocket_tls: endpoint.tls,
            http_tls: endpoint.tls,
            allow_untrusted_http_certificate: endpoint.tls && endpoint.allow_untrusted,
            transcoding: server.transcoding(),
            bitrate_kbps: server.bitrate,
            ..Default::default()
        })
        .map_err(|e| e.to_string())?;

        /* a replacement can reuse the profile ID while callbacks from the
        old session are still queued. browsing revisions are independent. */
        let id = server.id;
        let ticket = owner.requests.next_ticket();
        let events = owner.requests.inbox.clone();
        let subscription = session
            .register_listener(owner.core(), move |_| {
                events.borrow_mut().push(Event::Remote(id, ticket, None));
            })
            .map_err(|e| e.to_string())?;
        let opening =
            Self::connect(&mut session, owner.core(), owner.requests.inbox.clone(), id, ticket)?;
        Ok(Self {
            ticket,
            _subscription: subscription,
            opening,
            view: None,
            session,
            disconnected_by_user: false,
            failure: None,
            key: format!("remote:{id}:{}:{}", endpoint.identity(), endpoint.allow_untrusted),
        })
    }

    fn connect(
        session: &mut RemoteSession,
        context: &::musikcore::Context,
        events: Inbox,
        id: u64,
        ticket: u64,
    ) -> Result<::musikcore::Request> {
        session
            .connect(context, move |result| {
                let error = result.err().map(|e| {
                    if e.kind == ::musikcore::ErrorKind::Io {
                        "Could not reach the server. Check the host and port.".to_owned()
                    } else {
                        e.message
                    }
                });
                events.borrow_mut().push(Event::Remote(id, ticket, error));
            })
            .map_err(|e| e.to_string())
    }

    pub(super) fn view(&self) -> Option<&::musikcore::Library> {
        self.view.as_ref()
    }
}

#[derive(Default)]
pub(super) struct Connections {
    pub(super) profiles: Profiles,
    pub(super) sessions: HashMap<u64, Result<Remote>>,
    /* the selected tab may still be offline. only bind the browser to
    a view once the server accepts the connection. */
    pub(super) bound: u64,
    pub(super) controller: Option<u64>,
    pending: Option<u64>,
    dirty: bool,
}

impl Library {
    pub fn take_profiles_changed(&mut self) -> bool {
        std::mem::take(&mut self.connections.dirty)
    }

    pub fn profiles(&self) -> &Profiles {
        &self.connections.profiles
    }

    pub fn using_remote(&self) -> bool {
        self.connections.bound != LOCAL
    }

    pub fn remote_loading(&self) -> bool {
        self.using_remote() && self.browse.searching && self.window.tracks.is_none()
    }

    pub fn offline_reason(&self, id: u64) -> Option<&str> {
        match self.connections.sessions.get(&id)? {
            Ok(remote) => remote.failure.as_deref(),
            Err(error) => Some(error),
        }
    }

    pub fn ready(&self, id: u64) -> bool {
        id == LOCAL
            || matches!(self.connections.sessions.get(&id), Some(Ok(remote)) if remote.view.is_some())
    }

    pub fn move_tab(&mut self, from: usize, to: usize) {
        let tabs = &mut self.connections.profiles.tabs;
        if from < tabs.len() && to < tabs.len() {
            let id = tabs.remove(from);
            tabs.insert(to, id);
            self.connections.dirty = true;
        }
    }

    pub fn close_tab(&mut self, id: u64) -> Result<()> {
        self.disconnect(id)?;
        self.connections.profiles.set_open(id, false);
        self.connections.dirty = true;
        Ok(())
    }

    fn disconnected_by_user(&self, id: u64) -> bool {
        matches!(self.connections.sessions.get(&id), Some(Ok(remote)) if remote.disconnected_by_user)
    }

    pub fn disconnect(&mut self, id: u64) -> Result<()> {
        if id == LOCAL {
            return Ok(());
        }
        if self.connections.bound == id {
            self.bind_tab(LOCAL)?;
        }
        if self.connections.controller == Some(id) {
            self.core()
                .configure_playback_destination(PlaybackDestination::Local)
                .map_err(|e| e.to_string())?;
            self.connections.controller = None;
        }
        if self.connections.pending == Some(id) {
            self.connections.pending = None;
        }
        // Keep the session identity so reconnecting can revive queued tracks.
        if let Some(Ok(remote)) = self.connections.sessions.get_mut(&id)
            && !remote.disconnected_by_user
        {
            remote.session.disconnect().map_err(|e| e.to_string())?;
            remote.disconnected_by_user = true;
            remote.view = None;
            remote.failure = Some("Reconnect to browse this library.".into());
        }
        Ok(())
    }

    pub fn reconnect(&mut self, id: u64) -> Result<()> {
        if self.profiles().tabs.contains(&id) && self.offline_reason(id).is_some() {
            let server = self.profiles().get(id).unwrap().clone();
            self.open_session(&server)?;
        }
        Ok(())
    }

    fn open_session(&mut self, server: &Server) -> Result<()> {
        let id = server.id;
        if let Some(Ok(remote)) = self.connections.sessions.get_mut(&id) {
            // Retry on the original session so queued references can recover.
            if remote.disconnected_by_user
                || (remote.failure.is_some() && remote.opening.is_finished())
            {
                remote.opening = Remote::connect(
                    &mut remote.session,
                    self.musikcore.core(),
                    self.requests.inbox.clone(),
                    id,
                    remote.ticket,
                )?;
                remote.failure = None;
                remote.disconnected_by_user = false;
            }
        } else {
            let started = Remote::start(self, server);
            self.connections.sessions.insert(id, started);
        }
        Ok(())
    }

    pub fn apply_profiles(&mut self, profiles: Profiles, startup: bool) -> Result<()> {
        profiles.validate()?;
        let old = self.profiles().clone();
        let mut focus = None;
        for server in &old.servers {
            let id = server.id;
            if !profiles.get(id).is_some_and(|updated| server.same_session(updated)) {
                self.disconnect(id)?;
                self.connections.sessions.remove(&id);
            } else if old.tabs.contains(&id) && !profiles.tabs.contains(&id) {
                self.close_tab(id)?;
            }
        }
        for &id in &profiles.tabs {
            if id == LOCAL || (old.tabs.contains(&id) && self.disconnected_by_user(id)) {
                continue;
            }
            self.open_session(profiles.get(id).unwrap())?;
            if !startup && !old.tabs.contains(&id) {
                focus = Some(id);
            }
        }
        let mut profiles = profiles;
        if let Some(id) = focus.filter(|id| self.ready(*id)) {
            profiles.selected = id;
            focus = None;
        }
        let selected = profiles.selected;
        let playback_changed = old
            .get(selected)
            .zip(profiles.get(selected))
            .is_some_and(|(a, b)| a.control_playback_on_server != b.control_playback_on_server);
        self.connections.dirty |= !startup;
        self.connections.profiles = profiles;
        self.connections.pending = focus;
        if self.ready(selected) && (self.connections.bound != selected || playback_changed) {
            self.bind_tab(selected)?;
        }
        Ok(())
    }

    pub fn select_tab(&mut self, id: u64) -> Result<()> {
        if !self.profiles().tabs.contains(&id) {
            return Err("This connection is closed.".into());
        }
        self.connections.pending = None;
        if !self.disconnected_by_user(id) {
            self.reconnect(id)?;
        }
        let bound = if self.ready(id) {
            id
        } else {
            LOCAL
        };
        if bound != self.connections.bound {
            self.bind_tab(bound)?;
        }
        self.connections.dirty |= self.profiles().selected != id;
        self.connections.profiles.selected = id;
        Ok(())
    }

    pub(super) fn remote_changed(
        &mut self,
        id: u64,
        ticket: u64,
        error: Option<String>,
    ) -> Result<()> {
        let Some(Ok(remote)) = self.connections.sessions.get_mut(&id) else {
            return Ok(());
        };
        if remote.disconnected_by_user || remote.ticket != ticket || !remote.opening.is_finished() {
            return Ok(());
        }
        match remote.session.state() {
            RemoteState::Connected => {
                if remote.view.is_some() {
                    return Ok(());
                }
                match remote.session.library() {
                    Ok(view) => remote.view = Some(view),
                    Err(e) => {
                        remote.failure = Some(e.to_string());
                        return Ok(());
                    }
                }
                remote.failure = None;
                if self.connections.pending == Some(id) || self.profiles().selected == id {
                    self.bind_tab(id)?;
                    self.connections.dirty |= self.profiles().selected != id;
                    self.connections.profiles.selected = id;
                    if self.connections.pending == Some(id) {
                        self.connections.pending = None;
                    }
                }
                return Ok(());
            }
            RemoteState::AuthenticationFailed => {
                remote.failure = Some("The server rejected the password.".into())
            }
            RemoteState::IncompatibleVersion => {
                remote.failure = Some("The server version is incompatible.".into())
            }
            _ => {
                remote.failure = error
                    .or_else(|| remote.failure.take())
                    .or_else(|| Some("The server disconnected.".into()));
            }
        }
        if let Some(error) = remote.failure.clone() {
            self.activity.append(&format!("{}: {error}", self.profiles().title(id)));
        }
        if self.connections.bound == id {
            self.bind_tab(LOCAL)?;
        }
        if let Some(Ok(remote)) = self.connections.sessions.get_mut(&id) {
            remote.view = None;
        }
        Ok(())
    }

    fn bind_tab(&mut self, id: u64) -> Result<()> {
        let view = self.view(id);
        let controller = self.profiles().get(id).is_some_and(|s| s.control_playback_on_server);
        /* browsing Local keeps the current playback service and queue. */
        if controller || (id != LOCAL && self.connections.controller.is_some()) {
            let destination = if controller {
                PlaybackDestination::Remote(Some(view))
            } else {
                PlaybackDestination::Local
            };
            self.core().configure_playback_destination(destination).map_err(|e| e.to_string())?;
        }
        self.core().set_library(Some(view)).map_err(|e| e.to_string())?;
        if id != LOCAL {
            self.connections.controller = controller.then_some(id);
        }
        self.connections.bound = id;
        self.requests.source_revision += 1;
        self.browse = Browsing {
            page: if self.browse.page == View::Queue {
                View::Queue
            } else {
                View::Library
            },
            revision: self.browse.revision + 1,
            source: self.library().scope().map_err(|e| e.to_string())?.sources.and_then(
                |mut ids| {
                    if ids.len() == 1 {
                        ids.pop()
                    } else {
                        None
                    }
                },
            ),
            ..Default::default()
        };
        self.window = TrackWindow::default();
        self.queue_snapshot = None;
        self.notice = None;
        self.update_player();
        self.refresh()?;
        self.update_cover()?;
        self.refresh_lists()
    }

    pub(super) fn view(&self, id: u64) -> &::musikcore::Library {
        if id == LOCAL {
            return &self.local;
        }
        self.connections.sessions[&id]
            .as_ref()
            .ok()
            .and_then(Remote::view)
            .expect("bound remote library")
    }
}
