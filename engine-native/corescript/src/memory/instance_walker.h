#pragma once
// ============================================================================
// Instance Walker
//
// Traverses Roblox's internal instance tree using memory reading.
// Multiple strategies to find DataModel:
//   1. TaskScheduler → Jobs → RenderJob → DataModel
//   2. FakeDataModel global pointer
//   3. VisualEngine global → DataModel chain
//   4. Brute-force .data scan
// ============================================================================

#include <Windows.h>
#include <cstdint>
#include <string>
#include <algorithm>
#include <vector>
#include <iostream>
#include <chrono>
#include <functional>
#include "process/scanner.h"
#include "offsets.h"
#include "instance_utils.h"

struct RobloxInstance {
    uintptr_t address = 0;
    std::string name;
    std::string className;
};

class InstanceWalker {
public:
    InstanceWalker(HANDLE hProcess, uintptr_t baseAddress)
        : m_process(hProcess), m_base(baseAddress) {}

    // ---- Basic instance reading ----

    std::string GetName(uintptr_t instance) {
        if (!instance) return "";
        return rblx::ReadInstanceName(m_process, instance);
    }

    std::string GetClassName(uintptr_t instance) {
        if (!instance) return "";
        return rblx::ReadClassName(m_process, instance);
    }

    // Heuristic: determine whether an instance looks like the DataModel
    bool IsLikelyDataModel(uintptr_t candidate) {
        if (!candidate) return false;
        std::string cName = GetClassName(candidate);
        if (cName == "DataModel") return true;

        auto children = GetChildren(candidate);
        if (children.size() > 4) return true;
        for (auto c : children) {
            std::string n = GetName(c);
            if (n == "Players" || n == "CoreGui" || n == "StarterGui") return true;
        }
        return false;
    }

    uintptr_t GetParent(uintptr_t instance) {
        if (!instance) return 0;
        return ProcessScanner::Read<uintptr_t>(m_process, instance + offsets::Instance::Parent);
    }

    std::vector<uintptr_t> GetChildren(uintptr_t instance) {
        if (!instance) return {};
        return rblx::GetChildren(m_process, instance);
    }

    // ---- DataModel finders ----

    // Method 1: TaskScheduler → walk jobs → find one with DataModel
    uintptr_t FindDataModelViaTaskScheduler() {
        uintptr_t tsGlobal = m_base + offsets::Pointer::TaskScheduler;
        uintptr_t ts = ProcessScanner::Read<uintptr_t>(m_process, tsGlobal);
        if (!ts || ts < 0x10000) {
            std::cout << "    [TS] TaskScheduler pointer is null/invalid" << std::endl;
            return 0;
        }
        std::cout << "    [TS] TaskScheduler at: 0x" << std::hex << ts << std::dec << std::endl;

        uintptr_t jobStart = ProcessScanner::Read<uintptr_t>(m_process, ts + offsets::TaskScheduler::JobStart);
        uintptr_t jobEnd = ProcessScanner::Read<uintptr_t>(m_process, ts + offsets::TaskScheduler::JobEnd);

        if (!jobStart || !jobEnd || jobEnd <= jobStart) {
            std::cout << "    [TS] Job list is empty/invalid" << std::endl;
            return 0;
        }

        size_t jobCount = (jobEnd - jobStart) / sizeof(uintptr_t);
        if (jobCount > 10000) jobCount = 10000;
        std::cout << "    [TS] Walking " << jobCount << " jobs..." << std::endl;

        for (size_t i = 0; i < jobCount; i++) {
            uintptr_t jobPtr = ProcessScanner::Read<uintptr_t>(m_process, jobStart + i * sizeof(uintptr_t));
            if (!jobPtr) continue;

            // Read job name to find RenderJob
            std::string jobName = ProcessScanner::ReadString(m_process, jobPtr + offsets::Jobs::JobName);
            if (!jobName.empty()) {
                std::cout << "    [TS] Job[" << i << "] name=" << jobName << std::endl;
            }

            // Only inspect candidate render jobs for DataModel pointers
            if (!jobName.empty() && jobName.find("WaitingHybridScriptsJob") == std::string::npos 
                && jobName.find("RenderJob") == std::string::npos) {
                continue;
            }

            // Try DataModel at RenderJob offset
            uintptr_t dm = ProcessScanner::Read<uintptr_t>(m_process, jobPtr + offsets::RenderJob::DataModel);
            if (dm > 0x10000 && dm < 0x7FFFFFFFFFFF) {
                std::string name = GetName(dm);
                if (name == "Game" || name == "App") {
                    std::cout << "    [TS] Found DataModel in job '" << jobName << "' (index " << i << ")" << std::endl;
                    return dm;
                }
            }
        }

        return 0;
    }

    // Method 2: FakeDataModel global pointer
    uintptr_t FindDataModelViaFakePointer() {
        uintptr_t fakePtr = ProcessScanner::Read<uintptr_t>(m_process, m_base + offsets::Pointer::FakeDataModelPointer);
        if (!fakePtr || fakePtr < 0x10000) {
            std::cout << "    [Fake] FakeDataModel pointer is null" << std::endl;
            return 0;
        }

        // FakeDataModel has a DataModel field at a specific offset
        // Try reading the name directly first
        std::string name = GetName(fakePtr);
        if (name == "Game" || name == "App") {
            std::cout << "    [Fake] FakeDataModel IS the DataModel" << std::endl;
            return fakePtr;
        }

        // Try following the FakeDataModel → DataModel chain
        uintptr_t dm = ProcessScanner::Read<uintptr_t>(m_process, fakePtr + FakeDataModel_DataModel);
        if (dm > 0x10000 && dm < 0x7FFFFFFFFFFF) {
            name = GetName(dm);
            if (name == "Game" || name == "App") {
                std::cout << "    [Fake] Found DataModel via FakeDataModel chain" << std::endl;
                return dm;
            }
        }

        return 0;
    }

    // Method 3: VisualEngine global → DataModel
    uintptr_t FindDataModelViaVisualEngine() {
        uintptr_t veGlobal = ProcessScanner::Read<uintptr_t>(m_process, m_base + offsets::Pointer::VisualEnginePointer);
        if (!veGlobal || veGlobal < 0x10000) {
            std::cout << "    [VE] VisualEngine pointer is null" << std::endl;
            return 0;
        }
        std::cout << "    [VE] VisualEngine at: 0x" << std::hex << veGlobal << std::dec << std::endl;

        uintptr_t step1 = ProcessScanner::Read<uintptr_t>(m_process, veGlobal + offsets::VisualEngine::VisualEngineToDataModel1);
        if (step1 > 0x10000 && step1 < 0x7FFFFFFFFFFF) {
            uintptr_t dm = ProcessScanner::Read<uintptr_t>(m_process, step1 + offsets::VisualEngine::VisualEngineToDataModel2);
            if (dm > 0x10000 && dm < 0x7FFFFFFFFFFF) {
                std::string name = GetName(dm);
                if (name == "Game" || name == "App") {
                    std::cout << "    [VE] Found DataModel via VisualEngine chain" << std::endl;
                    return dm;
                }
            }
        }

        return 0;
    }

    // Method 4: Brute-force scan .data section
    uintptr_t FindDataModelBruteForce() {
        IMAGE_DOS_HEADER dosHeader{};
        ProcessScanner::ReadMemory(m_process, m_base, &dosHeader, sizeof(dosHeader));
        IMAGE_NT_HEADERS64 ntHeaders{};
        ProcessScanner::ReadMemory(m_process, m_base + dosHeader.e_lfanew, &ntHeaders, sizeof(ntHeaders));

        WORD numSections = ntHeaders.FileHeader.NumberOfSections;
        uintptr_t sectionHeadersAddr = m_base + dosHeader.e_lfanew + sizeof(IMAGE_NT_HEADERS64);

        // Limit brute-force scanning duration to avoid long hangs
        static constexpr double BruteForceTimeoutSeconds = 8.0;
        auto scanStart = std::chrono::steady_clock::now();
        for (WORD si = 0; si < numSections; si++) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::duration<double>>(now - scanStart).count() > BruteForceTimeoutSeconds) {
                std::cout << "    [BF] Aborting brute-force scan (timeout)\n" << std::endl;
                return 0;
            }
            IMAGE_SECTION_HEADER section{};
            ProcessScanner::ReadMemory(m_process, sectionHeadersAddr + si * sizeof(IMAGE_SECTION_HEADER),
                &section, sizeof(section));

            if (!(section.Characteristics & IMAGE_SCN_MEM_WRITE)) continue;

            char secName[9] = {};
            memcpy(secName, section.Name, 8);

            uintptr_t sectionStart = m_base + section.VirtualAddress;
            size_t sectionSize = section.Misc.VirtualSize;
            std::cout << "    [BF] Scanning '" << secName << "' (" << (sectionSize / 1024) << " KB)..." << std::endl;

            const size_t chunkSize = 0x100000;
            for (size_t offset = 0; offset < sectionSize; offset += chunkSize) {
                auto now = std::chrono::steady_clock::now();
                if (std::chrono::duration_cast<std::chrono::seconds>(now - scanStart).count() > 3) {
                    std::cout << "    [BF] Aborting brute-force scan (timeout)\n" << std::endl;
                    return 0;
                }
                size_t currentSize = std::min(chunkSize, sectionSize - offset);
                std::vector<uint8_t> buffer(currentSize);
                if (!ProcessScanner::ReadMemory(m_process, sectionStart + offset, buffer.data(), currentSize))
                    continue;

                for (size_t i = 0; i + 8 <= currentSize; i += 8) {
                    uintptr_t ptr = *reinterpret_cast<uintptr_t*>(&buffer[i]);
                    if (ptr < 0x10000 || ptr > 0x7FFFFFFFFFFF) continue;

                    if (IsLikelyDataModel(ptr)) {
                        if (rblx::IsValidInstance(m_process, ptr)) {
                            auto children = GetChildren(ptr);
                            std::cout << "    [BF] Found DataModel! (" << children.size() << " children)" << std::endl;
                            return ptr;
                        } else {
                            std::cout << "    [BF] Candidate matched heuristics but failed IsValidInstance check; skipping\n";
                        }
                    }
                }
            }
        }
        return 0;
    }

    // Master finder: try all methods
    uintptr_t FindDataModel() {
        uintptr_t dm = 0;

        std::cout << "[*] Method 1: TaskScheduler..." << std::endl;
        dm = FindDataModelViaTaskScheduler();
        if (dm) return dm;

        std::cout << "[*] Method 2: FakeDataModel pointer..." << std::endl;
        dm = FindDataModelViaFakePointer();
        if (dm) return dm;

        std::cout << "[*] Method 3: VisualEngine chain..." << std::endl;
        dm = FindDataModelViaVisualEngine();
        if (dm) return dm;

        std::cout << "[*] Method 4: Brute-force .data scan..." << std::endl;
        dm = FindDataModelBruteForce();
        if (dm) return dm;

        return 0;
    }

    // ---- Utility functions ----

    uintptr_t FindChild(uintptr_t parent, const std::string& name) {
        for (auto child : GetChildren(parent)) {
            if (GetName(child) == name) return child;
        }
        return 0;
    }

    uintptr_t FindChildByClass(uintptr_t parent, const std::string& className) {
        for (auto child : GetChildren(parent)) {
            if (GetClassName(child) == className) return child;
        }
        return 0;
    }

    uintptr_t FindDescendant(uintptr_t root, const std::string& name, int maxDepth = 10) {
        if (maxDepth <= 0) return 0;
        for (auto child : GetChildren(root)) {
            if (GetName(child) == name) return child;
            uintptr_t found = FindDescendant(child, name, maxDepth - 1);
            if (found) return found;
        }
        return 0;
    }

    std::vector<uintptr_t> FindModuleScripts(uintptr_t root, int maxDepth = 5) {
        std::vector<uintptr_t> modules;
        FindModuleScriptsRecursive(root, modules, maxDepth);
        return modules;
    }

    std::string GetFullName(uintptr_t instance) {
        if (!instance) return "";
        std::string path = GetName(instance);
        uintptr_t parent = GetParent(instance);
        int depth = 0;
        while (parent && depth < 20) {
            std::string pName = GetName(parent);
            if (pName.empty()) break;
            path = pName + "." + path;
            parent = GetParent(parent);
            depth++;
        }
        return path;
    }

    // Scan process memory for valid instance addresses whose ClassName matches
    // the provided class name. This is expensive and bounded by maxResults/maxSeconds.
    std::vector<uintptr_t> FindInstancesByClassName(const std::string& className, size_t maxResults = 64, double maxSeconds = 20.0) {
        std::vector<uintptr_t> results;
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        uintptr_t addr = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
        uintptr_t maxAddr = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);

        MEMORY_BASIC_INFORMATION mbi;
        const size_t chunkSize = 0x200000; // 2MB
        auto start = std::chrono::steady_clock::now();

        while (addr < maxAddr && results.size() < maxResults) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::duration<double>>(now - start).count() > maxSeconds) return results;
            if (VirtualQueryEx(m_process, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == 0) { addr += 0x1000; continue; }
            if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY))) {
                uintptr_t regionBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                SIZE_T regionSize = mbi.RegionSize;
                for (uintptr_t offset = 0; offset + sizeof(uint64_t) <= regionSize && results.size() < maxResults; offset += chunkSize) {
                    auto now2 = std::chrono::steady_clock::now();
                    if (std::chrono::duration_cast<std::chrono::duration<double>>(now2 - start).count() > maxSeconds) return results;
                    size_t toRead = (size_t)std::min< uintptr_t >(chunkSize, regionSize - offset);
                    std::vector<uint8_t> buf(toRead);
                    if (!ProcessScanner::ReadMemory(m_process, regionBase + offset, buf.data(), toRead)) continue;
                    for (size_t i = 0; i + sizeof(uint64_t) <= toRead && results.size() < maxResults; i += 8) {
                        uint64_t v; memcpy(&v, buf.data() + i, sizeof(v));
                        if (v < 0x10000 || v > 0x7FFFFFFFFFFF) continue;
                        uintptr_t cand = (uintptr_t)v;
                        if (!rblx::IsValidInstance(m_process, cand)) continue;
                        std::string cn = rblx::ReadClassName(m_process, cand);
                        if (cn == className) results.push_back(cand);
                    }
                }
            }
            addr = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        }
        return results;
    }

    // Similar to FindInstancesByClassName but matches by instance Name instead.
    std::vector<uintptr_t> FindInstancesByName(const std::string& name, size_t maxResults = 64, double maxSeconds = 20.0) {
        std::vector<uintptr_t> results;
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        uintptr_t addr = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
        uintptr_t maxAddr = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);

        MEMORY_BASIC_INFORMATION mbi;
        const size_t chunkSize = 0x200000; // 2MB
        auto start = std::chrono::steady_clock::now();

        while (addr < maxAddr && results.size() < maxResults) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::duration<double>>(now - start).count() > maxSeconds) return results;
            if (VirtualQueryEx(m_process, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == 0) { addr += 0x1000; continue; }
            if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY))) {
                uintptr_t regionBase = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                SIZE_T regionSize = mbi.RegionSize;
                for (uintptr_t offset = 0; offset + sizeof(uint64_t) <= regionSize && results.size() < maxResults; offset += chunkSize) {
                    auto now2 = std::chrono::steady_clock::now();
                    if (std::chrono::duration_cast<std::chrono::duration<double>>(now2 - start).count() > maxSeconds) return results;
                    size_t toRead = (size_t)std::min< uintptr_t >(chunkSize, regionSize - offset);
                    std::vector<uint8_t> buf(toRead);
                    if (!ProcessScanner::ReadMemory(m_process, regionBase + offset, buf.data(), toRead)) continue;
                    for (size_t i = 0; i + sizeof(uint64_t) <= toRead && results.size() < maxResults; i += 8) {
                        uint64_t v; memcpy(&v, buf.data() + i, sizeof(v));
                        if (v < 0x10000 || v > 0x7FFFFFFFFFFF) continue;
                        uintptr_t cand = (uintptr_t)v;
                        if (!rblx::IsValidInstance(m_process, cand)) continue;
                        std::string in = rblx::ReadInstanceName(m_process, cand);
                        if (in == name) results.push_back(cand);
                    }
                }
            }
            addr = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        }
        return results;
    }

private:
    HANDLE m_process;
    uintptr_t m_base;

    // FakeDataModel internal offset (try different values)
    static constexpr uintptr_t FakeDataModel_DataModel = 0x1C0;

    void FindModuleScriptsRecursive(uintptr_t instance, std::vector<uintptr_t>& out, int depth) {
        if (depth <= 0) return;
        for (auto child : GetChildren(instance)) {
            if (GetClassName(child) == "ModuleScript") out.push_back(child);
            FindModuleScriptsRecursive(child, out, depth - 1);
        }
    }
};
