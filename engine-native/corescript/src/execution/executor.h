#pragma once
#include <string>
#include <Windows.h>
#undef min
#undef max

// Forward declaration of the string reader defined in exports.cpp
std::string InternalReadString(HANDLE h, uintptr_t address);

#include <string>
#include <vector>
#include <iostream>
#include <algorithm>
#include <iomanip>
#include <optional>
#include <thread>
#include <chrono>
#include <set>
#include <mutex>
#include <Windows.h>
#include "process/scanner.h"
#include "offsets.h"
#include "execution/luau_wrapper.h"
#include "http_server.h"
#include "unc_payload.h"
#include "memory/pattern_scanner.h"
#include "memory/instance_walker.h"

class ScriptExecutor {
public:
    // Debug helper: expose FindCoreGui for diagnostics (wraps the internal logic)
    static uintptr_t DebugFindCoreGui(HANDLE hProcess, uintptr_t base, uintptr_t dataModel) {
        return FindCoreGui(hProcess, base, dataModel);
    }
    enum ErrorCode {
        SUCCESS = 0,
        ERR_NOT_CONNECTED = -1,
        ERR_NO_DATAMODEL = -2,
        ERR_NO_SCRIPT_FOUND = -3,
        ERR_COMPILE_FAILED = -4,
        ERR_ALLOC_FAILED = -5,
        ERR_WRITE_FAILED = -6,
        ERR_OVERWRITE_FAILED = -7,
        ERR_INJECT_FAILED = -8,
        ERR_NOT_INJECTED = -9,
        ERR_TIMEOUT = -10,
    };

private:
    static bool sInjected;
    static DWORD sRobloxPid;

    // Cached navigation
    static uintptr_t sCachedPLManager;
    static uintptr_t sCachedModules;
    static uintptr_t sCachedCoreGui;
    
    static std::set<uintptr_t> sUsedModules;
    static std::vector<uintptr_t> sRemoteAllocs;
    static std::mutex sStateMutex;

    // Track every module we modify so we can restore originals on leave
    struct ModifiedModule {
        uintptr_t moduleAddr;
        uintptr_t embeddedAddr;        // the ProtectedString object
        uintptr_t originalBytecodePtr; // original value at embedded+0x10
        uint64_t  originalSize;        // original value at embedded+0x20
        uint64_t  originalCapabilities;// original InstanceCapabilities
    };
    static std::vector<ModifiedModule> sModifiedModules;
    static HANDLE sLastProcessHandle;

    // ========================================================================
    // INIT SCRIPT — Injected via SpoofWith on first execution
    // Stays alive via script.Parent = container
    // ExecutionListener polls _exec module for C++ to write bytecode to
    // ========================================================================
    static std::string GetInitScript();

public:
    static int Execute(HANDLE hProcess, uintptr_t base, uintptr_t dataModel,
                       const std::string& source, std::string& errorOut);

private:
    static uintptr_t FindCoreGui(HANDLE hProcess, uintptr_t base, uintptr_t dataModel);
    static bool CacheNavigation(HANDLE hProcess, uintptr_t base, uintptr_t dataModel, std::string& errorOut);

public:
    // ========================================================================
    static int s_ModuleIndex;

    static uintptr_t FindUnloadedModule(HANDLE hProcess, std::string& outName);


private:

    // ========================================================================
    // InjectViaSpoof — SpoofWith technique (only for init script)
    // ========================================================================
    static int InjectViaSpoof(HANDLE hProcess, const std::string& luaSource,
                              const std::string& label, std::string& errorOut);

    // ========================================================================
    // SetBytecode — Write RSB1 data to ModuleScript's ProtectedString
    // ========================================================================
    static bool SetBytecode(HANDLE hProcess, uintptr_t moduleScript, const std::string& rsb1Data);

    // ========================================================================
    // SimulateEscKey
    // ========================================================================
    static void SimulateEscKey();

    static uintptr_t AllocateRemote(HANDLE h, size_t size);

public:
    static void FreeAllRemoteAllocs(HANDLE h) {
        for (uintptr_t addr : sRemoteAllocs) {
            void* p = reinterpret_cast<void*>(addr);
            SIZE_T regionSize = 0;
            syscall::NtFreeVirtualMemory(h, &p, &regionSize, MEM_RELEASE);
        }
        sRemoteAllocs.clear();
    }

public:
    static void SetRobloxPid(DWORD pid) { sRobloxPid = pid; }

    // Restore ALL modified modules back to their original bytecode + capabilities
    static void RestoreAllModules() {
        std::lock_guard<std::mutex> lock(sStateMutex);
        if (sModifiedModules.empty() || !sLastProcessHandle) return;
        std::cout << "[RESTORE] Restoring " << sModifiedModules.size() << " modified modules...\n" << std::flush;
        for (auto& m : sModifiedModules) {
            if (rblx::IsValidInstance(sLastProcessHandle, m.moduleAddr)) {
                // Restore original bytecode pointer
                ProcessScanner::WriteMemory(sLastProcessHandle, m.embeddedAddr + 0x10, &m.originalBytecodePtr, sizeof(uintptr_t));
                // Restore original bytecode size
                ProcessScanner::WriteMemory(sLastProcessHandle, m.embeddedAddr + 0x20, &m.originalSize, sizeof(uint64_t));
                // Restore original capabilities
                ProcessScanner::WriteMemory(sLastProcessHandle, m.moduleAddr + offsets::Instance::InstanceCapabilities, &m.originalCapabilities, sizeof(uint64_t));
                std::cout << "[RESTORE] Module @ 0x" << std::hex << m.moduleAddr << " restored\n" << std::dec << std::flush;
            } else {
                std::cout << "[RESTORE] Module @ 0x" << std::hex << m.moduleAddr << " skipped (invalid process or memory)\n" << std::dec << std::flush;
            }
        }
        sModifiedModules.clear();
        std::cout << "[RESTORE] All modules restored successfully\n" << std::flush;
    }

    static void ResetState() {
        RestoreAllModules();
        if (sLastProcessHandle)
            FreeAllRemoteAllocs(sLastProcessHandle);
        sInjected = false;
        sCachedPLManager = 0;
        sCachedModules = 0;
        sCachedCoreGui = 0;
        sUsedModules.clear();
        s_ModuleIndex = 0;
        sLastProcessHandle = nullptr;
    }
};
