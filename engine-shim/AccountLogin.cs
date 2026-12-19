using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Text.Json;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace EngineShim
{
    // Native "sign in with Roblox" flow: a private WebView2 window captures the
    // .ROBLOSECURITY cookie after a real login, then adds the account locally.
    internal static class AccountLogin
    {
        internal static void Open(Action<string, string> addAccount, Action<object> reply)
        {
            var thread = new Thread(() =>
            {
                var profile = Path.Combine(Path.GetTempPath(),
                    "meitnerium-login-" + Guid.NewGuid().ToString("N"));
                WebView2 web = null;
                Form form = null;
                System.Windows.Forms.Timer poll = null;
                bool busy = false;
                bool done = false;

                form = new Form
                {
                    Text = "Meitnerium - Sign in to Roblox",
                    Width = 520,
                    Height = 760,
                    StartPosition = FormStartPosition.CenterScreen,
                    BackColor = Color.FromArgb(20, 22, 27),
                    ShowInTaskbar = true,
                    TopMost = true
                };
                form.Icon = SystemIcons.Shield;

                var header = new Label
                {
                    Text = "Sign in to Roblox. Your account is added automatically when login completes.",
                    Dock = DockStyle.Top,
                    Height = 56,
                    Padding = new Padding(16, 12, 16, 12),
                    ForeColor = Color.FromArgb(210, 210, 214),
                    BackColor = Color.FromArgb(20, 22, 27),
                    Font = new Font("Segoe UI", 10f)
                };
                web = new WebView2
                {
                    Dock = DockStyle.Fill,
                    CreationProperties = new CoreWebView2CreationProperties
                    {
                        UserDataFolder = profile
                    },
                    DefaultBackgroundColor = Color.FromArgb(20, 22, 27)
                };

                form.Controls.Add(web);
                form.Controls.Add(header);
                form.BringToFront();
                web.BringToFront();

                void Finish()
                {
                    if (done) return;
                    done = true;
                    poll?.Stop();
                    if (form.IsHandleCreated && !form.IsDisposed)
                        form.BeginInvoke(new Action(() => { try { form.Close(); } catch { } }));
                    try { web?.Dispose(); } catch { }
                    _ = System.Threading.Tasks.Task.Run(async () =>
                    {
                        await System.Threading.Tasks.Task.Delay(1500);
                        try { Directory.Delete(profile, true); } catch { }
                    });
                }

                poll = new System.Windows.Forms.Timer { Interval = 700 };
                poll.Tick += async (_, __) =>
                {
                    if (busy || done || web.CoreWebView2 == null) return;
                    busy = true;
                    try
                    {
                        var cookies = await web.CoreWebView2.CookieManager
                            .GetCookiesAsync("https://www.roblox.com");
                        var c = cookies.FirstOrDefault(x =>
                            x.Name == ".ROBLOSECURITY" && x.Value.Length > 20);
                        if (c == null) return;

                        string cookie = c.Value;
                        string name = await LookupName(cookie);
                        if (string.IsNullOrWhiteSpace(name)) name = "RobloxUser";
                        addAccount(name, cookie);
                        reply(new { type = "result", op = "login", ok = true, username = name });
                        reply(new { type = "accounts", accounts = new[] { new { username = name } } });
                        Finish();
                    }
                    catch (Exception ex)
                    {
                        reply(new { type = "result", op = "login", ok = false, error = ex.Message });
                        Finish();
                    }
                    finally { busy = false; }
                };

                form.Load += async (_, __) =>
                {
                    try
                    {
                        await web.EnsureCoreWebView2Async();
                        web.CoreWebView2.Settings.AreDevToolsEnabled = false;
                        web.CoreWebView2.Settings.IsStatusBarEnabled = false;
                        web.CoreWebView2.Navigate("https://www.roblox.com/login");
                        poll.Start();
                        form.Activate();
                        form.BringToFront();
                    }
                    catch (Exception ex)
                    {
                        reply(new { type = "result", op = "login", ok = false, error = ex.Message });
                        Finish();
                    }
                };
                form.FormClosed += (_, __) => Finish();

                Application.Run(form);
            });
            thread.SetApartmentState(ApartmentState.STA);
            thread.IsBackground = true;
            thread.Start();
        }

        private static async System.Threading.Tasks.Task<string> LookupName(string cookie)
        {
            try
            {
                using var client = new HttpClient();
                client.DefaultRequestHeaders.Add("Cookie", ".ROBLOSECURITY=" + cookie);
                client.DefaultRequestHeaders.Add("User-Agent",
                    "Mozilla/5.0 (Windows NT 10.0; Win64; x64)");
                string json = await client.GetStringAsync(
                    "https://users.roblox.com/v1/users/authenticated");
                using var doc = JsonDocument.Parse(json);
                if (doc.RootElement.TryGetProperty("name", out var n))
                    return n.GetString();
            }
            catch { }
            return null;
        }
    }
}
