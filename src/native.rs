// Native Kite engine bridge — drives the compiled C++ injector/payload
// directly from Rust. QuorumAPI remains as a fallback.
use serde_json::{json, Value};
use std::io::{BufRead, BufReader, Write};
use std::os::windows::process::CommandExt;
use std::process::{Child, Command, Stdio};
use std::sync::{Arc, Mutex};
use std::thread;

const CREATE_NO_WINDOW: u32 = 0x0800_0000;

#[derive(Clone)]
pub struct NativeSession {
    pub pid: u32,
    pub pipe: String,
    pub injector: std::path::PathBuf,
    pub payload: std::path::PathBuf,
    pub profile: std::path::PathBuf,
    pub tables: std::path::PathBuf,
    pub version: String,
    pub child: Arc<Mutex<Option<Child>>>,
}

fn engine_dir() -> std::path::PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.join("kite")))
        .unwrap_or_else(|| std::path::PathBuf::from("kite"))
}

// Find the installed Roblox version folder name for a PID.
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

// Detect Roblox build version from version JSONs in the Roblox Versions folder.
fn detect_profile(version: &str, kite_dir: &std::path::Path) -> Option<std::path::PathBuf> {
    // The Kite engine ships verified profiles for 0.749/0.750/0.751.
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
    // KiteHelper (exeki-external.exe) is the real attach entrypoint: it uses
    // the out-of-process Lua bridge compatible with Roblox's patched Luau VM.
    let injector = dir.join("exeki-external.exe");
    let payload = dir.join("exeki-payload.dll");
    let tables = dir.clone();
    if !injector.exists() || !payload.exists() {
        return Err("native engine files missing".into());
    }
    let version = client_version(pid);
    let profile = detect_profile(&version, &dir)
        .ok_or_else(|| "no matching Roblox profile".to_string())?;
    let pipe_short = format!("meitn-{}", pid);
    let pipe_full = format!(r"\\.\pipe\{}", pipe_short);

    let mut cmd = Command::new(&injector);
    cmd.arg("--pid").arg(pid.to_string())
        .arg("--pipe").arg(&pipe_short)
        .arg("--profile").arg(&profile)
        .arg("--tables").arg(&tables)
        .arg("--version").arg(if version.is_empty() { "0.751" } else { &version })
        .creation_flags(CREATE_NO_WINDOW)
        .stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::piped());
    let child = cmd.spawn().map_err(|e| format!("injector failed: {}", e))?;
    let session = NativeSession {
        pid, pipe: pipe_full.clone(), injector, payload, profile, tables, version,
        child: Arc::new(Mutex::new(Some(child))),
    };
    // Connect to the payload pipe in the background so the helper's
    // handshake completes and its events are forwarded to the UI.
    let px = super::HOST_PROXY.lock().unwrap().clone();
    thread::spawn(move || {
        for _ in 0..60 {
            let f = std::fs::OpenOptions::new().read(true).write(true).open(&pipe_full);
            if let Ok(file) = f {
                let mut reader = BufReader::new(file);
                let mut last = String::new();
                loop {
                    let mut line = String::new();
                    match reader.read_line(&mut line) {
                        Ok(0) | Err(_) => return,
                        Ok(_) => {
                            let text = line.trim();
                            if text == last { continue; }
                            last = text.to_string();
                            if let Some(p) = &px {
                                // Surface the `status` text cleanly instead of raw JSON spam.
                                let msg = serde_json::from_str::<Value>(text).ok()
                                    .and_then(|v| v.get("text").and_then(|t| t.as_str()).map(|s| s.to_string()))
                                    .unwrap_or_else(|| text.to_string());
                                let _ = p.send_event(super::UserEvent::Host(format!(
                                    "{{\"type\":\"log\",\"text\":{}}}",
                                    serde_json::to_string(&msg).unwrap_or_default())));
                            }
                        }
                    }
                }
            }
            thread::sleep(std::time::Duration::from_millis(500));
        }
    });
    Ok(session)
}

// Write one JSON line to the payload's named pipe.
fn pipe_write(pipe: &str, line: &str) -> Result<(), String> {
    use std::os::windows::io::AsRawHandle;
    let f = std::fs::OpenOptions::new().read(true).write(true).open(pipe)
        .map_err(|e| format!("pipe connect failed: {}", e))?;
    let mut h = f.as_raw_handle() as isize;
    let mut data = line.as_bytes().to_vec();
    data.push(b'\n');
    let mut written = 0usize;
    let res = write_pipe_sync(&mut h, &data, &mut written);
    if res.is_err() { return res.map_err(|e| e.to_string()); }
    Ok(())
}

#[cfg(windows)]
fn write_pipe_sync(h: &mut isize, data: &[u8], written: &mut usize) -> Result<(), String> {
    #[link(name = "kernel32")]
    extern "system" {
        fn WriteFile(h: isize, buf: *const u8, len: u32, out: *mut u32, ov: *mut std::ffi::c_void) -> i32;
    }
    let mut done = 0u32;
    let ok = unsafe { WriteFile(*h, data.as_ptr(), data.len() as u32, &mut done, std::ptr::null_mut()) };
    *written = done as usize;
    if ok == 0 { return Err("WriteFile failed".into()); }
    Ok(())
}

impl NativeSession {
    pub fn execute(&self, code: &str, run_id: &str) -> Result<(), String> {
        let escaped = code.replace('\\', "\\\\")
            .replace('"', "\\\"")
            .replace('\n', "\\n")
            .replace('\r', "\\r")
            .replace('\t', "\\t");
        let line = format!("{{\"command\":\"execute\",\"run_id\":\"{}\",\"source\":\"{}\"}}", run_id, escaped);
        pipe_write(&self.pipe, &line)
    }

    pub fn is_alive(&self) -> bool {
        self.child.lock().map(|g| g.as_ref().map(|c| c.id()).is_some()).unwrap_or(false)
    }
}
