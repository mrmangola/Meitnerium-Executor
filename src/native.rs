use serde_json::{json, Value};
use std::io::Write;
use std::os::windows::process::CommandExt;
use std::process::{Child, Command, Stdio};
use std::sync::{Arc, Mutex};
use std::thread;

const CREATE_NO_WINDOW: u32 = 0x0800_0000;

#[link(name = "kernel32")]
extern "system" {
    fn WriteFile(h: isize, buf: *const u8, len: u32, out: *mut u32, ov: *mut std::ffi::c_void) -> i32;
}

pub struct NativeSession {
    pub pid: u32,
    pub pipe: String,
    pub child: Arc<Mutex<Option<Child>>>,
    handle: Arc<Mutex<Option<isize>>>,
}

fn engine_dir() -> std::path::PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.join("kite")))
        .unwrap_or_else(|| std::path::PathBuf::from("kite"))
}

fn client_version(pid: u32) -> String {
    let out = Command::new("wmic")
        .args(["process", "where", &format!("ProcessId={}", pid), "get", "ExecutablePath"])
        .creation_flags(CREATE_NO_WINDOW)
        .output()
        .ok();
    if let Some(o) = out {
        let s = String::from_utf8_lossy(&o.stdout);
        if let Some(pos) = s.find("version-") {
            let rest = &s[pos..];
            if let Some(end) = rest.find('\\') {
                return rest[..end].to_string();
            }
        }
    }
    String::new()
}

fn detect_profile(version: &str, kite_dir: &std::path::Path) -> Option<std::path::PathBuf> {
    let local = std::env::var("LOCALAPPDATA").unwrap_or_default();
    let versions_dir = std::path::Path::new(&local).join("Bloxstrap").join("Versions");
    if let Ok(entries) = std::fs::read_dir(&versions_dir) {
        for e in entries.flatten() {
            let p = e.path();
            if p.file_name().and_then(|x| x.to_str()) == Some(version) {
                if let Ok(txt) = std::fs::read_to_string(p.join("version.json")) {
                    if let Ok(v) = serde_json::from_str::<Value>(&txt) {
                        let vnum = v.get("RobloxClientSemver").and_then(|x| x.as_str()).unwrap_or("");
                        for cand in ["roblox-0.751.json", "roblox-0.750.json", "roblox-0.749.json"] {
                            let cp = kite_dir.join(cand);
                            if let Ok(pv) = std::fs::read_to_string(&cp) {
                                if pv.contains(&vnum[..std::cmp::min(vnum.len(), 11)]) {
                                    return Some(cp);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    let p = kite_dir.join("roblox-0.751.json");
    if p.exists() { Some(p) } else { None }
}

pub fn attach(pid: u32) -> Result<NativeSession, String> {
    let dir = engine_dir();
    let helper = dir.join("meitnerium-external.exe");
    let payload = dir.join("meitnerium-payload.dll");
    let legacy_helper = dir.join("exeki-external.exe");
    let helper = if helper.exists() { helper } else { legacy_helper };
    if !helper.exists() || !payload.exists() {
        return Err("native engine files missing".into());
    }
    let version = client_version(pid);
    let profile = detect_profile(&version, &dir)
        .ok_or_else(|| "no matching Roblox profile".to_string())?;
    let pipe_short = format!("meitn-{}", pid);
    let pipe_full = format!(r"\\.\pipe\{}", pipe_short);

    let mut cmd = Command::new(&helper);
    cmd.arg("--pid").arg(pid.to_string())
        .arg("--pipe").arg(&pipe_short)
        .arg("--profile").arg(&profile)
        .arg("--tables").arg(&dir)
        .arg("--version").arg(if version.is_empty() { "0.751" } else { &version })
        .creation_flags(CREATE_NO_WINDOW)
        .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
    let child = cmd.spawn().map_err(|e| format!("injector failed: {}", e))?;

    let handle: Arc<Mutex<Option<isize>>> = Arc::new(Mutex::new(None));
    let session = NativeSession {
        pid, pipe: pipe_full.clone(),
        child: Arc::new(Mutex::new(Some(child))),
        handle: handle.clone(),
    };

    // Single reader/writer connection to the payload pipe. Reusing this one
    // handle avoids "All pipe instances are busy" on Execute.
    let px = super::HOST_PROXY.lock().unwrap().clone();
    let h_for_thread = handle.clone();
    thread::spawn(move || {
        extern "system" {
            fn CreateFileW(name: *const u16, access: u32, share: u32, sec: *const std::ffi::c_void,
                           disp: u32, flags: u32, tmpl: isize) -> isize;
        }
        let wide: Vec<u16> = pipe_full.encode_utf16().chain(std::iter::once(0)).collect();
        let mut logged = false;
        for _ in 0..120 {
            let raw = unsafe {
                CreateFileW(wide.as_ptr(),
                    0xC000_0000, // GENERIC_READ | GENERIC_WRITE
                    0,           // no sharing (matches Kite)
                    std::ptr::null(), 3 /* OPEN_EXISTING */,
                    0x4000_0000, // FILE_FLAG_OVERLAPPED
                    0)
            };
            if raw == -1 && !logged {
                logged = true;
                let e = std::io::Error::last_os_error();
                let _ = std::fs::write("meitnerium-rust.log",
                    format!("{}PIPE OPEN ERR {} ({} -> {})\n",
                        std::fs::read_to_string("meitnerium-rust.log").unwrap_or_default(), e,
                        pipe_short, pipe_full));
            }
            if raw == -1 {
                extern "system" { fn WaitNamedPipeW(name: *const u16, ms: u32) -> i32; }
                unsafe { WaitNamedPipeW(wide.as_ptr(), 500); }
            }
            if raw != -1 && raw != 0 {
                *h_for_thread.lock().unwrap() = Some(raw);
                extern "system" {
                    fn ReadFile(h: isize, buf: *mut u8, len: u32, out: *mut u32, ov: *mut std::ffi::c_void) -> i32;
                    fn GetOverlappedResult(h: isize, ov: *mut std::ffi::c_void, written: *mut u32, wait: i32) -> i32;
                    fn CreateEventW(a: *const std::ffi::c_void, m: i32, i: i32, n: *const u16) -> isize;
                    fn CloseHandle(h: isize) -> i32;
                }
                #[repr(C)]
                struct Ov { internal: usize, internal_high: usize, offset: u32, offset_high: u32, h_event: isize }
                let ev = unsafe { CreateEventW(std::ptr::null(), 1, 0, std::ptr::null()) };
                let mut ov = Ov { internal: 0, internal_high: 0, offset: 0, offset_high: 0, h_event: ev };
                let mut buf = [0u8; 8192];
                let mut pending = String::new();
                let mut last = String::new();
                loop {
                    let mut n = 0u32;
                    let ok = unsafe { ReadFile(raw, buf.as_mut_ptr(), buf.len() as u32, &mut n, &mut ov as *mut _ as *mut std::ffi::c_void) };
                    if ok == 0 {
                        let err = std::io::Error::last_os_error().raw_os_error().unwrap_or(0);
                        if err != 997 { break; }
                        let mut done = 0u32;
                        if unsafe { GetOverlappedResult(raw, &mut ov as *mut _ as *mut std::ffi::c_void, &mut done, 1) } == 0 { break; }
                        n = done;
                    }
                    if n == 0 { break; }
                    pending.push_str(&String::from_utf8_lossy(&buf[..n as usize]));
                    while let Some(pos) = pending.find('\n') {
                        let line: String = pending.drain(..=pos).collect();
                        let text = line.trim();
                        if text == last || text.is_empty() { continue; }
                        last = text.to_string();
                        let msg = serde_json::from_str::<Value>(text).ok()
                            .and_then(|v| v.get("text").and_then(|t| t.as_str()).map(|s| s.to_string()))
                            .unwrap_or_default();
                        if msg.is_empty() || msg.starts_with("PlayerList") ||
                           msg.starts_with("reuse") || msg.starts_with("Game changed") {
                            continue;
                        }
                        if let Some(p) = &px {
                            let _ = p.send_event(super::UserEvent::Host(format!(
                                "{{\"type\":\"log\",\"text\":{}}}",
                                serde_json::to_string(&msg).unwrap_or_default())));
                        }
                    }
                }
                unsafe { CloseHandle(ev); }
                *h_for_thread.lock().unwrap() = None;
                return;
            }
            thread::sleep(std::time::Duration::from_millis(500));
        }
    });
    Ok(session)
}

impl NativeSession {
    pub fn execute(&self, code: &str, run_id: &str) -> Result<(), String> {
        if code.len() > 8 * 1024 * 1024 {
            return Err("script too large (max 8 MB)".into());
        }
        let escaped = code.replace('\\', "\\\\")
            .replace('"', "\\\"")
            .replace('\n', "\\n")
            .replace('\r', "\\r")
            .replace('\t', "\\t");
        let line = format!("{{\"command\":\"execute\",\"run_id\":\"{}\",\"source\":\"{}\"}}\n", run_id, escaped);
        // Wait briefly for the background reader to establish the pipe handle.
        let mut h = { self.handle.lock().unwrap().ok_or_else(|| "pipe not connected yet".to_string())? };
        for _ in 0..50 {
            if self.handle.lock().unwrap().is_some() { break; }
            thread::sleep(std::time::Duration::from_millis(100));
        }
        h = self.handle.lock().unwrap().ok_or_else(|| "pipe not connected yet".to_string())?;
        // Overlapped write with a 3s timeout: a stalled client can never
        // freeze the executor even with a huge script.
        #[repr(C)]
        struct Overlapped { internal: usize, internal_high: usize, offset: u32, offset_high: u32, h_event: isize }
        extern "system" {
            fn CreateEventW(attr: *const std::ffi::c_void, manual: i32, initial: i32, name: *const u16) -> isize;
            fn GetOverlappedResult(h: isize, ov: *mut Overlapped, written: *mut u32, wait: i32) -> i32;
            fn CancelIoEx(h: isize, ov: *mut Overlapped) -> i32;
            fn CloseHandle(h: isize) -> i32;
            fn WaitForSingleObject(h: isize, ms: u32) -> u32;
        }
        let event = unsafe { CreateEventW(std::ptr::null(), 1, 0, std::ptr::null()) };
        if event == 0 { return Err("CreateEventW failed".into()); }
        let mut ov = Overlapped { internal: 0, internal_high: 0, offset: 0, offset_high: 0, h_event: event };
        let mut done = 0u32;
        let ok = unsafe { WriteFile(h, line.as_ptr(), line.len() as u32, &mut done, &mut ov as *mut _ as *mut std::ffi::c_void) };
        let mut result = Ok(());
        if ok == 0 {
            let err = std::io::Error::last_os_error().raw_os_error().unwrap_or(0);
            if err == 997 { // ERROR_IO_PENDING
                if unsafe { WaitForSingleObject(event, 3000) } == 0 {
                    let mut n = 0u32;
                    if unsafe { GetOverlappedResult(h, &mut ov, &mut n, 0) } == 0 {
                        result = Err(format!("pipe write failed ({})", std::io::Error::last_os_error()));
                    }
                } else {
                    unsafe { CancelIoEx(h, &mut ov); }
                    result = Err("pipe write timed out".into());
                }
            } else {
                result = Err(format!("pipe write failed ({})", err));
            }
        }
        unsafe { CloseHandle(event); }
        result
    }
}
