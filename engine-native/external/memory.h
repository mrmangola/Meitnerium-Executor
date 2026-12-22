// Built by C-Master
#pragma once

#include <Windows.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace exeki {



struct RuntimeOffsets {
    
    uintptr_t fake_datamodel_pointer = 0x940D350;
    uintptr_t real_datamodel = 0x1F8;
    uintptr_t children_container = 0x70;
    uintptr_t instance_name_ptr = 0x68;
    uintptr_t class_descriptor = 0x18;
    uintptr_t class_name_ptr = 0x08;
    uintptr_t module_bytecode = 0x120;
    uintptr_t module_capabilities = 0x80;
    uintptr_t bytecode_pointer = 0x18;
    uintptr_t bytecode_size = 0x28;
    uintptr_t bytecode_capacity = 0x30;
    
    uintptr_t global_state_gcdisabled = 0x10;
    uintptr_t global_state_gcgoal = 0x60;
    uintptr_t global_state_gcstepmul = 0x64;
    uintptr_t global_state_gcstepsize = 0x68;
    uintptr_t global_state_allgcopages = 0x1B8;
    uintptr_t global_state_allgcopages_cage = 0x4B0;
    uintptr_t global_state_taggedpagesets = 0x2DC0;
    size_t global_state_taggedpageset_stride = 0x150;
    size_t global_state_taggedpageset_count = 8;
    uintptr_t global_state_mainthread = 0x1E8;
    uintptr_t global_state_ptrenckeynew = 0x5488;
    uintptr_t global_state_ptrencactive = 0x54C8;
    uintptr_t global_state_gcstats = 0x54D0;
    size_t lua_state_size = 0x90;
    uintptr_t lua_state_userdata = 0x10;
    uintptr_t lua_state_top = 0x18;
    uintptr_t lua_state_global = 0x20;
    uintptr_t lua_state_stack_last = 0x28;
    uintptr_t lua_state_base = 0x30;
    uintptr_t lua_state_stack = 0x38;
    uintptr_t lua_state_ci = 0x40;
    uintptr_t lua_state_gt = 0x70;
    uintptr_t lua_state_end_ci = 0x78;
    uintptr_t lua_state_base_ci = 0x80;
    size_t gc_page_header_size = 0x40;
    size_t gc_page_data_offset = 0x40;
    uintptr_t gc_page_next = 0x08;
    uintptr_t gc_page_size = 0x20;
    uintptr_t gc_page_block_size = 0x24;
    uintptr_t gc_page_free_next = 0x30;
    uintptr_t gc_page_busy_blocks = 0x34;
    uintptr_t gc_page_flags = 0x38;
    uintptr_t gc_page_typed_data = 0x40;
    size_t tvalue_size = 0x10;
    uintptr_t tvalue_tag = 0x0C;
    uintptr_t table_array_size = 0x08;
    uintptr_t table_array_ptr = 0x28;
    size_t table_size = 0x30;
    uintptr_t tstring_len = 0x14;
    uintptr_t tstring_data = 0x18;
    uintptr_t closure_is_c = 0x05;
    uintptr_t closure_env = 0x10;
    uintptr_t closure_proto = 0x18;
    uintptr_t closure_c_func = 0x28;
    size_t closure_size = 0x40;
    uintptr_t proto_debugname_xor = 0x40;
    uintptr_t proto_source_xor = 0x68;
    uintptr_t proto_linedefined = 0xA0;
    uint64_t scriptcontext_scan_outer_max = 0x800;
    uint64_t scriptcontext_scan_inner_max = 0x300;
    std::vector<std::pair<uint32_t, uint32_t>> vm_chains =
        {{0x6D0, 0x80}, {0x678, 0x28}, {0x358, 0x1B8}, {0x678, 0x208}, {0x700, 0x08}};
};

RuntimeOffsets& Offsets();
bool LoadRuntimeOffsetsFromProfile(const std::string& path, std::string& error);

struct RobloxLayout {
    DWORD pid = 0;
    uintptr_t base = 0;
    uintptr_t dataModel = 0;
    uintptr_t coreGui = 0;
    uintptr_t robloxGui = 0;
    uintptr_t modules = 0;
    uintptr_t playerList = 0;
    uintptr_t playerListManager = 0;
};

struct ModulePatch {
    uintptr_t module = 0;
    uintptr_t embedded = 0;
    uintptr_t origPtr = 0;
    uint64_t origSize = 0;
    uint64_t origCapacity = 0;
    uint64_t origCapabilities = 0;
    bool spoofed = false;
    uintptr_t origSpoof = 0;
};

class RobloxProcess {
  public:
    RobloxProcess() = default;
    ~RobloxProcess();

    RobloxProcess(const RobloxProcess&) = delete;
    RobloxProcess& operator=(const RobloxProcess&) = delete;

    bool Open(DWORD pid, std::string& error);
    bool IsAlive() const;
    void Close();

    DWORD pid() const { return pid_; }
    HANDLE handle() const { return handle_; }
    uintptr_t base() const { return base_; }

    bool Read(uintptr_t addr, void* out, size_t size) const;
    bool Write(uintptr_t addr, const void* data, size_t size) const;
    uint64_t ReadQword(uintptr_t addr) const;
    bool WriteQword(uintptr_t addr, uint64_t value) const;
    bool ReadBytes(uintptr_t addr, std::vector<uint8_t>& out, size_t size) const;

    std::string ReadString(uintptr_t addr) const;
    std::string InstanceName(uintptr_t inst) const;
    std::string ClassName(uintptr_t inst) const;
    std::vector<uintptr_t> Children(uintptr_t inst) const;
    uintptr_t FindChildByName(uintptr_t parent, const std::string& name) const;
    uintptr_t FindChildByClass(uintptr_t parent, const std::string& cls) const;
    std::vector<uintptr_t> WalkModules(uintptr_t root) const;

    uintptr_t AllocRemote(size_t size) const;

  private:
    HANDLE handle_ = nullptr;
    DWORD pid_ = 0;
    uintptr_t base_ = 0;
};

bool FindLayout(RobloxProcess& process, RobloxLayout& layout, std::string& error);
bool FindUnloadedModule(const RobloxProcess& process, uintptr_t coreGui, uintptr_t modules,
                        uintptr_t playerList, const std::set<uintptr_t>& used, uintptr_t& outModule,
                        std::string& outName);
bool FindInstancePath(const RobloxProcess& process, uintptr_t root, uintptr_t target,
                      std::vector<std::string>& path);
bool InjectBytecode(const RobloxProcess& process, uintptr_t module, const std::vector<uint8_t>& payload,
                    ModulePatch& patch, std::string& error);
void RestoreModule(const RobloxProcess& process, const ModulePatch& patch);
bool ApplySpoof(const RobloxProcess& process, uintptr_t playerListManager, uintptr_t target,
                ModulePatch& patch, std::string& error);
void RevertSpoof(const RobloxProcess& process, uintptr_t playerListManager, ModulePatch& patch);

HWND FindRobloxWindow(DWORD pid);
void SendEscKey(HWND hwnd);
bool SetClipboardText(const std::string& utf8);

}  
