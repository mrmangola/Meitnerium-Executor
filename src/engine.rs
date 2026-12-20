// All non-engine logic lives in Rust. The C# shim only forwards engine calls.
use serde_json::{json, Value};
use std::process::Command;
use std::path::{Path, PathBuf};

fn exe_dir() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.to_path_buf()))
        .unwrap_or_default()
}

pub fn accounts_path() -> PathBuf { exe_dir().join("accounts.json") }

pub fn load_accounts() -> Vec<Value> {
    std::fs::read_to_string(accounts_path())
        .ok()
        .and_then(|s| serde_json::from_str::<Vec<Value>>(&s).ok())
        .unwrap_or_default()
}

pub fn save_accounts(list: &[Value]) {
    let _ = std::fs::write(accounts_path(), serde_json::to_string(list).unwrap_or_default());
}

// Send the account list (without secrets) to the UI.
// Fill avatars for accounts that don't have one (e.g. added via login).
pub fn fill_missing_avatars() {
    let mut list = load_accounts();
    let mut changed = false;
    for a in list.iter_mut() {
        if a.get("avatar").and_then(|v| v.as_str()).unwrap_or("").is_empty() {
            if let Some(cookie) = a.get("cookie").and_then(|v| v.as_str()) {
                let av = avatar_for(cookie);
                if !av.is_empty() { a["avatar"] = json!(av); changed = true; }
            }
        }
    }
    if changed { save_accounts(&list); }
}

pub fn send_accounts(proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) {
    let list: Vec<Value> = load_accounts()
        .iter()
        .filter_map(|a| {
            let username = a.get("username").and_then(|v| v.as_str())?.to_string();
            let avatar = a.get("avatar").and_then(|v| v.as_str()).unwrap_or("").trim();
            if avatar.is_empty() {
                Some(json!({ "username": username }))
            } else {
                Some(json!({ "username": username, "avatar": avatar }))
            }
        })
        .collect();
    let _ = proxy.send_event(super::UserEvent::Host(
        json!({ "type": "accounts", "accounts": list }).to_string()));
}

// Import the saved cookies on this PC, including avatars. No branding.
pub fn import_accounts(proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) -> usize {
    let mut count = 0;
    let appdata = std::env::var("APPDATA").unwrap_or_default();
    let path = Path::new(&appdata).join("UL").join("CookieAccess.json");
    if let Ok(text) = std::fs::read_to_string(&path) {
        if let Ok(rows) = serde_json::from_str::<Vec<Value>>(&text) {
            let mut list = load_accounts();
            for r in rows {
                let get = |k: &str| r.get(k).and_then(|v| v.as_str()).unwrap_or("").trim().to_string();
                let (name, cookie, avatar) = (get("Name"), get("Cookie"), get("AvatarUrl"));
                if name.is_empty() || cookie.is_empty() { continue; }
                if let Some(a) = list.iter_mut().find(|a| a.get("username").and_then(|v| v.as_str()) == Some(&name)) {
                    if a.get("cookie").and_then(|v| v.as_str()).unwrap_or("").is_empty() { count += 1; }
                    a["cookie"] = json!(cookie); a["avatar"] = json!(avatar);
                } else {
                    list.push(json!({ "username": name, "cookie": cookie, "avatar": avatar }));
                    count += 1;
                }
            }
            save_accounts(&list);
        }
    }
    send_accounts(proxy);
    let _ = proxy.send_event(super::UserEvent::Host(
        json!({ "type": "result", "op": "importAccounts", "ok": true, "count": count }).to_string()));
    count
}

// Look up the Roblox avatar headshot for an account (best effort).
fn avatar_for(cookie: &str) -> String {
    // First get the authenticated user ID.
    let uid = match ureq::get("https://users.roblox.com/v1/users/authenticated")
        .set("Cookie", &format!(".ROBLOSECURITY={}", cookie)).call() {
        Ok(r) => r.into_json::<Value>().ok()
            .and_then(|v| v.get("id").and_then(|x| x.as_u64())).unwrap_or(0),
        Err(_) => 0,
    };
    if uid == 0 { return String::new(); }
    let url = format!("https://thumbnails.roblox.com/v1/users/avatar-headshot?userIds={}&size=150x150&format=Png&isCircular=true", uid);
    match ureq::get(&url).call() {
        Ok(r) => r.into_json::<Value>().ok()
            .and_then(|v| v.get("data").and_then(|d| d.as_array()).cloned())
            .and_then(|a| a.first().and_then(|x| x.get("imageUrl").and_then(|u| u.as_str()).map(|s| s.to_string())))
            .unwrap_or_default(),
        Err(_) => String::new(),
    }
}

pub fn add_account(name: &str, cookie: &str, proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) {
    let name = name.trim();
    if name.is_empty() {
        let _ = proxy.send_event(super::UserEvent::Host(
            json!({ "type": "result", "op": "addAccount", "ok": false, "error": "Username required" }).to_string()));
        return;
    }
    let mut list = load_accounts();
    let existing = list.iter().find(|a| a.get("username").and_then(|v| v.as_str()) == Some(name));
    let need_avatar = existing.map(|a| a.get("avatar").and_then(|v| v.as_str()).unwrap_or("").is_empty()).unwrap_or(true);
    let avatar = if need_avatar { avatar_for(cookie.trim()) } else { String::new() };
    if let Some(a) = list.iter_mut().find(|a| a.get("username").and_then(|v| v.as_str()) == Some(name)) {
        a["cookie"] = json!(cookie.trim());
        if !avatar.is_empty() { a["avatar"] = json!(avatar); }
    } else {
        list.push(json!({ "username": name, "cookie": cookie.trim(), "avatar": avatar }));
    }
    save_accounts(&list);
    let _ = proxy.send_event(super::UserEvent::Host(
        json!({ "type": "result", "op": "addAccount", "ok": true, "username": name }).to_string()));
    send_accounts(proxy);
}

pub fn del_account(name: &str, proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) {
    let mut list = load_accounts();
    list.retain(|a| a.get("username").and_then(|v| v.as_str()) != Some(name));
    save_accounts(&list);
    send_accounts(proxy);
}

// Fetch public servers for a place ID (was in C#).
pub fn fetch_servers(place_id: &str, proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) {
    let url = format!("https://games.roblox.com/v1/games/{}/servers/Public?sortOrder=Asc&limit=10", place_id);
    let result = ureq::get(&url).timeout(std::time::Duration::from_secs(12)).call();
    let (servers, error) = match result {
        Ok(res) => match res.into_json::<Value>() {
            Ok(v) => {
                let list = v.get("data").and_then(|d| d.as_array()).cloned().unwrap_or_default();
                let servers: Vec<Value> = list.iter().map(|s| json!({
                    "id": s.get("id").and_then(|x| x.as_str()).unwrap_or(""),
                    "playing": s.get("playing").and_then(|v| v.as_i64()).unwrap_or(0),
                    "capacity": s.get("maxPlayers").and_then(|v| v.as_i64()).unwrap_or(0),
                })).collect();
                (servers, String::new())
            }
            Err(e) => (Vec::new(), e.to_string()),
        },
        Err(e) => (Vec::new(), e.to_string()),
    };
    let _ = proxy.send_event(super::UserEvent::Host(
        json!({ "type": "servers", "servers": servers, "error": error }).to_string()));
}

// Get an auth ticket from a cookie using the two-step CSRF flow (was in C#).
// Roblox returns 403 with an x-csrf-token header on the first call; ureq
// returns that as Err(Error::Status), so we must read the token from it.
fn auth_ticket(cookie: &str) -> Option<String> {
    fn post(cookie: &str, csrf: Option<&str>) -> Result<ureq::Response, ureq::Error> {
        let mut req = ureq::post("https://auth.roblox.com/v1/authentication-ticket");
        req = req.set("Cookie", &format!(".ROBLOSECURITY={}", cookie));
        req = req.set("Referer", "https://www.roblox.com/games/");
        req = req.set("Content-Type", "application/json");
        if let Some(c) = csrf { req = req.set("X-CSRF-TOKEN", c); }
        req.send("".as_bytes())
    }

    let csrf = match post(cookie, None) {
        Ok(res) => res.header("x-csrf-token").map(|s| s.to_string()),
        Err(ureq::Error::Status(_, res)) => res.header("x-csrf-token").map(|s| s.to_string()),
        Err(_) => None,
    };
    let res = match &csrf {
        Some(c) => post(cookie, Some(c)),
        None => post(cookie, None),
    };
    match res {
        Ok(r) => r.header("rbx-authentication-ticket").map(|s| s.to_string()),
        Err(ureq::Error::Status(_, r)) => r.header("rbx-authentication-ticket").map(|s| s.to_string()),
        Err(_) => None,
    }
}

// Launch selected accounts with their cookies (was in C#).
pub fn launch_group(place_id: &str, job_id: &str, users: &[String], proxy: &winit::event_loop::EventLoopProxy<super::UserEvent>) {
    if users.is_empty() {
        let _ = proxy.send_event(super::UserEvent::Host(
            json!({ "type": "result", "op": "launchGroup", "ok": false, "error": "no accounts selected" }).to_string()));
        return;
    }
    let accounts = load_accounts();
    let mut ok = 0;
    for user in users {
        let cookie = accounts.iter()
            .find(|a| a.get("username").and_then(|v| v.as_str()) == Some(user.as_str()))
            .and_then(|a| a.get("cookie").and_then(|v| v.as_str()))
            .unwrap_or("").to_string();
        if cookie.is_empty() { continue; }
        let Some(ticket) = auth_ticket(&cookie) else { continue; };
        let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_millis();
        let tracker = 100_000_000_000u64 + (std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos() as u64 % 30_000_000_000);
        let uri = if place_id.trim().is_empty() {
            format!("roblox-player:1+launchmode:app+gameinfo:{}+launchtime:{}+browsertrackerid:{}+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp", ticket, now, tracker)
        } else {
            let launcher = if job_id.is_empty() {
                format!("https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGame&browserTrackerId={}&placeId={}&isPlayTogetherGame=false", tracker, place_id)
            } else {
                format!("https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGameJob&browserTrackerId={}&placeId={}&gameId={}&isPlayTogetherGame=false", tracker, place_id, job_id)
            };
            let enc = urlencode(&launcher);
            format!("roblox-player:1+launchmode:play+gameinfo:{}+launchtime:{}+placelauncherurl:{}+browsertrackerid:{}+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp", ticket, now, enc, tracker)
        };
        if Command::new("cmd").args(["/C", "start", "", &uri]).spawn().is_ok() { ok += 1; }
        std::thread::sleep(std::time::Duration::from_millis(400));
    }
    let _ = proxy.send_event(super::UserEvent::Host(
        json!({ "type": "result", "op": "launchGroup", "ok": ok > 0,
                "error": if ok > 0 { Value::Null } else { json!("no valid cookies") } }).to_string()));
}

fn urlencode(s: &str) -> String {
    let mut out = String::new();
    for b in s.bytes() {
        match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'_' | b'.' | b'~' => out.push(b as char),
            _ => out.push_str(&format!("%{:02X}", b)),
        }
    }
    out
}

// Find the installed Roblox player (was in C#).
pub fn find_player() -> Option<PathBuf> {
    let local = std::env::var("LOCALAPPDATA").unwrap_or_default();
    for root in [Path::new(&local).join("Voidstrap").join("RblxVersions"),
                 Path::new(&local).join("Roblox").join("Versions"),
                 Path::new(&local).join("Bloxstrap").join("Versions")] {
        if let Ok(entries) = std::fs::read_dir(&root) {
            let mut found: Vec<_> = entries.filter_map(|e| e.ok())
                .filter(|e| e.path().join("RobloxPlayerBeta.exe").exists())
                .filter_map(|e| e.metadata().ok().and_then(|m| m.modified().ok().map(|t| (t, e.path().join("RobloxPlayerBeta.exe")))))
                .collect();
            found.sort_by(|a, b| b.0.cmp(&a.0));
            if let Some((_, p)) = found.first() { return Some(p.clone()); }
        }
    }
    None
}

// List every running Roblox process with its state (was in C#).
// `attached` is a list of PIDs reported by the engine.
pub fn list_clients(attached: &[i32]) -> Vec<Value> {
    use std::collections::HashSet;
    let set: HashSet<i32> = attached.iter().copied().collect();
    let out: Vec<Value> = super::process_list("RobloxPlayerBeta")
        .into_iter()
        .map(|(pid, title)| json!({
            "pid": pid,
            "name": if title.is_empty() { format!("Roblox ({})", pid) } else { title },
            "version": "",
            "state": if set.contains(&(pid as i32)) { "Injected" } else { "Running" },
        }))
        .collect();
    let mut out = out;
    out.sort_by_key(|v| v.get("pid").and_then(|x| x.as_i64()).unwrap_or(0));
    out
}
