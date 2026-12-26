import AVFAudio
import SwiftUI
import musikcore

@main
struct Demo: App {
    var body: some Scene {
        WindowGroup {
            ServerView()
                .tint(.indigo)
        }
    }
}

private struct ServerView: View {
    @State private var login = Login(host: "", password: "")
    @State private var session: MusicSession?
    @State private var message: String?
    @State private var connecting = false
    @State private var hasSavedLogin = false

    var body: some View {
        Group {
            if let session {
                MusicView(session: session, login: login, edit: edit, disconnect: disconnect)
            } else if connecting {
                VStack(spacing: 24) {
                    ProgressView("Connecting to \(login.host)…")
                    Button("Cancel") { connecting = false }
                }
                .task { await connect() }
            } else {
                NavigationStack {
                    LoginForm(login: $login, connect: { connecting = true }) {
                        if let message { Text(message).foregroundStyle(.red) }
                        if hasSavedLogin { Button("Forget Login", role: .destructive, action: disconnect) }
                    }
                }
            }
        }
        .task {
            do {
                if let saved = try Login.load() {
                    login = saved
                    hasSavedLogin = true
                    connecting = true
                }
            } catch {
                message = "Could not load the saved login. \(error.localizedDescription)"
            }
        }
    }

    private func connect() async {
        message = nil
        login.host = login.host.trimmingCharacters(in: .whitespacesAndNewlines)
        do {
            let library = try await Library.connect(to: login.configuration(), password: login.password)
            guard !Task.isCancelled && connecting else { return }
            let opened = try MusicSession(library: library, remoteControl: login.remoteControl == true)
            session = opened
            do {
                try login.save()
                hasSavedLogin = true
            } catch {
                opened.problem = "Could not save this login. \(error.localizedDescription)"
            }
            login.password = ""
        } catch {
            guard !Task.isCancelled else { return }
            switch (error as? CoreError)?.reason {
            case .authenticationFailed: message = "Check the server password and try again."
            case .incompatibleVersion: message = "This server version is incompatible."
            default: message = error.localizedDescription
            }
        }
        connecting = false
    }

    private func edit() {
        do {
            let saved = try Login.load()
            try session?.disconnect()
            session = nil
            message = nil
            if let saved { login = saved }
        } catch {
            session?.problem = error.localizedDescription
        }
    }

    private func disconnect() {
        message = nil
        do {
            try session?.disconnect()
        } catch {
            message = error.localizedDescription
        }
        session = nil
        login.password = ""
        do {
            try Login.forget()
            hasSavedLogin = false
        } catch {
            message = "Could not forget this login. \(error.localizedDescription)"
        }
    }
}

private struct LoginForm<Footer: View>: View {
    @Binding var login: Login
    let connect: () -> Void
    @ViewBuilder let footer: () -> Footer

    @State private var port = ""
    @State private var audioPort = ""

    var body: some View {
        Form {
            Section("musikcube server") {
                TextField("Hostname or IP address", text: $login.host)
                    .keyboardType(.URL)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                SecureField("Password", text: $login.password)
            }
            Section {
                Picker(
                    "Play on",
                    selection: Binding(
                        get: { login.remoteControl == true }, set: { login.remoteControl = $0 }
                    )
                ) {
                    Text("This iPhone").tag(false)
                    Text("Server").tag(true)
                }
                .pickerStyle(.segmented)
            } header: {
                Text("Play on")
            } footer: {
                Text(
                    login.remoteControl == true
                        ? "Control the server’s queue and speakers."
                        : "Stream music from your server to this iPhone.")
            }
            Section {
                Toggle("Use TLS", isOn: Binding(get: { login.tls == true }, set: { login.tls = $0 }))
                portField("Library port", "7905", $port)
                portField("Audio port", "7906", $audioPort)
                if !validPorts {
                    Text("Enter a port between 1 and 65535 or leave it blank.").foregroundStyle(.red)
                }
            } footer: {
                if login.tls != true {
                    Text("This connection is unencrypted. Only connect on a trusted network.")
                }
            }
            Section {
                Button("Connect") {
                    login.port = UInt16(port)
                    login.audioPort = UInt16(audioPort)
                    connect()
                }
                .disabled(login.host.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || !validPorts)
            } footer: {
                Text("A successful login is saved in Keychain until you disconnect.")
            }
            footer()
        }
        .scrollDismissesKeyboard(.immediately)
        .onAppear {
            port = login.port.map(String.init) ?? ""
            audioPort = login.audioPort.map(String.init) ?? ""
        }
        .navigationTitle("musikcore")
    }

    private var validPorts: Bool {
        [port, audioPort].allSatisfy { $0.isEmpty || (UInt16($0) ?? 0) != 0 }
    }

    private func portField(_ name: String, _ placeholder: String, _ value: Binding<String>) -> some View {
        HStack {
            Text(name)
            TextField(placeholder, text: value)
                .keyboardType(.numberPad)
                .multilineTextAlignment(.trailing)
                .accessibilityLabel(name)
                .accessibilityIdentifier(name)
        }
    }
}

private struct MusicView: View {
    let session: MusicSession
    let login: Login
    let edit: () -> Void
    let disconnect: () -> Void

    @State private var path = NavigationPath()
    @State private var showQueue = false
    @State private var showSettings = false

    var body: some View {
        VStack(spacing: 0) {
            NavigationStack(path: $path) {
                HomeView(session: session, host: login.host, openQueue: { showQueue = true })
                    .toolbar {
                        ToolbarItem(placement: .topBarLeading) {
                            Button("Queue", systemImage: "list.bullet") { showQueue = true }
                        }
                        ToolbarItem(placement: .principal) {
                            Picker(
                                "Play on",
                                selection: Binding(
                                    get: { session.isRemote }, set: session.selectOutput
                                )
                            ) {
                                Text("Phone").tag(false)
                                Text("Server").tag(true)
                            }
                            .pickerStyle(.segmented)
                            .frame(maxWidth: 210)
                        }
                        settingsButton
                    }
                    .navigationDestination(for: LibraryPage.self) { page in
                        BrowseView(session: session, page: page)
                            .navigationBarTitleDisplayMode(.inline)
                            .toolbar { settingsButton }
                    }
            }
            Transport(session: session, expanded: path.isEmpty, openQueue: { showQueue = true })
                .fixedSize(horizontal: false, vertical: true)
        }
        .background(.teal.opacity(0.09))
        .safeAreaInset(edge: .top, spacing: 0) {
            if session.connection != .connected {
                Text(status).font(.callout).padding(8).frame(maxWidth: .infinity).background(.thinMaterial)
            }
        }
        .sheet(isPresented: $showQueue) {
            NavigationStack {
                QueueView(session: session)
                    .navigationBarTitleDisplayMode(.inline)
                    .toolbar {
                        ToolbarItem(placement: .topBarLeading) {
                            Button("Close", systemImage: "chevron.down") { showQueue = false }
                        }
                        settingsButton
                    }
            }
            .safeAreaInset(edge: .bottom, spacing: 0) {
                Transport(session: session, expanded: false, openQueue: nil)
            }
            .modifier(PlaybackAlert(session: session, active: true))
            .sheet(isPresented: settingsPresented(inQueue: true)) { settings }
        }
        .sheet(isPresented: settingsPresented(inQueue: false)) { settings }
        .modifier(PlaybackAlert(session: session, active: !showQueue))
        .task(id: session.isRemote) { await session.observePlayback() }
        .task(id: session.isRemote) { await session.observeQueue() }
        .task { await session.observeConnection() }
        .onReceive(
            NotificationCenter.default.publisher(for: AVAudioSession.interruptionNotification)
                .receive(on: DispatchQueue.main)
        ) { notification in
            if notification.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt
                == AVAudioSession.InterruptionType.began.rawValue
            {
                session.pauseLocalPlayback()
            }
        }
        .onReceive(
            NotificationCenter.default.publisher(for: AVAudioSession.routeChangeNotification)
                .receive(on: DispatchQueue.main)
        ) { notification in
            if notification.userInfo?[AVAudioSessionRouteChangeReasonKey] as? UInt
                == AVAudioSession.RouteChangeReason.oldDeviceUnavailable.rawValue
            {
                session.pauseLocalPlayback()
            }
        }
    }

    private var settingsButton: some ToolbarContent {
        ToolbarItem(placement: .topBarTrailing) {
            Button("Settings", systemImage: "gearshape") { showSettings = true }
        }
    }

    private func settingsPresented(inQueue: Bool) -> Binding<Bool> {
        Binding(get: { showSettings && showQueue == inQueue }, set: { showSettings = $0 })
    }

    private var settings: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent("Server", value: login.host)
                    LabeledContent("Status", value: status)
                    LabeledContent("Security", value: login.tls == true ? "TLS" : "Plaintext")
                    LabeledContent("Library port", value: String(login.port ?? 7905))
                    LabeledContent("Audio port", value: String(login.audioPort ?? 7906))
                    LabeledContent("Playing on", value: session.isRemote ? "Server" : "Phone")
                    Button("Edit Connection", action: edit)
                } header: {
                    Text("Connection")
                } footer: {
                    Text(
                        "Editing closes the current connection. Your saved login stays in Keychain until you connect again or forget it."
                    )
                }
                Section {
                    Button("Disconnect", role: .destructive, action: disconnect)
                } footer: {
                    Text("Disconnecting forgets the saved login on this iPhone.")
                }
            }
            .navigationTitle("Settings")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { Button("Done") { showSettings = false } }
        }
    }

    private var status: String {
        switch session.connection {
        case .connected: "Connected"
        case .connecting, .disconnected: "Reconnecting…"
        case .authenticationFailed: "Disconnect and check the saved password."
        case .incompatibleVersion: "This server version is incompatible."
        }
    }
}

private struct PlaybackAlert: ViewModifier {
    let session: MusicSession
    let active: Bool

    func body(content: Content) -> some View {
        content.alert(
            "musikcore",
            isPresented: Binding(
                get: { active && session.problem != nil },
                set: { if !$0 { session.problem = nil } })
        ) {
            Button("OK") { session.problem = nil }
        } message: {
            Text(session.problem ?? "")
        }
    }
}
