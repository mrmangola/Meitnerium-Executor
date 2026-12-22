// Built by C-Master
#pragma once

#include <cstdint>

namespace exeki {




constexpr uint32_t kLaunchMagic = 0x4558454B;  
constexpr uint32_t kLaunchVersion = 5;

constexpr uint32_t kFlagEraseHeaders = 1u << 1;
constexpr uint32_t kFlagStealthThreads = 1u << 2;





constexpr uint32_t kFlagAllowClientCall = 1u << 3;




constexpr uint32_t kFlagClientLoaderProbe = 1u << 4;



constexpr uint32_t kFlagImageHandoff = 1u << 5;

enum class PayloadStatus : uint32_t {
    Ok = 0,
    TlsFailure = 1,
    CrtFailure = 2,
    MissingStart = 3,
    ThreadFailure = 4,
    PipeFailure = 5,
    LuauFailure = 6,
    BootstrapEntered = 7,
    TlsReady = 8,
    CrtDone = 9,
    StartCalled = 10,
    
    
    
    
    StubCallingBootstrap = 21,
    Running = 0xFFFFFFFE,
    Pending = 0xFFFFFFFF,
};

struct LaunchArgs {
    uint32_t magic = kLaunchMagic;
    uint32_t version = kLaunchVersion;
    uint32_t target_pid = 0;
    uint32_t flags = 0;

    char client_version[64] = {};
    wchar_t pipe_name[260] = {};

    
    
    uint64_t target_base = 0;

    uint64_t image_base = 0;
    uint64_t image_size = 0;
    uint64_t image_entry = 0;   
    uint64_t start = 0;         
    uint64_t bootstrap = 0;     
    uint64_t nt_continue = 0;   
    uint64_t saved_context = 0; 

    uint64_t stub_base = 0;
    uint32_t stub_size = 0;
    uint32_t tls_index_rva = 0;
    uint32_t tls_raw_start_rva = 0;
    uint32_t tls_raw_end_rva = 0;
    uint32_t tls_zero_fill = 0;
    uint32_t tls_callbacks_rva = 0;
    uint32_t pdata_rva = 0;
    uint32_t pdata_size = 0;
    uint32_t reserved = 0;

    uint64_t status = 0; 
    uint64_t rtl_add_function_table = 0;
    uint64_t rtl_delete_function_table = 0;

    
    
    
    uint64_t offset_nilobject = 0;
    uint64_t offset_dummynode = 0;
    uint64_t offset_get_lua_state = 0;
    uint64_t offset_opcode_table = 0;
    uint64_t offset_whjs_vtable = 0;
    uint64_t offset_task_scheduler = 0;
    uint64_t offset_luau_execute = 0;
    uint64_t offset_luau_load = 0; 
    uint32_t offset_require_bypass = 0;
    uint32_t offset_to_resume = 0;
    uint32_t offset_job_script_context = 0;
    uint32_t offset_jobs_begin = 0;
    uint32_t offset_jobs_end = 0;
    uint32_t reserved2 = 0;

    
    
    uint64_t reserved_whitelist[3] = {};
    uint64_t page_mask = 0xFFFFFFFFFFFFF000ull;
    uint32_t page_shift = 12;
    uint32_t reserved3 = 0;
    uint64_t args_base = 0;
    uint32_t args_size = 0;
    uint32_t reserved4 = 0;

    
    
    uint64_t fn_tls_alloc = 0;
    uint64_t fn_tls_set_value = 0;
    uint64_t fn_virtual_alloc = 0;
    uint64_t security_cookie_addr = 0; 

    
    
    
    
    uint64_t offset_fake_datamodel = 0;
    uint32_t offset_real_datamodel = 0;
    uint32_t offset_dm_children_container = 0; 
    uint32_t offset_sc_lua_state = 0;           

    
    
    
    uint64_t ldrp_handle_tls_data = 0; 
    uint64_t fault_code = 0;       
    uint64_t fault_address = 0;    
    uint64_t fault_rva = 0;        
    uint64_t fault_stage = 0;      

    
    
    
    
    wchar_t dll_path[260] = {};
};

static_assert(sizeof(LaunchArgs) % 8 == 0, "LaunchArgs must stay pointer aligned");




extern "C" __declspec(dllexport) void __stdcall ExekiBootstrap(void* image_base, LaunchArgs* args);




extern "C" __declspec(dllexport) int __stdcall ExekiStart(LaunchArgs* args);

}  
