// This file is part of the Luau programming language and is licensed under MIT License; see LICENSE.txt for details
// This code is based on Lua 5.x implementation licensed under MIT License; see lua_LICENSE.txt for details
#pragma once

#include "lobject.h"
#include "ltm.h"
#include "ludata.h"

// registry
#define registry(L) (&L->global->registry)

// extra stack space to handle TM calls and some other extras
#define EXTRA_STACK 5

#define BASIC_CI_SIZE 8

#define BASIC_STACK_SIZE (2 * LUA_MINSTACK)

// clang-format off
typedef struct stringtable
{
    // 0.750 layout taken verbatim from the client Luau source shipped in
    // `information/version-70bb79661b974de9(Luau)/VM/src/lstate.h`: hash,
    // size, saltmult, saltadd, hashshift, nuse. The previous header had
    // saltmult/saltadd swapped, which made every vendored string hash miss
    // the client's buckets (that is why client-interned table keys had to
    // be found by raw scan instead of luaH_getstr).
    TString** hash; // 0x00
    int size; // 0x08
    uint32_t saltmult; // 0x0C
    uint32_t saltadd; // 0x10
    uint8_t hashshift; // 0x14
    uint32_t nuse; // 0x18
} stringtable; // 0x20
static_assert(offsetof(stringtable, saltmult) == 0x0C, "stringtable::saltmult (0.750 client)");
static_assert(offsetof(stringtable, saltadd) == 0x10, "stringtable::saltadd (0.750 client)");
static_assert(offsetof(stringtable, hashshift) == 0x14, "stringtable::hashshift (0.750 client)");
static_assert(offsetof(stringtable, nuse) == 0x18, "stringtable::nuse (0.750 client)");
static_assert(sizeof(stringtable) == 0x20, "stringtable size (0.750 client)");
// clang-format on

/*
** informations about a call
**
** the general Lua stack frame structure is as follows:
** - each function gets a stack frame, with function "registers" being stack slots on the frame
** - function arguments are associated with registers 0+
** - function locals and temporaries follow after; usually locals are a consecutive block per scope, and temporaries are allocated after this, but
*this is up to the compiler
**
** when function doesn't have varargs, the stack layout is as follows:
** ^ (func) ^^ [fixed args] [locals + temporaries]
** where ^ is the 'func' pointer in CallInfo struct, and ^^ is the 'base' pointer (which is what registers are relative to)
**
** when function *does* have varargs, the stack layout is more complex - the runtime has to copy the fixed arguments so that the 0+ addressing still
*works as follows:
** ^ (func) [fixed args] [varargs] ^^ [fixed args] [locals + temporaries]
**
** computing the sizes of these individual blocks works as follows:
** - the number of fixed args is always matching the `numparams` in a function's Proto object; runtime adds `nil` during the call execution as
*necessary
** - the number of variadic args can be computed by evaluating (ci->base - ci->func - 1 - numparams)
**
** the CallInfo structures are allocated as an array, with each subsequent call being *appended* to this array (so if f calls g, CallInfo for g
*immediately follows CallInfo for f)
** the `nresults` field in CallInfo is set by the caller to tell the function how many arguments the caller is expecting on the stack after the
*function returns
** the `flags` field in CallInfo contains internal execution flags that are important for pcall/etc, see LUA_CALLINFO_*
*/
// clang-format off
typedef struct CallInfo
{
    // 0.750 client order, read from client luaD_precall disassembly
    // (in-memory at RVA 0x244D887): it stores [base@+0x00, p@+0x08,
    // func@+0x10, top@+0x18, savedpc@+0x20, nresults@+0x28, flags@+0x2C].
    // Upstream Luau order rotates the first four fields; the client
    // read our vendored-written ci through its own layout, took the
    // unwritten `p` slot as `base`, and crashed in precall. All VM
    // code accesses fields by name, so matching the client order
    // here fixes every reader/writer at once. See log §8.24.
    StkId base; // 0x00
    Proto* p; // 0x08
    StkId func; // 0x10
    StkId top; // 0x18
    union
    {
        const Instruction* savedpc; // 0x20
        int errfunc; // 0x20
    };
    int nresults; // 0x28
    unsigned int flags; // 0x2C
} CallInfo;
// clang-format on
static_assert(offsetof(CallInfo, base) == 0x00, "CallInfo::base offset (0.750 client)");
static_assert(offsetof(CallInfo, p) == 0x08, "CallInfo::p offset (0.750 client)");
static_assert(offsetof(CallInfo, func) == 0x10, "CallInfo::func offset (0.750 client)");
static_assert(offsetof(CallInfo, top) == 0x18, "CallInfo::top offset (0.750 client)");
static_assert(offsetof(CallInfo, nresults) == 0x28, "CallInfo::nresults offset (0.750 client; pins savedpc union span)");
static_assert(offsetof(CallInfo, flags) == 0x2C, "CallInfo::flags offset (0.750 client)");
static_assert(sizeof(CallInfo) == 0x30, "CallInfo size (0.750 client)");

#define LUA_CALLINFO_RETURN (1 << 0) // should the interpreter return after returning from this callinfo? first frame must have this set
#define LUA_CALLINFO_HANDLE (1 << 1) // should the error thrown during execution get handled by continuation from this callinfo? func must be C
#define LUA_CALLINFO_NATIVE (1 << 2) // should this function be executed using execution callback for native code
#define LUA_CALLINFO_OPYIELD (1 << 3) // call frame has yielded on a non-call opcode and requires luaV_finishop

#define curr_func(L) (clvalue(L->ci->func))
#define ci_func(ci) (clvalue((ci)->func))
#define f_isLua(ci) (!ci_func(ci)->isC)
#define isLua(ci) (ttisfunction((ci)->func) && f_isLua(ci))

struct GCStats
{
    // data for proportional-integral controller of heap trigger value
    int32_t triggerterms[32] = {0};
    uint32_t triggertermpos = 0;
    int32_t triggerintegral = 0;

    size_t atomicstarttotalsizebytes = 0;
    size_t endtotalsizebytes = 0;
    size_t heapgoalsizebytes = 0;

    double starttimestamp = 0;
    double atomicstarttimestamp = 0;
    double endtimestamp = 0;
};

#ifdef LUAI_GCMETRICS
struct GCCycleMetrics
{
    size_t starttotalsizebytes = 0;
    size_t heaptriggersizebytes = 0;

    double pausetime = 0.0; // time from end of the last cycle to the start of a new one

    double starttimestamp = 0.0;
    double endtimestamp = 0.0;

    double marktime = 0.0;
    double markassisttime = 0.0;
    double markmaxexplicittime = 0.0;
    size_t markexplicitsteps = 0;
    size_t markwork = 0;

    double atomicstarttimestamp = 0.0;
    size_t atomicstarttotalsizebytes = 0;
    double atomictime = 0.0;

    // specific atomic stage parts
    double atomictimeupval = 0.0;
    double atomictimeweak = 0.0;
    double atomictimegray = 0.0;
    double atomictimeclear = 0.0;

    double sweeptime = 0.0;
    double sweepassisttime = 0.0;
    double sweepmaxexplicittime = 0.0;
    size_t sweepexplicitsteps = 0;
    size_t sweepwork = 0;

    size_t assistwork = 0;
    size_t explicitwork = 0;

    size_t propagatework = 0;
    size_t propagateagainwork = 0;

    size_t endtotalsizebytes = 0;
};

struct GCMetrics
{
    double stepexplicittimeacc = 0.0;
    double stepassisttimeacc = 0.0;

    // when cycle is completed, last cycle values are updated
    uint64_t completedcycles = 0;

    GCCycleMetrics lastcycle;
    GCCycleMetrics currcycle;
};
#endif

// Callbacks that can be used to to redirect code execution from Luau bytecode VM to a custom implementation (AoT/JiT/sandboxing/...)
struct lua_ExecutionCallbacks
{
    void* context;
    void (*close)(lua_State* L);                 // called when global VM state is closed
    void (*destroy)(lua_State* L, Proto* proto); // called when function is destroyed
    int (*enter)(lua_State* L, Proto* proto);    // called when function is about to start/resume (when execdata is present), return 0 to exit VM
    void (*disable)(lua_State* L, Proto* proto); // called when function has to be switched from native to bytecode in the debugger
    size_t (*getmemorysize)(lua_State* L, Proto* proto); // called to request the size of memory associated with native part of the Proto
    uint8_t (*gettypemapping)(lua_State* L, const char* str, size_t len); // called to get the userdata type index
    char* (*getcounterdata)(
        lua_State* L,
        Proto* proto,
        size_t* count
    ); // called to get the execution counter data and count {uint32_t, uint32_t, uint64_t}
    Proto* (*inlinefunction)(lua_State* L, Closure* caller, Closure* target, uint32_t pc); // called when inlining threshold is reached
    // Client 0.750 has eleven pointers here (sizeof 0x58): the two
    // execution-callback hooks beyond inlinefunction plus the trailing
    // commit hook. Twelve pointers made the struct 0x60 and shifted every
    // global_State field after ecb by 8 bytes.
    void* reserved1;
    void* reserved2;
};

struct lua_UdataDirectAccessData
{
    TValue indextm;
    TValue newindextm;
    TValue namecalltm;
    lua_UserdataDirectAccess index;
    lua_UserdataDirectAccess newindex;
    lua_UserdataDirectNamecall namecall;
};

/*
** `global state', shared by all threads of this state
*/
// clang-format off
typedef struct global_State
{
    // 0.750 layout (census PID 23260/9656): frealloc@+0x40 (sole early
    // IMAGE pointer), strt@+0x50 (hash array at +0x50, size 262144 at
    // +0x58, nuse 125264 at +0x68), registry@+0x620, cb@+0x660 (IMAGE
    // cluster 0x660/0x668/0x680). GC fields are kept at the head; the
    // huge GCthreshold at +0x00 keeps GC steps (which would walk the
    // permuted page lists) from running during our short pump window.
    // 0.750 layout taken verbatim from the client Luau source shipped in
    // `information/version-70bb79661b974de9(Luau)/VM/src/lstate.h`. The
    // previous revision kept GCthreshold/totalbytes at +0x00/+0x08 and put
    // mainthread at +0x78; the client has 0x30/0x38 and 0xA8. Every vendored
    // allocation therefore wrote GC accounting into the client's gray/weak
    // pointers, and lua_mainthread() read garbage.
    int gcgoal; // 0x000
    int gcstepsize; // 0x004
    int gcstepmul; // 0x008
    uint8_t _pad_gs0[4]; // 0x00C
    GCObject* gray; // 0x010
    GCObject* weak; // 0x018
    GCObject* grayagain; // 0x020
    uint8_t gcdisabled; // 0x028
    unsigned char gcstate; // 0x029
    unsigned char currentwhite; // 0x02A
    uint8_t _pad_gs1[5]; // 0x02B..0x02F
    size_t GCthreshold; // 0x030
    size_t totalbytes; // 0x038
    lua_Alloc frealloc; // 0x040
    void* ud; // 0x048
    stringtable strt; // 0x050
    struct lua_Page* sweepgcopage; // 0x070
    uint8_t _pad_gs2[8]; // 0x078
    UpVal uvhead; // 0x080
    struct lua_State* mainthread; // 0x0A8
    struct lua_Page* freepages[LUA_SIZECLASSES]; // 0x0B0
    struct lua_Page* freegcopages[LUA_SIZECLASSES]; // 0x1F0
    struct lua_Page* allgcopages; // 0x330
    TString* tmname[TM_N]; // 0x338
    TString* ttname[LUA_T_COUNT]; // 0x3E0
    struct LuaTable* mt[LUA_T_COUNT]; // 0x448
    uint64_t cagealloc; // 0x4B0 opaque
    struct lua_Page* freegcopages_cage[LUA_SIZECLASSES]; // 0x4B8
    void* cageud; // 0x5F8
    struct lua_Page* sweepgcopage_cage; // 0x600
    struct lua_Page* allgcopages_cage; // 0x608
    TValue pseudotemp; // 0x610
    TValue registry; // 0x620
    int registryfree; // 0x630
    uint8_t _pad_gs3[4]; // 0x634
    struct lua_jmpbuf* errorjmp; // 0x638
    lua_Callbacks cb; // 0x640
    uint64_t rngstate; // 0x6B0
    uint64_t ptrenckey[4]; // 0x6B8
    lua_ExecutionCallbacks ecb; // 0x6D8
    alignas(16) uint8_t ecbdata[LUA_EXECUTION_CALLBACK_STORAGE]; // 0x730
    lua_UdataDirectAccessData udatadirect[UTAG_INTERNAL_LIMIT]; // 0x930
    uint8_t taggedpageset[0xA80]; // 0x2DC0 opaque (8 x 0x150)
    int sweeppageset; // 0x3840
    uint8_t _pad_memcat[4]; // 0x3844
    size_t memcatbytes[LUA_MEMORY_CATEGORIES]; // 0x3848
    void (*udatagc[LUA_UTAG_LIMIT])(lua_State*, void*); // 0x4048
    uint64_t udatamark[LUA_UTAG_LIMIT]; // 0x4448 opaque
    LuaTable* udatamt[LUA_UTAG_LIMIT]; // 0x4848
    TValue weakregistry; // 0x4C48
    int weakregistryfree; // 0x4C58
    int weakregistrytop; // 0x4C5C
    uint64_t embeddergc; // 0x4C60 opaque
    TString* lightuserdataname[LUA_LUTAG_LIMIT]; // 0x4C68
    struct LuaTable* udatadirectfields[UTAG_INTERNAL_LIMIT]; // 0x5068
    struct Closure* builtinPcall; // 0x5478
    struct Closure* builtinXpcall; // 0x5480
    uint64_t ptrenckeynew[8]; // 0x5488
    bool ptrencactive; // 0x54C8
    uint8_t _pad_gs4[7]; // 0x54C9..0x54CF
    GCStats gcstats; // 0x54D0
    uint32_t lastprotoid; // 0x5588
    uint32_t lastclassid; // 0x558C
} global_State;
static_assert(offsetof(global_State, GCthreshold) == 0x30, "global_State::GCthreshold (0.750 client)");
static_assert(offsetof(global_State, totalbytes) == 0x38, "global_State::totalbytes (0.750 client)");
static_assert(offsetof(global_State, frealloc) == 0x40, "global_State::frealloc (0.750 client)");
static_assert(offsetof(global_State, strt) == 0x50, "global_State::strt (0.750 client)");
static_assert(offsetof(global_State, mainthread) == 0xA8, "global_State::mainthread (0.750 client)");
static_assert(offsetof(global_State, registry) == 0x620, "global_State::registry (0.750 client)");
static_assert(offsetof(global_State, errorjmp) == 0x638, "global_State::errorjmp (0.750 client)");
static_assert(offsetof(global_State, cb) == 0x640, "global_State::cb (0.750 client)");
static_assert(offsetof(global_State, ecb) == 0x6D8, "global_State::ecb (0.750 client)");
static_assert(offsetof(global_State, ecbdata) == 0x730, "global_State::ecbdata (0.750 client)");
static_assert(offsetof(global_State, udatadirect) == 0x930, "global_State::udatadirect (0.750 client)");
static_assert(offsetof(global_State, sweeppageset) == 0x3840, "global_State::sweeppageset (0.750 client)");
static_assert(offsetof(global_State, memcatbytes) == 0x3848, "global_State::memcatbytes (0.750 client)");
static_assert(offsetof(global_State, gcstats) == 0x54D0, "global_State::gcstats (0.750 client)");
static_assert(sizeof(global_State) == 0x5590, "global_State size (0.750 client)");

// clang-format on

/*
** `per thread' state
*/
// clang-format off
struct lua_State
{
    // 0.750 layout taken verbatim from the client Luau source shipped in
    // `information/version-70bb79661b974de9(Luau)/VM/src/lstate.h`.
    // The previous revision had `ci` and `base_ci` swapped (ci@0x50,
    // base_ci@0x30) and a phantom 0x88 field. That is fatal: lua_pcall
    // wrote the new CallInfo into the client's base_ci slot, and the
    // client's own precall read it from ci@0x30, so it called through a
    // frame we never prepared. This is the crash inside task.spawn.
    CommonHeader;
    uint8_t status; // 0x03
    bool singlestep; // 0x04
    bool isactive; // 0x05
    uint8_t activememcat; // 0x06
    uint8_t _pad_state0; // 0x07
    TString* namecall; // 0x08
    GCObject* gclist; // 0x10
    global_State* global; // 0x18
    StkId base; // 0x20
    StkId stack_last; // 0x28
    CallInfo* ci; // 0x30
    StkId top; // 0x38
    StkId stack; // 0x40
    CallInfo* end_ci; // 0x48
    CallInfo* base_ci; // 0x50
    LuaTable* finalizers; // 0x58
    RobloxExtraSpace* userdata; // 0x60
    LuaTable* gt; // 0x68
    UpVal* openupval; // 0x70
    unsigned short nCcalls; // 0x78
    unsigned short baseCcalls; // 0x7A
    unsigned int cachedslot; // 0x7C
    LSTATE_STACKSIZE_ENC<int> stacksize; // 0x80
    int size_ci; // 0x84
};
static_assert(offsetof(lua_State, global) == 0x18, "lua_State::global offset (0.750 client)");
static_assert(offsetof(lua_State, base) == 0x20, "lua_State::base offset (0.750 client)");
static_assert(offsetof(lua_State, stack_last) == 0x28, "lua_State::stack_last offset (0.750 client)");
static_assert(offsetof(lua_State, ci) == 0x30, "lua_State::ci offset (0.750 client)");
static_assert(offsetof(lua_State, top) == 0x38, "lua_State::top offset (0.750 client)");
static_assert(offsetof(lua_State, stack) == 0x40, "lua_State::stack offset (0.750 client)");
static_assert(offsetof(lua_State, end_ci) == 0x48, "lua_State::end_ci offset (0.750 client)");
static_assert(offsetof(lua_State, base_ci) == 0x50, "lua_State::base_ci offset (0.750 client)");
static_assert(offsetof(lua_State, userdata) == 0x60, "lua_State::userdata offset (0.750 client)");
static_assert(offsetof(lua_State, gt) == 0x68, "lua_State::gt offset (0.750 client)");
static_assert(offsetof(lua_State, stacksize) == 0x80, "lua_State::stacksize offset (0.750 client)");
static_assert(sizeof(lua_State) == 0x88, "lua_State size (0.750 client)");
static_assert(offsetof(global_State, frealloc) == 0x40, "global_State::frealloc offset (0.750)");
static_assert(offsetof(global_State, registry) == 0x620, "global_State::registry offset (0.750)");
static_assert(offsetof(global_State, tmname) == 0x338, "global_State::tmname offset (0.750)");
static_assert(offsetof(global_State, ttname) == 0x3E0, "global_State::ttname offset (0.750)");
// clang-format on

/*
** Union of all collectible objects
*/
union GCObject
{
    GCheader gch;
    struct TString ts;
    struct Udata u;
    struct Closure cl;
    struct LuaTable h;
    struct Proto p;
    struct UpVal uv;
    struct lua_State th; // thread
    struct LuauBuffer buf;
    struct LuauClass lclass;
    struct LuauObject lobject;
};

// macros to convert a GCObject into a specific value
#define gco2ts(o) check_exp((o)->gch.tt == LUA_TSTRING, &((o)->ts))
#define gco2u(o) check_exp((o)->gch.tt == LUA_TUSERDATA, &((o)->u))
#define gco2cl(o) check_exp((o)->gch.tt == LUA_TFUNCTION, &((o)->cl))
#define gco2h(o) check_exp((o)->gch.tt == LUA_TTABLE, &((o)->h))
#define gco2p(o) check_exp((o)->gch.tt == LUA_TPROTO, &((o)->p))
#define gco2uv(o) check_exp((o)->gch.tt == LUA_TUPVAL, &((o)->uv))
#define gco2th(o) check_exp((o)->gch.tt == LUA_TTHREAD, &((o)->th))
#define gco2buf(o) check_exp((o)->gch.tt == LUA_TBUFFER, &((o)->buf))
#define gco2class(o) check_exp((o)->gch.tt == LUA_TCLASS, &((o)->lclass))
#define gco2object(o) check_exp((o)->gch.tt == LUA_TOBJECT, &((o)->lobject))

// macro to convert any Lua object into a GCObject
#define obj2gco(v) check_exp(iscollectable(v), cast_to(GCObject*, (v) + 0))

LUAI_FUNC lua_State* luaE_newthread(lua_State* L);
LUAI_FUNC void luaE_freethread(lua_State* L, lua_State* L1, struct lua_Page* page);
