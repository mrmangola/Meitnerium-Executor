// Built by C-Master
#include "client_scan.h"

#include <windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace exeki_scan {
namespace {

void log_line(const std::string& text);

struct Range {
    uint64_t begin = 0;
    uint64_t end = 0;
    uint64_t size() const { return end > begin ? end - begin : 0; }
};

bool read_self(uint64_t address, void* out, size_t size) {
    if (!address || !out || !size) return false;
    SIZE_T read = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), out, size, &read) &&
           read == size;
}

template <typename T>
bool read_self_value(uint64_t address, T& out) {
    return read_self(address, &out, sizeof(T));
}

bool in_ranges(const std::vector<Range>& ranges, uint64_t address) {
    size_t low = 0;
    size_t high = ranges.size();
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (ranges[mid].end <= address) {
            low = mid + 1;
        } else if (ranges[mid].begin > address) {
            high = mid;
        } else {
            return true;
        }
    }
    return false;
}





bool find_module(const wchar_t* module_name, uint64_t& base, uint64_t& size_of_image) {
    
    
    
    
    
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snapshot != INVALID_HANDLE_VALUE) {
        
        
        std::string module_list = "client-scan: modules=";
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        uint64_t largest_base = 0;
        uint64_t largest_size = 0;
        for (BOOL ok = Module32FirstW(snapshot, &entry); ok; ok = Module32NextW(snapshot, &entry)) {
            char name[260] = {};
            WideCharToMultiByte(CP_ACP, 0, entry.szModule, -1, name, sizeof(name), nullptr, nullptr);
            char line[320] = {};
            std::snprintf(line, sizeof(line), " %s@0x%llX(0x%llX)", name,
                          static_cast<unsigned long long>(reinterpret_cast<uint64_t>(entry.modBaseAddr)),
                          static_cast<unsigned long long>(entry.modBaseSize));
            module_list += line;
            if (entry.modBaseSize > largest_size) {
                largest_size = entry.modBaseSize;
                largest_base = reinterpret_cast<uint64_t>(entry.modBaseAddr);
            }
            if (_wcsicmp(entry.szModule, module_name) == 0) {
                base = reinterpret_cast<uint64_t>(entry.modBaseAddr);
                size_of_image = entry.modBaseSize;
            }
        }
        CloseHandle(snapshot);
        log_line(module_list);
        
        
        if (!size_of_image && largest_size >= 0x100000) {
            base = largest_base;
            size_of_image = largest_size;
            log_line("client-scan: fell back to largest module");
        }
    }
    if (!base) {
        base = reinterpret_cast<uint64_t>(GetModuleHandleW(module_name));
    }
    if (base && !size_of_image) {
        uint32_t lfanew = 0;
        if (read_self_value(base + 0x3C, lfanew) && lfanew && lfanew <= 0x1000) {
            const uint64_t nt = base + lfanew;
            uint32_t signature = 0;
            uint16_t optional_magic = 0;
            uint32_t image_size = 0;
            if (read_self_value(nt, signature) && signature == 0x00004550 &&
                read_self_value(nt + 24, optional_magic) && optional_magic == 0x20B &&
                read_self_value(nt + 24 + 56, image_size) && image_size) {
                size_of_image = image_size;
            }
        }
    }
    return base != 0;
}

bool open_image(const wchar_t* module_name, uint64_t& base, uint64_t& size_of_image, std::vector<Range>& exec,
                std::vector<Range>& data) {
    if (!find_module(module_name, base, size_of_image)) return false;
    if (!size_of_image || size_of_image < 0x8000) return false;

    SYSTEM_INFO system = {};
    GetSystemInfo(&system);
    uint64_t cursor = reinterpret_cast<uint64_t>(system.lpMinimumApplicationAddress);
    const uint64_t limit = reinterpret_cast<uint64_t>(system.lpMaximumApplicationAddress);
    while (cursor < limit) {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &info, sizeof(info))) break;
        const uint64_t region_begin = std::max<uint64_t>(reinterpret_cast<uint64_t>(info.BaseAddress),
                                                         reinterpret_cast<uint64_t>(system.lpMinimumApplicationAddress));
        const uint64_t region_end = std::min<uint64_t>(reinterpret_cast<uint64_t>(info.BaseAddress) + info.RegionSize,
                                                       limit);
        if (region_end <= cursor) break;
        cursor = region_end;
        if (info.State != MEM_COMMIT) continue;
        if (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) continue;
        const DWORD protect = info.Protect & 0xFF;
        const bool in_image = region_begin < base + size_of_image && region_end > base;
        if (protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ || protect == PAGE_EXECUTE_READWRITE ||
            protect == PAGE_EXECUTE_WRITECOPY) {
            
            
            
            
            if (in_image) exec.push_back({region_begin, region_end});
        } else if (in_image &&
                   (protect == PAGE_READONLY || protect == PAGE_READWRITE || protect == PAGE_WRITECOPY)) {
            data.push_back({region_begin, region_end});
        }
    }
    auto merge = [](std::vector<Range>& ranges) {
        std::sort(ranges.begin(), ranges.end(), [](const Range& a, const Range& b) { return a.begin < b.begin; });
        std::vector<Range> merged;
        for (const Range& range : ranges) {
            if (!merged.empty() && range.begin <= merged.back().end) {
                merged.back().end = std::max(merged.back().end, range.end);
            } else {
                merged.push_back(range);
            }
        }
        ranges.swap(merged);
    };
    merge(exec);
    merge(data);
    return true;
}





const char* const kAnchors[] = {
    "bytecode version mismatch",
    "bytecode type version mismatch",
};
constexpr size_t kAnchorCount = sizeof(kAnchors) / sizeof(kAnchors[0]);

constexpr size_t kAnchorPrefixMax = 64;

void log_line(const std::string& text) {
    const char* temp = std::getenv("TEMP");
    char path[320] = {};
    if (temp && *temp) {
        std::snprintf(path, sizeof(path), "%s\\exeki-client-scan.log", temp);
    } else {
        std::snprintf(path, sizeof(path), "C:\\Windows\\Temp\\exeki-client-scan.log");
    }
    if (FILE* file = std::fopen(path, "a")) {
        std::fwrite(text.c_str(), 1, text.size(), file);
        std::fputc('\n', file);
        std::fclose(file);
    }
}

struct FunctionRef {
    uint64_t begin = 0;
    uint64_t end = 0;
};

FunctionRef function_at(uint64_t code_address) {
    FunctionRef result;
    using Lookup = PRUNTIME_FUNCTION(WINAPI*)(DWORD64, PDWORD64, PUNWIND_HISTORY_TABLE);
    static Lookup lookup = []() -> Lookup {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return nullptr;
        return reinterpret_cast<Lookup>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlLookupFunctionEntry")));
    }();
    if (!lookup) return result;
    DWORD64 image_base = 0;
    PRUNTIME_FUNCTION entry = lookup(static_cast<DWORD64>(code_address), &image_base, nullptr);
    if (!entry || !image_base) return result;
    result.begin = image_base + entry->BeginAddress;
    result.end = image_base + entry->EndAddress;
    return result;
}



int anchor_at(uint64_t address) {
    uint8_t head[kAnchorPrefixMax + 96] = {};
    size_t got = sizeof(head);
    while (got >= 32) {
        if (read_self(address, head, got)) break;
        got /= 2;
    }
    if (got < 32) return -1;
    for (size_t anchor = 0; anchor < kAnchorCount; ++anchor) {
        const size_t len = std::strlen(kAnchors[anchor]);
        for (size_t offset = 0; offset < kAnchorPrefixMax && offset + len <= got; ++offset) {
            if (std::memcmp(head + offset, kAnchors[anchor], len) == 0) return static_cast<int>(anchor);
        }
    }
    return -1;
}


bool decode_lea_rip(uint64_t instruction_address, const uint8_t* code, uint64_t& target) {
    if ((code[0] != 0x48 && code[0] != 0x4C) || code[1] != 0x8D) return false;
    if ((code[2] & 0xC7) != 0x05) return false;
    int32_t displacement = 0;
    std::memcpy(&displacement, code + 3, sizeof(displacement));
    target = instruction_address + 7 + static_cast<int64_t>(displacement);
    return true;
}

}  

std::string resolve_client_luau_load() {
    return resolve_client_luau_load_in(L"RobloxPlayerBeta.exe");
}

std::string resolve_client_luau_load_in(const wchar_t* module_name) {
    uint64_t base = 0;
    uint64_t image_size = 0;
    std::vector<Range> exec;
    std::vector<Range> data;
    if (!open_image(module_name, base, image_size, exec, data)) {
        log_line("client-scan: module not found or PE headers unreadable");
        return "client scan failed: image headers unreadable";
    }
    uint64_t exec_bytes = 0;
    for (const Range& range : exec) exec_bytes += range.size();
    char header[256] = {};
    std::snprintf(header, sizeof(header),
                  "client-scan: base=0x%llX image=0x%llX exec_regions=%zu exec_mb=%llu data_regions=%zu",
                  static_cast<unsigned long long>(base), static_cast<unsigned long long>(image_size), exec.size(),
                  static_cast<unsigned long long>(exec_bytes / (1024 * 1024)), data.size());
    log_line(header);
    if (!exec_bytes) return "client scan failed: no executable pages";
    if (!data.size()) return "client scan failed: no readable client data";

    struct Reference {
        uint64_t site = 0;
        uint64_t target = 0;
    };
    std::vector<Reference> references;
    const size_t window = 0x100000;
    std::vector<uint8_t> buffer;
    for (const Range& range : exec) {
        for (uint64_t offset = 0; offset + 7 <= range.size(); offset += window) {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(window, range.size() - offset));
            if (want < 7) break;
            buffer.resize(want);
            const uint64_t address = range.begin + offset;
            if (!read_self(address, buffer.data(), want)) {
                std::memset(buffer.data(), 0, want);
                for (size_t page = 0; page < want; page += 0x1000) {
                    const size_t page_len = std::min<size_t>(0x1000, want - page);
                    read_self(address + page, buffer.data() + page, page_len);
                }
            }
            for (size_t index = 0; index + 7 <= want; ++index) {
                const uint8_t lead = buffer[index];
                if (lead != 0x48 && lead != 0x4C) continue;
                if (buffer[index + 1] != 0x8D) continue;
                uint64_t target = 0;
                if (!decode_lea_rip(address + index, buffer.data() + index, target)) continue;
                if (!in_ranges(data, target)) continue;
                references.push_back({address + index, target});
            }
        }
    }
    log_line("client-scan: data references=" + std::to_string(references.size()));

    struct Site {
        uint64_t site = 0;
        uint64_t function_begin = 0;
        uint64_t function_end = 0;
        size_t anchor = 0;
    };
    std::vector<Site> sites;
    size_t anchor_hits[kAnchorCount] = {};
    for (const Reference& reference : references) {
        
        
        
        if (reference.site < base || reference.site >= base + image_size) continue;
        const int anchor = anchor_at(reference.target);
        if (anchor < 0) continue;
        Site site;
        site.site = reference.site;
        const FunctionRef fn = function_at(reference.site);
        site.function_begin = fn.begin;
        site.function_end = fn.end;
        site.anchor = static_cast<size_t>(anchor);
        sites.push_back(site);
        ++anchor_hits[anchor];
    }
    char anchor_line[256] = {};
    std::snprintf(anchor_line, sizeof(anchor_line), "client-scan: anchor xrefs version=%zu type_version=%zu",
                  anchor_hits[0], anchor_hits[1]);
    log_line(anchor_line);

    std::map<uint64_t, std::set<size_t>> function_hits;
    std::map<uint64_t, uint64_t> function_size;
    std::vector<Site> unresolved;
    for (const Site& site : sites) {
        if (site.function_begin) {
            function_hits[site.function_begin].insert(site.anchor);
            function_size[site.function_begin] =
                site.function_end > site.function_begin ? site.function_end - site.function_begin : 0;
        } else {
            unresolved.push_back(site);
        }
    }
    
    std::sort(unresolved.begin(), unresolved.end(), [](const Site& a, const Site& b) { return a.site < b.site; });
    for (size_t index = 0; index < unresolved.size();) {
        const uint64_t cluster_begin = unresolved[index].site;
        std::set<size_t> anchors_here;
        uint64_t cluster_end = cluster_begin;
        size_t next = index;
        while (next < unresolved.size() && unresolved[next].site - cluster_begin <= 0x1000) {
            anchors_here.insert(unresolved[next].anchor);
            cluster_end = std::max<uint64_t>(cluster_end, unresolved[next].site);
            ++next;
        }
        function_hits[cluster_begin].insert(anchors_here.begin(), anchors_here.end());
        function_size[cluster_begin] = cluster_end - cluster_begin;
        index = next;
    }

    uint64_t best = 0;
    size_t best_score = 0;
    for (const auto& entry : function_hits) {
        if (entry.second.size() > best_score || (entry.second.size() == best_score && best && entry.first < best)) {
            best_score = entry.second.size();
            best = entry.first;
        }
    }
    size_t listed = 0;
    for (const auto& entry : function_hits) {
        if (listed++ >= 8) break;
        char line[256] = {};
        std::snprintf(line, sizeof(line), "client-scan: candidate rva=0x%llX anchors=%zu size=0x%llX",
                      static_cast<unsigned long long>(entry.first - base), entry.second.size(),
                      static_cast<unsigned long long>(function_size[entry.first]));
        log_line(line);
    }

    if (!best || best_score < 2) {
        char text[256] = {};
        std::snprintf(text, sizeof(text),
                      "client scan: no luau_load candidate (anchors=%zu, refs=%zu, hits=%zu/%zu, exec=%lluMB)",
                      best_score, references.size(), anchor_hits[0], anchor_hits[1],
                      static_cast<unsigned long long>(exec_bytes / (1024 * 1024)));
        log_line(text);
        return text;
    }
    char text[224] = {};
    std::snprintf(text, sizeof(text), "client scan: luau_load candidate RVA 0x%llX (anchors=%zu size=0x%llX)",
                  static_cast<unsigned long long>(best - base), best_score,
                  static_cast<unsigned long long>(function_size[best]));
    log_line(text);
    return text;
}

}  
