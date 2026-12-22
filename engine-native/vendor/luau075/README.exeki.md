# Luau 0.750 client source (version-70bb79661b974de9)

Copy of `information/version-70bb79661b974de9(Luau)/{VM,Compiler,Ast,Bytecode,Common}`
(the real 0.750 client Luau source shipped in this repo), built by the payload.

Added `Roblox/` headers (taken from `hyperion_win_live.txt` section "Encryptions"
and the 0.750 offsets):
- `Encryptions.hpp` - the real field encryption macros for this client
  (PROTO_P_ENC = VMValue0, CLOSURE_CONT_ENC = VMValue1, LSTATE_STACKSIZE_ENC = VMValue4, ...).
- `EncryptionsHelper.hpp` - VMValue0..4 wrappers.
- `Offsets.hpp` - runtime pointers the payload sets: Offsets::Luau::LuaO_NilObject,
  LuaH_DummyNode, Roblox::Luau_Execute (client luau_execute, RVA 0x247A490 in the
  0.750 profile). ExekiLuau::SetRuntimeOffsets keeps the old call signature.

The old YuB-X based tree in `../luau` is no longer used by CMake.
