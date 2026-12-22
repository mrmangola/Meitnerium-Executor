using System;
using System.Text.Json;
using System.Threading.Tasks;
using QuorumAPI;

// Thin bridge to the proprietary .NET engine. All other logic is in Rust.
namespace EngineShim
{
    internal static class Program
    {
        private static QuorumModule quorum;

        private static void Reply(object value)
        {
            Console.Out.WriteLine(JsonSerializer.Serialize(value));
            Console.Out.Flush();
        }

        private static string Str(JsonElement root, string name, string fallback) =>
            root.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String
                ? v.GetString() ?? fallback : fallback;

        private static int Int(JsonElement root, string name, int fallback) =>
            root.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.Number && v.TryGetInt32(out int n)
                ? n : fallback;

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
                    switch (Str(root, "op", ""))
                    {
                        case "inject":
                        case "attach":
                        {
                            int pid = Int(root, "pid", 0);
                            // noCmd suppresses the in-client injection popups.
                            bool ok;
                            if (pid > 0) ok = await quorum.AttachAPI(pid, true);
                            else { await quorum.AttachAPI(true); ok = true; }
                            Reply(new { type = "result", op = "attach", ok });
                            break;
                        }
                        case "execute":
                            await quorum.ExecuteScript(Str(root, "code", ""));
                            Reply(new { type = "result", op = "execute", ok = true });
                            break;
                        case "login":
                            Reply(new { type = "result", op = "login", ok = true, started = true });
                            AccountLogin.Open((name, cookie) =>
                                Reply(new { type = "result", op = "loginSaved", ok = true, username = name }),
                                Reply);
                            break;
                        case "kill":
                            quorum.KillRoblox();
                            Reply(new { type = "result", op = "kill", ok = true });
                            break;
                        default:
                            Reply(new { type = "result", op = "unknown", ok = false, error = "not an engine op" });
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
