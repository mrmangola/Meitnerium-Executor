// Runtime-configurable client addresses for the 0.750 Luau VM.
//
// The injected payload sets these pointers before it touches the VM. The
// sentinel objects and the interpreter entry point belong to the client
// process; using our own would make the client's table/GC code write through
// memory it did not allocate.
#pragma once

#include <cstdint>

struct lua_State;

namespace Offsets::Luau {
inline uintptr_t LuaO_NilObject = 0;   // client luaO_nilobject sentinel
inline uintptr_t LuaH_DummyNode = 0;   // client luaH_dummynode sentinel
inline uintptr_t OpcodeLookupTable = 0; // reserved (client dispatch table)
}  // namespace Offsets::Luau

namespace Offsets {
// Client luaF_freeproto, used only when freeing a lazy chunk (rarely needed).
inline uintptr_t luaF_freeproto = 0;
}  // namespace Offsets

namespace Roblox {
// Client's Luau interpreter entry point: void(lua_State*).
inline void (*Luau_Execute)(lua_State*) = nullptr;
}  // namespace Roblox

namespace ExekiLuau {
inline void SetRuntimeOffsets(uintptr_t nil_object, uintptr_t dummy_node, uintptr_t opcode_table,
                              uintptr_t luau_execute) {
    Offsets::Luau::LuaO_NilObject = nil_object;
    Offsets::Luau::LuaH_DummyNode = dummy_node;
    Offsets::Luau::OpcodeLookupTable = opcode_table;
    Roblox::Luau_Execute = reinterpret_cast<void (*)(lua_State*)>(luau_execute);
}
}  // namespace ExekiLuau
