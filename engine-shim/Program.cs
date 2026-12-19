using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Text.Json;
using System.Security.Cryptography;
using System.Threading.Tasks;
using QuorumAPI;

namespace EngineShim
{
    internal sealed class Account
    {
        public string username { get; set; } = "";
        public string cookie { get; set; } = "";
        public long userId { get; set; }
        public string displayName { get; set; } = "";
        public long robux { get; set; } = -1;
        public string avatarUrl { get; set; } = "";
        public bool expired { get; set; }
    }

    internal static class Program
    {
        private static QuorumModule quorum;
        private static readonly string AccountsDirectory =
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Meitnerium");
        private static readonly string AccountsPath = Path.Combine(AccountsDirectory, "accounts.dat");
        private static readonly string LegacyAccountsPath =
            Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "accounts.json");
        private static readonly HttpClient RobloxHttp = new HttpClient(
            new HttpClientHandler { AllowAutoRedirect = false, UseCookies = false })
        { Timeout = TimeSpan.FromSeconds(12) };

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
            try
            {
                if (File.Exists(AccountsPath))
                {
                    byte[] plain = ProtectedData.Unprotect(File.ReadAllBytes(AccountsPath), null, DataProtectionScope.CurrentUser);
                    return JsonSerializer.Deserialize<List<Account>>(plain) ?? new List<Account>();
                }
            }
            catch { }

            // Migrate the old plaintext store once. Remove it only after encrypted save succeeds.
            try
            {
                if (File.Exists(LegacyAccountsPath))
                {
                    var legacy = JsonSerializer.Deserialize<List<Account>>(File.ReadAllText(LegacyAccountsPath)) ?? new List<Account>();
                    if (!SaveAccounts(legacy)) return new List<Account>();
                    File.Delete(LegacyAccountsPath);
                    return legacy;
                }
            }
            catch { }
            return new List<Account>();
        }

        private static bool SaveAccounts(List<Account> list)
        {
            try
            {
                Directory.CreateDirectory(AccountsDirectory);
                byte[] plain = JsonSerializer.SerializeToUtf8Bytes(list);
                byte[] protectedBytes = ProtectedData.Protect(plain, null, DataProtectionScope.CurrentUser);
                string temp = AccountsPath + ".tmp";
                File.WriteAllBytes(temp, protectedBytes);
                File.Move(temp, AccountsPath, true);
                return true;
            }
            catch { return false; }
        }

        private static void SendAccounts()
        {
            // Never send session values back to the WebView.
            var list = LoadAccounts().Select(a => new
            {
                username = a.username,
                displayName = a.displayName,
                userId = a.userId,
                robux = a.robux,
                avatarUrl = a.avatarUrl,
                expired = a.expired
            }).ToArray();
            Reply(new { type = "accounts", accounts = list });
        }

        private static string CleanCookie(string value)
        {
            string cookie = (value ?? "").Trim();
            int start = cookie.IndexOf(".ROBLOSECURITY=", StringComparison.OrdinalIgnoreCase);
            if (start >= 0) cookie = cookie.Substring(start + ".ROBLOSECURITY=".Length);
            else if (cookie.StartsWith("ROBLOSECURITY=", StringComparison.OrdinalIgnoreCase))
                cookie = cookie.Substring("ROBLOSECURITY=".Length);
            int end = cookie.IndexOf(';');
            if (end >= 0) cookie = cookie.Substring(0, end);
            return cookie.Trim().Trim('"').Trim();
        }

        private static async Task<long> FetchRobux(string cookie, long userId)
        {
            try
            {
                using var request = new HttpRequestMessage(HttpMethod.Get,
                    $"https://economy.roblox.com/v1/users/{userId}/currency");
                request.Headers.TryAddWithoutValidation("Cookie", ".ROBLOSECURITY=" + cookie);
                using var response = await RobloxHttp.SendAsync(request);
                if (!response.IsSuccessStatusCode) return -1;
                using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
                return json.RootElement.GetProperty("robux").GetInt64();
            }
            catch { return -1; }
        }

        private static async Task<string> FetchAvatar(string userId)
        {
            try
            {
                using var response = await RobloxHttp.GetAsync(
                    $"https://thumbnails.roblox.com/v1/users/avatar-headshot?userIds={userId}&size=150x150&format=Png&isCircular=false");
                if (!response.IsSuccessStatusCode) return "";
                using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
                var data = json.RootElement.GetProperty("data");
                return data.GetArrayLength() > 0 ? data[0].GetProperty("imageUrl").GetString() ?? "" : "";
            }
            catch { return ""; }
        }

        // Session values are sent only to Roblox profile, currency and thumbnail endpoints.
        // They are never logged or returned to the UI.
        private static async Task<string?> RefreshAccount(Account account)
        {
            using var request = new HttpRequestMessage(HttpMethod.Get, "https://users.roblox.com/v1/users/authenticated");
            request.Headers.TryAddWithoutValidation("Cookie", ".ROBLOSECURITY=" + account.cookie);
            using var response = await RobloxHttp.SendAsync(request);

            if (response.StatusCode == System.Net.HttpStatusCode.Unauthorized ||
                response.StatusCode == System.Net.HttpStatusCode.Forbidden)
            {
                account.expired = true;
                return "That Roblox session is invalid or expired.";
            }
            if ((int)response.StatusCode == 429)
                return "Roblox is rate-limiting account checks. Wait a little and retry.";
            if (!response.IsSuccessStatusCode)
                return $"Roblox profile check failed (HTTP {(int)response.StatusCode}).";

            using var json = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
            var root = json.RootElement;
            account.userId = root.GetProperty("id").GetInt64();
            account.username = root.GetProperty("name").GetString() ?? account.username;
            account.displayName = root.TryGetProperty("displayName", out var display)
                ? display.GetString() ?? account.username : account.username;
            account.expired = false;
            account.robux = await FetchRobux(account.cookie, account.userId);
            account.avatarUrl = await FetchAvatar(account.userId.ToString());
            return null;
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

        private static async Task<string?> LaunchAccount(Account account, long? placeId, string jobId)
        {
            try
            {
                HttpRequestMessage Build(string? csrf)
                {
                    var request = new HttpRequestMessage(HttpMethod.Post, "https://auth.roblox.com/v1/authentication-ticket");
                    request.Headers.TryAddWithoutValidation("Cookie", ".ROBLOSECURITY=" + account.cookie);
                    request.Headers.TryAddWithoutValidation("Referer", "https://www.roblox.com/games/");
                    if (csrf != null) request.Headers.TryAddWithoutValidation("X-CSRF-TOKEN", csrf);
                    request.Content = new StringContent("", System.Text.Encoding.UTF8, "application/json");
                    return request;
                }

                using var firstRequest = Build(null);
                using var firstResponse = await RobloxHttp.SendAsync(firstRequest);
                string? csrf = firstResponse.Headers.TryGetValues("x-csrf-token", out var values) ? values.FirstOrDefault() : null;
                if (string.IsNullOrEmpty(csrf))
                    return (int)firstResponse.StatusCode == 429
                        ? "Roblox is rate-limiting launches. Wait and retry."
                        : "Roblox did not provide an authentication challenge. Refresh the account and retry.";

                using var retryRequest = Build(csrf);
                using var response = await RobloxHttp.SendAsync(retryRequest);
                if ((int)response.StatusCode == 429) return "Roblox is rate-limiting launches. Wait and retry.";
                if (!response.Headers.TryGetValues("rbx-authentication-ticket", out var tickets))
                {
                    if (response.StatusCode == System.Net.HttpStatusCode.Unauthorized ||
                        response.StatusCode == System.Net.HttpStatusCode.Forbidden)
                        account.expired = true;
                    return "Roblox could not create a launch ticket. The session may have expired.";
                }

                string ticket = tickets.First();
                long now = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
                string tracker = Random.Shared.NextInt64(100000000000, 130000000000).ToString();
                string launchUri;
                if (placeId == null)
                {
                    launchUri = $"roblox-player:1+launchmode:app+gameinfo:{ticket}+launchtime:{now}" +
                        $"+browsertrackerid:{tracker}+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp";
                }
                else
                {
                    string launcher = string.IsNullOrWhiteSpace(jobId)
                        ? $"https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGame&browserTrackerId={tracker}&placeId={placeId}&isPlayTogetherGame=false"
                        : $"https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGameJob&browserTrackerId={tracker}&placeId={placeId}&gameId={jobId}&isPlayTogetherGame=false";
                    launchUri = $"roblox-player:1+launchmode:play+gameinfo:{ticket}+launchtime:{now}" +
                        $"+placelauncherurl:{Uri.EscapeDataString(launcher)}+browsertrackerid:{tracker}" +
                        "+robloxLocale:en_us+gameLocale:en_us+channel:+LaunchExp:InApp";
                }

                Process.Start(new ProcessStartInfo(launchUri) { UseShellExecute = true });
                return null;
            }
            catch (Exception ex) { return ex.Message; }
        }

        private static async Task LaunchGroup(string placeId, string jobId, string usersJson)
        {
            string[] users;
            try { users = JsonSerializer.Deserialize<string[]>(usersJson) ?? Array.Empty<string>(); }
            catch { users = Array.Empty<string>(); }
            if (users.Length == 0)
            {
                Reply(new { type = "result", op = "launchGroup", ok = false, error = "no accounts selected" });
                return;
            }
            long? targetPlace = null;
            if (!string.IsNullOrWhiteSpace(placeId))
            {
                if (!long.TryParse(placeId, out long parsedPlace) || parsedPlace <= 0)
                {
                    Reply(new { type = "result", op = "launchGroup", ok = false, error = "enter a valid Roblox Place ID" });
                    return;
                }
                targetPlace = parsedPlace;
            }

            var accounts = LoadAccounts();
            int launched = 0;
            foreach (string user in users)
            {
                var account = accounts.FirstOrDefault(a =>
                    string.Equals(a.username, user, StringComparison.OrdinalIgnoreCase));
                if (account == null)
                {
                    Reply(new { type = "log", text = "Account not found: " + user });
                    continue;
                }

                if (account.expired || account.userId <= 0)
                {
                    string? refreshError = await RefreshAccount(account);
                    if (refreshError != null)
                    {
                        Reply(new { type = "log", text = user + ": " + refreshError });
                        continue;
                    }
                }

                string? error = await LaunchAccount(account, targetPlace, jobId);
                if (error != null)
                {
                    Reply(new { type = "log", text = user + ": " + error });
                    continue;
                }

                launched++;
                if (launched < users.Length) await Task.Delay(2500);
            }

            SaveAccounts(accounts);
            SendAccounts();
            Reply(new
            {
                type = "result", op = "launchGroup", ok = launched > 0,
                error = launched == 0 ? "No selected accounts could be launched." : null
            });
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
                            var clients = quorum.GetClientsList()
                                .Select(c => new { pid = c.id, name = c.name, version = c.version, state = c.state })
                                .ToArray();
                            Reply(new { type = "clients", clients });
                            break;
                        }
                        case "kill":
                            quorum.KillRoblox();
                            Reply(new { type = "result", op, ok = true });
                            break;
                        case "accounts": SendAccounts(); break;
                        case "addAccount":
                        {
                            string cookie = CleanCookie(GetStr(root, "cookie", ""));
                            if (cookie.Length < 20 || cookie.Length > 8192)
                            {
                                Reply(new { type = "accountResult", op = "addAccount", ok = false, message = "Paste a valid .ROBLOSECURITY value." });
                                break;
                            }

                            var candidate = new Account { cookie = cookie };
                            string? error = await RefreshAccount(candidate);
                            if (error != null || candidate.userId <= 0)
                            {
                                Reply(new { type = "accountResult", op = "addAccount", ok = false, message = error ?? "Roblox could not verify that session." });
                                break;
                            }

                            var list = LoadAccounts();
                            var existing = list.FirstOrDefault(a => a.userId == candidate.userId ||
                                string.Equals(a.username, candidate.username, StringComparison.OrdinalIgnoreCase));
                            if (existing != null)
                            {
                                existing.cookie = candidate.cookie;
                                existing.username = candidate.username;
                                existing.displayName = candidate.displayName;
                                existing.robux = candidate.robux;
                                existing.avatarUrl = candidate.avatarUrl;
                                existing.expired = false;
                            }
                            else list.Insert(0, candidate);

                            if (!SaveAccounts(list))
                            {
                                Reply(new { type = "accountResult", op = "addAccount", ok = false, message = "Could not save this account securely on Windows." });
                                break;
                            }
                            SendAccounts();
                            Reply(new { type = "accountResult", op = "addAccount", ok = true, message = $"Verified @{candidate.username}." });
                            break;
                        }
                        case "refreshAccount":
                        {
                            string name = GetStr(root, "username", "");
                            var list = LoadAccounts();
                            var account = list.FirstOrDefault(a => string.Equals(a.username, name, StringComparison.OrdinalIgnoreCase));
                            if (account == null)
                            {
                                Reply(new { type = "accountResult", op = "refreshAccount", ok = false, message = "Account not found." });
                                break;
                            }
                            string? error = await RefreshAccount(account);
                            SaveAccounts(list);
                            SendAccounts();
                            Reply(new { type = "accountResult", op = "refreshAccount", ok = error == null, message = error ?? $"Updated @{account.username}." });
                            break;
                        }
                        case "refreshAccounts":
                        {
                            var list = LoadAccounts();
                            int updated = 0;
                            int failed = 0;
                            foreach (var account in list)
                            {
                                string? error = await RefreshAccount(account);
                                if (error == null) updated++; else failed++;
                                await Task.Delay(350);
                            }
                            SaveAccounts(list);
                            SendAccounts();
                            Reply(new { type = "accountResult", op = "refreshAccounts", ok = failed == 0, message = $"Updated {updated} account(s); {failed} need attention." });
                            break;
                        }
                        case "delAccount":
                        {
                            string name = GetStr(root, "username", "");
                            var list = LoadAccounts();
                            list.RemoveAll(a => string.Equals(a.username, name, StringComparison.OrdinalIgnoreCase));
                            if (!SaveAccounts(list))
                            {
                                Reply(new { type = "accountResult", op = "delAccount", ok = false, message = "Could not update the encrypted account store." });
                                break;
                            }
                            SendAccounts();
                            Reply(new { type = "accountResult", op = "delAccount", ok = true, message = "Account removed." });
                            break;
                        }
                        case "servers": await FetchServers(GetStr(root,"placeId","")); break;
                        case "launchGroup":
                            await LaunchGroup(GetStr(root,"placeId",""),
                                              GetStr(root,"jobId",""),
                                              GetStr(root,"users","[]"));
                            break;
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
