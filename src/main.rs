#![windows_subsystem = "windows"]

use std::borrow::Cow;
use std::io::{BufRead, BufReader, Write};
use std::process::{Child, Command, Stdio};
use std::os::windows::process::CommandExt;
use std::sync::mpsc::{channel, Sender};
use std::sync::{Arc, Mutex};
use std::thread;

mod engine;
mod native;

pub(crate) static HOST_PROXY: std::sync::Mutex<Option<winit::event_loop::EventLoopProxy<UserEvent>>> =
    std::sync::Mutex::new(None);

use winit::dpi::LogicalSize;
use winit::event_loop::EventLoop;
use winit::window::{Icon, WindowBuilder};
use winit::event::{Event, WindowEvent};
use winit::platform::windows::WindowBuilderExtWindows;
use wry::raw_window_handle::{HasWindowHandle, RawWindowHandle};
use wry::{PageLoadEvent, WebViewBuilder};

#[link(name = "user32")]
extern "system" {
    fn ReleaseCapture() -> i32;
    fn ShowWindow(h: isize, cmd: i32) -> i32;
    fn SendMessageW(h: isize, msg: u32, w: usize, l: isize) -> isize;
    fn PostMessageW(h: isize, msg: u32, w: usize, l: isize) -> i32;
    fn LoadImageW(hinst: isize, name: *const u16, kind: u32, cx: i32, cy: i32, flags: u32) -> isize;
}

#[link(name = "dwmapi")]
extern "system" {
    fn DwmSetWindowAttribute(hwnd: isize, attr: u32, value: *const i32, size: u32) -> i32;
}

#[link(name = "shell32")]
extern "system" {
    fn Shell_NotifyIconW(msg: u32, data: *mut NotifyIconDataW) -> i32;
}

// DWM draws smooth, anti-aliased rounded corners, but needs a window frame.
fn round_window(hwnd: isize) {
    if hwnd == 0 { return; }
    unsafe {
        const DWMWA_WINDOW_CORNER_PREFERENCE: u32 = 33;
        const DWMWCP_ROUND: i32 = 2;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &DWMWCP_ROUND, 4);
    }
}

#[repr(C)]
struct NotifyIconDataW {
    cb_size: u32,
    hwnd: isize,
    uid: u32,
    flags: u32,
    callback_msg: u32,
    icon: isize,
    tip: [u16; 128],
    state: u32,
    state_mask: u32,
    info: [u16; 256],
    timeout_or_version: u32,
    info_title: [u16; 64],
    info_flags: u32,
    guid_item: [u8; 16],
    balloon_icon: isize,
}

// Enumerate processes by name using the Win32 Toolhelp snapshot.
pub(crate) fn process_list(name: &str) -> Vec<(u32, String)> {
    use std::ffi::OsString;
    use std::os::windows::ffi::OsStringExt;
    // Map PID -> main window title so the clients list shows real Roblox windows.
    #[link(name = "user32")]
    extern "system" {
        fn EnumWindows(cb: Option<unsafe extern "system" fn(isize, isize) -> i32>, l: isize) -> i32;
        fn GetWindowTextW(h: isize, buf: *mut u16, n: i32) -> i32;
        fn GetWindowThreadProcessId(h: isize, pid: *mut u32) -> u32;
        fn IsWindowVisible(h: isize) -> i32;
    }
    use std::collections::HashMap;
    let mut titles: HashMap<u32, String> = HashMap::new();
    unsafe extern "system" fn enum_cb(h: isize, l: isize) -> i32 {
        let map = &mut *(l as *mut HashMap<u32, String>);
        if IsWindowVisible(h) == 0 { return 1; }
        let mut buf = [0u16; 512];
        let n = GetWindowTextW(h, buf.as_mut_ptr(), 512);
        if n > 0 {
            let mut pid = 0u32;
            GetWindowThreadProcessId(h, &mut pid);
            let title = OsString::from_wide(&buf[..n as usize]).to_string_lossy().to_string();
            map.entry(pid).or_insert(title);
        }
        1
    }
    unsafe { EnumWindows(Some(enum_cb), &mut titles as *mut _ as isize); }
    #[repr(C)]
    #[allow(non_snake_case)]
    struct ProcessEntry {
        size: u32, cnt: u32, pid: u32, heap: usize, module: u32,
        threads: u32, ppid: u32, prio: i32, flags: u32, exe: [u16; 260],
    }
    #[link(name = "kernel32")]
    extern "system" {
        fn CreateToolhelp32Snapshot(flags: u32, pid: u32) -> isize;
        fn Process32FirstW(h: isize, e: *mut ProcessEntry) -> i32;
        fn Process32NextW(h: isize, e: *mut ProcessEntry) -> i32;
        fn CloseHandle(h: isize) -> i32;
    }
    let mut out = Vec::new();
    unsafe {
        const TH32CS_SNAPPROCESS: u32 = 0x2;
        let h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if h == -1 { return out; }
        let mut e: ProcessEntry = std::mem::zeroed();
        e.size = std::mem::size_of::<ProcessEntry>() as u32;
        if Process32FirstW(h, &mut e) != 0 {
            loop {
                let len = e.exe.iter().position(|c| *c == 0).unwrap_or(260);
                let exe = OsString::from_wide(&e.exe[..len]).to_string_lossy().to_string();
                let want = format!("{}.exe", name);
                if exe.eq_ignore_ascii_case(name) || exe.eq_ignore_ascii_case(&want) {
                    let title = titles.get(&e.pid).cloned().unwrap_or_default();
                    out.push((e.pid, title));
                }
                if Process32NextW(h, &mut e) == 0 { break; }
            }
        }
        CloseHandle(h);
    }
    out
}

fn tray(hwnd: isize, add: bool) {
    let mut data = NotifyIconDataW {
        cb_size: std::mem::size_of::<NotifyIconDataW>() as u32,
        hwnd, uid: 1,
        flags: 0x0001 | 0x0002 | 0x0004, // NIF_MESSAGE | NIF_ICON | NIF_TIP
        callback_msg: 0x0800,
        icon: 0,
        tip: [0; 128], state: 0, state_mask: 0, info: [0; 256],
        timeout_or_version: 0, info_title: [0; 64], info_flags: 0,
        guid_item: [0; 16], balloon_icon: 0,
    };
    let tip: Vec<u16> = "Meitnerium Executor".encode_utf16().collect();
    for (i, ch) in tip.iter().enumerate() { data.tip[i] = *ch; }
    if add {
        let path = std::env::current_exe().unwrap_or_default();
        let icon_path = path.parent().unwrap_or(std::path::Path::new("")).join("tray.ico");
        let wide: Vec<u16> = icon_path.to_string_lossy().encode_utf16().chain(std::iter::once(0)).collect();
        data.icon = unsafe { LoadImageW(0, wide.as_ptr(), 1, 16, 16, 0x0000_0010) };
    }
    unsafe { Shell_NotifyIconW(if add { 0 } else { 2 }, &mut data); } // NIM_ADD / NIM_DELETE
}

#[derive(Debug)]
enum UserEvent {
    Host(String),
    ShowWindow,
}

fn main() {
    let event_loop = EventLoop::<UserEvent>::with_user_event().unwrap();
    let proxy = event_loop.create_proxy();
    *HOST_PROXY.lock().unwrap() = Some(proxy.clone());

    let window = WindowBuilder::new()
        .with_title("Meitnerium Executor")
        .with_window_icon(Icon::from_rgba(include_bytes!("../assets/app.rgba").to_vec(), 256, 256).ok())
        .with_taskbar_icon(Icon::from_rgba(include_bytes!("../assets/app.rgba").to_vec(), 256, 256).ok())
        .with_decorations(false)
        .with_transparent(true)
        .with_visible(false)
        .with_inner_size(LogicalSize::new(1100i32, 620i32))
        .build(&event_loop)
        .unwrap();

    // MCP bridge process (Node core), controlled from the UI.
    let mcp_child: Arc<Mutex<Option<Child>>> = Arc::new(Mutex::new(None));

    let (tx, rx): (Sender<String>, _) = channel();
    // A second handle so the shim reader can queue auto-execute scripts.
    let tx_auto = tx.clone();

    // Fresh start: bring in saved cookies automatically (now handled by Rust).
    if engine::load_accounts().is_empty() { engine::import_accounts(&proxy); }
    else { engine::fill_missing_avatars(); }

    // Native Kite engine session (compiled C++ injector + payload), editable source.
    let native_session: Arc<Mutex<Option<Arc<native::NativeSession>>>> = Arc::new(Mutex::new(None));
    let native_for_ipc = native_session.clone();

    // Engine thread: JSON-lines to the C# shim, responses back to the UI.
    let engine_proxy = proxy.clone();
    let child_slot: Arc<Mutex<Option<Child>>> = Arc::new(Mutex::new(None));
    let child_for_exit = child_slot.clone();
    thread::spawn(move || {
        let shim_path = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(|d| d.join("engine-shim.exe")))
            .unwrap_or_else(|| std::path::PathBuf::from("engine-shim.exe"));
        let shim = Command::new(shim_path)
            .creation_flags(0x0800_0000) // CREATE_NO_WINDOW - no console
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn();
        let mut child: Child = match shim {
            Ok(c) => c,
            Err(e) => {
                let _ = engine_proxy.send_event(UserEvent::Host(
                    format!("{{\"type\":\"log\",\"text\":\"engine failed: {}\"}}", e)
                ));
                return;
            }
        };
        let mut stdin = child.stdin.take().unwrap();
        let stdout = child.stdout.take().unwrap();
        *child_slot.lock().unwrap() = Some(child);

        // Commands from JS -> shim stdin
        let writer_proxy = engine_proxy.clone();
        thread::spawn(move || {
            for msg in rx {
                if writeln!(stdin, "{}", msg).is_err() || stdin.flush().is_err() {
                    let _ = writer_proxy.send_event(UserEvent::Host(
                        "{\"type\":\"log\",\"text\":\"engine write failed\"}".into()));
                    break;
                }
            }
        });

        // Responses from shim stdout -> JS
        let reader = BufReader::new(stdout);
        for line in reader.lines() {
            match line {
                Ok(s) => {
                    // A successful attach is the trigger for the autoexec folder.
                    if s.contains("\"op\":\"attach\"") && s.contains("\"ok\":true") {
                        engine::run_autoexec(&tx_auto);
                    }
                    // The shim only knows the one account it just added; ask Rust
                    // for the full list so the UI doesn't lose the others.
                    if s.contains("\"op\":\"loginSaved\"") {
                        engine::send_accounts(&engine_proxy);
                    }
                    let _ = engine_proxy.send_event(UserEvent::Host(s));
                }
                Err(_) => break,
            }
        }
        if let Some(c) = child_slot.lock().unwrap().as_mut() { let _ = c.wait(); }
    });

    let hwnd = match window.window_handle().unwrap().as_ref() {
        RawWindowHandle::Win32(h) => h.hwnd.get() as isize,
        _ => 0,
    };
    round_window(hwnd);
    tray(hwnd, true);
    let show_proxy = proxy.clone();

    let html = include_str!("../ui/index.html").to_string();
    let html_for_protocol = html.clone();
    let webview = WebViewBuilder::new()
        .with_custom_protocol("meitnerium".into(), move |_id, _request| {
            wry::http::Response::builder()
                .header("Content-Type", "text/html; charset=utf-8")
                .body(Cow::Owned(html_for_protocol.as_bytes().to_vec()))
                .unwrap()
        })
        .with_url("meitnerium://local/index.html")
        .with_initialization_script(
            "window.onerror=function(m,s,l,c){try{window.ipc.postMessage(JSON.stringify({type:'jserror',msg:String(m),line:l,col:c}))}catch(e){}};"
        )
        .with_initialization_script(
            "setTimeout(function(){var l=document.getElementById('loader');if(l)l.classList.add('hidden');},2600);"
        )
        .with_transparent(true)
        .with_background_color((0, 0, 0, 0))
        .with_navigation_handler(|url| {
            // The UI is served only from our custom origin. Block every other
            // navigation so clicks or theme changes can't show a broken page.
            url.starts_with("meitnerium://") ||
                url.starts_with("http://meitnerium.local") ||
                url.starts_with("https://meitnerium.local") ||
                url == "about:blank"
        })
        .with_devtools(false)
        .with_hotkeys_zoom(false)
        .with_on_page_load_handler(move |event, _url| {
            if matches!(event, PageLoadEvent::Finished) {
                let _ = show_proxy.send_event(UserEvent::ShowWindow);
            }
        })
        .with_ipc_handler(move |request| {
            let msg = request.body();
            let parsed: serde_json::Value = match serde_json::from_str(msg) { Ok(v) => v, Err(_) => return };
            let kind = parsed.get("type").and_then(|v| v.as_str()).unwrap_or("");
            match kind {
                "drag" => unsafe {
                    ReleaseCapture();
                    SendMessageW(hwnd, 0x00A1, 2, 0); // WM_NCLBUTTONDOWN / HTCAPTION
                },
                "minimize" => unsafe { ShowWindow(hwnd, 6); }, // SW_MINIMIZE
                "close" => unsafe { PostMessageW(hwnd, 0x0010, 0, 0); }, // WM_CLOSE
                "boot" => {
                    let line = std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default();
                    let _ = std::fs::write("meitnerium-rust.log", line + "BOOT OK\n");
                }
                "jserror" => {
                    let line = std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default();
                    let text = format!("{}JS ERROR: {} @{}:{}\n", line,
                        parsed.get("msg").and_then(|v| v.as_str()).unwrap_or(""),
                        parsed.get("line").and_then(|v| v.as_u64()).unwrap_or(0),
                        parsed.get("col").and_then(|v| v.as_u64()).unwrap_or(0));
                    let _ = std::fs::write("meitnerium-rust.log", text);
                }
                // File operations belong to the host, not the engine shim.
                // Forwarding these used to produce "unknown op" errors on every keystroke.
                "save" | "saveAll" => {
                    let ws = engine::workspace_dir();
                    if kind == "save" {
                        let raw = parsed.get("name").and_then(|v| v.as_str()).unwrap_or("script.lua");
                        let name = engine::sanitize_name(raw);
                        let code = parsed.get("code").and_then(|v| v.as_str()).unwrap_or("");
                        let _ = std::fs::write(ws.join(name), code);
                    } else if let Some(tabs) = parsed.get("tabs").and_then(|v| v.as_str()) {
                        if let Ok(list) = serde_json::from_str::<Vec<serde_json::Value>>(tabs) {
                            for t in list {
                                let raw = t.get("title").and_then(|v| v.as_str()).unwrap_or("tab.lua");
                                let name = engine::sanitize_name(raw);
                                let code = t.get("code").and_then(|v| v.as_str()).unwrap_or("");
                                let _ = std::fs::write(ws.join(name), code);
                            }
                        }
                    }
                }
                // Workspace browsing: Rust owns the folder, the UI just renders it.
                "listFiles" => engine::list_files(&proxy),
                "openFile" => {
                    let name = parsed.get("name").and_then(|v| v.as_str()).unwrap_or("");
                    engine::open_file(name, &proxy);
                }
                "autoexec" => {
                    let on = parsed.get("enabled").and_then(|v| v.as_bool()).unwrap_or(true);
                    engine::AUTOEXEC.store(on, std::sync::atomic::Ordering::Relaxed);
                }
                // AI bridge (MCP) controls.
                "mcpStart" => {
                    let mut slot = mcp_child.lock().unwrap();
                    if slot.as_ref().map(|c| c.id()).is_none() {
                        let dir = std::env::current_exe().ok()
                            .and_then(|p| p.parent().map(|d| d.join("mcp")));
                        if let Some(d) = dir {
                            let core = d.join("dist").join("core.js");
                            if core.exists() {
                                let node = std::path::PathBuf::from(r"C:\Program Files\nodejs\node.exe");
                                let exe = if node.exists() { node } else { std::path::PathBuf::from("node") };
                                if let Ok(c) = Command::new(exe).arg(core).current_dir(&d)
                                    .creation_flags(0x0800_0000)
                                    .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null()).spawn() {
                                    *slot = Some(c);
                                }
                            }
                        }
                    }
                    let running = slot.as_ref().map(|c| c.id()).is_some();
                    let _ = proxy.send_event(UserEvent::Host(
                        serde_json::json!({ "type": "result", "op": "mcpStart", "ok": running,
                            "error": if running { serde_json::Value::Null } else { serde_json::json!("Node.js or MCP files missing") } }).to_string()));
                }
                "mcpStop" => {
                    let mut slot = mcp_child.lock().unwrap();
                    if let Some(c) = slot.take() {
                        let _ = Command::new("taskkill").args(["/PID", &c.id().to_string(), "/T", "/F"])
                            .creation_flags(0x0800_0000).output();
                    }
                    let _ = proxy.send_event(UserEvent::Host(
                        serde_json::json!({ "type": "result", "op": "mcpStop", "ok": true }).to_string()));
                }
                "mcpStatus" => {
                    let running = mcp_child.lock().unwrap().as_ref().map(|c| c.id()).is_some();
                    let _ = proxy.send_event(UserEvent::Host(
                        serde_json::json!({ "type": "result", "op": "mcpStatus", "running": running }).to_string()));
                }
                "mcpInject" => {
                    let script = "while not getgenv().MCP_Loaded do pcall(function() loadstring(game:HttpGet('http://localhost:16384/script.luau'))() end) task.wait(0.15) end";
                    let normalized = serde_json::json!({ "op": "execute", "code": script }).to_string();
                    let _ = tx.send(normalized);
                    let _ = proxy.send_event(UserEvent::Host(
                        serde_json::json!({ "type": "result", "op": "mcpInject", "ok": true }).to_string()));
                }
                // Everything that doesn't require the proprietary engine is now Rust.
                "loginSaved" => {
                    // The UI already sent the account; just refresh the list.
                    engine::send_accounts(&proxy);
                }
                "accounts" => engine::send_accounts(&proxy),
                "importAccounts" => { engine::import_accounts(&proxy); }
                "addAccount" => engine::add_account(
                    parsed.get("username").and_then(|v| v.as_str()).unwrap_or(""),
                    parsed.get("cookie").and_then(|v| v.as_str()).unwrap_or(""), &proxy),
                "delAccount" => engine::del_account(
                    parsed.get("username").and_then(|v| v.as_str()).unwrap_or(""), &proxy),
                "servers" => {
                    let p = parsed.get("placeId").and_then(|v| v.as_str()).unwrap_or("").to_string();
                    let px = proxy.clone();
                    thread::spawn(move || engine::fetch_servers(&p, &px));
                }
                "launchGroup" => {
                    let _ = std::fs::write("meitnerium-rust.log",
                        std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default() + "LAUNCH REQUEST\n");
                    let place = parsed.get("placeId").and_then(|v| v.as_str()).unwrap_or("").to_string();
                    let job = parsed.get("jobId").and_then(|v| v.as_str()).unwrap_or("").to_string();
                    let users: Vec<String> = parsed.get("users").and_then(|v| v.as_array())
                        .map(|a| a.iter().filter_map(|x| x.as_str().map(|s| s.to_string())).collect())
                        .unwrap_or_default();
                    let px = proxy.clone();
                    thread::spawn(move || engine::launch_group(&place, &job, &users, &px));
                }
                // These need the .NET engine, but the surrounding work is Rust.
                "clients" => {
                    // Rust enumerates all Roblox processes directly - no shim round-trip.
                    let clients = engine::list_clients(&[]);
                    let _ = proxy.send_event(UserEvent::Host(
                        serde_json::json!({ "type": "clients", "clients": clients }).to_string()));
                }
                "launch" => {
                    if let Some(p) = engine::find_player() {
                        let _ = Command::new(p).spawn();
                        let _ = proxy.send_event(UserEvent::Host(
                            serde_json::json!({ "type": "result", "op": "launch", "ok": true }).to_string()));
                    } else {
                        let _ = proxy.send_event(UserEvent::Host(
                            serde_json::json!({ "type": "result", "op": "launch", "ok": false, "error": "player not found" }).to_string()));
                    }
                }
                "inject" | "attach" | "execute" | "kill" => {
                    // Prefer the editable native engine; fall back to QuorumAPI.
                    let op = kind.to_string();
                    let native_ok = match op.as_str() {
                        "inject" | "attach" => {
                            let pid = parsed.get("pid").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
                            let target = if pid > 0 { pid } else {
                                engine::list_clients(&[]).first()
                                    .and_then(|c| c.get("pid").and_then(|v| v.as_u64()))
                                    .unwrap_or(0) as u32
                            };
                            // Ignore duplicate inject clicks on an already attached client.
                            let existing = native_for_ipc.lock().unwrap().as_ref().map(|s| s.pid).unwrap_or(0);
                            if existing == target && target > 0 { true }
                            else if target > 0 {
                                let px = proxy.clone();
                                let slot = native_for_ipc.clone();
                                let tx_for_native = tx.clone();
                                thread::spawn(move || match native::attach(target) {
                                    Ok(s) => {
                                        *slot.lock().unwrap() = Some(Arc::new(s));
                                        let _ = px.send_event(UserEvent::Host(
                                            serde_json::json!({ "type": "result", "op": "attach", "ok": true }).to_string()));
                                    }
                                    Err(e) => {
                                        // Native attach failed; fall back to the legacy engine.
                                        let fb = serde_json::json!({ "op": "attach", "pid": target }).to_string();
                                        let _ = tx_for_native.send(fb);
                                        let _ = px.send_event(UserEvent::Host(
                                            serde_json::json!({ "type": "log", "text": format!("Attach: {}", e) }).to_string()));
                                    }
                                });
                                true
                            } else { false }
                        }
                        "execute" => {
                            let code = parsed.get("code").and_then(|v| v.as_str()).unwrap_or("").to_string();
                            let sid = format!("run-{}", std::time::SystemTime::now()
                                .duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_millis());
                            // Send on a worker thread so a big script never blocks the UI/IPC thread.
                            let px = proxy.clone();
                            // Clone the Arc and drop the mutex immediately so the
                            // UI thread never waits on a previous execute's pipe I/O.
                            let session = native_for_ipc.lock().unwrap().clone();
                            if let Some(s) = session {
                                thread::spawn(move || {
                                    match s.execute(&code, &sid) {
                                        Ok(()) => {
                                            let _ = std::fs::write("meitnerium-rust.log",
                                                format!("{}EXEC OK {} bytes\n",
                                                    std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default(), code.len()));
                                        }
                                        Err(e) => {
                                            let _ = std::fs::write("meitnerium-rust.log",
                                                format!("{}EXEC ERR {}\n",
                                                    std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default(), e));
                                            let _ = px.send_event(UserEvent::Host(
                                                serde_json::json!({ "type": "log", "text": format!("Execute: {}", e) }).to_string()));
                                        }
                                    }
                                });
                                true
                            } else {
                                false // fall through to Quorum shim
                            }
                        }
                        "kill" => { *native_for_ipc.lock().unwrap() = None; false }
                        _ => false,
                    };
                    if native_ok {
                        let _ = proxy.send_event(UserEvent::Host(
                            serde_json::json!({ "type": "result", "op": if op == "inject" { "attach" } else { &op }, "ok": true }).to_string()));
                    } else {
                        let normalized = match serde_json::from_str::<serde_json::Value>(msg) {
                            Ok(mut v) => {
                                if let Some(t) = v.get("type").and_then(|x| x.as_str()).map(|s| s.to_string()) {
                                    v["op"] = serde_json::Value::String(t);
                                }
                                serde_json::to_string(&v).unwrap_or_else(|_| msg.to_string())
                            }
                            Err(_) => msg.to_string(),
                        };
                        let _ = tx.send(normalized);
                    }
                }
                _ => {
                    // The engine shim reads "op"; the UI bridge uses "type".
                    let normalized = match serde_json::from_str::<serde_json::Value>(msg) {
                        Ok(mut v) => {
                            if let Some(t) = v.get("type").and_then(|x| x.as_str()).map(|s| s.to_string()) {
                                v["op"] = serde_json::Value::String(t);
                            }
                            serde_json::to_string(&v).unwrap_or_else(|_| msg.to_string())
                        }
                        Err(_) => msg.to_string(),
                    };
                    let _ = tx.send(normalized);
                }
            }
        })
        .build(&window)
        .unwrap();

    event_loop.run(move |event, target| {
        match event {
            Event::UserEvent(UserEvent::Host(json)) => {
                let js = format!("window.onHostMessage({})", serde_json::to_string(&json).unwrap());
                let _ = webview.evaluate_script(&js);
            }
            Event::UserEvent(UserEvent::ShowWindow) => window.set_visible(true),
            Event::WindowEvent { event: WindowEvent::Resized(_), .. } => {
                round_window(hwnd);
            }
            Event::WindowEvent { event: WindowEvent::CloseRequested, .. } => {
                tray(hwnd, false);
                if let Some(c) = child_for_exit.lock().unwrap().as_mut() { let _ = c.kill(); }
                target.exit();
            }
            _ => {}
        }
    }).unwrap();
}
