// Built by C-Master
#include <Windows.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "exeki_launch.h"
#include "json.h"
#include "mapper.h"
#include "process.h"

namespace {

struct Profile {
    uint64_t nilobject = 0x6859078;
    uint64_t dummynode = 0x6858F30;
    uint64_t get_lua_state = 0x1EE7C00;
    uint64_t opcode_table = 0x740D660;
    uint64_t whjs_vtable = 0x71A05F0;
    uint64_t task_scheduler = 0x8F17A58;
    uint64_t luau_execute = 0x23AB400;
    uint64_t luau_load = 0;
    uint32_t require_bypass = 0xA30;
    uint32_t to_resume = 0x9F8;
    uint32_t job_script_context = 0x1C0;
    uint32_t jobs_begin = 0xC8;
    uint32_t jobs_end = 0xD0;
    uint64_t fake_datamodel = 0;
    uint32_t real_datamodel = 0;
    uint32_t dm_children_container = 0;
    uint32_t sc_lua_state = 0;
    
    
    uint64_t allow_client_call = 0;
    uint64_t client_loader_probe = 0;
};

void print_usage() {
    std::fputs(
        "exeki-injector --pid <pid> --dll <payload.dll> --pipe <name> [options]\n"
        "  --version <client>       Client version recorded for diagnostics\n"
        "  --profile <file.json>    Load runtime offsets from a profile\n"
        "  --nilobject <hex>        LuaO_NilObject RVA\n"
        "  --dummynode <hex>        LuaH_DummyNode RVA\n"
        "  --getlua <hex>           GetLuaStateForInstance RVA\n"
        "  --opcode <hex>           Opcode lookup table RVA\n"
        "  --whjs-vtable <hex>      WaitingHybridScriptsJob vtable RVA\n"
        "  --task-scheduler <hex>   TaskScheduler global RVA\n"
        "  --luau-execute <hex>     Roblox Luau_Execute RVA\n"
        "  --require-bypass <hex>   ScriptContext require bypass offset\n"
        "  --to-resume <hex>        ScriptContext ToResume offset\n"
        "  --job-script-context <hex> Job -> ScriptContext offset\n"
        "  --jobs-begin <hex>       TaskScheduler jobs vector begin offset\n"
        "  --jobs-end <hex>         TaskScheduler jobs vector end offset\n"
        "  --suspend-all            Suspend other client threads during mapping\n"
        "  --no-erase               Keep the mapped PE headers\n",
        stderr);
}

bool parse_u64(const char* text, uint64_t& value) {
    if (!text || !*text) return false;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(text, &end, 0);
    if (end == text || *end != '\0') return false;
    value = static_cast<uint64_t>(parsed);
    return true;
}

bool read_profile(const std::wstring& path, Profile& profile, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = "Could not open profile.";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::map<std::string, exeki::json::Value> values;
    if (!exeki::json::parse_object(text, values, error)) return false;

    auto number = [&](const char* key, uint64_t& target) {
        const auto it = values.find(key);
        if (it != values.end() && it->second.is_number) target = it->second.number;
    };
    number("nilobject", profile.nilobject);
    number("dummynode", profile.dummynode);
    number("get_lua_state", profile.get_lua_state);
    number("opcode_table", profile.opcode_table);
    number("whjs_vtable", profile.whjs_vtable);
    number("task_scheduler", profile.task_scheduler);
    number("luau_execute", profile.luau_execute);
    number("luau_load", profile.luau_load);
    
    
    
    
    
    
    auto number32 = [&](const char* key, uint32_t& target) {
        const auto it = values.find(key);
        if (it != values.end() && it->second.is_number) target = static_cast<uint32_t>(it->second.number);
    };
    number32("require_bypass", profile.require_bypass);
    number32("to_resume", profile.to_resume);
    number32("job_script_context", profile.job_script_context);
    number32("jobs_begin", profile.jobs_begin);
    number32("jobs_end", profile.jobs_end);
    number("fake_datamodel", profile.fake_datamodel);
    number32("real_datamodel", profile.real_datamodel);
    number32("dm_children_container", profile.dm_children_container);
    number32("sc_lua_state", profile.sc_lua_state);
    number("allow_client_call", profile.allow_client_call);
    number("client_loader_probe", profile.client_loader_probe);
    return true;
}



uint32_t file_export_rva(const std::vector<uint8_t>& filebuf, const char* wanted) {
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(filebuf.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(filebuf.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    const uint32_t exp_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
    const uint32_t exp_size = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
    if (!exp_rva || !exp_size) return 0;
    auto rva_to_ptr = [&](uint32_t rva, size_t need) -> const uint8_t* {
        auto* sections = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            const uint32_t va = sections[i].VirtualAddress;
            const uint32_t raw = sections[i].SizeOfRawData;
            if (rva >= va && rva < va + raw && (rva - va) + need <= raw) {
                const size_t off = sections[i].PointerToRawData + (rva - va);
                if (off + need <= filebuf.size()) return filebuf.data() + off;
            }
        }
        return nullptr;
    };
    const auto* dir_bytes = rva_to_ptr(exp_rva, sizeof(IMAGE_EXPORT_DIRECTORY));
    if (!dir_bytes) return 0;
    const auto* dir = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(dir_bytes);
    const auto* names = rva_to_ptr(dir->AddressOfNames, dir->NumberOfNames * 4);
    const auto* ords = rva_to_ptr(dir->AddressOfNameOrdinals, dir->NumberOfNames * 2);
    const auto* funcs = rva_to_ptr(dir->AddressOfFunctions, dir->NumberOfFunctions * 4);
    if (!names || !ords || !funcs) return 0;
    for (DWORD i = 0; i < dir->NumberOfNames; ++i) {
        const uint32_t name_rva = *reinterpret_cast<const uint32_t*>(names + i * 4);
        const auto* name = reinterpret_cast<const char*>(rva_to_ptr(name_rva, 1));
        if (!name || std::strcmp(name, wanted) != 0) continue;
        const uint16_t ord = *reinterpret_cast<const uint16_t*>(ords + i * 2);
        if (ord >= dir->NumberOfFunctions) return 0;
        return *reinterpret_cast<const uint32_t*>(funcs + ord * 4);
    }
    return 0;
}







constexpr bool host_hdr_patch_enabled() { return true; }


bool neutralize_host_module(HANDLE process, uint64_t host_base, uint32_t host_lfanew,
                            uint64_t new_base, uint64_t image_size, std::string& error) {
    
    if (host_hdr_patch_enabled()) {
        const uint64_t tls_dir_addr = host_base + host_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) +
                                      offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory) +
                                      IMAGE_DIRECTORY_ENTRY_TLS * 8;
        uint32_t zero[2] = {0, 0};
        DWORD prev = 0;
        if (exeki::protect_remote(process, tls_dir_addr, sizeof(zero), PAGE_READWRITE, prev, error) &&
            exeki::write_remote(process, tls_dir_addr, zero, sizeof(zero), error)) {
            DWORD tmp = 0;
            exeki::protect_remote(process, tls_dir_addr, sizeof(zero), prev, tmp, error);
        } else {
            std::fwprintf(stderr, L"stomp: clear host TLS dir failed\n");
            return false;
        }
    }

    
    
    
    
    
    
    
    uint32_t host_entry_rva = 0;
    const uint64_t aoe_addr = host_base + host_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) +
                              offsetof(IMAGE_OPTIONAL_HEADER64, AddressOfEntryPoint);
    if (!exeki::read_remote(process, aoe_addr, &host_entry_rva, sizeof(host_entry_rva), error) || !host_entry_rva) {
        std::fwprintf(stderr, L"stomp: read host entry RVA failed\n");
        return false;
    }
    const uint64_t entry_va = host_base + host_entry_rva;
    if (entry_va >= new_base && entry_va < new_base + image_size) {
        std::fwprintf(stderr, L"stomp: host entry overlaps payload image\n");
        return false;
    }
    const uint8_t entry_stub[6] = {0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3};  
    DWORD prev = 0;
    if (!exeki::protect_remote(process, entry_va, 0x1000, PAGE_EXECUTE_READWRITE, prev, error) ||
        !exeki::write_remote(process, entry_va, entry_stub, sizeof(entry_stub), error)) {
        std::fwprintf(stderr, L"stomp: patch host entry code failed\n");
        return false;
    }
    DWORD tmp = 0;
    exeki::protect_remote(process, entry_va, 0x1000, PAGE_EXECUTE_READ, tmp, error);
    return true;
}





int stomp_write_main(int argc, wchar_t** argv) {
    uint32_t pid = 0;
    std::wstring src_path;
    uint64_t old_base = 0;
    uint64_t image_size = 0;
    uint64_t new_base = 0;
    uint64_t host_base = 0;
    for (int i = 2; i < argc; ++i) {
        const std::wstring arg = argv[i];
        auto next = [&]() -> const wchar_t* { return (i + 1 < argc) ? argv[++i] : nullptr; };
        auto hex = [](const wchar_t* value, uint64_t& out) -> bool {
            if (!value) return false;
            wchar_t* end = nullptr;
            out = wcstoull(value, &end, 16);
            return end && *end == 0;
        };
        if (arg == L"--pid") { const wchar_t* v = next(); pid = v ? static_cast<uint32_t>(wcstoul(v, nullptr, 10)) : 0; }
        else if (arg == L"--src") { const wchar_t* v = next(); if (v) src_path = v; }
        else if (arg == L"--old-base") { if (!hex(next(), old_base)) return 2; }
        else if (arg == L"--image-size") { if (!hex(next(), image_size)) return 2; }
        else if (arg == L"--new-base") { if (!hex(next(), new_base)) return 2; }
        else if (arg == L"--host-base") { if (!hex(next(), host_base)) return 2; }
    }
    if (!pid || src_path.empty() || !old_base || !image_size || !new_base) return 2;
    std::string error;
    exeki::enable_debug_privilege(error);
    HANDLE process = exeki::open_process(pid, error);
    if (!process) return 3;

    std::ifstream file(src_path, std::ios::binary);
    if (!file) return 4;
    std::vector<uint8_t> filebuf((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (filebuf.size() < 0x100) return 4;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(filebuf.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 4;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(filebuf.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 4;
    const DWORD reloc_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress;
    const DWORD reloc_size = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size;
    auto rva_to_ptr = [&](DWORD rva) -> uint8_t* {
        auto* sections = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            const DWORD va = sections[i].VirtualAddress;
            const DWORD raw = sections[i].SizeOfRawData;
            if (rva >= va && rva < va + raw) {
                const size_t off = sections[i].PointerToRawData + (rva - va);
                if (off < filebuf.size()) return filebuf.data() + off;
            }
        }
        return nullptr;
    };

    std::vector<uint8_t> buf(static_cast<size_t>(image_size));
    if (!exeki::read_remote(process, old_base, buf.data(), buf.size(), error)) return 5;

    
    const uint64_t delta = new_base - old_base;
    if (reloc_rva && reloc_size) {
        uint8_t* reloc_ptr = rva_to_ptr(reloc_rva);
        if (!reloc_ptr) return 6;
        const size_t reloc_avail = static_cast<size_t>(filebuf.data() + filebuf.size() - reloc_ptr);
        const size_t reloc_len = reloc_size < reloc_avail ? reloc_size : reloc_avail;
        uint8_t* cursor = reloc_ptr;
        uint8_t* end = reloc_ptr + reloc_len;
        while (cursor + 8 <= end) {
            auto* block = reinterpret_cast<IMAGE_BASE_RELOCATION*>(cursor);
            if (block->SizeOfBlock < 8) break;
            const DWORD page_rva = block->VirtualAddress;
            const size_t count = (block->SizeOfBlock - 8) / 2;
            auto* entries = reinterpret_cast<WORD*>(cursor + 8);
            for (size_t i = 0; i < count; ++i) {
                const WORD type = entries[i] >> 12;
                const WORD off = entries[i] & 0xFFF;
                if (type != IMAGE_REL_BASED_DIR64) continue;
                const DWORD rva = page_rva + off;
                if (static_cast<size_t>(rva) + 8 > buf.size()) continue;
                auto* slot = reinterpret_cast<uint64_t*>(buf.data() + rva);
                const uint64_t value = *slot;
                if (value >= old_base && value < old_base + image_size) *slot = value + delta;
            }
            cursor += block->SizeOfBlock;
        }
    }

    auto* sections = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const DWORD va = sections[i].VirtualAddress;
        SIZE_T sz = sections[i].Misc.VirtualSize ? sections[i].Misc.VirtualSize : sections[i].SizeOfRawData;
        if (va == 0 || va >= image_size) continue;
        sz = (sz + 0xFFF) & ~static_cast<SIZE_T>(0xFFF);
        if (va + sz > image_size) sz = static_cast<SIZE_T>(image_size - va);
        DWORD previous = 0;
        if (!exeki::protect_remote(process, new_base + va, sz, PAGE_EXECUTE_READWRITE, previous, error)) {
            std::fwprintf(stderr, L"stomp: protect RWX failed va=%x: %hs\n", va, error.c_str());
            return 7;
        }
        if (!exeki::write_remote(process, new_base + va, buf.data() + va, sz, error)) {
            std::fwprintf(stderr, L"stomp: write failed va=%x: %hs\n", va, error.c_str());
            return 8;
        }
        DWORD want = PAGE_READONLY;
        if (sections[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) want = PAGE_EXECUTE_READ;
        else if (sections[i].Characteristics & IMAGE_SCN_MEM_WRITE) want = PAGE_READWRITE;
        DWORD tmp = 0;
        if (!exeki::protect_remote(process, new_base + va, sz, want, tmp, error)) {
            std::fwprintf(stderr, L"stomp: restore protect failed va=%x: %hs\n", va, error.c_str());
            return 9;
        }
    }
    
    
    
    
    
    DWORD host_lfanew = 0;
    if (host_base) {
        uint8_t host_dos[0x40] = {};
        if (exeki::read_remote(process, host_base, host_dos, sizeof(host_dos), error)) {
            host_lfanew = *reinterpret_cast<const DWORD*>(host_dos + 0x3c);
        }
        if (!host_lfanew) {
            std::fwprintf(stderr, L"stomp: host base %llx has no PE header\n", static_cast<unsigned long long>(host_base));
            return 13;
        }
    }
    const DWORD pdata_rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].VirtualAddress;
    const DWORD pdata_size = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].Size;
    if (host_base && host_lfanew && pdata_rva && pdata_size && host_hdr_patch_enabled()) {
        const uint64_t dir_addr =
            host_base + host_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) + offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory) + 3 * 8;
        const uint32_t new_rva = static_cast<uint32_t>((new_base - host_base) + pdata_rva);
        uint32_t entry[2] = {new_rva, pdata_size};
        DWORD prev = 0;
        if (exeki::protect_remote(process, dir_addr, sizeof(entry), PAGE_READWRITE, prev, error) &&
            exeki::write_remote(process, dir_addr, entry, sizeof(entry), error)) {
            DWORD tmp = 0;
            exeki::protect_remote(process, dir_addr, sizeof(entry), prev, tmp, error);
        } else {
            std::fwprintf(stderr, L"stomp: patch host exception dir failed\n");
            return 10;
        }
    }
    if (host_base && host_lfanew) {
        
        
        if (!neutralize_host_module(process, host_base, host_lfanew, new_base, image_size, error)) {
            std::fwprintf(stderr, L"stomp: neutralize host module failed: %hs\n", error.c_str());
            return 12;
        }
    }
    CloseHandle(process);
    return 0;
}

}  

int wmain(int argc, wchar_t** argv) {
    if (argc >= 2 && std::wstring(argv[1]) == L"--stomp-write") {
        return stomp_write_main(argc, argv);
    }
    uint32_t pid = 0;
    std::wstring payload_path;
    std::wstring pipe_name;
    std::wstring profile_path;
    std::string client_version = "unknown";
    Profile profile;
    bool suspend_all = false;
    bool erase_headers = true;

    for (int index = 1; index < argc; ++index) {
        const std::wstring argument = argv[index];
        auto next = [&](const wchar_t* name) -> const wchar_t* {
            if (index + 1 >= argc) {
                std::fwprintf(stderr, L"Missing value for %s\n", name);
                return nullptr;
            }
            return argv[++index];
        };
        if (argument == L"--help" || argument == L"-h") {
            print_usage();
            return 0;
        }
        if (argument == L"--pid") {
            const wchar_t* value = next(L"--pid");
            if (!value) return 2;
            uint64_t parsed = 0;
            if (!parse_u64(exeki::narrow(value).c_str(), parsed) || parsed > 0xFFFFFFFFull) {
                std::fputs("Invalid --pid.\n", stderr);
                return 2;
            }
            pid = static_cast<uint32_t>(parsed);
        } else if (argument == L"--dll") {
            const wchar_t* value = next(L"--dll");
            if (!value) return 2;
            payload_path = value;
        } else if (argument == L"--pipe") {
            const wchar_t* value = next(L"--pipe");
            if (!value) return 2;
            pipe_name = value;
        } else if (argument == L"--version") {
            if (!next(L"--version")) return 2;
            client_version = exeki::narrow(argv[index]);
        } else if (argument == L"--profile") {
            if (!next(L"--profile")) return 2;
            profile_path = argv[index];
        } else if (argument == L"--nilobject") {
            if (!next(L"--nilobject") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.nilobject)) return 2;
        } else if (argument == L"--dummynode") {
            if (!next(L"--dummynode") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.dummynode)) return 2;
        } else if (argument == L"--getlua") {
            if (!next(L"--getlua") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.get_lua_state)) return 2;
        } else if (argument == L"--opcode") {
            if (!next(L"--opcode") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.opcode_table)) return 2;
        } else if (argument == L"--whjs-vtable") {
            if (!next(L"--whjs-vtable") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.whjs_vtable)) return 2;
        } else if (argument == L"--task-scheduler") {
            if (!next(L"--task-scheduler") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.task_scheduler)) return 2;
        } else if (argument == L"--luau-execute") {
            if (!next(L"--luau-execute") || !parse_u64(exeki::narrow(argv[index]).c_str(), profile.luau_execute)) return 2;
        } else if (argument == L"--require-bypass") {
            uint64_t value = 0;
            if (!next(L"--require-bypass") || !parse_u64(exeki::narrow(argv[index]).c_str(), value)) return 2;
            profile.require_bypass = static_cast<uint32_t>(value);
        } else if (argument == L"--to-resume") {
            uint64_t value = 0;
            if (!next(L"--to-resume") || !parse_u64(exeki::narrow(argv[index]).c_str(), value)) return 2;
            profile.to_resume = static_cast<uint32_t>(value);
        } else if (argument == L"--job-script-context") {
            uint64_t value = 0;
            if (!next(L"--job-script-context") || !parse_u64(exeki::narrow(argv[index]).c_str(), value)) return 2;
            profile.job_script_context = static_cast<uint32_t>(value);
        } else if (argument == L"--jobs-begin") {
            uint64_t value = 0;
            if (!next(L"--jobs-begin") || !parse_u64(exeki::narrow(argv[index]).c_str(), value)) return 2;
            profile.jobs_begin = static_cast<uint32_t>(value);
        } else if (argument == L"--jobs-end") {
            uint64_t value = 0;
            if (!next(L"--jobs-end") || !parse_u64(exeki::narrow(argv[index]).c_str(), value)) return 2;
            profile.jobs_end = static_cast<uint32_t>(value);
        } else if (argument == L"--suspend-all") {
            suspend_all = true;
        } else if (argument == L"--no-erase") {
            erase_headers = false;
        } else {
            std::fwprintf(stderr, L"Unknown argument: %s\n", argument.c_str());
            print_usage();
            return 2;
        }
    }

    if (!pid || payload_path.empty() || pipe_name.empty()) {
        print_usage();
        return 2;
    }

    std::string error;
    if (!profile_path.empty() && !read_profile(profile_path, profile, error)) {
        std::fprintf(stderr, "Profile error: %s\n", error.c_str());
        return 2;
    }

    wchar_t full_payload[MAX_PATH]{};
    if (!GetFullPathNameW(payload_path.c_str(), MAX_PATH, full_payload, nullptr)) {
        std::fprintf(stderr, "Invalid payload path: %s\n", exeki::last_error("GetFullPathName").c_str());
        return 2;
    }
    const DWORD attributes = GetFileAttributesW(full_payload);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        std::fprintf(stderr, "Payload DLL does not exist: %s\n", exeki::narrow(full_payload).c_str());
        return 2;
    }

    std::wstring full_pipe = pipe_name;
    if (full_pipe.rfind(L"\\\\.\\pipe\\", 0) != 0) full_pipe = L"\\\\.\\pipe\\" + full_pipe;

    {
        
        
        
        
        
        
        const std::wstring deterministic = L"\\\\.\\pipe\\exeki-" + std::to_wstring(pid);
        const std::wstring* probes[2] = {&full_pipe, &deterministic};
        for (const std::wstring* probe : probes) {
            HANDLE existing = CreateFileW(probe->c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (existing != INVALID_HANDLE_VALUE) {
                CloseHandle(existing);
                std::fprintf(stderr, "Exeki is already injected into PID %lu; detach first or restart Roblox.\n",
                             static_cast<unsigned long>(pid));
                return 4;
            }
            const DWORD pipe_error = GetLastError();
            if (pipe_error != ERROR_FILE_NOT_FOUND && pipe_error != ERROR_PATH_NOT_FOUND) {
                std::fprintf(stderr, "Exeki pipe already exists for PID %lu (error %lu); detach first or restart Roblox.\n",
                             static_cast<unsigned long>(pid), static_cast<unsigned long>(pipe_error));
                return 4;
            }
        }
    }

    if (!exeki::enable_debug_privilege(error)) {
        std::fprintf(stderr, "Privilege note: %s\n", error.c_str());
    }

    HANDLE process = exeki::open_process(pid, error);
    if (!process) {
        std::fprintf(stderr, "OpenProcess failed: %s\n", error.c_str());
        return 3;
    }

    std::vector<exeki::RemoteModule> modules = exeki::snapshot_modules(pid, error);
    if (modules.empty()) {
        std::fprintf(stderr, "Module snapshot failed: %s\n", error.c_str());
        CloseHandle(process);
        return 3;
    }
    const exeki::RemoteModule* executable = exeki::find_module(modules, "robloxplayerbeta.exe");
    if (!executable) {
        std::fputs("The target is not RobloxPlayerBeta.exe.\n", stderr);
        CloseHandle(process);
        return 3;
    }

    bool hyperion = false;
    std::string hyperion_error;
    exeki::is_hyperion_protected(process, modules, hyperion, hyperion_error);

    exeki::InjectOptions options;
    options.payload_path = full_payload;
    options.pipe_name = full_pipe;
    options.suspend_all = suspend_all;
    options.erase_headers = erase_headers;
    options.args.pipe_name[0] = 0;
    wcsncpy_s(options.args.dll_path, options.payload_path.c_str(), _TRUNCATE);
    options.args.magic = exeki::kLaunchMagic;
    options.args.version = exeki::kLaunchVersion;
    options.args.flags = (profile.allow_client_call ? exeki::kFlagAllowClientCall : 0u) |
                         (profile.client_loader_probe ? exeki::kFlagClientLoaderProbe : 0u);
    options.args.offset_nilobject = profile.nilobject;
    options.args.offset_dummynode = profile.dummynode;
    options.args.offset_get_lua_state = profile.get_lua_state;
    options.args.offset_opcode_table = profile.opcode_table;
    options.args.offset_whjs_vtable = profile.whjs_vtable;
    options.args.offset_task_scheduler = profile.task_scheduler;
    options.args.offset_luau_execute = profile.luau_execute;
    options.args.offset_luau_load = profile.luau_load;
    options.args.offset_require_bypass = profile.require_bypass;
    options.args.offset_to_resume = profile.to_resume;
    options.args.offset_job_script_context = profile.job_script_context;
    options.args.offset_jobs_begin = profile.jobs_begin;
    options.args.offset_jobs_end = profile.jobs_end;
    options.args.offset_fake_datamodel = profile.fake_datamodel;
    options.args.offset_real_datamodel = profile.real_datamodel;
    options.args.offset_dm_children_container = profile.dm_children_container;
    options.args.offset_sc_lua_state = profile.sc_lua_state;
    options.args.target_base = executable->base;
    strncpy_s(options.args.client_version, client_version.c_str(), _TRUNCATE);

    std::fprintf(stderr, "Injecting into PID %u (client %s, Hyperion=%s)...\n", pid, client_version.c_str(),
                 hyperion ? "yes" : "no");

    const bool ok = exeki::inject(process, modules, options, error);
    CloseHandle(process);
    if (!ok) {
        std::fprintf(stderr, "Injection failed: %s\n", error.c_str());
        return 4;
    }

    std::printf("OK\n");
    return 0;
}
