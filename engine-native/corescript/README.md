# CoreGui bytecode route (Hyperion-safe execution) — research notes

Goal: run Lua without any executable memory or new threads in Roblox, so
Hyperion has nothing to flag and the client stays open.

Reference: https://github.com/peyton2065/Roblox-External (cloned to %TEMP%
for study, not vendored here). It is a pure external executor for an older
client (version-6776addb8fbc4d17).

## Mechanism from the reference

1. Compile the script with Roblox's Luau compiler and an opcode encoder
   that multiplies every opcode byte by 227 (`BytecodeEncoder`, see
   `luau_wrapper.h`). Our vendored `Luau::compile` with the same
   `BytecodeEncoder` can produce this.
2. Sign the raw bytecode with BLAKE3 (`rsb1_encoder.h`):
   - hash = BLAKE3(bytecode)
   - transform 32 hash bytes with key bytes "ROFL", per-byte rotate/xor
   - footer 40 bytes: `dword[0] = first_hash_dword ^ 0x946AC432`,
     `dword[1] = first_hash_dword ^ 0x4C464F52` ("ROFL"), then the 32
     transformed hash bytes; append footer to bytecode.
3. RSB1 pack: `"RSB1"` + uint32 signed_size + ZSTD(max level); then XOR
   every byte with `(xxh32(buf, seed=42)[i%4] + 41*i) & 0xFF`.
4. Locate `CoreGui.RobloxGui.Modules` in the game DataModel.
5. Find an unloaded `ModuleScript` under Modules (recursively). The
   reference checks `loadedStatus` byte == 0 and that Parent/Parent.Parent
   are valid instances, then rotates `s_ModuleIndex` so each run uses a
   different module.
6. Allocate plain PAGE_READWRITE memory in the client, write the RSB1
   blob there (no executable page, no thread).
7. Redirect that ModuleScript's bytecode string: write the blob pointer
   and blob size into its embedded bytecode object, and set its
   capabilities to max.
8. Spoof: write `PlayerListManager + SpoofTarget` = that ModuleScript,
   press ESC (menu opens; PlayerListManager requires the spoofed module),
   wait for the init script to signal (creates a known folder in CoreGui),
   press ESC again, restore the original pointer.
9. The init script (running inside Roblox's own Luau VM) starts an HTTP
   listener on 127.0.0.1 and polls for scripts; the external helper
   compiles them and serves them over HTTP; scripts run via the same
   in-client `loadstring`.

## Verified on 0.751 (version-dd5930ab197f4590), live read-only probes

- DataModel (FakeDataModel slot 0x9C92450, +0x1F8) -> `CoreGui` ->
  `RobloxGui` -> `Modules` works. `Modules` holds ~200+ ModuleScripts
  (400 found with depth <= 2). `CoreGui.RobloxGui.Modules.PlayerList.PlayerListManager`
  is found.
- Children list on 0.751: container at `Instance+0x70`, entries are
  16-byte stride (first qword = child pointer).
- Instance fields on 0.751 (same as RbxDumper output): NameContainer 0x68,
  Name 0, Parent 0x60, ChildrenStart 0x70, ClassDescriptor 0x18,
  ClassName string at descriptor+0x8.
- RbxDumper 0.751 output gives `LocalScript::GUID = 0xB8`,
  `LocalScript::Hash = 0x188`; old client used GUID 0xB0 / Hash 0x160.
  Dumper could not find `ByteCode` offset on 0.751 (wrote 0), and its
  0.751 `ByteCode::Pointer = 0x18`, `ByteCode::Size = 0x28` (old client:
  0x10 / 0x20) — the embedded bytecode string object grew a qword.
- Our 0.751 Instance layout has no verified `InstanceCapabilities` offset
  yet (old: 0x208).

## Derived on 0.751 (implemented in `src-tauri/executor/external/`)

- `ModuleScript::ByteCode = 0x120`; embedded object: data pointer
  `+0x18`, size `+0x28`, capacity `+0x30`.
- Unloaded marker: `read_qword(module + 0x130) == 1 &&
  read_qword(module + 0x148) == 0`. Loaded modules hold tagged pointers
  there (e.g. `0x1d6e78e60d1`).
- `InstanceCapabilities = 0x80`; the helper writes `0x3FFFFFFF` and
  restores the original value after the module loads.
- `PlayerListManager::SpoofTarget = +0x8` (still valid on 0.751). The
  0.751 menu toggles on ESC; send ESC and poll for `CoreGui.Exeki.ExekiInit`,
  retrying ESC (open/close toggle) up to 4 times.
- 0.751 bytecode payload: 8-byte wrapper
  `52 7A 10 4A 5B 32 09 E0` + Luau bytecode + 24-byte signature trailer.
  The digest is BLAKE3 (bytes 4..15) over the bytecode **without** the
  wrapper, padded to 1024 bytes. The trailer is 16-byte signature + 4
  bytes `sig[0..3] ^ 0x74171870` + 4 bytes `sig[0..3] ^ 0x32C46A01`.
  Verified against the live 0.751 `PlayerListManager` bytecode (195 bytes,
  digest match). The signer/tables live in `external/signer/` and
  `tables/`; profile 0.742.0.7421053 still matches 0.751.
- The init script is injected once per client session into the unloaded
  `PlayerList.jest.config` module. It anchors itself as
  `CoreGui.Exeki._init`, sets up `genv`, and polls the helper HTTP bridge.

## Implemented for Kite

- `src-tauri/executor/external/exeki-external.exe`: pure external helper
  (no executable pages, no threads created in Roblox). It opens the pipe
  `\\.\pipe\exeki-<pid>`, starts a localhost HTTP bridge, injects the init
  script once, and handles `execute`/`cancel`/`ping`/`detach` from the
  Tauri host. The host launches it instead of `exeki-injector.exe`.
- HTTP endpoints: `/ping`, `/poll`, `/ls`, `/output`, `/done`,
  `/clipboard`, `/req`, `/writefile`, `/appendfile`, `/readfile`,
  `/isfile`, `/isfolder`, `/makefolder`, `/delfile`, `/delfolder`,
  `/listfiles`, `/cleanup`.
- Init script `genv`: `loadstring`, `getgenv`, `getrenv`, `identifyexecutor`,
  `print`/`warn` capture, `getrawmetatable`/`setrawmetatable`,
  `setclipboard`, file functions, `request`/`http_request`/`httpget`,
  `getloadedmodules`, `cloneref`, `hookfunction` stub, identity functions,
  `task`/`coroutine`/`Instance`/`require` via the base environment.
- Derived offsets and the payload format are recorded in
  `information/version-dd5930ab197f4590/COREGUI_BYTECODE_0.751.md`.

## Verified live (2026-12-16)

- PID 10340, 0.751, place 113264082193197: external helper attached,
  executed `print("kite ok")`, `loadstring("return 42")` -> 42,
  `getgenv()` persistence, GUI creation/parenting, `task.wait`,
  `task.spawn/defer/delay`, `coroutine`, `Heartbeat`, file functions,
  runtime error and compile error events, then detached cleanly with
  Roblox still alive.
- PID 2548: CoreGui injection survived 25+ minutes (launch 19:03:47,
  checked 19:29:10, uptime 1523 s) with no Hyperion close.

- PID 11408: 44 iterations / 1362.6 s, failures=0, alive=True, helper
  return=0. Re-attach on the same live client works (0.7-0.9 s ready,
  script executes, detach OK). One output under a concurrent Tauri build
  was dropped; pipe write timeout and init output/done timeouts raised to
  5 s.
- Game proxy adds `game:HttpGet`/`HttpPost` and Async variants. Exact UNC
  loader runs; score 9.8% (15/153 scored) on PID 11768.

- FlyGuiV3 test (`loadstring(game:HttpGet("https://raw.githubusercontent.com/XNEOFF/FlyGuiV3/main/FlyGuiV3.txt"))()`)
  on PID 11768: ran with no errors in 1.8 s. The `main` ScreenGui was
  created in `Players.<local>.PlayerGui`, `Enabled=true`, with a visible
  190x57 Frame and buttons `up`, `down`, `onof` ("fly"), `plus`, `mine`,
  `Close`, `minimize`, `minimize2`; the client stayed alive. Button
  clicks were not simulated or visually viewed.
