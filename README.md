# Meitnerium Executor

Dark, Meitnerium-styled LuaU executor front-end with a built-in engine.
Run as administrator (UAC prompt on launch).

## Latest build

`C:\Users\wolfg\Documents\Default Project\MeitneriumExecutor\MeitneriumExecutor.exe`
(with `QuorumAPI.dll` and `Newtonsoft.Json.dll` beside it — internal dependencies).

## UI

- Custom title bar, no OS-style buttons on the right
- Window controls (minimize / maximize / close) in the bottom status bar
- Top navigation: Home / Editor / Script Hub / Roblox Clients / Settings
- Left sidebar: file search + Scripts / Auto-Execute / Workspace folders
- Tabbed editor with line numbers and LuaU syntax colors
- Toolbar: Execute, Clear, Open, Save, Copy, Clients dropdown, PID
- Right "GET STARTED" panel
- Bottom panel: Problems / Roblox Output / Terminal
- Status bar with theme dot and system state

## Themes (Settings tab)

- **Midnight** — purple dark theme
- **Christmas** — red/green holiday palette with falling snow
- **Aurora** — blue/cyan theme

## Branding

No engine names appear in the UI or logs. Window title, tabs, status messages
and settings all use "Meitnerium Executor".

## Build

```powershell
cd 'C:\Users\wolfg\Documents\Default Project\QuorumExecutor'
dotnet build -c Release -o 'C:\Users\wolfg\Documents\Default Project\MeitneriumExecutor'
```
