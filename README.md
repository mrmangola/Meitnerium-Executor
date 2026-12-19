# Meitnerium Executor

Dark, Meitnerium-styled Windows desktop app with a Rust/Wry host and a .NET engine shim.

## Latest build

The Windows x64 installer is published as the **Meitnerium Executor v1.1** GitHub release.

## UI

- Standalone Meitnerium interface embedded into the native WebView.
- Original Meitnerium intro and loading animation retained.
- Home, Editor, Roblox Clients, Account Management, and Settings views.
- Quill Manager account cards, profile status, balances, refresh, and remove controls.
- Tabbed editor, local workspace, script saving, themes, preferences, and terminal panel.

## Build and installer

The GitHub Actions workflow at `.github/workflows/windows-release.yml` builds on Windows whenever the UI, Rust host, engine shim, assets, or installer definition changes.

It retrieves the required runtime DLL dependencies from the existing `v1.0` release, builds the Rust host and .NET 10 engine shim, and publishes:
- `MeitneriumExecutor-Setup.exe` — Inno Setup installer
- `MeitneriumExecutor-v1.1.zip` — portable application bundle

For local Windows builds, place `QuorumAPI.dll` and `Newtonsoft.Json.dll` in `engine-shim/vendor/`. The final application folder also needs `WebView2Loader.dll` and `tray.ico` beside `MeitneriumExecutor.exe`.
