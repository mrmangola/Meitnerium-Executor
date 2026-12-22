// Built by C-Master
#include <Windows.h>

#include <cstdint>

struct lua_State;

extern "C" lua_State* exeki_call_get_lua_state_guarded(uint64_t getter_addr, uint64_t script_context, bool* faulted) {
    *faulted = false;
    using Getter = lua_State*(__fastcall*)(uint64_t, uint64_t*, uint64_t*);
    const auto getter = reinterpret_cast<Getter>(getter_addr);
    uint64_t null_identity = 0;
    uint64_t null_script = 0;
    lua_State* result = nullptr;
    __try {
        result = getter(script_context, &null_identity, &null_script);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *faulted = true;
        result = nullptr;
    }
    return result;
}
