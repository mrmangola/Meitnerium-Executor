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
            var list = LoadAccounts().Select(a => new { username = a.username }).ToArray();
            Reply(new { type = "accounts", accounts = list });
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
            string exe = FindPlayer();
            if (exe == null) { Reply(new { type = "result", op = "launchGroup", ok = false, error = "player not found" }); return; }
            foreach (string user in users)
            {
                try
                {
                    var psi = new ProcessStartInfo(exe)
                    {
                        UseShellExecute = true,
                        Arguments = $"--placeId {placeId}" + (string.IsNullOrEmpty(jobId) ? "" : $" --jobId {jobId}")
                    };
                    psi.EnvironmentVariables["MEITNERIUM_ACCOUNT"] = user;
                    Process.Start(psi);
                    await Task.Delay(500);
                }
                catch (Exception ex) { Reply(new { type = "log", text = "Launch failed for " + user + ": " + ex.Message }); }
            }
            Reply(new { type = "result", op = "launchGroup", ok = true });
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
                            string name = GetStr(root,"username","");
                            if (!string.IsNullOrWhiteSpace(name))
                            {
                                var list = LoadAccounts();
                                if (list.All(a => a.username != name))
                                {
                                    list.Add(new Account { username = name, cookie = GetStr(root,"cookie","") });
                                    SaveAccounts(list);
                                }
                            }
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
