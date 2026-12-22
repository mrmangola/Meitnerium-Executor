#include <iostream>
#include <string>
#include <WinSock2.h>
#include <thread>
#include <chrono>
#include "exports.h"
#include "syscalls/syscalls.h"
#include "process/scanner.h"
#include "offsets.h"
#include "memory/instance_walker.h"
#include "execution/executor.h"
#include "memory/pattern_scanner.h"
#include <optional>
#include <memory>
#include <vector>
#include <cstring>
#include <algorithm>
#include <ostream>
#include <iomanip>

// Internal state
static std::optional<RobloxProcess> gCore;
static uintptr_t gDataModel = 0;
static std::string gLastError;
void CleanupSession(); // Forward declaration

// Forward-declare GetDataModel so the retry wrapper can call it
extern "C" uintptr_t __stdcall GetDataModel();

// Retry/backoff helper for transient DataModel lookups
static uintptr_t GetDataModelWithRetries(int attempts = 5, int initialDelayMs = 200);

// Internal helpers
std::string InternalReadString(HANDLE h, uintptr_t address) {
    if (address < 0x10000 || address > 0x7FFFFFFFFFFF) return "";
    struct {
        union { char buffer[16]; char* ptr; };
        size_t length;
        size_t capacity;
    } strData;
    if (!ProcessScanner::ReadMemory(h, address, &strData, sizeof(strData))) return "";
    if (strData.length == 0 || strData.length > 200) return "";
    if (strData.length < 16) return std::string(strData.buffer, strData.length);
    uintptr_t dataAddr = reinterpret_cast<uintptr_t>(strData.ptr);
    std::vector<char> buffer(strData.length + 1, 0);
    if (ProcessScanner::ReadMemory(h, dataAddr, buffer.data(), strData.length)) return std::string(buffer.data(), strData.length);
    return "";
}

// Validate that a candidate pointer really looks like a live DataModel
static bool ValidateDataModel(HANDLE h, uintptr_t dm) {
    if (!dm || !rblx::IsValidInstance(h, dm)) return false;
    // Heuristics (ordered): prefer concrete signals first
    // 1) Players service
    uintptr_t players = rblx::FindChildByClassName(h, dm, "Players");
    if (players) return true;

    // 2) PlaceId / JobId
    uint64_t placeId = ProcessScanner::Read<uint64_t>(h, dm + offsets::DataModel::PlaceId);
    if (placeId != 0) return true;

    std::string jobId = rblx::ReadRobloxString(h, dm + offsets::DataModel::JobId);
    if (!jobId.empty()) return true;

    // 3) Reasonable number of children
    auto children = rblx::GetChildren(h, dm);
    if (children.size() >= 3) return true;

    // 4) Finally accept canonical class/name if present
    std::string className = rblx::ReadClassName(h, dm);
    std::string instName = rblx::ReadInstanceName(h, dm);
    if (className == "DataModel" || instName == "Game" || instName == "App") return true;

    return false;
}

// Attempt to run GetDataModel multiple times with exponential backoff to
// tolerate transient DataModel invalidations (teleports/leaves).
static uintptr_t GetDataModelWithRetries(int attempts, int initialDelayMs) {
    for (int i = 0; i < attempts; ++i) {
        uintptr_t dm = GetDataModel();
        if (dm) return dm;
        int delay = initialDelayMs * (1 << std::min(i, 6));
        std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    }
    return 0;
}


extern "C" {

RBLX_API bool __stdcall Initialize() {
    return SyscallResolver::Initialize();
}

RBLX_API DWORD __stdcall FindRobloxProcess() {
    auto pids = ProcessScanner::FindRobloxProcesses();
    if (pids.empty()) return 0;
    if (pids.size() == 1) return pids[0];
    
    // Multiple Roblox processes: pick the game client (most jobs)
    DWORD bestPid = 0;
    int bestJobs = 0;
    
    for (DWORD pid : pids) {
        auto proc = ProcessScanner::Connect(pid);
        if (!proc) continue;
        
        HANDLE h = proc->handle;
        uintptr_t base = proc->baseAddress;
        uintptr_t ts = ProcessScanner::Read<uintptr_t>(h, base + offsets::Pointer::TaskScheduler);
        if (!ts) continue;
        
        uintptr_t jS = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobStart);
        uintptr_t jE = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobEnd);
        int jobs = (int)((jE > jS) ? (jE - jS) / 8 : 0);
        
        if (jobs > bestJobs) {
            bestJobs = jobs;
            bestPid = pid;
        }
    }
    
    return bestPid ? bestPid : pids[0];
}

RBLX_API bool __stdcall Connect(DWORD pid) {
    gCore = ProcessScanner::Connect(pid);
    if (gCore.has_value()) {
        ScriptExecutor::SetRobloxPid(pid);
        // Start HTTP server for Lua<->C++ communication
        if (!HttpServer::IsRunning()) {
            HttpServer::Start();
        }
        
        // Find DataModel before claiming a successful attach (with retries)
        if (!gDataModel) GetDataModelWithRetries(6, 200);
        if (!gDataModel) {
            std::cout << "[CONNECT] Failed to find DataModel after attaching\n";
            gCore.reset();
            return false;
        }

        return true;
    }
    return false;
}

RBLX_API void __stdcall Disconnect() {
    std::cout << "[API] Disconnect called — clearing session\n" << std::flush;
    gCore.reset();
    gDataModel = 0;
    ScriptExecutor::ResetState();
    HttpServer::Stop();
}

} // end extern "C" (temporary close for CleanupSession)

// Internal: Just reset DataModel state when leaving a server, keep the handle
void CleanupSession() {
    std::cout << "[API] Resetting session state (keeping handle)\n" << std::flush;
    gDataModel = 0;
    ScriptExecutor::ResetState();
}

extern "C" {

RBLX_API DWORD __stdcall GetRobloxPid() {
    return (gCore && gCore->pid) ? gCore->pid : 0;
}

RBLX_API void __stdcall RedirConsole() {
    // Attempt to sync with whatever console is available
    FreeConsole();
    if (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole()) {
        FILE* f;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
        
        std::ios::sync_with_stdio(true);
        std::cout.clear();
        std::cerr.clear();
        std::cout.setstate(std::ios::goodbit);
        
        std::cout << "[DLL] Native console redirection successful\n" << std::flush;
    }
}

RBLX_API uintptr_t __stdcall GetDataModel() {
    if (!gCore || !gCore->handle) { std::cout << "[DM] No core/handle\n"; return 0; }
    if (gDataModel) return gDataModel;

    HANDLE h = gCore->handle;
    uintptr_t base = gCore->baseAddress;
    std::cout << "[DM] Base: 0x" << std::hex << base << std::dec << "\n";

    InstanceWalker walker(h, base);
    uintptr_t dm = walker.FindDataModel();
    if (dm) {
        if (ValidateDataModel(h, dm)) {
            gDataModel = dm;
            std::cout << "[DM] Found DataModel via InstanceWalker: 0x" << std::hex << dm << std::dec << "\n";
            return gDataModel;
        } else {
            std::cout << "[DM] InstanceWalker candidate failed validation; continuing fallback\n";
        }
    }

    std::cout << "[DM] InstanceWalker failed to locate DataModel, trying legacy scan...\n";

    // Legacy fallback: FakeDataModel pointer + TaskScheduler job scan
    uintptr_t fakeDM = ProcessScanner::Read<uintptr_t>(h, base + offsets::Pointer::FakeDataModelPointer);
    if (fakeDM) {
        uintptr_t dmCandidate = ProcessScanner::Read<uintptr_t>(h, fakeDM + offsets::FakeDataModel::DataModel);
        if (dmCandidate) {
            if (ValidateDataModel(h, dmCandidate)) {
                gDataModel = dmCandidate;
                std::cout << "[DM] FOUND via legacy FakeDataModel fallback!\n";
                return gDataModel;
            } else {
                std::cout << "[DM] FakeDataModel candidate failed validation; skipping\n";
            }
        }
    }

    uintptr_t ts = ProcessScanner::Read<uintptr_t>(h, base + offsets::Pointer::TaskScheduler);
    if (ts) {
        uintptr_t jS = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobStart);
        uintptr_t jE = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobEnd);
        size_t count = (jE > jS) ? (jE - jS) / 8 : 0;
        for (size_t i = 0; i < count; i++) {
            uintptr_t job = ProcessScanner::Read<uintptr_t>(h, jS + i * 8);
            if (!job) continue;

            std::vector<uintptr_t> jobMem(0x80, 0);
            ProcessScanner::ReadMemory(h, job, jobMem.data(), jobMem.size() * 8);

            for (size_t k = 0; k < jobMem.size(); k++) {
                uintptr_t ptr = jobMem[k];
                if (ptr < 0x10000 || ptr > 0x7FFFFFFFFFFF || (ptr % 8 != 0)) continue;

                uintptr_t cd = ProcessScanner::Read<uintptr_t>(h, ptr + offsets::Instance::ClassDescriptor);
                if (cd < 0x10000 || cd > 0x7FFFFFFFFFFF || (cd % 8 != 0)) continue;

                uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(h, cd + offsets::Instance::ClassDescriptorToClassName);
                if (namePtr < 0x10000 || namePtr > 0x7FFFFFFFFFFF) continue;
                std::string className = InternalReadString(h, namePtr);
                if (className == "DataModel") {
                    if (ValidateDataModel(h, ptr)) {
                        gDataModel = ptr;
                        std::cout << "[DM] FOUND via legacy job scan!\n";
                        return gDataModel;
                    } else {
                        std::cout << "[DM] Job-scan candidate failed validation; skipping\n";
                    }
                }
            }
        }
    }

    std::cout << "[DM] Legacy fallback failed to locate DataModel\n";
    // Aggressive fallback: pattern-scan for literal "DataModel" and locate ClassDescriptor
    {
        PatternScanner ps(h, base);
        std::string searchBytes;
        const char* dmStr = "DataModel";
        for (int i = 0; dmStr[i]; i++) {
            char hex[8];
            snprintf(hex, sizeof(hex), "%02X ", (unsigned char)dmStr[i]);
            searchBytes += hex;
        }
        uintptr_t strAddr = ps.ScanAllSections(searchBytes);
        if (strAddr) {
            std::cout << "[DM] Found literal 'DataModel' at 0x" << std::hex << strAddr << std::dec << "\n";

            // Search for pointers to this string by scanning for the pointer bytes
            PatternScanner ps2(h, base);
            // Build little-endian byte pattern for strAddr
            uint64_t sval = (uint64_t)strAddr;
            char ptrPattern[64] = {0};
            for (int b = 0; b < 8; ++b) {
                unsigned char v = (sval >> (8 * b)) & 0xFF;
                char hex[8]; snprintf(hex, sizeof(hex), "%02X ", v);
                strcat_s(ptrPattern, hex);
            }

            uintptr_t foundPtr = ps2.ScanAllSections(std::string(ptrPattern));
            while (foundPtr) {
                uintptr_t pointerAddr = foundPtr;
                uintptr_t cdCandidate = pointerAddr - offsets::Instance::ClassDescriptorToClassName;
                if (cdCandidate >= 0x10000 && cdCandidate <= 0x7FFFFFFFFFFF) {
                    uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(h, cdCandidate + offsets::Instance::ClassDescriptorToClassName);
                    std::string name = InternalReadString(h, namePtr);
                    if (name == "DataModel") {
                        // Search for instances referencing this class descriptor
                        // Build pattern for cdCandidate pointer bytes
                        uint64_t cval = (uint64_t)cdCandidate;
                        char cdPattern[64] = {0};
                        for (int b = 0; b < 8; ++b) { unsigned char v = (cval >> (8*b)) & 0xFF; char hex[8]; snprintf(hex, sizeof(hex), "%02X ", v); strcat_s(cdPattern, hex); }

                        uintptr_t instancePtrLoc = ps2.ScanAllSections(std::string(cdPattern));
                        while (instancePtrLoc) {
                            // instancePtrLoc is the address where the 8-byte cdCandidate occurs; the instance address should be instancePtrLoc - offsets::Instance::ClassDescriptor
                            uintptr_t inst = instancePtrLoc - offsets::Instance::ClassDescriptor;
                                if (inst >= 0x10000 && inst <= 0x7FFFFFFFFFFF) {
                                uintptr_t checkCd = ProcessScanner::Read<uintptr_t>(h, inst + offsets::Instance::ClassDescriptor);
                                if (checkCd == cdCandidate) {
                                    std::string instName = InternalReadString(h, ProcessScanner::Read<uintptr_t>(h, inst + offsets::Instance::Name));
                                    std::cout << "[DM] Candidate DataModel instance @ 0x" << std::hex << inst << " name=" << instName << std::dec << "\n";
                                    if (ValidateDataModel(h, inst)) {
                                        gDataModel = inst;
                                        return gDataModel;
                                    } else {
                                        std::cout << "[DM] Pattern-scan instance failed validation; continuing\n";
                                    }
                                }
                            }
                            // find next occurrence after instancePtrLoc+8
                            uintptr_t nextSearchStart = instancePtrLoc + 8;
                            instancePtrLoc = ps2.ScanAllSections(std::string(cdPattern));
                            // If ScanAllSections doesn't support start offset, break to avoid infinite loop
                            break;
                        }
                    }
                }
                // find next occurrence (scan returns first match only) — break to avoid long loops
                break;
            }
        }

        // Process-wide string/pointer scan fallback for DataModel
        uintptr_t procStr = ProcessScanner::FindStringInProcess(h, "DataModel");
        if (procStr) {
            std::cout << "[DM] Found 'DataModel' string process-wide at 0x" << std::hex << procStr << std::dec << "\n";
            auto ptrs = ProcessScanner::FindPointersInProcess(h, procStr, 512);
            for (auto pointerAddr : ptrs) {
                uintptr_t cdCandidate = pointerAddr - offsets::Instance::ClassDescriptorToClassName;
                if (cdCandidate < 0x10000 || cdCandidate > 0x7FFFFFFFFFFF) continue;
                uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(h, cdCandidate + offsets::Instance::ClassDescriptorToClassName);
                if (namePtr < 0x10000 || namePtr > 0x7FFFFFFFFFFF) continue;
                std::string name = InternalReadString(h, namePtr);
                if (name != "DataModel") continue;

                std::cout << "[DM] Candidate ClassDescriptor at 0x" << std::hex << cdCandidate << std::dec << "\n";
                auto instPtrLocs = ProcessScanner::FindPointersInProcess(h, cdCandidate, 1024);
                for (auto loc : instPtrLocs) {
                    uintptr_t inst = loc - offsets::Instance::ClassDescriptor;
                    if (inst < 0x10000 || inst > 0x7FFFFFFFFFFF) continue;
                    uintptr_t checkCd = ProcessScanner::Read<uintptr_t>(h, inst + offsets::Instance::ClassDescriptor);
                    if (checkCd != cdCandidate) continue;
                    std::string instName = InternalReadString(h, ProcessScanner::Read<uintptr_t>(h, inst + offsets::Instance::Name));
                    std::cout << "[DM] Candidate DataModel instance @ 0x" << std::hex << inst << " name=" << instName << std::dec << "\n";
                    gDataModel = inst;
                    return gDataModel;
                }
            }
        }
    }
    return 0;
}

RBLX_API int __stdcall GetJobCount() {
    if (!gCore || !gCore->handle) return -1;
    HANDLE h = gCore->handle;
    uintptr_t base = gCore->baseAddress;
    uintptr_t ts = ProcessScanner::Read<uintptr_t>(h, base + offsets::Pointer::TaskScheduler);
    if (!ts) return -1;
    uintptr_t jS = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobStart);
    uintptr_t jE = ProcessScanner::Read<uintptr_t>(h, ts + offsets::TaskScheduler::JobEnd);
    return (int)((jE - jS) / 8);
}

RBLX_API int __stdcall ExecuteScript(const char* source, int sourceLen) {
    if (!gCore || !gCore->handle) {
        gLastError = "Not connected to Roblox";
        return ScriptExecutor::ERR_NOT_CONNECTED;
    }
    
    // Ensure DataModel is found and still valid
    if (gDataModel) {
        if (!ValidateDataModel(gCore->handle, gDataModel)) {
            std::cout << "[API] DataModel invalid — attempting re-find before reset\n";
            uintptr_t newDm = GetDataModelWithRetries(6, 150);
            if (newDm) {
                gDataModel = newDm;
                std::cout << "[API] Recovered DataModel @ 0x" << std::hex << gDataModel << std::dec << "\n";
            } else {
                std::cout << "[API] DataModel invalid — resetting session\n";
                CleanupSession();
            }
        }
    }

    if (!gDataModel) {
        GetDataModelWithRetries(6, 150);
        if (!gDataModel) {
            std::cout << "[API] ERROR: Could not find DataModel\n";
            gLastError = "DataModel not found";
            return ScriptExecutor::ERR_NO_DATAMODEL;
        }
    }

    std::string src(source, sourceLen > 0 ? sourceLen : strlen(source));
    std::cout << "[API] ExecuteScript: " << src.size() << " bytes\n";
    
    return ScriptExecutor::Execute(gCore->handle, gCore->baseAddress, gDataModel, src, gLastError);
}

RBLX_API int __stdcall GetLastExecError(char* buffer, int bufLen) {
    if (!buffer || bufLen <= 0) return 0;
    int copyLen = (int)std::min((size_t)bufLen - 1, gLastError.size());
    memcpy(buffer, gLastError.c_str(), copyLen);
    buffer[copyLen] = '\0';
    return copyLen;
}

RBLX_API uintptr_t __stdcall DebugFindCoreGui() {
    if (!gCore || !gCore->handle) return 0;
    if (!gDataModel) {
        std::cout << "[DEBUG] DataModel not set — attempting GetDataModel()...\n";
        uintptr_t dm = GetDataModelWithRetries(6, 150);
        if (!dm) { std::cout << "[DEBUG] GetDataModel() failed\n"; return 0; }
        gDataModel = dm;
    }
    return ScriptExecutor::DebugFindCoreGui(gCore->handle, gCore->baseAddress, gDataModel);
}

RBLX_API bool __stdcall ReadMemory(uintptr_t address, void* buffer, size_t size) {
    if (!gCore || !gCore->handle) return false;
    return ProcessScanner::ReadMemory(gCore->handle, address, buffer, size);
}

RBLX_API bool __stdcall WriteMemory(uintptr_t address, const void* buffer, size_t size) {
    if (!gCore || !gCore->handle) return false;
    return ProcessScanner::WriteMemory(gCore->handle, address, buffer, size);
}

RBLX_API bool __stdcall GetClientInfo(char* buffer, int maxSize) {
    if (!gCore || !gCore->handle || !gDataModel) return false;
    HANDLE h = gCore->handle;
    
    std::string jobId = "Active";
    std::string name = "Unknown";
    std::string userId = "1";

    // Attempt to get JobId
    std::string jid = rblx::ReadRobloxString(h, gDataModel + offsets::DataModel::JobId);
    if (!jid.empty()) jobId = jid;

    // Get Players Service
    uintptr_t players = rblx::FindChildByClassName(h, gDataModel, "Players");
    if (players) {
        // Get LocalPlayer
        uintptr_t lp = ProcessScanner::Read<uintptr_t>(h, players + offsets::Players::LocalPlayer);
        if (lp) {
            std::string lpName = rblx::ReadInstanceName(h, lp);
            if (!lpName.empty()) name = lpName;
            
            uint64_t uid = ProcessScanner::Read<uint64_t>(h, lp + offsets::Player::UserId);
            if (uid > 0) userId = std::to_string(uid);
        }
    }

    std::string placeId = "0";
    uint64_t pid = ProcessScanner::Read<uint64_t>(h, gDataModel + offsets::DataModel::PlaceId);
    if (pid > 0) placeId = std::to_string(pid);

    std::string result = name + "|" + userId + "|" + jobId + "|" + placeId;
    if (result.length() >= (size_t)maxSize) return false;

    strcpy_s(buffer, maxSize, result.c_str());
    return true;
}

}
