// Built by C-Master
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct ProcessImage {
    DWORD pid = 0;
    HANDLE process = nullptr;
    uint64_t base = 0;
    uint32_t size = 0;
    std::string exe_path;
    uint64_t rdata_begin = 0;
    uint64_t rdata_end = 0;
    std::vector<uint8_t> mem;
    struct Range { uint64_t begin; uint64_t end; bool exec; };
    std::vector<Range> ranges;
};

struct Reader {
    ProcessImage* img = nullptr;

    bool read(uint64_t addr, void* out, size_t size) const {
        if (!addr || !out || !size) return false;
        SIZE_T got = 0;
        return ReadProcessMemory(img->process, reinterpret_cast<LPCVOID>(addr), out, size, &got) &&
               got == size;
    }
    uint64_t q(uint64_t addr) const {
        uint64_t v = 0;
        if (!read(addr, &v, sizeof(v))) return 0;
        return v;
    }
    uint32_t d(uint64_t addr) const {
        uint32_t v = 0;
        if (!read(addr, &v, sizeof(v))) return 0;
        return v;
    }
    bool cstr(uint64_t addr, std::string& out, size_t max_len = 96) const {
        out.clear();
        if (!addr) return false;
        std::vector<uint8_t> buf(max_len + 1, 0);
        SIZE_T got = 0;
        if (!ReadProcessMemory(img->process, reinterpret_cast<LPCVOID>(addr), buf.data(), max_len, &got) ||
            !got) return false;
        size_t n = 0;
        while (n < got && buf[n] >= 32 && buf[n] < 127) {
            out.push_back(static_cast<char>(buf[n]));
            ++n;
        }
        return !out.empty();
    }
    
    bool std_string(uint64_t addr, std::string& out) const {
        out.clear();
        uint8_t buf[0x20] = {};
        if (!read(addr, buf, sizeof(buf))) return false;
        const uint32_t len = *reinterpret_cast<uint32_t*>(buf + 0x10);
        if (!len || len > 160) return false;
        if (len <= 15) {
            out.assign(reinterpret_cast<const char*>(buf), len);
        } else {
            const uint64_t ptr = *reinterpret_cast<uint64_t*>(buf);
            if (!cstr(ptr, out, len + 1) || out.size() != len) return false;
        }
        return true;
    }
    bool image_rva_ok(uint64_t rva, size_t len) const {
        return img->mem.size() >= len && rva + len <= img->mem.size();
    }
    uint8_t image_byte(uint64_t rva) const { return img->mem[static_cast<size_t>(rva)]; }
    uint64_t image_q(uint64_t rva) const {
        if (!image_rva_ok(rva, 8)) return 0;
        uint64_t v = 0;
        std::memcpy(&v, img->mem.data() + rva, 8);
        return v;
    }
    uint32_t image_d(uint64_t rva) const {
        if (!image_rva_ok(rva, 4)) return 0;
        uint32_t v = 0;
        std::memcpy(&v, img->mem.data() + rva, 4);
        return v;
    }
};

struct RipRef {
    uint64_t site_rva;
    uint64_t target_rva;
};

DWORD find_roblox_pid() {
    DWORD chosen = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe") == 0) {
            if (!chosen || pe.th32ProcessID > chosen) chosen = pe.th32ProcessID;
        }
    }
    CloseHandle(snap);
    return chosen;
}

static std::string wide_to_utf8(const wchar_t* w) {
    if (!w || !*w) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), static_cast<char>(0));
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

bool get_module(DWORD pid, uint64_t& base, uint32_t& size, std::string& path) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    uint64_t largest_base = 0;
    uint32_t largest_size = 0;
    wchar_t largest_path[MAX_PATH] = {};
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
        if (_wcsicmp(me.szModule, L"RobloxPlayerBeta.exe") == 0) {
            base = reinterpret_cast<uint64_t>(me.modBaseAddr);
            size = me.modBaseSize;
            path = wide_to_utf8(me.szExePath);
            found = true;
        }
        if (me.modBaseSize > largest_size) {
            largest_size = me.modBaseSize;
            largest_base = reinterpret_cast<uint64_t>(me.modBaseAddr);
            wcscpy_s(largest_path, me.szExePath);
        }
    }
    CloseHandle(snap);
    if (!found && largest_size >= 0x1000000) {
        base = largest_base;
        size = largest_size;
        path = wide_to_utf8(largest_path);
        found = true;
    }
    return found;
}

bool parse_sections(const Reader& rd, std::vector<ProcessImage::Range>& out) {
    if (!rd.image_rva_ok(0, 0x1000)) return false;
    uint32_t lfanew = 0;
    std::memcpy(&lfanew, rd.img->mem.data() + 0x3C, 4);
    if (lfanew < 0x40 || lfanew + 0x108 > rd.img->mem.size()) return false;
    const uint8_t* nt = rd.img->mem.data() + lfanew;
    uint16_t nsec = 0, opt_size = 0;
    std::memcpy(&nsec, nt + 6, 2);
    std::memcpy(&opt_size, nt + 20, 2);
    const size_t sec_off = static_cast<size_t>(lfanew) + 24 + opt_size;
    if (nsec == 0 || nsec > 64 || sec_off + nsec * 40 > rd.img->mem.size()) return false;
    for (uint16_t i = 0; i < nsec; ++i) {
        const uint8_t* s = rd.img->mem.data() + sec_off + i * 40;
        char sname[9] = {};
        std::memcpy(sname, s, 8);
        uint32_t vsize = 0, vaddr = 0, rsize = 0, roff = 0, chars = 0;
        std::memcpy(&vsize, s + 8, 4);
        std::memcpy(&vaddr, s + 12, 4);
        std::memcpy(&rsize, s + 16, 4);
        std::memcpy(&roff, s + 20, 4);
        std::memcpy(&chars, s + 36, 4);
        (void)rsize;
        (void)roff;
        uint64_t begin = vaddr;
        uint64_t end = static_cast<uint64_t>(vaddr) + std::max(vsize, 1u);
        if (end > rd.img->size) end = rd.img->size;
        if (begin < end) {
            out.push_back({rd.img->base + begin, rd.img->base + end, (chars & 0x20000000u) != 0});
            if (std::strcmp(sname, ".rdata") == 0) {
                rd.img->rdata_begin = begin;
                rd.img->rdata_end = end;
            }
        }
    }
    return !out.empty();
}

void load_image(ProcessImage& img) {
    img.mem.assign(img.size, 0);
    uint64_t cursor = img.base;
    const uint64_t limit = img.base + img.size;
    while (cursor < limit) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQueryEx(img.process, reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi))) break;
        const uint64_t rb = reinterpret_cast<uint64_t>(mbi.BaseAddress);
        const uint64_t re = std::min<uint64_t>(rb + mbi.RegionSize, limit);
        if (re <= cursor) break;
        cursor = re;
        if (mbi.State != MEM_COMMIT) continue;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) continue;
        const DWORD prot = mbi.Protect & 0xFF;
        const bool readable = prot == PAGE_READONLY || prot == PAGE_READWRITE || prot == PAGE_WRITECOPY ||
                              prot == PAGE_EXECUTE_READ || prot == PAGE_EXECUTE_READWRITE ||
                              prot == PAGE_EXECUTE_WRITECOPY;
        if (!readable) continue;
        uint64_t off = rb;
        while (off < re) {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(4 * 1024 * 1024, re - off));
            SIZE_T got = 0;
            ReadProcessMemory(img.process, reinterpret_cast<LPCVOID>(off), img.mem.data() + (off - img.base),
                              want, &got);
            off += want;
        }
    }
}



bool decode_rip_ref(const Reader& rd, const ProcessImage& img, uint64_t rva, uint64_t& trva) {
    const uint8_t b0 = rd.image_byte(rva);
    auto ok_disp = [&](uint64_t site, size_t len) -> bool {
        if (site + len > img.size) return false;
        int32_t disp = 0;
        std::memcpy(&disp, img.mem.data() + site + len - 4, 4);
        const int64_t tgt = static_cast<int64_t>(site) + static_cast<int64_t>(len) + disp;
        if (tgt < 0) return false;
        trva = static_cast<uint64_t>(tgt);
        return trva < img.size;
    };
    if ((b0 & 0xF0) == 0x40) {
        const uint8_t op = rd.image_byte(rva + 1);
        if (op == 0x0F) {
            const uint8_t op2 = rd.image_byte(rva + 2);
            if ((op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF || op2 == 0x28 || op2 == 0x29 ||
                 op2 == 0x6F || op2 == 0x7F) && (rd.image_byte(rva + 3) & 0xC7) == 0x05) {
                return ok_disp(rva, 8);
            }
            return false;
        }
        if (op == 0x8D || op == 0x8B || op == 0x89 || op == 0x8A || op == 0x88 || op == 0x03 ||
            op == 0x2B || op == 0x3B || op == 0x39 || op == 0x85 || op == 0x01 || op == 0x29) {
            if ((rd.image_byte(rva + 2) & 0xC7) == 0x05) return ok_disp(rva, 7);
        }
        return false;
    }
    if (b0 == 0x0F) {
        const uint8_t op2 = rd.image_byte(rva + 1);
        if ((op2 == 0xB6 || op2 == 0xB7 || op2 == 0xBE || op2 == 0xBF || op2 == 0x28 || op2 == 0x29 ||
             op2 == 0x6F || op2 == 0x7F) && (rd.image_byte(rva + 2) & 0xC7) == 0x05) {
            return ok_disp(rva, 7);
        }
        return false;
    }
    if (b0 == 0x8D || b0 == 0x8B || b0 == 0x89 || b0 == 0x8A || b0 == 0x88 || b0 == 0x03 ||
        b0 == 0x2B || b0 == 0x3B || b0 == 0x39 || b0 == 0x85 || b0 == 0x01 || b0 == 0x29) {
        if ((rd.image_byte(rva + 1) & 0xC7) == 0x05) return ok_disp(rva, 6);
    }
    return false;
}

void scan_rip_refs(const ProcessImage& img, const Reader& rd, const std::vector<uint64_t>& targets,
                   std::vector<RipRef>& out) {
    out.clear();
    std::set<uint64_t> target_set(targets.begin(), targets.end());
    for (const auto& range : img.ranges) {
        if (!range.exec) continue;
        const uint64_t begin = range.begin - img.base;
        const uint64_t end = range.end - img.base;
        for (uint64_t rva = begin; rva + 8 < end; ++rva) {
            uint64_t trva = 0;
            if (!decode_rip_ref(rd, img, rva, trva)) continue;
            if (target_set.count(trva)) out.push_back({rva, trva});
        }
    }
}

size_t find_string_rva(const Reader& rd, const char* text, std::vector<uint64_t>& out) {
    out.clear();
    const size_t len = std::strlen(text);
    if (!len || rd.img->mem.size() < len) return 0;
    const uint8_t* base = rd.img->mem.data();
    const size_t n = rd.img->mem.size();
    size_t pos = 0;
    while (pos + len <= n) {
        const void* p = std::memchr(base + pos, text[0], n - pos - len + 1);
        if (!p) break;
        const size_t at = static_cast<const uint8_t*>(p) - base;
        if (std::memcmp(base + at, text, len) == 0) {
            out.push_back(at);
            pos = at + 1;
        } else {
            pos = at + 1;
        }
    }
    return out.size();
}

bool looks_like_scheduler(const Reader& rd, uint64_t sched, uint32_t& job_start, uint32_t& job_end,
                          uint64_t& render_job) {
    if (!sched || sched < 0x10000) return false;
    for (uint32_t i = 0x40; i < 0x300; i += 8) {
        uint64_t start = rd.q(sched + i);
        if (start < 0x10000) continue;
        for (uint32_t j = 0x40; j < 0x300; j += 8) {
            if (j == i) continue;
            uint64_t end = rd.q(sched + j);
            if (end <= start || end - start > 0x4000) continue;
            if ((end - start) % 0x10 != 0) continue;
            const uint64_t count = (end - start) / 0x10;
            if (!count || count > 512) continue;
            size_t hits = 0;
            uint64_t rj = 0;
            for (uint64_t k = 0; k < count; ++k) {
                uint64_t job = rd.q(start + k * 0x10);
                if (job < 0x10000) continue;
                std::string name;
                if (!rd.std_string(job + 0x18, name)) continue;
                bool printable = !name.empty();
                for (char c : name) {
                    if (c < 32 || c >= 127) printable = false;
                }
                if (!printable) continue;
                ++hits;
                if (name == "RenderJob") rj = job;
            }
            if (hits >= 3 && rj) {
                job_start = i;
                job_end = j;
                render_job = rj;
                return true;
            }
        }
    }
    return false;
}

bool instance_class_name(const Reader& rd, uint64_t instance, std::string& out) {
    out.clear();
    uint64_t desc = rd.q(instance + 0x18);
    if (desc < 0x10000) return false;
    uint64_t name_ptr = rd.q(desc + 0x08);
    if (name_ptr < 0x10000) return false;
    if (!rd.cstr(name_ptr, out, 64)) return false;
    if (out.size() < 2) return false;
    for (char c : out) {
        if (c < 32 || c >= 127) return false;
    }
    return true;
}


uint32_t data_model_children_offset(const Reader& rd, uint64_t dm) {
    if (!dm || dm < 0x10000) return 0;
    for (uint32_t off = 0x20; off <= 0x180; off += 8) {
        uint64_t container = rd.q(dm + off);
        if (container < 0x10000) continue;
        uint64_t begin = rd.q(container);
        uint64_t end = rd.q(container + 8);
        if (!begin || end <= begin || end - begin > 0x6000) continue;
        const uint64_t span = end - begin;
        for (uint64_t stride : {16ULL, 8ULL}) {
            if (span % stride != 0) continue;
            const uint64_t count = span / stride;
            if (count < 2 || count > 4096) continue;
            size_t good = 0;
            bool has_workspace = false;
            for (uint64_t i = 0; i < std::min<uint64_t>(count, 48); ++i) {
                uint64_t child = rd.q(begin + i * stride);
                if (child < 0x10000) continue;
                std::string cls;
                if (!instance_class_name(rd, child, cls)) continue;
                ++good;
                if (cls == "Workspace") has_workspace = true;
            }
            if (good >= 2 && has_workspace) return off;
        }
    }
    return 0;
}

std::vector<uint64_t> scan_pattern(const ProcessImage& img, const std::vector<int>& pat) {
    std::vector<uint64_t> hits;
    if (!pat.size() || img.mem.size() < pat.size()) return hits;
    const uint8_t* b = img.mem.data();
    const size_t n = img.mem.size();
    const size_t m = pat.size();
    const int first = pat[0];
    for (size_t i = 0; i + m <= n; ++i) {
        if (b[i] != static_cast<uint8_t>(first)) continue;
        bool ok = true;
        for (size_t j = 1; j < m; ++j) {
            if (pat[j] >= 0 && b[i + j] != static_cast<uint8_t>(pat[j])) { ok = false; break; }
        }
        if (ok) hits.push_back(static_cast<uint64_t>(i));
    }
    return hits;
}

std::string rva_string(uint64_t v) {
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(v));
    return buf;
}


std::vector<uint64_t> find_global_slots(const Reader& rd, uint64_t value) {
    std::vector<uint64_t> out;
    if (!value) return out;
    const uint8_t* b = rd.img->mem.data();
    const size_t n = rd.img->mem.size();
    for (size_t i = 0; i + 8 <= n; i += 8) {
        uint64_t v = 0;
        std::memcpy(&v, b + i, 8);
        if (v == value) out.push_back(i);
    }
    return out;
}

void json_escape(std::string& out, const std::string& s) {
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
}

}  

int main(int argc, char** argv) {
    DWORD pid = 0;
    std::string out_path = "exeki-scanner-result.json";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--pid") == 0 && i + 1 < argc) {
            pid = static_cast<DWORD>(std::strtoul(argv[++i], nullptr, 10));
        } else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("usage: exeki-scanner [--pid N] [--out result.json]\n");
            std::printf("Start Roblox first, then run this. It only reads memory.\n");
            return 0;
        }
    }
    if (!pid) pid = find_roblox_pid();
    if (!pid) {
        std::fprintf(stderr, "RobloxPlayerBeta.exe is not running. Start Roblox, then run the scanner again.\n");
        return 1;
    }

    ProcessImage img;
    img.pid = pid;
    img.process = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!img.process) {
        std::fprintf(stderr, "OpenProcess(%lu) failed: %lu\n", static_cast<unsigned long>(pid), GetLastError());
        return 1;
    }
    if (!get_module(pid, img.base, img.size, img.exe_path)) {
        std::fprintf(stderr, "Could not find the Roblox module in process %lu.\n", static_cast<unsigned long>(pid));
        return 1;
    }
    if (!img.size || img.size > 0x40000000u) {
        std::fprintf(stderr, "Unexpected module size 0x%X.\n", img.size);
        return 1;
    }
    load_image(img);
    Reader rd{&img};
    parse_sections(rd, img.ranges);

    std::string version = "unknown";
    const size_t slash = img.exe_path.find_last_of("\\/");
    if (slash != std::string::npos) version = img.exe_path.substr(slash + 1);
    const size_t vpos = img.exe_path.find("version-");
    std::string client_version = "unknown";
    if (vpos != std::string::npos) {
        client_version = img.exe_path.substr(vpos);
        const size_t sep = client_version.find_first_of("\\/");
        if (sep != std::string::npos) client_version = client_version.substr(0, sep);
    }

    std::fprintf(stderr, "process=%lu base=0x%llX size=0x%X version=%s\n",
                 static_cast<unsigned long>(pid), static_cast<unsigned long long>(img.base), img.size,
                 client_version.c_str());

    
    std::vector<uint64_t> opcode_candidates;
    {
        const uint8_t* b = img.mem.data();
        const size_t n = img.mem.size();
        if (n >= 256) {
            int counts[256] = {};
            int distinct = 0;
            for (size_t i = 0; i < 256; ++i) {
                if (counts[b[i]]++ == 0) ++distinct;
            }
            for (size_t i = 0; i + 256 <= n; ++i) {
                if (i > 0) {
                    const uint8_t out_b = b[i - 1];
                    if (--counts[out_b] == 0) --distinct;
                    const uint8_t in_b = b[i + 255];
                    if (counts[in_b]++ == 0) ++distinct;
                }
                if (distinct == 256) {
                    opcode_candidates.push_back(i);
                }
            }
        }
    }

    
    const char* ts_anchors[] = {
        "Default job arbiter must always be valid",
        "Out of arbiter nodes",
    };
    std::vector<uint64_t> ts_string_rvas;
    for (const char* anchor : ts_anchors) {
        std::vector<uint64_t> found;
        find_string_rva(rd, anchor, found);
        for (uint64_t r : found) ts_string_rvas.push_back(r);
    }
    std::vector<RipRef> anchor_refs;
    scan_rip_refs(img, rd, ts_string_rvas, anchor_refs);

    uint64_t task_scheduler_rva = 0;
    uint32_t jobs_begin = 0, jobs_end = 0;
    uint64_t render_job = 0;
    
    std::set<uint64_t> tested_slots;
    for (const RipRef& aref : anchor_refs) {
        const uint64_t lo = aref.site_rva > 0x800 ? aref.site_rva - 0x800 : 0;
        const uint64_t hi = std::min<uint64_t>(img.size, aref.site_rva + 0x800);
        for (uint64_t rva = lo; rva + 7 < hi; ++rva) {
            const uint8_t b0 = rd.image_byte(rva);
            if (b0 != 0x48 && b0 != 0x4C) continue;
            const uint8_t op = rd.image_byte(rva + 1);
            if (op != 0x8D && op != 0x8B && op != 0x89) continue;
            const uint8_t modrm = rd.image_byte(rva + 2);
            if ((modrm & 0xC7) != 0x05) continue;
            int32_t disp = 0;
            std::memcpy(&disp, img.mem.data() + rva + 3, 4);
            const int64_t tgt = static_cast<int64_t>(rva) + 7 + disp;
            if (tgt < 0 || static_cast<uint64_t>(tgt) + 8 > img.size) continue;
            const uint64_t slot = static_cast<uint64_t>(tgt);
            if (tested_slots.count(slot)) continue;
            tested_slots.insert(slot);
            const uint64_t sched = rd.image_q(slot);
            uint32_t js = 0, je = 0;
            uint64_t rj = 0;
            if (looks_like_scheduler(rd, sched, js, je, rj)) {
                task_scheduler_rva = slot;
                jobs_begin = js;
                jobs_end = je;
                render_job = rj;
                break;
            }
        }
        if (task_scheduler_rva) break;
    }
    
    if (!task_scheduler_rva) {
        for (const auto& range : img.ranges) {
            if (range.exec) continue;
            const uint64_t begin = range.begin - img.base;
            const uint64_t end = range.end - img.base;
            for (uint64_t rva = (begin + 7) & ~7ULL; rva + 8 <= end; rva += 8) {
                const uint64_t p = rd.image_q(rva);
                if (p < 0x10000) continue;
                uint32_t js = 0, je = 0;
                uint64_t rj = 0;
                if (looks_like_scheduler(rd, p, js, je, rj)) {
                    task_scheduler_rva = rva;
                    jobs_begin = js;
                    jobs_end = je;
                    render_job = rj;
                    break;
                }
            }
            if (task_scheduler_rva) break;
        }
    }

    
    uint64_t fake_datamodel_rva = 0;
    uint32_t real_datamodel = 0;
    uint32_t dm_children_container = 0;
    uint64_t fake_dm = 0, real_dm = 0;
    if (render_job) {
        
        for (uint32_t rjoff = 0x20; rjoff <= 0xA0 && !real_datamodel; rjoff += 8) {
            const uint64_t p = rd.q(render_job + rjoff);
            if (p < 0x10000) continue;
            for (int delta : {-8, 0}) {
                const uint64_t cand = static_cast<uint64_t>(static_cast<int64_t>(p) + delta);
                if (cand < 0x10000) continue;
                for (uint32_t roff = 0x80; roff <= 0x600; roff += 8) {
                    const uint64_t dm = rd.q(cand + roff);
                    if (dm < 0x10000) continue;
                    const uint32_t coff = data_model_children_offset(rd, dm);
                    if (!coff) continue;
                    fake_dm = cand;
                    real_dm = dm;
                    real_datamodel = roff;
                    dm_children_container = coff;
                    auto slots = find_global_slots(rd, cand);
                    for (uint64_t s : slots) {
                        if (!fake_datamodel_rva) fake_datamodel_rva = s;
                    }
                    break;
                }
                if (real_datamodel) break;
            }
        }
    }

    
    uint64_t luau_execute_guess = 0;
    std::vector<uint64_t> luau_execute_candidates;
    {
        const std::vector<int> pat = {
            0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, -1, 0x00, 0x48,
            0x8B, 0xD9, 0x74, -1, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0xE9};
        luau_execute_candidates = scan_pattern(img, pat);
        if (luau_execute_candidates.empty()) {
            const std::vector<int> core = {
                0x80, 0x79, -1, 0x00, 0x48, 0x8B, 0xD9, 0x74, -1, 0x48,
                0x83, 0xC4, 0x20, 0x5B, 0xE9};
            for (uint64_t h : scan_pattern(img, core)) {
                const uint64_t start = (h >= 6 && img.mem[h - 6] == 0x40 && img.mem[h - 5] == 0x53 &&
                                        img.mem[h - 4] == 0x48 && img.mem[h - 3] == 0x83 &&
                                        img.mem[h - 2] == 0xEC && img.mem[h - 1] == 0x20) ? h - 6 : h;
                luau_execute_candidates.push_back(start);
            }
        }
        if (!luau_execute_candidates.empty()) luau_execute_guess = luau_execute_candidates[0];
    }

    
    std::vector<uint64_t> opcode_anchor_rvas;
    for (const char* anchor : {"bytecode version mismatch", "bytecode type version mismatch"}) {
        std::vector<uint64_t> found;
        find_string_rva(rd, anchor, found);
        for (uint64_t r : found) opcode_anchor_rvas.push_back(r);
    }
    std::vector<uint64_t> raw_opcode_candidates = opcode_candidates;
    std::vector<uint64_t> opcode_selected;
    for (uint64_t c : raw_opcode_candidates) {
        for (uint64_t a : opcode_anchor_rvas) {
            const uint64_t dist = c > a ? c - a : a - c;
            if (dist <= 0x1000) { opcode_selected.push_back(c); break; }
        }
    }
    if (!opcode_selected.empty()) {
        std::sort(opcode_selected.begin(), opcode_selected.end(), [&](uint64_t x, uint64_t y) {
            auto d = [&](uint64_t v) {
                uint64_t best = ~0ULL;
                for (uint64_t a : opcode_anchor_rvas) best = std::min(best, v > a ? v - a : a - v);
                return best;
            };
            return d(x) < d(y);
        });
        opcode_candidates = opcode_selected;
    }
    std::vector<uint64_t> opcode_xrefs;
    if (!opcode_candidates.empty()) {
        std::vector<uint64_t> targets = {opcode_candidates[0]};
        std::vector<RipRef> refs;
        scan_rip_refs(img, rd, targets, refs);
        for (const auto& ref : refs) opcode_xrefs.push_back(ref.site_rva);
    }

    
    
    struct SentinelCandidate { uint64_t rva; size_t refs; uint32_t zero_run; };
    std::vector<SentinelCandidate> sentinels;
    {
        
        
        std::vector<uint64_t> all_data_refs_targets;
        
        std::map<uint64_t, size_t> target_counts;
        for (const auto& range : img.ranges) {
            if (!range.exec) continue;
            const uint64_t begin = range.begin - img.base;
            const uint64_t end = range.end - img.base;
            for (uint64_t rva = begin; rva + 7 < end; ++rva) {
                const uint8_t b0 = rd.image_byte(rva);
                if (b0 != 0x48 && b0 != 0x4C) continue;
                const uint8_t op = rd.image_byte(rva + 1);
                if (op != 0x8D && op != 0x8B && op != 0x89) continue;
                const uint8_t modrm = rd.image_byte(rva + 2);
                if ((modrm & 0xC7) != 0x05) continue;
                int32_t disp = 0;
                std::memcpy(&disp, img.mem.data() + rva + 3, 4);
                const int64_t tgt = static_cast<int64_t>(rva) + 7 + disp;
                if (tgt < 0) continue;
                const uint64_t trva = static_cast<uint64_t>(tgt);
                if (trva + 16 > img.size) continue;
                if (!img.rdata_begin || trva < img.rdata_begin || trva >= img.rdata_end) continue;
                if (trva + 16 > img.rdata_end) continue;
                
                uint64_t w0 = rd.image_q(trva), w1 = rd.image_q(trva + 8);
                if ((w0 | w1) != 0) continue;
                if (trva & 0x7) continue;
                target_counts[trva]++;
            }
        }
        for (const auto& kv : target_counts) {
            if (kv.second < 4) continue;
            uint32_t zr = 0;
            while (zr < 64 && kv.first + zr < img.size && img.mem[kv.first + zr] == 0) ++zr;
            sentinels.push_back({kv.first, kv.second, zr});
        }
        std::sort(sentinels.begin(), sentinels.end(), [](const auto& a, const auto& b) {
            if (a.refs != b.refs) return a.refs > b.refs;
            return a.rva < b.rva;
        });
        if (sentinels.size() > 16) sentinels.resize(16);
    }

    std::string json;
    json += "{\n";
    json += "  \"client\": \"Roblox (auto-scanned)\",\n";
    json += "  \"client_version\": \"" + client_version + "\",\n";
    uint64_t nil_pick = 0, dummy_pick = 0;
    for (const auto& c : sentinels) {
        if (!nil_pick && c.zero_run == 16) nil_pick = c.rva;
        if (!dummy_pick && c.zero_run == 32 && c.rva != nil_pick) dummy_pick = c.rva;
    }
    if (!nil_pick && sentinels.size() > 0) nil_pick = sentinels[0].rva;
    if (!dummy_pick && sentinels.size() > 1) dummy_pick = sentinels[1].rva;
    auto dec = [](uint64_t v) { return std::to_string(v); };
    json += "  \"nilobject\": " + dec(nil_pick) + ",\n";
    json += "  \"dummynode\": " + dec(dummy_pick) + ",\n";
    json += "  \"get_lua_state\": 0,\n";
    json += "  \"opcode_table\": " + dec(opcode_candidates.empty() ? 0 : opcode_candidates[0]) + ",\n";
    json += "  \"whjs_vtable\": 0,\n";
    json += "  \"task_scheduler\": " + dec(task_scheduler_rva) + ",\n";
    json += "  \"luau_execute\": " + dec(luau_execute_guess) + ",\n";
    json += "  \"lua_resume\": 0,\n";
    json += "  \"luau_load\": 0,\n";
    json += "  \"lua_newthread\": 0,\n";
    json += "  \"load_context_run\": 0,\n";
    json += "  \"luaD_rawrunprotected\": 0,\n";
    json += "  \"require_bypass\": 0,\n";
    json += "  \"to_resume\": 0,\n";
    json += "  \"job_script_context\": 0,\n";
    json += "  \"jobs_begin\": " + std::to_string(jobs_begin) + ",\n";
    json += "  \"jobs_end\": " + std::to_string(jobs_end) + ",\n";
    json += "  \"fake_datamodel\": " + dec(fake_datamodel_rva) + ",\n";
    json += "  \"real_datamodel\": " + std::to_string(real_datamodel) + ",\n";
    json += "  \"dm_children_container\": " + std::to_string(dm_children_container) + ",\n";
    json += "  \"sc_lua_state\": 0,\n";
    json += "  \"allow_client_call\": 1,\n";
    json += "  \"client_loader_probe\": 1,\n";
    json += "  \"_scan\": {\n";
    json += "    \"pid\": " + std::to_string(pid) + ",\n";
    json += "    \"base\": \"" + rva_string(img.base) + "\",\n";
    json += "    \"module_size\": \"" + rva_string(img.size) + "\",\n";
    {
        std::string list;
        for (size_t i = 0; i < std::min<size_t>(opcode_candidates.size(), 16); ++i) {
            if (!list.empty()) list += ", ";
            list += "\"" + rva_string(opcode_candidates[i]) + "\"";
        }
        json += "    \"opcode_candidates\": [" + list + "],\n";
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%zu", opcode_xrefs.size());
        json += "    \"opcode_xref_count\": " + std::string(buf) + ",\n";
        std::string anchors;
        for (uint64_t a : opcode_anchor_rvas) {
            if (!anchors.empty()) anchors += ", ";
            anchors += "\"" + rva_string(a) + "\"";
        }
        json += "    \"opcode_anchor_rvas\": [" + anchors + "],\n";
        std::vector<std::pair<uint64_t, uint64_t>> perm_ranges;
        for (uint64_t c : raw_opcode_candidates) {
            if (!perm_ranges.empty() && c <= perm_ranges.back().second + 1) {
                perm_ranges.back().second = c;
            } else {
                perm_ranges.push_back({c, c});
            }
        }
        std::string rawc;
        for (const auto& pr : perm_ranges) {
            if (!rawc.empty()) rawc += ", ";
            rawc += "\"" + rva_string(pr.first);
            if (pr.second != pr.first) rawc += ".." + rva_string(pr.second);
            rawc += "\"";
        }
        json += "    \"all_permutation_candidates\": [" + rawc + "],\n";
        std::string luc;
        for (uint64_t c : luau_execute_candidates) {
            if (!luc.empty()) luc += ", ";
            luc += "\"" + rva_string(c) + "\"";
        }
        json += "    \"luau_execute_candidates\": [" + luc + "],\n";
        std::string sites;
        for (size_t i = 0; i < std::min<size_t>(opcode_xrefs.size(), 24); ++i) {
            if (!sites.empty()) sites += ", ";
            sites += "\"" + rva_string(opcode_xrefs[i]) + "\"";
        }
        json += "    \"opcode_xref_sites\": [" + sites + "],\n";
    }
    {
        std::string list;
        for (size_t i = 0; i < sentinels.size(); ++i) {
            if (i) list += ", ";
            list += "\"" + rva_string(sentinels[i].rva) + " (refs=" + std::to_string(sentinels[i].refs) + ")\"";
        }
        json += "    \"zero_sentinel_candidates\": [" + list + "],\n";
        json += "    \"render_job\": \"" + rva_string(render_job) + "\",\n";
        json += "    \"fake_datamodel_ptr\": \"" + rva_string(fake_dm) + "\",\n";
        json += "    \"real_datamodel_ptr\": \"" + rva_string(real_dm) + "\"";
        json += "\n";
    }
    json += "  }\n}\n";

    if (FILE* f = std::fopen(out_path.c_str(), "wb")) {
        std::fwrite(json.data(), 1, json.size(), f);
        std::fclose(f);
    } else {
        std::fprintf(stderr, "Could not write %s (%lu)\n", out_path.c_str(), GetLastError());
    }
    std::fputs(json.c_str(), stdout);
    std::fprintf(stderr, "wrote %s\n", out_path.c_str());
    CloseHandle(img.process);
    return 0;
}
