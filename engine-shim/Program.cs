using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Text.Json;
using System.Threading.Tasks;
using QuorumAPI;

namespace EngineShim
{
    internal sealed class Account
    {
        public string username { get; set; }
        public string cookie { get; set; }
        public string avatar { get; set; } = "";
    }

    internal static class Program
    {
        private static QuorumModule quorum;
        private static readonly string AccountsPath =
            Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "accounts.json");

        private static void Reply(object value)
        {
            Console.Out.WriteLine(JsonSerializer.Serialize(value));
            Console.Out.Flush();
        }

        private static string GetStr(JsonElement root, string name, string fallback)
        {
            return root.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String
                ? v.GetString() ?? fallback : fallback;
        }

        private static int GetInt(JsonElement root, string name, int fallback)
        {
            return root.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.Number && v.TryGetInt32(out int n)
                ? n : fallback;
        }

        private static List<Account> LoadAccounts()
        {
            try { return JsonSerializer.Deserialize<List<Account>>(File.ReadAllText(AccountsPath)) ?? new List<Account>(); }
            catch { return new List<Account>(); }
        }

        private static void SaveAccounts(List<Account> list)
        {
            File.WriteAllText(AccountsPath, JsonSerializer.Serialize(list));
        }

        private static void SendAccounts()
        {
            var list = LoadAccounts().Select(a => new { username = a.username, avatar = a.avatar ?? "" }).ToArray();
            Reply(new { type = "accounts", accounts = list });
        }

        private static void ImportAccounts()
        {
            int count = 0;
            try
            {
                string path = Path.Combine(
                    Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                    "UL", "CookieAccess.json");
                if (File.Exists(path))
                {
                    using var doc = JsonDocument.Parse(File.ReadAllText(path));
                    var list = LoadAccounts();
                    foreach (var r in doc.RootElement.EnumerateArray())
                    {
                        string Field(string n) => r.TryGetProperty(n, out var v) && v.ValueKind == JsonValueKind.String
                            ? v.GetString() ?? "" : "";
                        string name = Field("Name").Trim();
                        string cookie = Field("Cookie").Trim();
                        string avatar = Field("AvatarUrl").Trim();
                        if (name.Length == 0 || cookie.Length == 0) continue;
                        var a = list.FirstOrDefault(x => x.username == name);
                        if (a == null)
                        {
                            list.Add(new Account { username = name, cookie = cookie, avatar = avatar });
                            count++;
                        }
                        else
                        {
                            if (string.IsNullOrWhiteSpace(a.cookie)) count++;
                            a.cookie = cookie;
                            a.avatar = avatar;
                        }
                    }
                    SaveAccounts(list);
                }
            }
            catch { }
            SendAccounts();
            Reply(new { type = "result", op = "importAccounts", ok = true, count = count });
        }

        private static string FindPlayer()
        {
            string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            foreach (string root in new[] { Path.Combine(local, "Voidstrap", "RblxVersions"), Path.Combine(local, "Roblox", "Versions") })
            {
                if (!Directory.Exists(root)) continue;
                string found = Directory.GetFiles(root, "RobloxPlayerBeta.exe", SearchOption.AllDirectories)
                    .OrderByDescending(File.GetLastWriteTime).FirstOrDefault();
                if (found != null) return found;
            }
            return null;
        }

        private static async Task FetchServers(string placeId)
        {
            try
            {
                using var client = new HttpClient { Timeout = TimeSpan.FromSeconds(12) };
                string url = $"https://games.roblox.com/v1/games/{placeId}/servers/Public?sortOrder=Asc&limit=10";
                string body = await client.GetStringAsync(url);
                using var doc = JsonDocument.Parse(body);
                var servers = new List<object>();
                foreach (var s in doc.RootElement.GetProperty("data").EnumerateArray())
                    servers.Add(new
                    {
                        id = s.GetProperty("id").GetString(),
                        playing = s.GetProperty("playing").GetInt32(),
                        capacity = s.GetProperty("maxPlayers").GetInt32()
                    });
                Reply(new { type = "servers", servers });
            }
            catch (Exception ex)
            {
                Reply(new { type = "servers", servers = Array.Empty<object>(), error = ex.Message });
            }
        }

        private static async Task LaunchGroup(string placeId, string jobId, string usersJson)
        {
            string[] users;
            try { users = JsonSerializer.Deserialize<string[]>(usersJson) ?? Array.Empty<string>(); }
            catch { users = Array.Empty<string>(); }
            if (users.Length == 0) { Reply(new { type = "result", op = "launchGroup", ok = false, error = "no accounts selected" }); return; }

            var accounts = LoadAccounts();
            int ok = 0;
            foreach (string user in users)
            {
                var acc = accounts.FirstOrDefault(a => a.username == user);
                if (acc == null || string.IsNullOrWhiteSpace(acc.cookie))
                {
                    Reply(new { type = "log", text = "No cookie for " + user });
                    continue;
                }
                try
                {
                    string ticket = await AuthTicket(acc.cookie);
                    if (string.IsNullOrEmpty(ticket))
                    {
                        Reply(new { type = "log", text = "Expired cookie: " + user });
                        continue;
                    }
                    long now = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
                    string tracker = Random.Shared.NextInt64(100000000000, 130000000000).ToString();
                    string uri;
                    if (string.IsNullOrWhiteSpace(placeId))
                    {
                        uri = $"roblox-player:1+launchmode:app+gameinfo:{ticket}+launchtime:{now}" +
                              $"+browsertrackerid:{tracker}+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp";
                    }
                    else
                    {
                        string launcher = string.IsNullOrEmpty(jobId)
                            ? $"https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGame&browserTrackerId={tracker}&placeId={placeId}&isPlayTogetherGame=false"
                            : $"https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGameJob&browserTrackerId={tracker}&placeId={placeId}&gameId={jobId}&isPlayTogetherGame=false";
                        uri = $"roblox-player:1+launchmode:play+gameinfo:{ticket}+launchtime:{now}" +
                              $"+placelauncherurl:{Uri.EscapeDataString(launcher)}+browsertrackerid:{tracker}" +
                              "+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp";
                    }
                    Process.Start(new ProcessStartInfo(uri) { UseShellExecute = true });
                    ok++;
                    await Task.Delay(400);
                }
                catch (Exception ex) { Reply(new { type = "log", text = "Launch failed for " + user + ": " + ex.Message }); }
            }
            Reply(new { type = "result", op = "launchGroup", ok = ok > 0,
                        error = ok > 0 ? null : "no valid cookies" });
        }

        private static readonly HttpClient AuthClient = new HttpClient();
        private static async Task<string> AuthTicket(string cookie)
        {
            HttpRequestMessage Build(string csrf)
            {
                var r = new HttpRequestMessage(HttpMethod.Post,
                    "https://auth.roblox.com/v1/authentication-ticket");
                r.Headers.TryAddWithoutValidation("Cookie", ".ROBLOSECURITY=" + cookie);
                r.Headers.TryAddWithoutValidation("Referer", "https://www.roblox.com/games/");
                if (csrf != null) r.Headers.TryAddWithoutValidation("X-CSRF-TOKEN", csrf);
                r.Content = new System.Net.Http.StringContent("", System.Text.Encoding.UTF8, "application/json");
                return r;
            }
            using var first = await AuthClient.SendAsync(Build(null));
            string csrf = first.Headers.TryGetValues("x-csrf-token", out var c) ? c.FirstOrDefault() : null;
            using var res = csrf != null ? await AuthClient.SendAsync(Build(csrf)) : first;
            return res.Headers.TryGetValues("rbx-authentication-ticket", out var t)
                ? t.FirstOrDefault() : null;
        }

        private static async Task<int> Main()
        {
            QuorumModule.UseAutoUpdate = true;
            QuorumModule.UseAPIAutoUpdate = true;
            QuorumModule.UseDependencyChecker = true;
            QuorumModule.AutoUpdateLogs = false;
            QuorumModule.MsgBoxLogs = false;
            QuorumModule.DisableMissingWarning = false;
            quorum = new QuorumModule("Rosemary");
            quorum.UseOutput(true);
            QuorumModule.Logger.OnLog += (m, c) => Reply(new { type = "log", text = m });
            QuorumModule.Logger.StartRobloxLogWatcher(1000);

            // Fresh installs start with no accounts: bring in the saved
            // cookies automatically so the account manager is ready on boot.
            if (LoadAccounts().Count == 0) ImportAccounts();

            string line;
            while ((line = Console.In.ReadLine()) != null)
            {
                if (string.IsNullOrWhiteSpace(line)) continue;
                try
                {
                    using var doc = JsonDocument.Parse(line);
                    var root = doc.RootElement;
                    string op = GetStr(root,"op","");
                    switch (op)
                    {
                        case "inject": goto case "attach";
                        case "launch":
                        {
                            string exe = FindPlayer();
                            if (exe == null) { Reply(new { type = "result", op = "launch", ok = false, error = "player not found" }); break; }
                            Process.Start(exe);
                            Reply(new { type = "result", op = "launch", ok = true });
                            break;
                        }
                        case "attach":
                        {
                            int pid = GetInt(root,"pid",0);
                            bool ok;
                            // noCmd = true suppresses the in-client injection popups.
                            if (pid > 0) ok = await quorum.AttachAPI(pid, true);
                            else { await quorum.AttachAPI(true); ok = true; }
                            Reply(new { type = "result", op, ok });
                            break;
                        }
                        case "execute":
                            await quorum.ExecuteScript(GetStr(root,"code",""));
                            Reply(new { type = "result", op, ok = true });
                            break;
                        case "clients":
                        {
                            // List every running Roblox process (including ones the
                            // executor hasn't attached to yet), with a live state.
                            var attached = new HashSet<int>();
                            try { foreach (var c in quorum.GetClientsList()) attached.Add(c.id); }
                            catch { }
                            var clients = Process.GetProcessesByName("RobloxPlayerBeta")
                                .Select(p => new {
                                    pid = p.Id,
                                    name = string.IsNullOrWhiteSpace(p.MainWindowTitle)
                                        ? "Roblox (" + p.Id + ")" : p.MainWindowTitle,
                                    version = "",
                                    state = attached.Contains(p.Id) ? "Injected" : "Running"
                                })
                                .OrderBy(c => c.pid)
                                .ToArray();
                            Reply(new { type = "clients", clients });
                            break;
                        }
                        case "kill":
                            quorum.KillRoblox();
                            Reply(new { type = "result", op, ok = true });
                            break;
                        case "accounts": SendAccounts(); break;
                        case "importAccounts": ImportAccounts(); break;
                        case "login":
                            Reply(new { type = "result", op = "login", ok = true, started = true });
                            AccountLogin.Open((name, cookie) =>
                            {
                                var list = LoadAccounts();
                                var existing = list.FirstOrDefault(a => a.username == name);
                                if (existing != null) existing.cookie = cookie;
                                else list.Add(new Account { username = name, cookie = cookie });
                                SaveAccounts(list);
                            }, Reply);
                            break;
                        case "addAccount":
                        {
                            string name = GetStr(root,"username","").Trim();
                            string cookie = GetStr(root,"cookie","").Trim();
                            if (!string.IsNullOrWhiteSpace(name))
                            {
                                var list = LoadAccounts();
                                var acc = list.FirstOrDefault(a => a.username == name);
                                if (acc == null)
                                    list.Add(new Account { username = name, cookie = cookie });
                                else
                                    acc.cookie = cookie;   // update an existing account's cookie
                                SaveAccounts(list);
                                Reply(new { type = "result", op = "addAccount", ok = true, username = name });
                            }
                            else
                                Reply(new { type = "result", op = "addAccount", ok = false, error = "Username required" });
                            SendAccounts();
                            break;
                        }
                        case "delAccount":
                        {
                            string name = GetStr(root,"username","");
                            var list = LoadAccounts();
                            list.RemoveAll(a => a.username == name);
                            SaveAccounts(list);
                            SendAccounts();
                            break;
                        }
                        case "servers": await FetchServers(GetStr(root,"placeId","")); break;
                        case "launchGroup":
                        {
                            string usersJson = root.TryGetProperty("users", out var uv) &&
                                uv.ValueKind == JsonValueKind.Array
                                ? uv.GetRawText() : GetStr(root, "users", "[]");
                            await LaunchGroup(GetStr(root,"placeId",""),
                                              GetStr(root,"jobId",""), usersJson);
                            break;
                        }
                        default:
                            Reply(new { type = "result", op, ok = false, error = "unknown op" });
                            break;
                    }
                }
                catch (Exception ex)
                {
                    Reply(new { type = "result", op = "error", ok = false, error = ex.Message });
                }
            }
            return 0;
        }
    }
}
