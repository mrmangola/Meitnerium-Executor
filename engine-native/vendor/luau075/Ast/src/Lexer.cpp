// Built by C-Master
#include <Windows.h>

#include <process.h>

#include <atomic>
#include <cstring>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "exeki_launch.h"
#include "json.h"
#include "luau_host.h"
#include "pipe.h"

namespace {

constexpr size_t kMaxFrame = 2 * 1024 * 1024 + 4096;
constexpr int kProtocolVersion = 1;

std::mutex g_status_mutex;
std::string g_last_status;

void remember_status(const std::string& text) {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    g_last_status = text;
}

std::string current_status() {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    return g_last_status;
}





std::mutex g_log_mutex;

void payload_log(const std::string& message) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    wchar_t path[MAX_PATH]{};
    const DWORD len = GetTempPathW(MAX_PATH, path);
    if (!len || len >= MAX_PATH) return;
    std::wstring full(path, len);
    full += L"exeki-payload.log";
    HANDLE file = CreateFileW(full.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const std::string line = "[" + std::to_string(GetTickCount64()) + " tid=" +
                             std::to_string(GetCurrentThreadId()) + "] " + message + "\r\n";
    DWORD written = 0;
    WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(file);
}

bool write_event(const std::shared_ptr<exeki::Pipe>& pipe, const std::string& kind, const std::string& run_id,
                 const std::string& text) {
    if (!pipe) return false;
    std::string line;
    if (kind == "status") {
        line = "{\"kind\":\"status\",\"status\":\"" + exeki::json::escape(text) + "\"}";
    } else {
        line = "{\"kind\":\"" + exeki::json::escape(kind) + "\",\"run_id\":\"" +
               exeki::json::escape(run_id) + "\",\"text\":\"" + exeki::json::escape(text) + "\"}";
    }
    std::string error;
    return pipe->write_line(line, error);
}

struct ServiceContext {
    std::shared_ptr<exeki::Pipe> pipe;
    exeki::LaunchArgs args;
    HANDLE timer_queue = nullptr;
    HANDLE timer = nullptr;
    bool connected = false;
    bool initialized = false;
};

void service_tick(ServiceContext& context);
std::atomic<bool> g_svc_stopped{false};
std::mutex g_tick_mutex;






void CALLBACK timer_service_entry(PVOID parameter, BOOLEAN) {
    auto* context = static_cast<ServiceContext*>(parameter);
    std::unique_lock<std::mutex> lock(g_tick_mutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    if (g_svc_stopped.load()) return;
    service_tick(*context);
    exeki::HostPollTick();
}

unsigned __stdcall fallback_service_entry(void* parameter) {
    payload_log("fallback_service_entry entered");
    auto* context = static_cast<ServiceContext*>(parameter);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(g_tick_mutex, std::try_to_lock);
            if (lock.owns_lock() && !g_svc_stopped.load()) {
                service_tick(*context);
                exeki::HostPollTick();
            }
        }
        Sleep(10);
    }
    return 0;
}



void CALLBACK timer_warmup_entry(PVOID, BOOLEAN) {
    payload_log("timer_warmup_entry entered");
    exeki::HostRunWarmup();
    payload_log("timer_warmup_entry returned");
}

unsigned __stdcall fallback_warmup_entry(void*) {
    payload_log("fallback_warmup_entry entered");
    exeki::HostRunWarmup();
    payload_log("fallback_warmup_entry returned");
    return 0;
}

void destroy_service_context(ServiceContext* context) {
    if (!context) return;
    if (context->timer) {
        DeleteTimerQueueTimer(context->timer_queue, context->timer, INVALID_HANDLE_VALUE);
        context->timer = nullptr;
    }
    if (context->timer_queue) {
        DeleteTimerQueueEx(context->timer_queue, INVALID_HANDLE_VALUE);
        context->timer_queue = nullptr;
    }
    delete context;
}

void send_hello(const std::shared_ptr<exeki::Pipe>& pipe, const exeki::LaunchArgs& args) {
    const bool ready = exeki::HostReady();
    std::string status = ready ? "ready" : "initializing";
    std::string detail;
    {
        std::lock_guard<std::mutex> lock(g_status_mutex);
        detail = g_last_status;
    }
    if (!ready && detail.rfind("error:", 0) == 0) status = "error";
    std::string line = "{\"kind\":\"hello\",\"protocol\":" + std::to_string(kProtocolVersion) +
                       ",\"pid\":" + std::to_string(args.target_pid) +
                       ",\"client\":\"" + exeki::json::escape(args.client_version) +
                       "\",\"status\":\"" + exeki::json::escape(status) +
                       "\",\"text\":\"" + exeki::json::escape(detail) + "\"}";
    std::string error;
    pipe->write_line(line, error);
}

void send_command_error(const std::shared_ptr<exeki::Pipe>& pipe, const std::string& run_id,
                        const std::string& text) {
    write_event(pipe, "error", run_id, text);
    if (!run_id.empty()) write_event(pipe, "completed", run_id, "");
}

std::string field_string(const std::map<std::string, exeki::json::Value>& object, const char* key) {
    const auto it = object.find(key);
    return it == object.end() ? std::string() : it->second.string;
}

bool has_field(const std::map<std::string, exeki::json::Value>& object, const char* key) {
    return object.find(key) != object.end();
}


bool handle_command(const std::shared_ptr<exeki::Pipe>& pipe, const std::string& line) {
    std::map<std::string, exeki::json::Value> object;
    std::string error;
    if (!exeki::json::parse_object(line, object, error)) {
        write_event(pipe, "error", "", "Malformed command: " + error);
        return false;
    }

    const std::string command = field_string(object, "command");
    if (command == "execute") {
        const std::string run_id = field_string(object, "run_id");
        if (run_id.empty() || run_id.size() > 128) {
            send_command_error(pipe, "", "The run identifier is invalid.");
            return false;
        }
        if (!has_field(object, "source")) {
            send_command_error(pipe, run_id, "The execute command has no source.");
            return false;
        }
        std::string enqueue_error;
        if (!exeki::HostEnqueue(run_id, field_string(object, "source"), enqueue_error)) {
            send_command_error(pipe, run_id, enqueue_error);
        } else {
            exeki::HostPumpOnce();
        }
        return false;
    }

    if (command == "cancel") {
        const std::string run_id = field_string(object, "run_id");
        if (run_id.empty()) {
            send_command_error(pipe, "", "The cancel command has no run identifier.");
            return false;
        }
        exeki::HostCancel(run_id);
        return false;
    }

    if (command == "ping") {
        uint64_t id = 0;
        const auto it = object.find("id");
        if (it != object.end() && it->second.is_number) id = it->second.number;
        std::string ping_error;
        pipe->write_line("{\"kind\":\"pong\",\"id\":" + std::to_string(id) + "}", ping_error);
        return false;
    }

    if (command == "detach") {
        exeki::HostShutdown();
        write_event(pipe, "status", "", "detached");
        return true;
    }

    write_event(pipe, "error", "", "Unknown executor command.");
    return false;
}

std::atomic<bool> g_service_busy{false};
std::atomic<uint64_t> g_service_busy_since{0};

void service_tick(ServiceContext& context) {
    const uint64_t now = GetTickCount64();
    if (g_service_busy.exchange(true)) {
        if (now - g_service_busy_since.load() < 400) return;
        
    }
    g_service_busy_since.store(now);

    const auto pipe = context.pipe;
    const exeki::LaunchArgs& args = context.args;
    bool detach = false;

    if (!context.connected) {
        bool connected = false;
        std::string error;
        if (pipe->try_connect(connected, error)) {
            if (connected) {
                payload_log("pipe connected");
                send_hello(pipe, args);
                payload_log("hello sent");
                context.connected = true;
            }
        } else {
            payload_log("pipe connect failed: " + error);
        }
    }

    if (context.connected && !context.initialized) {
        context.initialized = true;
        std::string init_error;
        const bool initialized = exeki::HostInitialize(
            args, pipe,
            [pipe](const std::string& kind, const std::string& run_id, const std::string& text) {
                if (kind == "status") {
                    remember_status(text);
                    const bool ok = write_event(pipe, kind, run_id, text);
                    payload_log(std::string("emit status ok=") + (ok ? "1" : "0") + ": " + text.substr(0, 512));
                    return;
                }
                write_event(pipe, kind, run_id, text);
            },
            init_error);
        payload_log(std::string("HostInitialize -> ") + (initialized ? "ok" : "FAIL: ") +
                    (initialized ? std::string() : init_error));
        if (!initialized) {
            remember_status("error: " + init_error);
            send_hello(pipe, args);
            payload_log("HostInitialize failed; closing pipe");
            pipe->close();
            context.connected = false;
            detach = true;
        } else {
            send_hello(pipe, args);
            bool warmup_scheduled = false;
            HANDLE warmup_queue = context.timer_queue;
            if (!warmup_queue) warmup_queue = CreateTimerQueue();
            if (warmup_queue) {
                HANDLE warmup_timer = nullptr;
                warmup_scheduled = CreateTimerQueueTimer(&warmup_timer, warmup_queue, timer_warmup_entry, nullptr,
                                                         0, 0, WT_EXECUTELONGFUNCTION) != FALSE;
            }
            payload_log(std::string("warmup timer scheduled=") + (warmup_scheduled ? "1" : "0") +
                        " queue=" + std::to_string(reinterpret_cast<uintptr_t>(warmup_queue)) +
                        " gle=" + std::to_string(GetLastError()));
            if (!warmup_scheduled) {
                const uintptr_t fallback =
                    _beginthreadex(nullptr, 0, fallback_warmup_entry, nullptr, 0, nullptr);
                payload_log(std::string("warmup fallback thread=") + std::to_string(fallback));
                if (fallback) CloseHandle(reinterpret_cast<HANDLE>(fallback));
            }
        }
    }

    if (context.connected && !detach) {
        for (;;) {
            std::string line;
            std::string read_error;
            const int result = pipe->poll_line(line, kMaxFrame, read_error);
            
            
            if (result == 0) break;
            if (result < 0) {
                payload_log("pipe read end: " + read_error + " gle=" + std::to_string(GetLastError()));
                pipe->disconnect();
                context.connected = false;
                break;
            }
            payload_log("command received: " + line.substr(0, 80));
            if (handle_command(pipe, line)) {
                detach = true;
                break;
            }
        }
    }

    if (detach) {
        payload_log("detach: closing pipe and stopping service burst");
        g_svc_stopped.store(true);
        pipe->close();
    }
    g_service_busy.store(false);
}

}  

static int __stdcall ExekiStartImpl(exeki::LaunchArgs* args) {
    if (!args || args->magic != exeki::kLaunchMagic || args->version != exeki::kLaunchVersion) {
        return static_cast<int>(exeki::PayloadStatus::MissingStart);
    }

    std::wstring pipe_name = args->pipe_name;
    if (pipe_name.empty()) {
        pipe_name = L"\\\\.\\pipe\\exeki-" + std::to_wstring(args->target_pid);
    }

    payload_log("ExekiStart pid=" + std::to_string(args->target_pid));
    try {
        auto pipe = std::make_shared<exeki::Pipe>();
        std::string error;
        if (!pipe->create(pipe_name, error)) {
            payload_log("pipe create FAILED: " + error);
            return static_cast<int>(exeki::PayloadStatus::PipeFailure);
        }
        payload_log("pipe created");

        

        auto* context = new ServiceContext();
        context->pipe = pipe;
        context->args = *args;

        
        
        
        
        HANDLE queue = CreateTimerQueue();
        if (queue) {
            
            
            
            
            
            
            
            context->timer_queue = queue;
            HANDLE timer = nullptr;
            if (CreateTimerQueueTimer(&timer, queue, timer_service_entry, context, 0, 10, WT_EXECUTELONGFUNCTION)) {
                context->timer = timer;
                payload_log("service timer created");
                return 0;
            }
            payload_log("service timer FAILED gle=" + std::to_string(GetLastError()));
            context->timer_queue = nullptr;
            DeleteTimerQueueEx(queue, INVALID_HANDLE_VALUE);
        }

        const uintptr_t fallback = _beginthreadex(nullptr, 0, fallback_service_entry, context, 0, nullptr);
        payload_log("service fallback thread=" + std::to_string(fallback));
        if (!fallback) {
            delete context;
            return static_cast<int>(exeki::PayloadStatus::ThreadFailure);
        }
        CloseHandle(reinterpret_cast<HANDLE>(fallback));
        
    } catch (...) {
        return static_cast<int>(exeki::PayloadStatus::ThreadFailure);
    }
    return 0;
}



extern "C" __declspec(dllexport) void __stdcall ExekiImageInit(void* image_base);




extern "C" __declspec(dllexport) int __stdcall ExekiHostEntry(void*, unsigned, void*) {
    return 1;
}

extern "C" __declspec(dllexport) int __stdcall ExekiStartImage(exeki::LaunchArgs* args) {
    return ExekiStartImpl(args);
}

namespace {








bool TryStompHandoff(exeki::LaunchArgs* args) {
    const uintptr_t old_base = static_cast<uintptr_t>(args->image_base);
    const size_t image_size = static_cast<size_t>(args->image_size);
    if (!old_base || image_size == 0 || args->dll_path[0] == 0) {
        payload_log("stomp: missing args");
        return false;
    }

    
    HANDLE file = CreateFileW(args->dll_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        payload_log("stomp: open dll failed gle=" + std::to_string(GetLastError()));
        return false;
    }
    LARGE_INTEGER file_size{};
    GetFileSizeEx(file, &file_size);
    if (file_size.QuadPart <= 0 || file_size.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(file);
        payload_log("stomp: bad dll size");
        return false;
    }
    std::vector<uint8_t> filebuf(static_cast<size_t>(file_size.QuadPart));
    DWORD read_bytes = 0;
    const BOOL read_ok = ReadFile(file, filebuf.data(), static_cast<DWORD>(filebuf.size()), &read_bytes, nullptr);
    CloseHandle(file);
    if (!read_ok || read_bytes != filebuf.size()) {
        payload_log("stomp: read dll failed");
        return false;
    }
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(filebuf.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > filebuf.size()) {
        payload_log("stomp: bad dos header");
        return false;
    }
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(filebuf.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        payload_log("stomp: bad nt header");
        return false;
    }
    const size_t copy_size = nt->OptionalHeader.SizeOfImage;
    if (copy_size > image_size) {
        payload_log("stomp: file image larger than mapped image");
        return false;
    }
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
    if (!reloc_rva || !reloc_size) {
        payload_log("stomp: no relocs");
        return false;
    }
    uint8_t* reloc_ptr = rva_to_ptr(reloc_rva);
    if (!reloc_ptr) {
        payload_log("stomp: reloc rva unmapped");
        return false;
    }
    const size_t reloc_avail = static_cast<size_t>(filebuf.data() + filebuf.size() - reloc_ptr);
    const size_t reloc_len = reloc_size < reloc_avail ? reloc_size : reloc_avail;

    
    struct SectionInfo {
        DWORD va;
        DWORD size;
        DWORD chars;
    };
    std::vector<SectionInfo> image_sections;
    {
        auto* sections = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            const DWORD va = sections[i].VirtualAddress;
            SIZE_T sz = sections[i].Misc.VirtualSize ? sections[i].Misc.VirtualSize : sections[i].SizeOfRawData;
            if (va == 0 || va >= copy_size) continue;
            if (va + sz > copy_size) sz = copy_size - va;
            sz = (sz + 0xFFF) & ~static_cast<SIZE_T>(0xFFF);
            if (va + sz > copy_size) sz = copy_size - va;
            image_sections.push_back({va, static_cast<DWORD>(sz), sections[i].Characteristics});
        }
    }

    
    
    
    
    static const wchar_t* kCandidates[] = {
        L"ze_intel_gpu_raytracing.dll", L"rdpsharercom.dll", L"WMNetMgr.dll",
        L"ConstraintIndex.Search.dll", L"uReFS.dll", L"kerberos.dll", L"MPSSVC.dll",
        L"quartz.dll", L"msxml3.dll",
    };
    uint8_t* host_base = nullptr;
    uintptr_t host_offset = 0;
    for (const wchar_t* name : kCandidates) {
        char name_ascii[64] = {};
        WideCharToMultiByte(CP_UTF8, 0, name, -1, name_ascii, sizeof(name_ascii), nullptr, nullptr);
        
        HMODULE mod = GetModuleHandleW(name);
        if (!mod) {
            std::wstring path = std::wstring(L"C:\\Windows\\System32\\") + name;
            mod = LoadLibraryW(path.c_str());
        }
        if (!mod) {
            payload_log("stomp: load candidate failed gle=" + std::to_string(GetLastError()));
            continue;
        }
        auto* dos2 = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
        if (dos2->e_magic != IMAGE_DOS_SIGNATURE) continue;
        auto* nt2 = reinterpret_cast<IMAGE_NT_HEADERS64*>(reinterpret_cast<uint8_t*>(mod) + dos2->e_lfanew);
        const size_t target_size = nt2->OptionalHeader.SizeOfImage;
        if (target_size < copy_size + 0x4000) continue;
        
        
        
        
        
        auto page_protect = [&](uintptr_t rva) -> DWORD {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(reinterpret_cast<uint8_t*>(mod) + rva), &mbi,
                             sizeof(mbi)) == 0) {
                return 0;
            }
            if (mbi.State != MEM_COMMIT) return 0;
            return mbi.Protect & 0xFF;
        };
        bool found = false;
        for (uintptr_t o = 0x1000; o + copy_size <= target_size; o += 0x1000) {
            bool fits = true;
            for (const auto& sec : image_sections) {
                const DWORD prot = page_protect(o + sec.va);
                if (prot == 0 || prot == PAGE_NOACCESS) {
                    fits = false;
                    break;
                }
                if (sec.chars & IMAGE_SCN_MEM_EXECUTE) {
                    if (!(prot & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                  PAGE_EXECUTE_WRITECOPY))) {
                        fits = false;
                        break;
                    }
                } else if (sec.chars & IMAGE_SCN_MEM_WRITE) {
                    if (!(prot & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE |
                                  PAGE_EXECUTE_WRITECOPY))) {
                        
                        
                        
                        if (sec.size > 0x1000) {
                            fits = false;
                            break;
                        }
                    }
                }
            }
            (void)fits;
            if (fits) {
                host_base = reinterpret_cast<uint8_t*>(mod);
                host_offset = o;
                found = true;
                break;
            }
        }
        if (!found) {
            payload_log("stomp: host layout mismatch size=" + std::to_string(target_size) +
                        " name=" + std::string(name_ascii));
            continue;
        }
        payload_log("stomp: host base=" + std::to_string(reinterpret_cast<uintptr_t>(mod)) + " off=" +
                    std::to_string(host_offset) + " size=" + std::to_string(target_size) + " need=" +
                    std::to_string(copy_size) + " name=" + std::string(name_ascii));
        break;
    }
    if (!host_base) {
        payload_log("stomp: no usable host module");
        return false;
    }

    const uintptr_t new_addr = reinterpret_cast<uintptr_t>(host_base) + host_offset;

    
    
    std::wstring helper = args->dll_path;
    const size_t slash = helper.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        payload_log("stomp: helper path unresolved");
        return false;
    }
    helper = helper.substr(0, slash + 1) + L"exeki-injector.exe";
    wchar_t cmd[1400] = {};
    _snwprintf_s(cmd, _countof(cmd), _TRUNCATE,
                 L"\"%ls\" --stomp-write --pid %lu --src \"%ls\" --old-base %llx --image-size %llx --new-base %llx --host-base %llx",
                 helper.c_str(), GetCurrentProcessId(), args->dll_path,
                 static_cast<unsigned long long>(old_base), static_cast<unsigned long long>(image_size),
                 static_cast<unsigned long long>(new_addr),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(host_base)));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const BOOL started = CreateProcessW(helper.c_str(), cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                        nullptr, &si, &pi);
    if (!started) {
        payload_log("stomp: CreateProcess helper failed gle=" + std::to_string(GetLastError()));
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, 8000);
    DWORD exit_code = 99;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    payload_log("stomp: helper wait=" + std::to_string(wait) + " exit=" + std::to_string(exit_code));
    if (wait != WAIT_OBJECT_0 || exit_code != 0) return false;

    payload_log("stomp: image written, calling image entry");
    
    
    
    if (args->rtl_delete_function_table && args->pdata_rva) {
        using DelFunctionTable = unsigned char(NTAPI*)(PRUNTIME_FUNCTION);
        reinterpret_cast<DelFunctionTable>(args->rtl_delete_function_table)(
            reinterpret_cast<PRUNTIME_FUNCTION>(old_base + args->pdata_rva));
    }
    
    if (args->rtl_add_function_table && args->pdata_rva && args->pdata_size) {
        using AddFunctionTable = unsigned char(NTAPI*)(PRUNTIME_FUNCTION, DWORD, ULONG_PTR);
        reinterpret_cast<AddFunctionTable>(args->rtl_add_function_table)(
            reinterpret_cast<PRUNTIME_FUNCTION>(new_addr + args->pdata_rva),
            args->pdata_size / sizeof(RUNTIME_FUNCTION), new_addr);
    }
    
    
    {
        using ImageInit = void(__stdcall*)(void*);
        const uintptr_t init_addr = reinterpret_cast<uintptr_t>(&ExekiImageInit) - old_base + new_addr;
        reinterpret_cast<ImageInit>(init_addr)(reinterpret_cast<void*>(new_addr));
    }
    args->flags |= exeki::kFlagImageHandoff;
    using StartPoint = int(__stdcall*)(exeki::LaunchArgs*);
    const uintptr_t entry_addr = reinterpret_cast<uintptr_t>(&ExekiStartImpl) - old_base + new_addr;
    const int result = reinterpret_cast<StartPoint>(entry_addr)(args);
    payload_log("stomp: image entry returned " + std::to_string(result));
    return true;
}

}  





extern "C" __declspec(dllexport) int __stdcall ExekiStart(exeki::LaunchArgs* args) {
    if (!args || args->magic != exeki::kLaunchMagic || args->version != exeki::kLaunchVersion) {
        return static_cast<int>(exeki::PayloadStatus::MissingStart);
    }
    HMODULE self = nullptr;
    const bool image_backed =
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ExekiStart), &self) != FALSE;
    if (image_backed) return ExekiStartImpl(args);
    
    
    
    
    
    constexpr bool kEnableStompHandoff = true;
    if (kEnableStompHandoff) {
        payload_log("mapped ExekiStart: stomp handoff");
        if (TryStompHandoff(args)) return 0;
        payload_log("stomp handoff failed; continuing in mapped image");
    }
    return ExekiStartImpl(args);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
