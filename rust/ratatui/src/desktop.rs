mod dwrite;
mod gdi;
mod renderer;

use crate::{app::App, mouse::Mouse, runtime_paths, ui};
use crossterm::event::{
    Event, KeyCode as K, KeyEvent, KeyModifiers as M, MouseButton as B, MouseEvent,
    MouseEventKind as MK,
};
use musikcore::{Context, Wake};
use ratatui::{Terminal, backend::TestBackend};
use std::{cell::RefCell, error::Error, io, path::PathBuf, ptr};
use windows::Win32::{Foundation as win, Graphics::Direct2D::Common::D2D_SIZE_U};
use windows_sys::{
    Win32::{
        Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM},
        Graphics::{
            Dwm::{
                DWMSBT_NONE, DWMSBT_TRANSIENTWINDOW, DWMWA_SYSTEMBACKDROP_TYPE,
                DWMWA_USE_IMMERSIVE_DARK_MODE, DwmExtendFrameIntoClientArea, DwmSetWindowAttribute,
            },
            Gdi::{InvalidateRect, ScreenToClient, ValidateRect},
        },
        System::LibraryLoader::GetModuleHandleW,
        UI::{Controls::MARGINS, HiDpi::*, Input::KeyboardAndMouse::*, WindowsAndMessaging::*},
    },
    w,
};

const CORE_WAKE: u32 = WM_APP + 1;
const TICK: usize = 1;

#[derive(Default)]
struct Pending {
    events: Vec<Event>,
    redraw: bool,
    paint: bool,
    closed: bool,
    surrogate: Option<u16>,
}

thread_local! {
    static PENDING: RefCell<Pending> = RefCell::new(Pending::default());
}

struct Window(HWND);

impl Window {
    fn create() -> io::Result<Self> {
        unsafe {
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            let instance = GetModuleHandleW(ptr::null());
            if instance.is_null() {
                return Err(io::Error::last_os_error());
            }
            let class = w!("MusikcubeRatatuiDesktop");
            if RegisterClassW(&WNDCLASSW {
                lpfnWndProc: Some(dispatch),
                hInstance: instance,
                hCursor: LoadCursorW(ptr::null_mut(), IDC_ARROW),
                lpszClassName: class,
                ..Default::default()
            }) == 0
            {
                return Err(io::Error::last_os_error());
            }
            let hwnd = CreateWindowExW(
                0,
                class,
                w!("musikcube — Ratatui desktop"),
                WS_OVERLAPPEDWINDOW,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                1180,
                690,
                ptr::null_mut(),
                ptr::null_mut(),
                instance,
                ptr::null(),
            );
            if hwnd.is_null() {
                Err(io::Error::last_os_error())
            } else {
                Ok(Self(hwnd))
            }
        }
    }

    fn set_glass(&self, enabled: bool) -> bool {
        fn set(hwnd: HWND, attribute: i32, value: i32) -> bool {
            unsafe {
                DwmSetWindowAttribute(
                    hwnd,
                    attribute as u32,
                    (&raw const value).cast(),
                    size_of::<i32>() as u32,
                ) >= 0
            }
        }

        let hwnd = self.0;
        if !enabled {
            unsafe {
                DwmExtendFrameIntoClientArea(hwnd, &MARGINS::default());
            }
            set(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, DWMSBT_NONE);
            set(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, 0);
            return false;
        }
        if !set(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, DWMSBT_TRANSIENTWINDOW) {
            return false;
        }
        let margins = MARGINS {
            cxLeftWidth: -1,
            cxRightWidth: -1,
            cyTopHeight: -1,
            cyBottomHeight: -1,
        };
        if unsafe { DwmExtendFrameIntoClientArea(hwnd, &margins) } < 0 {
            set(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, DWMSBT_NONE);
            return false;
        }
        set(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, 1);
        true
    }

    fn size(&self) -> io::Result<(D2D_SIZE_U, f32)> {
        let mut area = RECT::default();
        if unsafe { GetClientRect(self.0, &mut area) } == 0 {
            return Err(io::Error::last_os_error());
        }
        let dpi = unsafe { GetDpiForWindow(self.0) }.max(96) as f32;
        Ok((
            D2D_SIZE_U {
                width: area.right.saturating_sub(area.left) as u32,
                height: area.bottom.saturating_sub(area.top) as u32,
            },
            dpi,
        ))
    }
}

impl Drop for Window {
    fn drop(&mut self) {
        unsafe {
            if IsWindow(self.0) != 0 {
                DestroyWindow(self.0);
            }
        }
    }
}

enum Painter {
    Direct2D(renderer::Renderer),
    Gdi(gdi::Renderer),
}

pub fn run(diagnostics: PathBuf, argument: Option<&str>) -> Result<(), Box<dyn Error>> {
    let mut renderer = match argument {
        None | Some("--opaque") => Painter::Gdi(gdi::Renderer::directwrite()?),
        Some("--direct2d") => Painter::Direct2D(renderer::Renderer::new(false)?),
        Some("--software") => Painter::Direct2D(renderer::Renderer::new(true)?),
        Some("--gdi") => Painter::Gdi(gdi::Renderer::default()),
        Some(argument) => {
            return Err(io::Error::other(format!("unknown argument: {argument}")).into());
        }
    };
    let window = Window::create()?;
    let supports_glass = argument.is_none();
    let hwnd = window.0 as usize;
    let context = Context::builder()
        .plugin_directory(&runtime_paths::plugins().map_err(io::Error::other)?)
        .wake(Wake::Callback(Box::new(move || unsafe {
            PostMessageW(hwnd as HWND, CORE_WAKE, 0, 0);
        })))
        .build()?;
    let mut app = App::new(context, diagnostics)?;
    app.restore_playback_destination();
    let mut glass_requested = supports_glass && app.settings.transparent;
    let mut glass = glass_requested && window.set_glass(true);
    let mut terminal = Terminal::new(TestBackend::new(1, 1))?;
    let mut mouse = Mouse::default();
    unsafe {
        ShowWindow(window.0, SW_SHOW);
    }
    PENDING.with_borrow_mut(|pending| pending.redraw = true);

    loop {
        let pending = PENDING.with_borrow_mut(|pending| Pending {
            events: std::mem::take(&mut pending.events),
            redraw: std::mem::take(&mut pending.redraw),
            paint: std::mem::take(&mut pending.paint),
            closed: pending.closed,
            surrogate: None,
        });
        if pending.closed {
            return Ok(());
        }
        let redraw = pending.redraw || !pending.events.is_empty();
        for event in pending.events {
            let quit = match event {
                Event::Key(key) => app.key(key),
                Event::Mouse(event) => mouse.event(event).is_some_and(|action| app.mouse(action)),
                _ => false,
            };
            if quit {
                return Ok(());
            }
        }
        if redraw || pending.paint {
            let (pixels, dpi) = window.size()?;
            if redraw {
                let scale = dpi / 96.0;
                let width = ((pixels.width as f32 / (renderer::WIDTH * scale)) as u16).max(1);
                let height = ((pixels.height as f32 / (renderer::HEIGHT * scale)) as u16).max(1);
                let area = terminal.backend().buffer().area;
                if (area.width, area.height) != (width, height) {
                    terminal.backend_mut().resize(width, height);
                }
                app.height = ui::track_height(height, &app);
                app.update()?;
                let requested = supports_glass && app.settings.transparent;
                if requested != glass_requested {
                    glass_requested = requested;
                    glass = window.set_glass(requested);
                }
                terminal.draw(|frame| ui::draw(frame, &app, &mut mouse))?;
                unsafe {
                    KillTimer(window.0, TICK);
                    if let Some(timeout) = app.wait_timeout() {
                        SetTimer(
                            window.0,
                            TICK,
                            timeout.as_millis().clamp(1, u128::from(u32::MAX)) as u32,
                            None,
                        );
                    }
                }
            }
            if pixels.width > 0 && pixels.height > 0 {
                let caret = if terminal.backend().cursor_visible() {
                    Some(terminal.get_cursor_position()?)
                } else {
                    None
                };
                let buffer = terminal.backend().buffer();
                match &mut renderer {
                    Painter::Direct2D(renderer) => {
                        renderer.draw(win::HWND(window.0), pixels, dpi, buffer, caret)?
                    }
                    Painter::Gdi(renderer) => {
                        renderer.draw(window.0, pixels, dpi, buffer, caret, glass)?
                    }
                }
            }
        }
        let mut message = MSG::default();
        match unsafe { GetMessageW(&mut message, ptr::null_mut(), 0, 0) } {
            -1 => return Err(io::Error::last_os_error().into()),
            0 => return Ok(()),
            _ => unsafe {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            },
        }
    }
}

unsafe extern "system" fn dispatch(
    hwnd: HWND,
    message: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    match message {
        WM_ERASEBKGND => return 1,
        WM_PAINT => {
            unsafe {
                ValidateRect(hwnd, ptr::null());
            }
            PENDING.with_borrow_mut(|pending| pending.paint = true);
        }
        WM_DPICHANGED => {
            let suggested = unsafe { &*(lparam as *const RECT) };
            unsafe {
                SetWindowPos(
                    hwnd,
                    ptr::null_mut(),
                    suggested.left,
                    suggested.top,
                    suggested.right - suggested.left,
                    suggested.bottom - suggested.top,
                    SWP_NOZORDER | SWP_NOACTIVATE,
                );
                InvalidateRect(hwnd, ptr::null(), 0);
            }
            PENDING.with_borrow_mut(|pending| pending.redraw = true);
        }
        WM_SIZE | WM_TIMER | CORE_WAKE => PENDING.with_borrow_mut(|pending| pending.redraw = true),
        WM_DESTROY => {
            PENDING.with_borrow_mut(|pending| pending.closed = true);
            unsafe {
                PostQuitMessage(0);
            }
        }
        WM_KEYDOWN | WM_SYSKEYDOWN => {
            let modifiers = modifiers();
            if let Some(code) = key(wparam as u16, modifiers) {
                enqueue(Event::Key(KeyEvent::new(code, modifiers)));
            } else {
                return unsafe { DefWindowProcW(hwnd, message, wparam, lparam) };
            }
        }
        WM_CHAR | WM_SYSCHAR => {
            let unit = wparam as u16;
            if unit >= 32 && unit != 127 {
                PENDING.with_borrow_mut(|pending| {
                    if (0xD800..=0xDBFF).contains(&unit) {
                        pending.surrogate = Some(unit);
                        return;
                    }
                    let units = [pending.surrogate.take().unwrap_or(unit), unit];
                    let units = if units[0] == unit {
                        &units[..1]
                    } else {
                        &units[..]
                    };
                    for character in char::decode_utf16(units.iter().copied())
                        .map(|value| value.unwrap_or(char::REPLACEMENT_CHARACTER))
                    {
                        pending
                            .events
                            .push(Event::Key(KeyEvent::new(K::Char(character), modifiers())));
                    }
                });
            }
        }
        WM_LBUTTONDOWN | WM_RBUTTONDOWN | WM_LBUTTONUP | WM_RBUTTONUP | WM_MOUSEMOVE
        | WM_MOUSEWHEEL => {
            if let Some(event) = mouse_event(hwnd, message, wparam, lparam) {
                enqueue(Event::Mouse(event));
            }
        }
        _ => return unsafe { DefWindowProcW(hwnd, message, wparam, lparam) },
    }
    0
}

fn enqueue(event: Event) {
    PENDING.with_borrow_mut(|pending| pending.events.push(event));
}

fn pressed(key: VIRTUAL_KEY) -> bool {
    unsafe { GetKeyState(i32::from(key)) < 0 }
}

fn modifiers() -> M {
    let mut modifiers = M::NONE;
    modifiers.set(M::SHIFT, pressed(VK_SHIFT));
    modifiers.set(M::CONTROL, pressed(VK_CONTROL));
    modifiers.set(M::ALT, pressed(VK_MENU));
    modifiers
}

fn key(code: VIRTUAL_KEY, modifiers: M) -> Option<K> {
    Some(match code {
        VK_ESCAPE => K::Esc,
        VK_RETURN => K::Enter,
        VK_TAB => {
            if modifiers.contains(M::SHIFT) {
                K::BackTab
            } else {
                K::Tab
            }
        }
        VK_BACK => K::Backspace,
        VK_DELETE => K::Delete,
        VK_INSERT => K::Insert,
        VK_LEFT => K::Left,
        VK_RIGHT => K::Right,
        VK_UP => K::Up,
        VK_DOWN => K::Down,
        VK_HOME => K::Home,
        VK_END => K::End,
        VK_PRIOR => K::PageUp,
        VK_NEXT => K::PageDown,
        VK_F4 if modifiers.contains(M::ALT) => return None,
        VK_F1..=VK_F12 => K::F((code - VK_F1 + 1) as u8),
        VK_A..=VK_Z if modifiers == M::CONTROL => K::Char((code as u8).to_ascii_lowercase().into()),
        _ => return None,
    })
}

fn mouse_event(hwnd: HWND, message: u32, keys: WPARAM, coords: LPARAM) -> Option<MouseEvent> {
    let mut pt = POINT {
        x: i32::from(coords as i16),
        y: i32::from((coords >> 16) as i16),
    };
    let kind = match message {
        WM_LBUTTONDOWN => {
            unsafe {
                SetCapture(hwnd);
            }
            MK::Down(B::Left)
        }
        WM_RBUTTONDOWN => MK::Down(B::Right),
        WM_LBUTTONUP => {
            unsafe {
                ReleaseCapture();
            }
            MK::Up(B::Left)
        }
        WM_RBUTTONUP => MK::Up(B::Right),
        WM_MOUSEMOVE if keys & 1 != 0 => MK::Drag(B::Left),
        WM_MOUSEWHEEL => {
            if unsafe { ScreenToClient(hwnd, &mut pt) } == 0 {
                return None;
            }
            if (keys >> 16) as i16 > 0 {
                MK::ScrollUp
            } else {
                MK::ScrollDown
            }
        }
        _ => return None,
    };
    let scale = unsafe { GetDpiForWindow(hwnd) }.max(96) as f32 / 96.0;
    Some(MouseEvent {
        kind,
        column: (pt.x.max(0) as f32 / (renderer::WIDTH * scale)) as u16,
        row: (pt.y.max(0) as f32 / (renderer::HEIGHT * scale)) as u16,
        modifiers: modifiers(),
    })
}
