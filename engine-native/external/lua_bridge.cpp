// Built by C-Master
#include "lua_bridge.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_map>
#include <fstream>
#include <vector>

namespace exeki {
namespace {

constexpr uint32_t kLuaTTable = 6;
constexpr uint32_t kLuaTString = 5;
constexpr uint32_t kLuaTThread = 9;
constexpr uint32_t kLuaBreak = 5;
constexpr size_t kPageHeader = 0x40;
constexpr size_t kPageDataOffset = 0x40;
constexpr int kSizeClasses = 40;
constexpr size_t kTValueSize = 16;
constexpr size_t kLuaTableSize = 0x30;
constexpr size_t kStateSnapshot = 0x90;


#define kGcAllPages (Offsets().global_state_allgcopages)
#define kGcAllPagesCage (Offsets().global_state_allgcopages_cage)
#define kGcTaggedPagesets (Offsets().global_state_taggedpagesets)
#define kTaggedPagesetStride (Offsets().global_state_taggedpageset_stride)
#define kTaggedPagesetCount (Offsets().global_state_taggedpageset_count)
#define kTaggedPagesetAllPages (Offsets().global_state_taggedpageset_stride > 16 ? Offsets().global_state_taggedpageset_stride - 16 : 0x140)
#define kScriptContextMaxOuter (static_cast<uint32_t>(Offsets().scriptcontext_scan_outer_max))
#define kHolderMaxInner (static_cast<uint32_t>(Offsets().scriptcontext_scan_inner_max))
#define kGcPtrEncKeys (Offsets().global_state_ptrenckeynew)
#define kGcPtrEncActive (Offsets().global_state_ptrencactive)

bool PlausiblePointer(uint64_t p, uint64_t imageBase) {
    if (p < 0x10000 || p >= 0x800000000000ULL || (p & 7) != 0) return false;
    if (imageBase && p >= imageBase && p < imageBase + 0x20000000ULL) return false;
    return true;
}

uint64_t Qword(const uint8_t* buf, size_t size, uint32_t off) {
    uint64_t v = 0;
    if (off + sizeof(v) <= size) std::memcpy(&v, buf + off, sizeof(v));
    return v;
}

}  

LuaBridge::LuaBridge(RobloxProcess& process, RobloxLayout& layout)
    : process_(process), layout_(layout) {}

bool LuaBridge::Read(uintptr_t addr, void* out, size_t size) {
    return process_.Read(addr, out, size);
}

bool LuaBridge::Write(uintptr_t addr, const void* data, size_t size) {
    return process_.Write(addr, data, size);
}

uint64_t LuaBridge::ReadQword(uintptr_t addr) {
    return process_.ReadQword(addr);
}

bool LuaBridge::WriteQword(uintptr_t addr, uint64_t value) {
    return process_.WriteQword(addr, value);
}




bool LuaBridge::ValidateState(uintptr_t addr, const uint8_t* buf, size_t size) const {
    (void)addr;
    if (size < kStateSnapshot) return false;
    if (!((buf[1] == kLuaTThread && buf[3] <= kLuaBreak) || buf[0] == kLuaTThread)) return false;
    const uint64_t base = layout_.base;
    const RuntimeOffsets& ro = Offsets();
    const uint64_t userdata = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_userdata));
    const uint64_t top = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_top));
    const uint64_t global = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_global));
    const uint64_t stackLast = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_stack_last));
    const uint64_t stackBase = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_base));
    const uint64_t stack = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_stack));
    const uint64_t ci = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_ci));
    const uint64_t gt = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_gt));
    const uint64_t endCi = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_end_ci));
    const uint64_t baseCi = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_base_ci));
    if (!PlausiblePointer(userdata, base) || !PlausiblePointer(global, base) ||
        !PlausiblePointer(top, base) || !PlausiblePointer(stackLast, base) ||
        !PlausiblePointer(stackBase, base) || !PlausiblePointer(stack, base) ||
        !PlausiblePointer(ci, base) || !PlausiblePointer(endCi, base) ||
        !PlausiblePointer(baseCi, base) || !PlausiblePointer(gt, base)) {
        return false;
    }
    if (!(stack <= stackBase && stackBase <= top && top <= stackLast)) return false;
    if (!(baseCi <= ci && ci <= endCi) || ((ci - baseCi) % 0x30) != 0) return false;

    
    uint64_t shared = 0;
    if (!process_.Read(userdata + 0x18, &shared, sizeof(shared))) return false;
    if (!PlausiblePointer(shared, base)) return false;
    uint8_t sharedBuf[0x48] = {};
    if (!process_.Read(shared, sharedBuf, sizeof(sharedBuf))) return false;
    bool owned = false;
    for (uint32_t off = 0; off + sizeof(uint64_t) <= sizeof(sharedBuf); off += 8) {
        if (Qword(sharedBuf, sizeof(sharedBuf), off) == scriptContext_) {
            owned = true;
            break;
        }
    }
    if (!owned) return false;

    uint64_t gcThreshold = 0, totalBytes = 0;
    if (!process_.Read(global, &gcThreshold, sizeof(gcThreshold)) || !gcThreshold) return false;
    if (!process_.Read(global + 0x08, &totalBytes, sizeof(totalBytes)) || !totalBytes) return false;
    return true;
}

bool LuaBridge::TryChain(uint32_t outer, uint32_t inner, uintptr_t& outState) {
    uint64_t holder = 0;
    if (!process_.Read(scriptContext_ + outer, &holder, sizeof(holder))) return false;
    if (!PlausiblePointer(holder, layout_.base)) return false;
    uint64_t cand = 0;
    if (!process_.Read(holder + inner, &cand, sizeof(cand))) return false;
    if (!PlausiblePointer(cand, layout_.base)) return false;
    uint8_t buf[kStateSnapshot] = {};
    if (!process_.Read(cand, buf, sizeof(buf))) return false;
    if (!ValidateState(cand, buf, sizeof(buf))) return false;

    const RuntimeOffsets& ro = Offsets();
    const uint64_t global = Qword(buf, sizeof(buf), static_cast<uint32_t>(ro.lua_state_global));
    uint64_t mainthread = 0;
    if (process_.Read(global + ro.global_state_mainthread, &mainthread, sizeof(mainthread)) &&
        PlausiblePointer(mainthread, layout_.base)) {
        uint8_t mbuf[kStateSnapshot] = {};
        if (process_.Read(mainthread, mbuf, sizeof(mbuf)) &&
            ValidateState(mainthread, mbuf, sizeof(mbuf)) &&
            Qword(mbuf, sizeof(mbuf), static_cast<uint32_t>(ro.lua_state_global)) == global) {
            global_ = global;
            mainthread_ = mainthread;
            outState = mainthread;
            return true;
        }
    }
    global_ = global;
    mainthread_ = 0;
    outState = cand;
    return true;
}

bool LuaBridge::Locate(std::string& diag) {
    if (state_) return true;

    scriptContext_ = 0;
    if (layout_.dataModel) {
        scriptContext_ = process_.FindChildByClass(layout_.dataModel, "ScriptContext");
    }
    if (!scriptContext_) {
        diag = "ScriptContext not found under DataModel.";
        return false;
    }

    for (const auto& chain : Offsets().vm_chains) {
        uintptr_t found = 0;
        if (TryChain(chain.first, chain.second, found)) {
            state_ = found;
            return true;
        }
    }
    for (uint32_t outer = 0; outer <= kScriptContextMaxOuter; outer += 8) {
        uint64_t holder = 0;
        if (!process_.Read(scriptContext_ + outer, &holder, sizeof(holder))) continue;
        if (!PlausiblePointer(holder, layout_.base) || holder == scriptContext_) continue;
        for (uint32_t inner = 0; inner <= kHolderMaxInner; inner += 8) {
            uintptr_t found = 0;
            if (TryChain(outer, inner, found)) {
                state_ = found;
                return true;
            }
        }
    }
    diag = "No validated 0.751 lua_State found under ScriptContext.";
    return false;
}

std::map<uint64_t, LuaBridge::GcCache>& LuaBridge::ThreadGcCache() {
    thread_local std::map<uint64_t, GcCache> cache;
    return cache;
}

std::unordered_map<uint64_t, LuaBridge::ProtoExtra>& LuaBridge::ThreadProtoExtras() {
    thread_local std::unordered_map<uint64_t, ProtoExtra> extras;
    return extras;
}

void LuaBridge::BeginRequest() {
    ThreadGcCache().clear();
}

LuaBridge::GcCache* LuaBridge::GetGcCache(uintptr_t global, std::string& diag) {
    (void)diag;
    auto& gcCache = ThreadGcCache();
    auto existing = gcCache.find(global);
    if (existing != gcCache.end()) return &existing->second;
    GcCache cache;
    const RuntimeOffsets& ro = Offsets();
    std::vector<uintptr_t> heads;
    heads.push_back(global + ro.global_state_allgcopages);
    heads.push_back(global + ro.global_state_allgcopages_cage);
    for (size_t i = 0; i < ro.global_state_taggedpageset_count; ++i) {
        heads.push_back(global + ro.global_state_taggedpagesets + i * ro.global_state_taggedpageset_stride +
                        (ro.global_state_taggedpageset_stride > 16 ? ro.global_state_taggedpageset_stride - 16 : 0x140));
    }
    uint64_t pageCount = 0, busySum = 0;
    for (uintptr_t head : heads) {
        uintptr_t page = ReadQword(head);
        int guard = 0;
        while (page && guard++ < 200000) {
            uint8_t header[kPageHeader + 8] = {};
            if (!Read(page, header, kPageHeader + 8)) break;
            int pageSize = 0, blockSize = 0, freeNext = 0, busyBlocks = 0, flags = 0;
            std::memcpy(&pageSize, header + ro.gc_page_size, 4);
            std::memcpy(&blockSize, header + ro.gc_page_block_size, 4);
            std::memcpy(&freeNext, header + ro.gc_page_free_next, 4);
            std::memcpy(&busyBlocks, header + ro.gc_page_busy_blocks, 4);
            std::memcpy(&flags, header + ro.gc_page_flags, 4);
            ++pageCount;
            if (busyBlocks > 0) busySum += static_cast<uint64_t>(busyBlocks);
            const uintptr_t next = Qword(header, sizeof(header), static_cast<uint32_t>(ro.gc_page_next));
            if (pageSize <= static_cast<int>(ro.gc_page_data_offset) || pageSize > (1 << 20) ||
                blockSize < 16 || blockSize > pageSize) {
                page = next;
                continue;
            }
            uintptr_t data = page + ro.gc_page_data_offset;
            if (flags == 1) data = Qword(header, sizeof(header), static_cast<uint32_t>(ro.gc_page_typed_data));
            const int blockCount = (pageSize - static_cast<int>(ro.gc_page_data_offset)) / blockSize;
            const int startOffset = freeNext + blockSize;
            if (!data || blockCount <= 0 || startOffset < 0 || startOffset > blockCount * blockSize) {
                page = next;
                continue;
            }
            const size_t start = static_cast<size_t>(startOffset);
            const size_t span = static_cast<size_t>(blockCount) * static_cast<size_t>(blockSize) - start;
            if (span == 0 || span > (1 << 20)) {
                page = next;
                continue;
            }
            std::vector<uint8_t> blocks(span);
            if (!Read(data + start, blocks.data(), blocks.size())) {
                page = next;
                continue;
            }
            for (size_t off = 0; off + static_cast<size_t>(blockSize) <= span; off += static_cast<size_t>(blockSize)) {
                
                const int tt = blocks[off];
                if (tt == 0) continue;
                uint32_t arenaOffset = static_cast<uint32_t>(cache.arena.size());
                cache.arena.insert(cache.arena.end(), blocks.begin() + off, blocks.begin() + off + blockSize);
                cache.objects.push_back({data + start + off, tt, arenaOffset, static_cast<uint32_t>(blockSize)});
            }
            page = next;
        }
    }
    cache.pageCount = pageCount;
    cache.busySum = busySum;
    Read(global + 0x11, &cache.gcState, 1);
    Read(global + 0x12, &cache.currentWhite, 1);
    auto inserted = gcCache.emplace(global, std::move(cache));
    return &inserted.first->second;
}

bool LuaBridge::WalkGcFor(uintptr_t global,
                          const std::function<bool(uintptr_t, int, const uint8_t*, size_t)>& visitor,
                          std::string& diag) {
    GcCache* cache = GetGcCache(global, diag);
    if (!cache) return false;
    bool stopped = false;
    for (const auto& obj : cache->objects) {
        if (stopped) break;
        if (!visitor(obj.addr, obj.tt, cache->arena.data() + obj.offset, obj.size)) stopped = true;
    }
    lastPageCount_ = cache->pageCount;
    lastBusySum_ = cache->busySum;
    return true;
}

bool LuaBridge::LookupCachedString(GcCache& cache, uint64_t ptr, std::string& out) {
    
    
    auto it = cache.strings.find(ptr);
    if (it != cache.strings.end()) {
        out = it->second;
        return true;
    }
    if (!PlausiblePointer(ptr, layout_.base)) return false;
    uint32_t len = 0;
    if (!Read(ptr + 0x14, &len, 4) || len > 8192) return false;
    std::string text(len, '\0');
    if (len && !Read(ptr + 0x18, text.data(), len)) return false;
    cache.strings.emplace(ptr, text);
    out = std::move(text);
    return true;
}

bool LuaBridge::ReadProtoHeader(uintptr_t global, uint64_t proto, uint8_t* hdr) {
    std::string dummy;
    GcCache* cache = GetGcCache(global, dummy);
    if (cache) {
        if (!cache->protosBuilt) {
            for (uint32_t i = 0; i < cache->objects.size(); ++i) {
                const auto& obj = cache->objects[i];
                if (obj.tt >= 11 && obj.tt <= 14) cache->protos.emplace(obj.addr, i);
            }
            cache->protosBuilt = true;
        }
        auto it = cache->protos.find(proto);
        if (it != cache->protos.end()) {
            const auto& obj = cache->objects[it->second];
            if (obj.size >= 0xC0) {
                std::memcpy(hdr, cache->arena.data() + obj.offset, 0xC0);
                return true;
            }
        }
    }
    return Read(proto, hdr, 0xC0);
}

bool LuaBridge::WalkGc(const std::function<bool(uintptr_t, int, const uint8_t*, size_t)>& visitor,
                       std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    return WalkGcFor(global_, visitor, diag);
}

namespace {
bool BasicStateOk(const uint8_t* buf, size_t size, uint64_t imageBase, uint64_t* outGlobal) {
    if (size < kStateSnapshot) return false;
    if (!((buf[1] == kLuaTThread && buf[3] <= kLuaBreak) || buf[0] == kLuaTThread)) return false;
    const RuntimeOffsets& ro = Offsets();
    const uint64_t global = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_global));
    const uint64_t top = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_top));
    const uint64_t stackLast = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_stack_last));
    const uint64_t stackBase = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_base));
    const uint64_t stack = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_stack));
    const uint64_t ci = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_ci));
    const uint64_t endCi = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_end_ci));
    const uint64_t baseCi = Qword(buf, size, static_cast<uint32_t>(ro.lua_state_base_ci));
    if (!PlausiblePointer(global, imageBase) || !PlausiblePointer(top, imageBase) ||
        !PlausiblePointer(stackLast, imageBase) || !PlausiblePointer(stackBase, imageBase) ||
        !PlausiblePointer(stack, imageBase) || !PlausiblePointer(ci, imageBase) ||
        !PlausiblePointer(endCi, imageBase) || !PlausiblePointer(baseCi, imageBase)) return false;
    if (!(stack <= stackBase && stackBase <= top && top <= stackLast)) return false;
    if (!(baseCi <= ci && ci <= endCi) || ((ci - baseCi) % 0x30) != 0) return false;
    if (outGlobal) *outGlobal = global;
    return true;
}
}  

bool LuaBridge::ScanVmsJson(std::string& body, std::string& diag) {
    if (!scriptContext_) {
        if (layout_.dataModel) scriptContext_ = process_.FindChildByClass(layout_.dataModel, "ScriptContext");
        if (!scriptContext_) {
            diag = "ScriptContext not found";
            return false;
        }
    }
    std::map<uint64_t, uint64_t> globals;  
    std::map<uint64_t, const char*> how;
    auto consider = [&](uint64_t cand, const char* source) {
        uint8_t buf[0x90] = {};
        if (!Read(cand, buf, sizeof(buf))) return;
        uint64_t global = 0;
        if (!BasicStateOk(buf, sizeof(buf), layout_.base, &global)) return;
        if (globals.count(global)) return;
        uint64_t threshold = 0, total = 0;
        if (!Read(global, &threshold, sizeof(threshold)) || !threshold) return;
        if (!Read(global + 0x08, &total, sizeof(total)) || !total || total > 0x80000000ULL) return;
        uint64_t mainthread = 0;
        if (!Read(global + Offsets().global_state_mainthread, &mainthread, sizeof(mainthread)) || !PlausiblePointer(mainthread, layout_.base)) return;
        uint8_t mbuf[0x90] = {};
        if (!Read(mainthread, mbuf, sizeof(mbuf))) return;
        uint64_t mglobal = 0;
        if (!BasicStateOk(mbuf, sizeof(mbuf), layout_.base, &mglobal) || mglobal != global) return;
        globals[global] = mainthread;
        how[global] = source;
    };
    for (const auto& c : Offsets().vm_chains) {
        uint64_t holder = 0;
        if (!Read(scriptContext_ + c.first, &holder, sizeof(holder)) || !PlausiblePointer(holder, layout_.base)) continue;
        uint64_t cand = 0;
        if (Read(holder + c.second, &cand, sizeof(cand))) consider(cand, "chain");
    }
    std::vector<uint64_t> holders;
    for (uint32_t outer = 0; outer <= kScriptContextMaxOuter; outer += 8) {
        uint64_t holder = 0;
        if (!Read(scriptContext_ + outer, &holder, sizeof(holder)) || !PlausiblePointer(holder, layout_.base) || holder == scriptContext_) continue;
        holders.push_back(holder);
        for (uint32_t inner = 0; inner <= kHolderMaxInner; inner += 8) {
            uint64_t cand = 0;
            if (Read(holder + inner, &cand, sizeof(cand))) consider(cand, "scan");
        }
    }
    std::string json = "{\"ok\":true,\"vms\":[";
    bool firstVm = true;
    std::vector<std::pair<uint64_t, uint64_t>> order(globals.begin(), globals.end());
    for (const auto& kv : order) {
        const uint64_t global = kv.first;
        const uint64_t mainthread = kv.second;
        
        bool looksReal = false;
        {
            uint64_t head = 0;
            if (Read(global + kGcAllPages, &head, sizeof(head)) && PlausiblePointer(head, layout_.base)) {
                uint8_t ph[kPageHeader + 8] = {};
                if (Read(head, ph, sizeof(ph))) {
                    int pageSize = 0, blockSize = 0, flags = 0;
                    std::memcpy(&pageSize, ph + Offsets().gc_page_size, 4);
                    std::memcpy(&blockSize, ph + Offsets().gc_page_block_size, 4);
                    std::memcpy(&flags, ph + Offsets().gc_page_flags, 4);
                    looksReal = pageSize > static_cast<int>(Offsets().gc_page_data_offset) && pageSize <= (1 << 20) &&
                                blockSize >= 16 && blockSize <= pageSize && (flags == 0 || flags == 1);
                }
            }
        }
        if (!looksReal) continue;
        std::map<int, uint64_t> counts;
        uint64_t total = 0;
        std::string walkDiag;
        bool walked = WalkGcFor(global, [&](uintptr_t, int tt, const uint8_t*, size_t) {
            counts[tt]++;
            total++;
            return true;
        }, walkDiag);
        if (!firstVm) json += ",";
        firstVm = false;
        char buf[320];
        std::snprintf(buf, sizeof(buf),
                      "{\"global\":\"0x%llx\",\"mainthread\":\"0x%llx\",\"how\":\"%s\",\"walked\":%s,\"total\":%llu,\"types\":{",
                      static_cast<unsigned long long>(global), static_cast<unsigned long long>(mainthread),
                      how.count(global) ? how[global] : "scan", walked ? "true" : "false",
                      static_cast<unsigned long long>(total));
        json += buf;
        bool firstType = true;
        for (const auto& item : counts) {
            if (!firstType) json += ",";
            firstType = false;
            json += "\"" + std::to_string(item.first) + "\":" + std::to_string(item.second);
        }
        json += "}}";
    }
    json += "]}";
    body = json;
    return true;
}

std::vector<uint64_t> LuaBridge::ChainGlobals() {
    std::vector<uint64_t> out;
    auto add = [&](uint64_t g) {
        if (!g) return;
        uint64_t head = 0;
        if (!Read(g + kGcAllPages, &head, sizeof(head)) || !PlausiblePointer(head, layout_.base)) return;
        uint8_t ph[kPageHeader + 8] = {};
        if (!Read(head, ph, sizeof(ph))) return;
        int pageSize = 0, blockSize = 0, flags = 0;
        std::memcpy(&pageSize, ph + Offsets().gc_page_size, 4);
        std::memcpy(&blockSize, ph + Offsets().gc_page_block_size, 4);
        std::memcpy(&flags, ph + Offsets().gc_page_flags, 4);
        if (!(pageSize > static_cast<int>(Offsets().gc_page_data_offset) && pageSize <= (1 << 20) && blockSize >= 16 &&
              blockSize <= pageSize && (flags == 0 || flags == 1))) return;
        for (uint64_t existing : out) {
            if (existing == g) return;
        }
        out.push_back(g);
    };
    if (global_) add(global_);
    if (scriptContext_) {
        auto consider = [&](uint64_t cand) {
            uint8_t buf[kStateSnapshot] = {};
            if (!Read(cand, buf, sizeof(buf))) return;
            uint64_t g = 0;
            if (!BasicStateOk(buf, sizeof(buf), layout_.base, &g)) return;
            uint64_t mainthread = 0;
            if (!Read(g + Offsets().global_state_mainthread, &mainthread, sizeof(mainthread)) || !PlausiblePointer(mainthread, layout_.base)) return;
            uint8_t mbuf[kStateSnapshot] = {};
            if (!Read(mainthread, mbuf, sizeof(mbuf))) return;
            uint64_t mg = 0;
            if (!BasicStateOk(mbuf, sizeof(mbuf), layout_.base, &mg) || mg != g) return;
            add(g);
        };
        for (const auto& c : Offsets().vm_chains) {
            uint64_t holder = 0;
            if (!Read(scriptContext_ + c.first, &holder, sizeof(holder)) || !PlausiblePointer(holder, layout_.base)) continue;
            uint64_t cand = 0;
            if (Read(holder + c.second, &cand, sizeof(cand))) consider(cand);
        }
        for (uint32_t outer = 0; outer <= kScriptContextMaxOuter; outer += 8) {
            uint64_t holder = 0;
            if (!Read(scriptContext_ + outer, &holder, sizeof(holder)) || !PlausiblePointer(holder, layout_.base) || holder == scriptContext_) continue;
            for (uint32_t inner = 0; inner <= kHolderMaxInner; inner += 8) {
                uint64_t cand = 0;
                if (Read(holder + inner, &cand, sizeof(cand))) consider(cand);
            }
        }
    }
    return out;
}

bool LuaBridge::FindNamedClosures(const std::string& name, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    auto readTString = [&](uint64_t ptr) -> std::string {
        if (!PlausiblePointer(ptr, layout_.base)) return {};
        uint32_t len = 0;
        if (!Read(ptr + 0x14, &len, 4) || len > 4096) return {};
        std::string out(len, '\0');
        if (len && !Read(ptr + 0x18, out.data(), len)) return {};
        return out;
    };
    std::string json = "{\"ok\":true,\"name\":\"" + name + "\",\"found\":[";
    bool first = true;
    int vmIndex = 0;
    for (uint64_t g : ChainGlobals()) {
        ++vmIndex;
        if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t*, size_t) {
                if (tt != 7) return true;
                uint8_t hdr[8] = {};
                if (!Read(gco, hdr, sizeof(hdr))) return true;
                if (hdr[5] != 0) return true;  
                uint64_t proto = 0;
                if (!Read(gco + 0x18, &proto, sizeof(proto)) || !PlausiblePointer(proto, layout_.base)) return true;
                uint64_t dbgEnc = 0, srcEnc = 0;
                if (!Read(proto + 0x40, &dbgEnc, sizeof(dbgEnc))) return true;
                if (!Read(proto + 0x68, &srcEnc, sizeof(srcEnc))) return true;
                const uint64_t dbg = (proto + 0x40) + dbgEnc;  
                const uint64_t src = (proto + 0x68) ^ srcEnc;  
                std::string dbgName = readTString(dbg);
                if (dbgName != name) return true;
                std::string source = readTString(src);
                int linedefined = 0;
                Read(proto + 0xa0, &linedefined, 4);
                if (!first) json += ",";
                first = false;
                char buf[512];
                std::snprintf(buf, sizeof(buf),
                              "{\"closure\":\"0x%llx\",\"vm\":%d,\"proto\":\"0x%llx\",\"source\":\"%s\",\"line\":%d}",
                              static_cast<unsigned long long>(gco), vmIndex,
                              static_cast<unsigned long long>(proto), source.c_str(), linedefined);
                json += buf;
                return true;
            }, diag)) {
            return false;
        }
    }
    json += "]}";
    body = json;
    return true;
}

namespace {

inline uint64_t SipRotate(uint64_t v, int s) { return (v << s) | (v >> (64 - s)); }
inline void SipRound(uint64_t& v0, uint64_t& v1, uint64_t& v2, uint64_t& v3) {
    v0 += v1; v1 = SipRotate(v1, 13); v1 ^= v0; v0 = SipRotate(v0, 32);
    v2 += v3; v3 = SipRotate(v3, 16); v3 ^= v2;
    v2 += v1; v1 = SipRotate(v1, 17); v1 ^= v2; v2 = SipRotate(v2, 32);
    v0 += v3; v3 = SipRotate(v3, 21); v3 ^= v0;
}
uint64_t SipHash24(uint64_t k0, uint64_t k1, uint32_t input) {
    uint64_t v0 = k0 ^ 0x736f6d6570736575ULL;
    uint64_t v1 = k1 ^ 0x646f72616e646f6dULL;
    uint64_t v2 = k0 ^ 0x6c7967656e657261ULL;
    uint64_t v3 = k1 ^ 0x7465646279746573ULL;
    const uint64_t m0 = (4ULL << 56ULL) | input;
    v3 ^= m0;
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    v0 ^= m0;
    v2 ^= 0xff;
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}
}  

namespace {
uint64_t EncodeWith(uint64_t ptr, const uint64_t keys[8], bool active) {
    if (!active) return ptr;
    const uint64_t mask = 0xffffffffULL;
    uint64_t l0 = ptr & mask;
    uint64_t r0 = ptr >> 32;
    for (int i = 0; i < 4; ++i) {
        const uint64_t f = SipHash24(keys[i * 2 + 0], keys[i * 2 + 1], static_cast<uint32_t>(r0)) & mask;
        const uint64_t rnext = l0 ^ f;
        l0 = r0;
        r0 = rnext;
    }
    return (r0 << 32) | l0;
}
uint64_t DecodeEncWith(uint64_t enc, const uint64_t keys[8], bool active) {
    if (!active) return enc;
    const uint64_t mask = 0xffffffffULL;
    uint64_t l = enc & mask;
    uint64_t r = (enc >> 32) & mask;
    for (int i = 3; i >= 0; --i) {
        const uint64_t ri = l;
        const uint64_t f = SipHash24(keys[i * 2 + 0], keys[i * 2 + 1], static_cast<uint32_t>(ri)) & mask;
        const uint64_t li = r ^ f;
        l = li;
        r = ri;
    }
    return (r << 32) | l;
}
}  

bool LuaBridge::FindEncodedClosure(uint64_t enc, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    std::string json = "{\"ok\":true,\"enc\":\"0x" + [&] {
        char b[32];
        std::snprintf(b, sizeof(b), "%016llx", static_cast<unsigned long long>(enc));
        return std::string(b);
    }() + "\",\"found\":[";
    bool first = true;
    int vmIndex = 0;
    for (uint64_t g : ChainGlobals()) {
        ++vmIndex;
        uint64_t keys[8] = {};
        uint8_t active = 0;
        if (!Read(g + kGcPtrEncKeys, keys, sizeof(keys))) continue;
        Read(g + kGcPtrEncActive, &active, 1);
        if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t*, size_t) {
                if (tt != 7) return true;
                if (EncodeWith(gco, keys, active != 0) != enc) return true;
                if (!first) json += ",";
                first = false;
                char buf[256];
                std::snprintf(buf, sizeof(buf), "{\"closure\":\"0x%llx\",\"vm\":%d,\"global\":\"0x%llx\"}",
                              static_cast<unsigned long long>(gco), vmIndex, static_cast<unsigned long long>(g));
                json += buf;
                return true;
            }, diag)) {
            return false;
        }
    }
    json += "]}";
    body = json;
    return true;
}

void LuaBridge::DisableGcForRawWrite() {
    
    
    
    uint8_t one = 1;
    if (global_) Write(global_ + Offsets().global_state_gcdisabled, &one, 1);
    for (uint64_t g : ChainGlobals()) {
        if (g != global_) Write(g + Offsets().global_state_gcdisabled, &one, 1);
    }
}

bool LuaBridge::IsDeadObject(uint64_t g, const uint8_t* data) {
    std::string dummy;
    GcCache* cache = GetGcCache(g, dummy);
    if (!cache || cache->gcState != 4) return false;  
    return (data[2] & 0xB) == ((cache->currentWhite ^ 3) & 3);
}

void LuaBridge::BarrierCarrierTable(uintptr_t table) {
    if (!table) return;
    
    std::vector<uint64_t> globals;
    globals.push_back(global_);
    for (uint64_t g : ChainGlobals()) {
        if (g != global_) globals.push_back(g);
    }
    for (uint64_t g : globals) {
        std::string dummy;
        GcCache* cache = GetGcCache(g, dummy);
        if (!cache) continue;
        bool found = false;
        for (const auto& obj : cache->objects) {
            if (obj.addr == table) { found = true; break; }
        }
        if (!found) continue;
        uint8_t marked = 0, state = 0;
        if (!Read(table + 2, &marked, 1) || !Read(g + 0x11, &state, 1)) return;
        if (state == 4) return;  
        if ((marked & 0x7) == 0) return;  
        
        
        
        
        
        uint8_t gray = marked & ~7;
        uint64_t grayagain = ReadQword(g + 0x28);
        if (!Write(table + 2, &gray, 1)) return;
        if (!WriteQword(table + 0x18, grayagain)) return;
        WriteQword(g + 0x28, table);
        return;
    }
}

bool LuaBridge::SetGcDisabledJson(bool disable, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uint8_t value = disable ? 1 : 0;
    std::vector<uint64_t> globals;
    globals.push_back(global_);
    for (uint64_t g : ChainGlobals()) {
        if (g != global_) globals.push_back(g);
    }
    bool wrote = false;
    for (uint64_t g : globals) {
        const uint64_t addr = g + Offsets().global_state_gcdisabled;  
        if (!Write(addr, &value, 1)) continue;
        wrote = true;
    }
    if (!wrote) {
        diag = "cannot write gcdisabled";
        return false;
    }
    uint8_t verify = 0xFF;
    if (!Read(global_ + Offsets().global_state_gcdisabled, &verify, 1) || verify != value) {
        diag = "gcdisabled verify failed";
        return false;
    }
    body = std::string("{\"ok\":true,\"gcdisabled\":") + (disable ? "true" : "false") + "}";
    return true;
}

bool LuaBridge::SyncPtrKeyJson(std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    if (ptrKeySaved_) {
        body = "{\"ok\":true,\"already\":true}";
        return true;
    }
    
    
    
    std::vector<uint64_t> globals = ChainGlobals();
    uint64_t best = 0;
    uint64_t bestCount = ~0ULL;
    uint64_t fallback = 0;
    uint64_t fallbackCount = ~0ULL;
    for (uint64_t g : globals) {
        uint64_t count = 0;
        std::string d;
        if (!WalkGcFor(g, [&](uintptr_t, int, const uint8_t*, size_t) { ++count; return true; }, d)) continue;
        if (!count) continue;
        if (count < fallbackCount) { fallbackCount = count; fallback = g; }
        if (count >= 4000 && count < bestCount) { bestCount = count; best = g; }
    }
    if (!best) { best = fallback; bestCount = fallbackCount; }
    if (!best) {
        body = "{\"ok\":true,\"skipped\":true}";
        return true;
    }
    uint64_t keys[8] = {};
    uint8_t active = 0;
    if (!Read(best + kGcPtrEncKeys, keys, sizeof(keys)) || !Read(best + kGcPtrEncActive, &active, 1)) {
        diag = "cannot read game VM key";
        return false;
    }
    
    
    ptrKeyCount_ = 0;
    for (uint64_t g : globals) {
        if (g == best || ptrKeyCount_ >= 8) continue;
        int i = ptrKeyCount_;
        if (!Read(g + kGcPtrEncKeys, ptrKeyBackup_[i], sizeof(ptrKeyBackup_[i])) ||
            !Read(g + kGcPtrEncActive, &ptrKeyActiveBackup_[i], 1)) {
            diag = "cannot read backup key";
            return false;
        }
        ptrKeyBackupGlobals_[i] = g;
        ptrKeyCount_++;
        if (!Write(g + kGcPtrEncKeys, keys, sizeof(keys)) ||
            !Write(g + kGcPtrEncActive, &active, 1)) {
            diag = "cannot write synced key";
            return false;
        }
    }
    ptrKeySaved_ = true;
    char buf[256];
    std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"source\":\"0x%llx\",\"synced\":%d,\"objects\":%llu}",
                  static_cast<unsigned long long>(best), ptrKeyCount_,
                  static_cast<unsigned long long>(bestCount));
    body = buf;
    return true;
}

bool LuaBridge::RestorePtrKeyJson(std::string& body, std::string& diag) {
    if (!state_ || !ptrKeySaved_) {
        body = "{\"ok\":true,\"nothing\":true}";
        return true;
    }
    for (int i = 0; i < ptrKeyCount_; ++i) {
        uint64_t g = ptrKeyBackupGlobals_[i];
        if (!Write(g + kGcPtrEncKeys, ptrKeyBackup_[i], sizeof(ptrKeyBackup_[i])) ||
            !Write(g + kGcPtrEncActive, &ptrKeyActiveBackup_[i], 1)) {
            diag = "cannot restore ptr key";
            return false;
        }
    }
    ptrKeyCount_ = 0;
    ptrKeySaved_ = false;
    body = "{\"ok\":true,\"restored\":true}";
    return true;
}

bool LuaBridge::EncodePointerJson(uint64_t global, uint64_t ptr, std::string& body, std::string& diag) {
    if (!global) {
        if (!state_) {
            if (!Locate(diag)) return false;
        }
        global = global_;
    }
    uint64_t keys[8] = {};
    if (!Read(global + kGcPtrEncKeys, keys, sizeof(keys))) {
        diag = "cannot read ptr enc keys";
        return false;
    }
    uint8_t active = 0;
    if (!Read(global + kGcPtrEncActive, &active, 1)) {
        diag = "cannot read ptr enc active";
        return false;
    }
    uint64_t enc = ptr;
    if (active) {
        const uint64_t mask = 0xffffffffULL;
        uint64_t l0 = ptr & mask;
        uint64_t r0 = ptr >> 32;
        for (int i = 0; i < 4; ++i) {
            const uint64_t f = SipHash24(keys[i * 2 + 0], keys[i * 2 + 1], static_cast<uint32_t>(r0)) & mask;
            const uint64_t rnext = l0 ^ f;
            l0 = r0;
            r0 = rnext;
        }
        enc = (r0 << 32) | l0;
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"global\":\"0x%llx\",\"ptr\":\"0x%llx\",\"active\":%s,\"enc\":\"0x%016llx\"}",
                  static_cast<unsigned long long>(global), static_cast<unsigned long long>(ptr),
                  active ? "true" : "false", static_cast<unsigned long long>(enc));
    body = buf;
    return true;
}

bool LuaBridge::GcStatsJson(std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    std::map<int, uint64_t> counts;
    uint64_t total = 0, pages = 0, busy = 0;
    for (uint64_t g : ChainGlobals()) {
        if (!WalkGcFor(g, [&](uintptr_t, int tt, const uint8_t*, size_t) {
                counts[tt]++;
                total++;
                return true;
            }, diag)) {
            return false;
        }
        pages += lastPageCount_;
        busy += lastBusySum_;
    }
    std::string json = "{\"ok\":true,\"pages\":" + std::to_string(pages) +
                       ",\"busy\":" + std::to_string(busy) + ",\"total\":" + std::to_string(total) +
                       ",\"types\":{";
    bool first = true;
    for (const auto& item : counts) {
        if (!first) json += ",";
        first = false;
        json += "\"" + std::to_string(item.first) + "\":" + std::to_string(item.second);
    }
    json += "}}";
    body = json;
    return true;
}

bool LuaBridge::ProbeToken(const std::string& token, std::string& body, std::string& diag) {
    if (token.empty() || token.size() > 512) {
        diag = "invalid token";
        return false;
    }
    uintptr_t stringAddr = 0;
    if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
            if (tt != static_cast<int>(kLuaTString)) return true;
            if (size < 0x18) return true;
            uint32_t len = 0;
            std::memcpy(&len, data + 0x14, 4);
            if (len != token.size()) return true;
            if (0x18 + size_t(len) <= size) {
                if (std::memcmp(data + 0x18, token.data(), len) == 0) {
                    stringAddr = gco;
                    return false;
                }
            } else {
                std::string text(len, '\0');
                if (Read(gco + 0x18, text.data(), text.size()) && text == token) {
                    stringAddr = gco;
                    return false;
                }
            }
            return true;
        }, diag)) {
        return false;
    }
    if (!stringAddr) {
        diag = "token string not found in GC";
        return false;
    }
    uintptr_t tableAddr = 0, arrayAddr = 0;
    int arraySize = 0;
    if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
            if (tt != static_cast<int>(kLuaTTable)) return true;
            if (size < kLuaTableSize) return true;
            int sizeArray = 0;
            std::memcpy(&sizeArray, data + 0x08, 4);
            if (sizeArray <= 0) return true;
            uintptr_t array = 0;
            std::memcpy(&array, data + 0x28, 8);
            if (!PlausiblePointer(array, layout_.base)) return true;
            uint8_t slot[kTValueSize] = {};
            if (!Read(array, slot, sizeof(slot))) return true;
            int ttSlot = 0;
            std::memcpy(&ttSlot, slot + 0x0c, 4);
            const uint64_t ptr = Qword(slot, sizeof(slot), 0);
            if (ttSlot == static_cast<int>(kLuaTString) && ptr == stringAddr) {
                tableAddr = gco;
                arrayAddr = array;
                arraySize = sizeArray;
                return false;
            }
            return true;
        }, diag)) {
        return false;
    }
    if (!tableAddr) {
        diag = "marker table not found in GC";
        return false;
    }
    auto slotJson = [&](int index) -> std::string {
        uint8_t slot[kTValueSize] = {};
        if (!Read(arrayAddr + static_cast<size_t>(index) * kTValueSize, slot, sizeof(slot))) return "null";
        uint64_t value = Qword(slot, sizeof(slot), 0);
        int extra = 0, ttSlot = 0;
        std::memcpy(&extra, slot + 0x08, 4);
        std::memcpy(&ttSlot, slot + 0x0c, 4);
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "{\"value\":\"0x%llx\",\"extra\":\"0x%x\",\"tt\":%d}",
                      static_cast<unsigned long long>(value), static_cast<unsigned>(extra), ttSlot);
        return buf;
    };
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "{\"ok\":true,\"string\":\"0x%llx\",\"table\":\"0x%llx\",\"array\":\"0x%llx\",\"sizearray\":%d,\"slot0\":%s,\"slot1\":%s,\"slot2\":%s}",
                  static_cast<unsigned long long>(stringAddr), static_cast<unsigned long long>(tableAddr),
                  static_cast<unsigned long long>(arrayAddr), arraySize, slotJson(0).c_str(),
                  slotJson(1).c_str(), slotJson(2).c_str());
    body = buf;
    return true;
}

bool LuaBridge::DecodeHostPointer(uint64_t enc, uint64_t& ptr, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uint64_t keys[8] = {};
    uint8_t active = 0;
    if (!Read(global_ + kGcPtrEncKeys, keys, sizeof(keys)) || !Read(global_ + kGcPtrEncActive, &active, 1)) {
        diag = "cannot read ptr key for decode";
        return false;
    }
    if (!active) {
        ptr = enc;
        return true;
    }
    const uint64_t mask = 0xffffffffULL;
    uint64_t l = enc & mask;        
    uint64_t r = (enc >> 32) & mask; 
    for (int i = 3; i >= 0; --i) {
        const uint64_t ri = l;
        const uint64_t f = SipHash24(keys[i * 2 + 0], keys[i * 2 + 1], static_cast<uint32_t>(ri)) & mask;
        const uint64_t li = r ^ f;
        l = li;
        r = ri;
    }
    ptr = (r << 32) | l;
    return true;
}


bool LuaBridge::FilterFuncsText(const std::string& name, const std::string& constSpec, const std::string& upSpec,
                                const std::string& token, uint64_t capacity, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    struct Spec { char kind; std::string text; double num; bool isnan; std::string bytes; uint64_t tsPtr = 0; };
    auto parseSpec = [](const std::string& spec) {
        std::vector<Spec> out;
        size_t pos = 0;
        while (pos < spec.size()) {
            size_t bar = spec.find('|', pos);
            std::string part = spec.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
            if (part.size() >= 2 && part[1] == ':') {
                Spec sp{};
                sp.kind = part[0];
                sp.text = part.substr(2);
                if (sp.kind == 'n') {
                    sp.isnan = (sp.text == "nan" || sp.text == "NaN");
                    sp.num = sp.isnan ? 0.0 : std::strtod(sp.text.c_str(), nullptr);
                } else if (sp.kind == 's') {
                    auto hv = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return 0;
                    };
                    for (size_t i = 0; i + 1 < sp.text.size(); i += 2) {
                        sp.bytes.push_back(static_cast<char>((hv(sp.text[i]) << 4) | hv(sp.text[i + 1])));
                    }
                }
                out.push_back(sp);
            }
            if (bar == std::string::npos) break;
            pos = bar + 1;
        }
        return out;
    };
    auto hexDecode = [](const std::string& hex) {
        std::string out;
        for (size_t i = 0; i + 1 < hex.size(); i += 2) {
            auto val = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return 0;
            };
            out.push_back(static_cast<char>((val(hex[i]) << 4) | val(hex[i + 1])));
        }
        return out;
    };
    auto tvalueMatches = [&](const uint8_t* tv, const Spec& sp, GcCache& cache) -> bool {
        int tt = 0;
        std::memcpy(&tt, tv + 0x0c, 4);
        if (sp.kind == 'n') {
            if (tt != 3) return false;
            double d = 0;
            std::memcpy(&d, tv, 8);
            if (sp.isnan) return d != d;
            if (d != d) return false;
            if (d == 0.0 && sp.num == 0.0) return std::signbit(d) == std::signbit(sp.num);
            return d == sp.num;
        }
        if (sp.kind == 's') {
            if (tt != 5) return false;
            uint64_t ptr = 0;
            std::memcpy(&ptr, tv, 8);
            if (sp.bytes.size() > 8192) return false;
            if (sp.tsPtr != 0) return ptr == sp.tsPtr;
            if (!PlausiblePointer(ptr, layout_.base)) return false;
            std::string text;
            if (!LookupCachedString(cache, ptr, text)) return false;
            if (text.size() != sp.bytes.size()) return false;
            if (text.empty()) return true;
            return std::memcmp(text.data(), sp.bytes.data(), text.size()) == 0;
        }
        if (sp.kind == 'b') {
            if (tt != 1) return false;
            int b = 0;
            std::memcpy(&b, tv, 4);
            return (sp.text == "1") == (b != 0);
        }
        return false;
    };
    auto consts = parseSpec(constSpec);
    auto ups = parseSpec(upSpec);
    uintptr_t carrierArray = 0;
    uintptr_t filterCarrierTable = 0;
    if (!token.empty()) {
        uintptr_t tokString = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
                uint32_t len = 0;
                std::memcpy(&len, data + 0x14, 4);
                if (len != token.size()) return true;
                if (0x18 + size_t(len) <= size) {
                    if (std::memcmp(data + 0x18, token.data(), len) == 0) { tokString = gco; return false; }
                } else {
                    std::string text(len, char(0));
                    if (Read(gco + 0x18, text.data(), text.size()) && text == token) { tokString = gco; return false; }
                }
                return true;
            }, diag)) return false;
        if (!tokString) { diag = "filter carrier token not found"; return false; }
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
                int sizeArray = 0;
                std::memcpy(&sizeArray, data + 0x08, 4);
                if (sizeArray < static_cast<int>(capacity)) return true;
                uintptr_t array = 0;
                std::memcpy(&array, data + 0x28, 8);
                if (!PlausiblePointer(array, layout_.base)) return true;
                uint8_t slot[kTValueSize] = {};
                if (!Read(array, slot, sizeof(slot))) return true;
                int ttSlot = 0;
                std::memcpy(&ttSlot, slot + 0x0c, 4);
                if (ttSlot == static_cast<int>(kLuaTString) && Qword(slot, sizeof(slot), 0) == tokString) {
                    filterCarrierTable = gco;
                    carrierArray = array; return false;
                }
                return true;
            }, diag)) return false;
        if (!carrierArray) { diag = "filter carrier table not found"; return false; }
        DisableGcForRawWrite();
    }
    std::vector<uint8_t> slotsBuf;
    std::string out;
    std::vector<uint64_t> globals = ChainGlobals();
    for (uint64_t g : globals) {
        uint64_t gKeys[8] = {};
        uint8_t gActive = 0;
        Read(g + kGcPtrEncKeys, gKeys, sizeof(gKeys));
        Read(g + kGcPtrEncActive, &gActive, 1);
        GcCache* cache = GetGcCache(g, diag);
        if (!cache) return false;
        if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != 7) return true;
                if (IsDeadObject(g, data)) return true;
                uint8_t hdrBuf[8] = {};
                const uint8_t* hdr = data;
                if (size < 8) {
                    if (!Read(gco, hdrBuf, sizeof(hdrBuf))) return true;
                    hdr = hdrBuf;
                }
                if (hdr[5] != 0) return true;
                uint64_t proto = 0;
                if (size >= 0x20) {
                    std::memcpy(&proto, data + 0x18, sizeof(proto));
                } else if (!Read(gco + 0x18, &proto, sizeof(proto))) {
                    return true;
                }
                if (!PlausiblePointer(proto, layout_.base)) return true;
                uint8_t ph[0xC0] = {};
                bool havePh = false;
                auto ensurePh = [&]() -> bool {
                    if (!havePh) {
                        if (!ReadProtoHeader(g, proto, ph)) return false;
                        havePh = true;
                    }
                    return true;
                };
                if (!name.empty()) {
                    if (!ensurePh()) return true;
                    uint64_t dbgEnc = 0;
                    std::memcpy(&dbgEnc, ph + 0x40, sizeof(dbgEnc));
                    uint64_t dbg = (proto + 0x40) + dbgEnc;
                    std::string nm;
                    if (!LookupCachedString(*cache, dbg, nm) || nm != name) return true;
                }
                if (!consts.empty()) {
                    if (!ensurePh()) return true;
                    uint64_t kAddr = 0;
                    int sizek = 0;
                    std::memcpy(&kAddr, ph + 0x48, sizeof(kAddr));
                    std::memcpy(&sizek, ph + 0xA4, 4);
                    if (sizek < static_cast<int>(consts.size()) || sizek > 100000 || !PlausiblePointer(kAddr, layout_.base)) return true;
                    const uint8_t* kbuf = nullptr;
                    auto& protoExtras = ThreadProtoExtras();
                    auto pit = protoExtras.find(proto);
                    if (pit != protoExtras.end() && pit->second.sizek == sizek && pit->second.kAddr == kAddr &&
                        std::memcmp(pit->second.header, ph, 0xC0) == 0) {
                        kbuf = pit->second.constants.data();
                    } else {
                        ProtoExtra pe;
                        pe.constants.resize(static_cast<size_t>(sizek) * 16);
                        if (!Read(kAddr, pe.constants.data(), pe.constants.size())) return true;
                        std::memcpy(pe.header, ph, 0xC0);
                        pe.sizek = sizek;
                        pe.kAddr = kAddr;
                        protoExtras[proto] = std::move(pe);
                        kbuf = protoExtras[proto].constants.data();
                    }
                    for (const auto& sp : consts) {
                        bool found = false;
                        for (int i = 0; i < sizek; ++i) {
                            if (tvalueMatches(kbuf + static_cast<size_t>(i) * 16, sp, *cache)) { found = true; break; }
                        }
                        if (!found) return true;
                    }
                }
                if (!ups.empty()) {
                    uint8_t nup = hdr[6];
                    if (nup > 64) return true;
                    uint8_t ubuf[64 * 16] = {};
                    const uint8_t* upData = nullptr;
                    if (nup) {
                        if (size >= 0x20 + static_cast<size_t>(nup) * 16) {
                            upData = data + 0x20;
                        } else {
                            if (!Read(gco + 0x20, ubuf, static_cast<size_t>(nup) * 16)) return true;
                            upData = ubuf;
                        }
                    }
                    std::vector<uint8_t> resolved(static_cast<size_t>(nup) * 16);
                    for (int i = 0; i < nup; ++i) {
                        const uint8_t* tv = upData + static_cast<size_t>(i) * 16;
                        int utt = 0;
                        std::memcpy(&utt, tv + 0x0c, 4);
                        if (utt == 15) {
                            uint64_t upv = 0;
                            std::memcpy(&upv, tv, 8);
                            uint64_t vptr = 0;
                            if (PlausiblePointer(upv, layout_.base) && Read(upv + 0x8, &vptr, 8) && PlausiblePointer(vptr, layout_.base)) {
                                uint8_t val[16] = {};
                                if (Read(vptr, val, 16)) {
                                    std::memcpy(&resolved[static_cast<size_t>(i) * 16], val, 16);
                                }
                            }
                        } else {
                            std::memcpy(&resolved[static_cast<size_t>(i) * 16], tv, 16);
                        }
                    }
                    for (const auto& sp : ups) {
                        bool found = false;
                        for (int i = 0; i < nup; ++i) {
                            if (tvalueMatches(&resolved[static_cast<size_t>(i) * 16], sp, *cache)) { found = true; break; }
                        }
                        if (!found) return true;
                    }
                }
                uint64_t enc = EncodeWith(static_cast<uint64_t>(gco), gKeys, gActive != 0);
                if (carrierArray && capacity > 0 && slotsBuf.size() / 16 < capacity) {
                    uint8_t slot[16] = {};
                    uint64_t val = static_cast<uint64_t>(gco);
                    std::memcpy(slot, &val, 8);
                    int st = 7;
                    std::memcpy(slot + 0x0c, &st, 4);
                    slotsBuf.insert(slotsBuf.end(), slot, slot + 16);
                }
                char buf[128];
                std::snprintf(buf, sizeof(buf), "%016llx %llx\n",
                              static_cast<unsigned long long>(enc),
                              static_cast<unsigned long long>(gco));
                out += buf;
                return true;
            }, diag)) {
            return false;
        }
    }
    if (carrierArray && !slotsBuf.empty()) {
        if (!Write(carrierArray, slotsBuf.data(), slotsBuf.size())) {
            diag = "filter carrier write failed";
            return false;
        }
        BarrierCarrierTable(filterCarrierTable);
    }
    body = out;
    return true;
}

bool LuaBridge::FunctionHashJson(uint64_t targetEnc, uint64_t rawPtr, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uint64_t ptr = rawPtr;
    if (!ptr) {
        if (!DecodeHostPointer(targetEnc, ptr, diag)) return false;
    }
    uint8_t hdr[8] = {};
    if (!Read(ptr, hdr, sizeof(hdr)) || hdr[0] != 7) { diag = "funchash: not a closure"; return false; }
    uint64_t proto = 0;
    if (!Read(ptr + 0x18, &proto, sizeof(proto)) || !PlausiblePointer(proto, layout_.base)) {
        diag = "funchash: bad proto"; return false;
    }
    uint8_t ph[0xC0] = {};
    if (!Read(proto, ph, sizeof(ph))) { diag = "funchash: proto read failed"; return false; }
    int sizecode = 0, sizek = 0, sizep = 0;
    std::memcpy(&sizecode, ph + 0xB0, 4);
    std::memcpy(&sizek, ph + 0xA4, 4);
    uint64_t codePtr = 0, kPtr = 0;
    std::memcpy(&codePtr, ph + 0x50, 8);
    std::memcpy(&kPtr, ph + 0x48, 8);
    if (sizecode < 0 || sizecode > 2000000 || sizek < 0 || sizek > 200000) { diag = "funchash: bad sizes"; return false; }
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const void* d, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(d);
        for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    };
    uint8_t fixed[4] = {ph[3], ph[5], ph[7], 0};
    mix(fixed, 4);
    if (sizecode > 0 && PlausiblePointer(codePtr, layout_.base)) {
        std::vector<uint8_t> code(static_cast<size_t>(sizecode) * 4);
        if (!Read(codePtr, code.data(), code.size())) { diag = "funchash: code read failed"; return false; }
        mix(code.data(), code.size());
    }
    if (sizek > 0 && PlausiblePointer(kPtr, layout_.base)) {
        std::vector<uint8_t> ks(static_cast<size_t>(sizek) * 16);
        if (!Read(kPtr, ks.data(), ks.size())) { diag = "funchash: const read failed"; return false; }
        for (int i = 0; i < sizek; ++i) {
            const uint8_t* tv = ks.data() + static_cast<size_t>(i) * 16;
            int tt = 0;
            std::memcpy(&tt, tv + 0x0c, 4);
            mix(&tt, 4);
            if (tt == 3) {
                mix(tv, 8);
            } else if (tt == 5) {
                uint64_t sp = 0;
                std::memcpy(&sp, tv, 8);
                if (PlausiblePointer(sp, layout_.base)) {
                    uint32_t len = 0;
                    if (Read(sp + 0x14, &len, 4) && len <= 4096) {
                        mix(&len, 4);
                        if (len) {
                            std::string text(len, char(0));
                            if (Read(sp + 0x18, text.data(), len)) mix(text.data(), len);
                        }
                    }
                }
            } else if (tt == 1) {
                mix(tv, 4);
            }
        }
    }
    char out[64];
    std::snprintf(out, sizeof(out), "{\"ok\":true,\"hash\":\"fnh_%016llx\"}", static_cast<unsigned long long>(h));
    body = out;
    return true;
}

bool LuaBridge::FindClosureJson(uint64_t childPtr, const std::string& token, uint64_t capacity,
                                 std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    if (!token.empty()) {
        uintptr_t tokString = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
                uint32_t len = 0;
                std::memcpy(&len, data + 0x14, 4);
                if (len != token.size()) return true;
                if (0x18 + size_t(len) <= size) {
                    if (std::memcmp(data + 0x18, token.data(), len) == 0) { tokString = gco; return false; }
                } else {
                    std::string text(len, char(0));
                    if (Read(gco + 0x18, text.data(), text.size()) && text == token) { tokString = gco; return false; }
                }
                return true;
            }, diag)) return false;
        if (!tokString) { diag = "findclosure token not found"; return false; }
        uintptr_t carrierArray = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
                int sizeArray = 0;
                std::memcpy(&sizeArray, data + 0x08, 4);
                if (sizeArray < 1) return true;
                uintptr_t array = 0;
                std::memcpy(&array, data + 0x28, 8);
                if (!PlausiblePointer(array, layout_.base)) return true;
                uint8_t slot[16] = {};
                if (!Read(array, slot, sizeof(slot))) return true;
                int ttSlot = 0;
                std::memcpy(&ttSlot, slot + 0x0c, 4);
                if (ttSlot == static_cast<int>(kLuaTString) && Qword(slot, sizeof(slot), 0) == tokString) {
                    carrierArray = array; return false;
                }
                return true;
            }, diag)) return false;
        if (!carrierArray) { diag = "findclosure carrier not found"; return false; }
        uintptr_t fcCarrierTable = 0;
        {
            uintptr_t array = 0;
            for (uint64_t g : ChainGlobals()) {
                std::string d2;
                GcCache* c = GetGcCache(g, d2);
                if (!c) continue;
                for (const auto& o : c->objects) {
                    if (o.tt != static_cast<int>(kLuaTTable) || o.size < kLuaTableSize) continue;
                    uintptr_t array2 = 0;
                    std::memcpy(&array2, c->arena.data() + o.offset + 0x28, 8);
                    if (array2 == carrierArray) { fcCarrierTable = o.addr; break; }
                }
                if (fcCarrierTable) break;
            }
            (void)array;
        }
        DisableGcForRawWrite();
        std::vector<uint64_t> matches;
        for (uint64_t g : ChainGlobals()) {
            size_t scanned = 0;
            int foundHere = 0;
            if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                    if (tt != 7 || size < 0x20) return true;
                    if (IsDeadObject(g, data)) return true;
                    ++scanned;
                    if (data[5] != 0) return true;
                    uint64_t proto = 0;
                    std::memcpy(&proto, data + 0x18, 8);
                    if (proto != childPtr) return true;
                    ++foundHere;
                    matches.push_back(static_cast<uint64_t>(gco));
                    return true;
                }, diag)) return false;
            if (foundHere > 0) break;
        }
        auto onStack = [&](uint64_t ptr) -> bool {
            bool found = false;
            std::string dummy;
            WalkGc([&](uintptr_t gco, int tt, const uint8_t*, size_t size) {
                if (tt != static_cast<int>(kLuaTThread) || size < kStateSnapshot) return true;
                uint8_t buf[kStateSnapshot] = {};
                if (!Read(gco, buf, sizeof(buf))) return true;
                uint64_t ci = Qword(buf, sizeof(buf), 0x40);
                uint64_t base = Qword(buf, sizeof(buf), 0x80);
                if (ci < base || ((ci - base) % 0x30) != 0 || (ci - base) > 0x10000) return true;
                for (uint64_t c = ci; c >= base; c -= 0x30) {
                    uint8_t cbuf[0x30] = {};
                    if (Read(c, cbuf, sizeof(cbuf))) {
                        uint64_t sb = Qword(cbuf, sizeof(cbuf), 0);
                        uint64_t st = Qword(cbuf, sizeof(cbuf), 0x10);
                        if (PlausiblePointer(sb, layout_.base) && PlausiblePointer(st, layout_.base) && st >= sb && (st - sb) <= 0x10000) {
                            for (uint64_t p = sb; p + 16 <= st; p += 16) {
                                uint8_t tv[16] = {};
                                if (!Read(p, tv, sizeof(tv))) break;
                                int t = 0; std::memcpy(&t, tv + 12, 4);
                                if (t == 7 && Qword(tv, sizeof(tv), 0) == ptr) { found = true; break; }
                            }
                        }
                    }
                    if (found || c == base) break;
                }
                return !found;
            }, dummy);
            return found;
        };
        std::vector<uint64_t> ordered;
        for (uint64_t m : matches) if (onStack(m)) ordered.push_back(m);
        for (uint64_t m : matches) if (!onStack(m)) ordered.push_back(m);
        matches.swap(ordered);
        uint32_t count = 0;
        for (uint64_t m : matches) {
            if (count >= capacity) break;
            uint8_t slot[16] = {};
            uint64_t val = m;
            std::memcpy(slot, &val, 8);
            int st = 7;
            std::memcpy(slot + 0x0c, &st, 4);
            if (!Write(carrierArray + static_cast<size_t>(count) * 16, slot, 16)) return false;
            ++count;
        }
        BarrierCarrierTable(fcCarrierTable);
        body = "{\"ok\":true,\"count\":" + std::to_string(count) + "}";
        return true;
    }
    diag = "findclosure missing token";
    return false;
}

bool LuaBridge::ForeignNamesText(std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    std::string out;
    for (uint64_t g : ChainGlobals()) {
        uint64_t gKeys[8] = {};
        uint8_t gActive = 0;
        Read(g + kGcPtrEncKeys, gKeys, sizeof(gKeys));
        Read(g + kGcPtrEncActive, &gActive, 1);
        GcCache* cache = GetGcCache(g, diag);
        if (!cache) return false;
        if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != 7) return true;
                uint8_t hdrBuf[8] = {};
                const uint8_t* hdr = data;
                if (size < 8) {
                    if (!Read(gco, hdrBuf, sizeof(hdrBuf))) return true;
                    hdr = hdrBuf;
                }
                if (hdr[5] != 0) return true;
                uint64_t proto = 0;
                if (size >= 0x20) {
                    std::memcpy(&proto, data + 0x18, sizeof(proto));
                } else if (!Read(gco + 0x18, &proto, sizeof(proto))) {
                    return true;
                }
                if (!PlausiblePointer(proto, layout_.base)) return true;
                uint8_t ph[0xC0] = {};
                if (!ReadProtoHeader(g, proto, ph)) return true;
                uint64_t dbgEnc = 0;
                std::memcpy(&dbgEnc, ph + 0x40, sizeof(dbgEnc));
                std::string nm;
                if (!LookupCachedString(*cache, (proto + 0x40) + dbgEnc, nm) || nm.empty()) return true;
                for (char& c : nm) { if (c == ' ' || c == '\n' || c == '\r') c = '_'; }
                uint64_t enc = EncodeWith(static_cast<uint64_t>(gco), gKeys, gActive != 0);
                char buf[128];
                std::snprintf(buf, sizeof(buf), "%016llx %llx ", static_cast<unsigned long long>(enc),
                              static_cast<unsigned long long>(gco));
                out += buf;
                out += nm;
                out += "\n";
                return true;
            }, diag)) return false;
    }
    body = out;
    return true;
}

bool LuaBridge::SetReadonlyJson(const std::string& token, bool readonly, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uintptr_t tokString = 0;
    if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
            if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
            uint32_t len = 0;
            std::memcpy(&len, data + 0x14, 4);
            if (len != token.size()) return true;
            if (0x18 + size_t(len) <= size) {
                if (std::memcmp(data + 0x18, token.data(), len) == 0) { tokString = gco; return false; }
            } else {
                std::string text(len, char(0));
                if (Read(gco + 0x18, text.data(), text.size()) && text == token) { tokString = gco; return false; }
            }
            return true;
        }, diag)) return false;
    if (!tokString) { diag = "setreadonly token not found"; return false; }
    uintptr_t tablePtr = 0;
    if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
            if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
            int sizeArray = 0;
            std::memcpy(&sizeArray, data + 0x08, 4);
            if (sizeArray < 2) return true;
            uintptr_t array = 0;
            std::memcpy(&array, data + 0x28, 8);
            if (!PlausiblePointer(array, layout_.base)) return true;
            uint8_t slot[32] = {};
            if (!Read(array, slot, 32)) return true;
            int tts = 0; std::memcpy(&tts, slot + 0x0c, 4);
            if (tts != 5 || Qword(slot, 16, 0) != tokString) return true;
            int vt = 0; std::memcpy(&vt, slot + 28, 4);
            if (vt != 6) return true;
            tablePtr = Qword(slot + 16, 16, 0);
            return false;
        }, diag)) return false;
    if (!tablePtr) { diag = "setreadonly table not found"; return false; }
    uint8_t hdr[8] = {};
    if (!Read(tablePtr, hdr, sizeof(hdr))) { diag = "setreadonly read failed"; return false; }
    hdr[6] = readonly ? 1 : 0;
    if (!Write(tablePtr, hdr, sizeof(hdr))) { diag = "setreadonly write failed"; return false; }
    body = "{\"ok\":true}";
    return true;
}

bool LuaBridge::FilterTablesJson(const std::string& keysSpec, const std::string& valsSpec, const std::string& kvSpec,
                                 uint64_t metatablePtr, const std::string& mtToken, const std::string& token, uint64_t capacity,
                                 std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    struct Spec { char kind; std::string text; double num; bool isnan; std::string bytes; uint64_t tsPtr = 0; };
    auto parseSpec = [](const std::string& spec) {
        std::vector<Spec> out;
        size_t pos = 0;
        while (pos < spec.size()) {
            size_t bar = spec.find('|', pos);
            std::string part = spec.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
            if (part.size() >= 2 && part[1] == ':') {
                Spec sp{};
                sp.kind = part[0];
                sp.text = part.substr(2);
                if (sp.kind == 'n') {
                    sp.isnan = (sp.text == "nan" || sp.text == "NaN");
                    sp.num = sp.isnan ? 0.0 : std::strtod(sp.text.c_str(), nullptr);
                } else if (sp.kind == 's') {
                    auto hv = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return 0;
                    };
                    for (size_t i = 0; i + 1 < sp.text.size(); i += 2) {
                        sp.bytes.push_back(static_cast<char>((hv(sp.text[i]) << 4) | hv(sp.text[i + 1])));
                    }
                }
                out.push_back(sp);
            }
            if (bar == std::string::npos) break;
            pos = bar + 1;
        }
        return out;
    };
    auto tvalueMatches = [&](const uint8_t* tv, const Spec& sp, GcCache& cache) -> bool {
        int tt = 0;
        std::memcpy(&tt, tv + 0x0c, 4);
        if (sp.kind == 'n') {
            if (tt != 3) return false;
            double d = 0;
            std::memcpy(&d, tv, 8);
            if (sp.isnan) return d != d;
            if (d != d) return false;
            return d == sp.num;
        }
        if (sp.kind == 's') {
            if (tt != 5) return false;
            uint64_t ptr = 0;
            std::memcpy(&ptr, tv, 8);
            if (sp.bytes.size() > 8192) return false;
            if (sp.tsPtr != 0) return ptr == sp.tsPtr;
            if (!PlausiblePointer(ptr, layout_.base)) return false;
            std::string text;
            if (!LookupCachedString(cache, ptr, text)) return false;
            if (text.size() != sp.bytes.size()) return false;
            if (text.empty()) return true;
            return std::memcmp(text.data(), sp.bytes.data(), text.size()) == 0;
        }
        if (sp.kind == 'b') {
            if (tt != 1) return false;
            int b = 0;
            std::memcpy(&b, tv, 4);
            return (sp.text == "1") == (b != 0);
        }
        return false;
    };
    auto keys = parseSpec(keysSpec);
    auto vals = parseSpec(valsSpec);
    std::vector<Spec> kvKeys, kvVals;
    size_t semi = kvSpec.find(';');
    if (semi != std::string::npos) {
        kvKeys = parseSpec(kvSpec.substr(0, semi));
        kvVals = parseSpec(kvSpec.substr(semi + 1));
    }
    {
        auto resolveInterned = [&](Spec& sp) {
            if (sp.kind != 's' || sp.tsPtr != 0 || sp.bytes.size() > 8192) return;
            std::string d;
            uint64_t found = 0;
            if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                    if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
                    uint32_t len = 0;
                    std::memcpy(&len, data + 0x14, 4);
                    if (len != sp.bytes.size()) return true;
                    if (0x18 + size_t(len) <= size) {
                        if (len == 0 || std::memcmp(data + 0x18, sp.bytes.data(), len) == 0) { found = gco; return false; }
                    } else {
                        std::string text(len, char(0));
                        if (Read(gco + 0x18, text.data(), text.size()) && text == sp.bytes) { found = gco; return false; }
                    }
                    return true;
                }, d)) sp.tsPtr = found;
        };
        for (auto& sp : keys) resolveInterned(sp);
        for (auto& sp : vals) resolveInterned(sp);
        for (auto& sp : kvKeys) resolveInterned(sp);
        for (auto& sp : kvVals) resolveInterned(sp);
    }
    uintptr_t carrierArray = 0;
    uintptr_t tableCarrierTable = 0;
    if (!token.empty()) {
        uintptr_t tokString = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
                uint32_t len = 0;
                std::memcpy(&len, data + 0x14, 4);
                if (len != token.size()) return true;
                if (0x18 + size_t(len) <= size) {
                    if (std::memcmp(data + 0x18, token.data(), len) == 0) { tokString = gco; return false; }
                } else {
                    std::string text(len, char(0));
                    if (Read(gco + 0x18, text.data(), text.size()) && text == token) { tokString = gco; return false; }
                }
                return true;
            }, diag)) return false;
        if (!tokString) { diag = "table filter carrier token not found"; return false; }
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
                int sizeArray = 0;
                std::memcpy(&sizeArray, data + 0x08, 4);
                if (sizeArray < static_cast<int>(capacity)) return true;
                uintptr_t array = 0;
                std::memcpy(&array, data + 0x28, 8);
                if (!PlausiblePointer(array, layout_.base)) return true;
                uint8_t slot[kTValueSize] = {};
                if (!Read(array, slot, sizeof(slot))) return true;
                int ttSlot = 0;
                std::memcpy(&ttSlot, slot + 0x0c, 4);
                if (ttSlot == static_cast<int>(kLuaTString) && Qword(slot, sizeof(slot), 0) == tokString) {
                    carrierArray = array; return false;
                }
                return true;
            }, diag)) return false;
        if (!carrierArray) { diag = "table filter carrier table not found"; return false; }
        for (uint64_t gOwner : ChainGlobals()) {
            std::string d2;
            GcCache* c = GetGcCache(gOwner, d2);
            if (!c) continue;
            for (const auto& o : c->objects) {
                if (o.tt != static_cast<int>(kLuaTTable) || o.size < kLuaTableSize) continue;
                uintptr_t array2 = 0;
                std::memcpy(&array2, c->arena.data() + o.offset + 0x28, 8);
                if (array2 == carrierArray) { tableCarrierTable = o.addr; break; }
            }
            if (tableCarrierTable) break;
        }
        DisableGcForRawWrite();
    }
    if (!mtToken.empty()) {
        uintptr_t tokStr = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTString) || size < 0x18) return true;
                uint32_t len = 0;
                std::memcpy(&len, data + 0x14, 4);
                if (len != mtToken.size()) return true;
                std::string text(len, char(0));
                if (0x18 + size_t(len) <= size) {
                    if (std::memcmp(data + 0x18, mtToken.data(), len) == 0) { tokStr = gco; return false; }
                } else if (Read(gco + 0x18, text.data(), text.size()) && text == mtToken) { tokStr = gco; return false; }
                return true;
            }, diag)) return false;
        if (!tokStr) { diag = "mt token not found"; return false; }
        int found = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
                uint64_t array = 0;
                std::memcpy(&array, data + 0x28, 8);
                if (!PlausiblePointer(array, layout_.base)) return true;
                uint8_t slot[16] = {};
                if (!Read(array, slot, 16)) return true;
                int tts = 0;
                std::memcpy(&tts, slot + 0x0c, 4);
                if (tts != 5) return true;
                uint64_t sp = 0;
                std::memcpy(&sp, slot, 8);
                if (sp != tokStr) return true;
                uint8_t val[16] = {};
                if (!Read(array + 16, val, 16)) return true;
                int vt = 0;
                std::memcpy(&vt, val + 0x0c, 4);
                if (vt == 6) {
                    uint64_t vp = 0;
                    std::memcpy(&vp, val, 8);
                    metatablePtr = vp;
                    found = 1;
                    return false;
                }
                return true;
            }, diag)) return false;
        if (!found) { diag = "mt carrier value not found"; return false; }
    }
    uint32_t count = 0;
    GcCache* tableCache = GetGcCache(global_, diag);
    if (!tableCache) return false;
    if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
            if (tt != static_cast<int>(kLuaTTable) || size < kLuaTableSize) return true;
            if (IsDeadObject(global_, data)) return true;
            int lsizenode = data[4];
            int sizearray = 0;
            std::memcpy(&sizearray, data + 0x08, 4);
            uint64_t mt = 0;
            std::memcpy(&mt, data + 0x10, 8);
            uint64_t nodePtr = 0;
            std::memcpy(&nodePtr, data + 0x20, 8);
            uint64_t arrayPtr = 0;
            std::memcpy(&arrayPtr, data + 0x28, 8);
            if (metatablePtr && mt != metatablePtr) return true;
            if (sizearray < 0 || sizearray > 1000000) return true;
            if (lsizenode < 0 || lsizenode > 16) return true;
            if (sizearray > 0 && !PlausiblePointer(arrayPtr, layout_.base)) return true;
            int nodeCount = 1 << lsizenode;
            if (nodeCount > 1024) nodeCount = 1024;
            const bool hasSpecs = !keys.empty() || !vals.empty() || !kvKeys.empty();
            if (hasSpecs && (nodeCount > 256 || sizearray > 1024)) return true;
            if (nodeCount > 0 && !PlausiblePointer(nodePtr, layout_.base)) {
                if (lsizenode > 0) return true;
                nodePtr = 0;
                nodeCount = 0;
            }
            const int scanArray = sizearray > 1024 ? 1024 : sizearray;
            std::vector<uint8_t> arrBuf, nodeBuf;
            if (hasSpecs && scanArray > 0 && arrayPtr) {
                arrBuf.resize(static_cast<size_t>(scanArray) * 16);
                if (!Read(arrayPtr, arrBuf.data(), arrBuf.size())) arrBuf.clear();
            }
            if (hasSpecs && nodeCount > 0 && nodePtr) {
                nodeBuf.resize(static_cast<size_t>(nodeCount) * 32);
                if (!Read(nodePtr, nodeBuf.data(), nodeBuf.size())) nodeBuf.clear();
            }
            auto findEntry = [&](const Spec& keySpec, const Spec* valSpec, bool requireVal) -> bool {
                if (keySpec.kind == 'n' && !keySpec.isnan) {
                    double d = keySpec.num;
                    int idx = static_cast<int>(d);
                    if (idx == d && idx >= 1 && idx <= sizearray) {
                        if (idx > scanArray || arrBuf.size() < static_cast<size_t>(idx) * 16) return false;
                        const uint8_t* tv = arrBuf.data() + static_cast<size_t>(idx - 1) * 16;
                        int ttVal = 0;
                        std::memcpy(&ttVal, tv + 0x0c, 4);
                        if (ttVal == 0) return false;
                        if (valSpec && requireVal && !tvalueMatches(tv, *valSpec, *tableCache)) return false;
                        return true;
                    }
                }
                if (nodeBuf.size() < static_cast<size_t>(nodeCount) * 32) return false;
                for (int i = 0; i < nodeCount; ++i) {
                    const uint8_t* nd = nodeBuf.data() + static_cast<size_t>(i) * 32;
                    const uint8_t* key = nd + 16;
                    int kttField = 0;
                    std::memcpy(&kttField, key + 12, 4);
                    int ktt = kttField & 0xF;
                    if (ktt == 0) continue;
                    if (!tvalueMatches(key, keySpec, *tableCache)) continue;
                    int vtt = 0;
                    std::memcpy(&vtt, nd + 12, 4);
                    if (vtt == 0) continue;
                    if (valSpec && requireVal && !tvalueMatches(nd, *valSpec, *tableCache)) continue;
                    return true;
                }
                return false;
            };
            bool ok = true;
            for (const auto& k : keys) {
                if (!findEntry(k, nullptr, false)) { ok = false; break; }
            }
            for (size_t i = 0; ok && i < kvKeys.size(); ++i) {
                const Spec* v = i < kvVals.size() ? &kvVals[i] : nullptr;
                if (!findEntry(kvKeys[i], v, true)) { ok = false; break; }
            }
            if (ok) {
                for (const auto& want : vals) {
                    bool found = false;
                    if (arrayPtr && scanArray > 0 && arrBuf.size() >= static_cast<size_t>(scanArray) * 16) {
                        for (int i = 0; i < scanArray; ++i) {
                            const uint8_t* tv = arrBuf.data() + static_cast<size_t>(i) * 16;
                            if (tvalueMatches(tv, want, *tableCache)) { found = true; break; }
                        }
                    }
                    if (!found && nodePtr && nodeBuf.size() >= static_cast<size_t>(nodeCount) * 32) {
                        for (int i = 0; i < nodeCount; ++i) {
                            const uint8_t* nd = nodeBuf.data() + static_cast<size_t>(i) * 32;
                            const uint8_t* key = nd + 16;
                            int kttField = 0;
                            std::memcpy(&kttField, key + 12, 4);
                            if ((kttField & 0xF) == 0) continue;
                            if (tvalueMatches(nd, want, *tableCache)) { found = true; break; }
                        }
                    }
                    if (!found) { ok = false; break; }
                }
            }
            if (ok && carrierArray && count < capacity) {
                uint8_t slot[16] = {};
                uint64_t val = static_cast<uint64_t>(gco);
                std::memcpy(slot, &val, 8);
                int st = 6;
                std::memcpy(slot + 0x0c, &st, 4);
                if (!Write(carrierArray + static_cast<size_t>(count) * 16, slot, 16)) return false;
                ++count;
            }
            return true;
        }, diag)) return false;
    if (carrierArray && count > 0) {
        BarrierCarrierTable(tableCarrierTable);
    }
    body = "{\"ok\":true,\"count\":" + std::to_string(count) + "}";
    return true;
}

bool LuaBridge::HookClosureJson(const std::string& action, uint64_t targetEnc, uint64_t rawTarget, uint64_t envEnc,
                                uint64_t dispatcherEnc, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    auto writeFields = [&](uint64_t addr, const uint8_t hdr[4], uint64_t env, uint64_t proto) -> bool {
        if (!Write(addr + 3, hdr, 4)) return false;
        if (!Write(addr + 0x10, &env, sizeof(env))) return false;
        if (!Write(addr + 0x18, &proto, sizeof(proto))) return false;
        return true;
    };
    if (action == "getproto") {
        uint64_t target = 0, clonePtr = 0;
        if (rawTarget) target = rawTarget;
        else if (!DecodeHostPointer(targetEnc, target, diag)) return false;
        bool previewOnly = (envEnc == 0);
        if (!previewOnly && !DecodeHostPointer(envEnc, clonePtr, diag)) return false;
        uint64_t index = dispatcherEnc;
        uint8_t thdr[8] = {}, chdr[8] = {};
        if (!Read(target, thdr, sizeof(thdr)) || thdr[0] != 7 || thdr[5] != 0) {
            diag = "getproto target is not a Lua closure";
            return false;
        }
        if (!previewOnly && (!Read(clonePtr, chdr, sizeof(chdr)) || chdr[0] != 7 || chdr[5] != 0)) {
            diag = "getproto placeholder is not a Lua closure";
            return false;
        }
        uint64_t proto = 0;
        if (!Read(target + 0x18, &proto, sizeof(proto)) || !PlausiblePointer(proto, layout_.base)) {
            diag = "getproto cannot read proto";
            return false;
        }
        int sizep = 0;
        Read(proto + 0xB4, &sizep, 4);
        if (index < 1 || sizep < 1 || index > static_cast<uint64_t>(sizep)) {
            diag = "getproto invalid index";
            return false;
        }
        uint64_t rawP = 0;
        if (!Read(proto + 0x18, &rawP, sizeof(rawP))) {
            diag = "getproto cannot read child array field";
            return false;
        }
        uint64_t candidates[4] = {rawP, rawP ^ (proto + 0x18), rawP + (proto + 0x18), rawP - (proto + 0x18)};
        uint64_t children = 0;
        for (uint64_t cand : candidates) {
            if (!PlausiblePointer(cand, layout_.base)) continue;
            uint64_t child = 0;
            if (Read(cand + (index - 1) * 8, &child, 8) && PlausiblePointer(child, layout_.base)) {
                uint8_t ctt = 0;
                if (Read(child, &ctt, 1) && ctt == 14) { children = cand; break; }
            }
        }
        if (!children) {
            diag = "getproto cannot decode child proto array";
            return false;
        }
        uint64_t child = 0;
        if (!Read(children + (index - 1) * 8, &child, 8) || !PlausiblePointer(child, layout_.base)) {
            diag = "getproto cannot read child proto";
            return false;
        }
        uint64_t env = 0;
        if (!Read(target + 0x10, &env, sizeof(env))) {
            diag = "getproto cannot read env";
            return false;
        }
        uint8_t chdrChild[8] = {};
        if (!Read(child, chdrChild, sizeof(chdrChild)) || chdrChild[0] != 14) {
            diag = "getproto child is not proto";
            return false;
        }
        unsigned char maxstack = 0, nups = 0;
        Read(child + 0x4, &maxstack, 1);
        Read(child + 0x5, &nups, 1);
        if (maxstack == 0) maxstack = 1;
        if (nups > 32) nups = 0;
        auto readTSName = [&](uint64_t ptr) -> std::string {
            if (!PlausiblePointer(ptr, layout_.base)) return {};
            uint32_t len = 0;
            if (!Read(ptr + 0x14, &len, 4) || len > 512) return {};
            std::string out(len, char(0));
            if (len && !Read(ptr + 0x18, out.data(), len)) return {};
            return out;
        };
        std::string dbgName, srcName;
        int lineDef = 1;
        if (previewOnly) {
            uint64_t nameEnc = 0, srcEnc = 0;
            if (Read(child + 0x40, &nameEnc, 8)) dbgName = readTSName((child + 0x40) + nameEnc);
            if (Read(child + 0x68, &srcEnc, 8)) srcName = readTSName((child + 0x68) ^ srcEnc);
            if (!srcName.empty() && (srcName[0] == '=' || srcName[0] == '@')) srcName.erase(srcName.begin());
            Read(child + 0xA0, &lineDef, 4);
            auto esc = [](const std::string& in) {
                std::string o;
                for (char c : in) {
                    if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
                    else if (c == '\n' || c == '\r' || c == '\t') o.push_back(' ');
                    else o.push_back(c);
                }
                return o;
            };
            char pb[1300];
            std::snprintf(pb, sizeof(pb),
                "{\"ok\":true,\"preview\":true,\"count\":%d,\"nups\":%u,\"maxstack\":%u,\"name\":\"%s\",\"source\":\"%s\",\"line\":%d,\"child\":\"0x%llx\"}",
                sizep, (unsigned)nups, (unsigned)maxstack, esc(dbgName).c_str(), esc(srcName).c_str(), lineDef, static_cast<unsigned long long>(child));
            body = pb;
            return true;
        }
        if (chdr[6] != nups) {
            diag = "getproto placeholder upvalue count mismatch";
            return false;
        }
        if (maxstack > chdr[3]) {
            if (!Write(clonePtr + 3, &maxstack, 1)) return false;
        }
        if (!Write(clonePtr + 0x10, &env, sizeof(env))) return false;
        if (!Write(clonePtr + 0x18, &child, sizeof(child))) return false;
        if (nups > 0) {
            uint8_t tnup = thdr[6];
            if (tnup >= nups && nups <= 64) {
                uint8_t uprefs[64 * 16] = {};
                if (Read(target + 0x20, uprefs, static_cast<size_t>(nups) * 16)) {
                    if (!Write(clonePtr + 0x20, uprefs, static_cast<size_t>(nups) * 16)) {
                        diag = "getproto cannot write uprefs";
                        return false;
                    }
                }
            }
        }
        {
            char jb[512];
            std::snprintf(jb, sizeof(jb),
                "{\"ok\":true,\"child\":\"%llx\",\"maxs\":%u,\"nups\":%u,\"ch\":\"%02x%02x%02x%02x%02x%02x%02x%02x\",\"proto\":\"%llx\",\"target\":\"%llx\",\"clone\":\"%llx\"}",
                (unsigned long long)child, (unsigned)maxstack, (unsigned)nups,
                chdrChild[0], chdrChild[1], chdrChild[2], chdrChild[3], chdrChild[4], chdrChild[5], chdrChild[6], chdrChild[7],
                (unsigned long long)proto, (unsigned long long)target, (unsigned long long)clonePtr);
            body = jb;
        }
        return true;
    }
    if (action == "clone") {
        uint64_t target = 0, clonePtr = 0;
        if (rawTarget) target = rawTarget;
        else if (!DecodeHostPointer(targetEnc, target, diag)) return false;
        if (!DecodeHostPointer(envEnc, clonePtr, diag)) return false;
        uint8_t thdr[8] = {}, chdr[8] = {};
        if (!Read(target, thdr, sizeof(thdr)) || thdr[0] != 7 || thdr[5] != 0) {
            diag = "clone target is not a Lua closure";
            return false;
        }
        if (!Read(clonePtr, chdr, sizeof(chdr)) || chdr[0] != 7 || chdr[5] != 0) {
            diag = "clone placeholder is not a Lua closure";
            return false;
        }
        uint8_t tnup = thdr[6];
        uint8_t cnup = chdr[6];
        if (tnup > cnup) {
            diag = "clone placeholder has too few upvalues";
            return false;
        }
        uint64_t env = 0, proto = 0;
        if (!Read(target + 0x10, &env, sizeof(env)) || !Read(target + 0x18, &proto, sizeof(proto))) {
            diag = "cannot read clone target fields";
            return false;
        }
        if (!Write(clonePtr + 3, thdr + 3, 4)) return false;
        if (!Write(clonePtr + 0x10, &env, sizeof(env))) return false;
        if (!Write(clonePtr + 0x18, &proto, sizeof(proto))) return false;
        if (tnup > 0) {
            uint8_t uprefs[64 * 16] = {};
            if (tnup > 64) tnup = 64;
            if (!Read(target + 0x20, uprefs, static_cast<size_t>(tnup) * 16)) {
                diag = "cannot read clone uprefs";
                return false;
            }
            if (!Write(clonePtr + 0x20, uprefs, static_cast<size_t>(tnup) * 16)) {
                diag = "cannot write clone uprefs";
                return false;
            }
        }
        body = "{\"ok\":true}";
        return true;
    }
    if (action == "hook") {
        uint64_t target = 0, env = 0, disp = 0;
        if (rawTarget) target = rawTarget;
        else if (!DecodeHostPointer(targetEnc, target, diag)) return false;
        if (!DecodeHostPointer(envEnc, env, diag)) return false;
        if (!DecodeHostPointer(dispatcherEnc, disp, diag)) return false;
        uint8_t thdr[8] = {}, dhdr[8] = {}, ehdr[4] = {};
        if (!Read(target, thdr, sizeof(thdr)) || thdr[0] != 7) {
            diag = "target is not a closure";
            return false;
        }
        if (!Read(disp, dhdr, sizeof(dhdr)) || dhdr[0] != 7 || dhdr[5] != 0) {
            diag = "dispatcher is not a Lua closure";
            return false;
        }
        if (!Read(env, ehdr, sizeof(ehdr)) || ehdr[0] != 6) {
            diag = "hook env is not a table";
            return false;
        }
        uint64_t dproto = 0;
        if (!Read(disp + 0x18, &dproto, sizeof(dproto)) || !PlausiblePointer(dproto, layout_.base)) {
            diag = "cannot read dispatcher proto";
            return false;
        }
        auto it = closureHooks_.find(target);
        if (it == closureHooks_.end()) {
            ClosureHookRec rec;
            if (!Read(target + 3, rec.origHdr, 4) ||
                !Read(target + 0x10, &rec.origEnv, sizeof(rec.origEnv)) ||
                !Read(target + 0x18, &rec.origProto, sizeof(rec.origProto))) {
                diag = "cannot read target closure";
                return false;
            }
            it = closureHooks_.emplace(target, rec).first;
        }
        ClosureHookRec& rec = it->second;
        uint64_t writeProto = dproto;
        if (rawTarget) {
            
            
            
            
            std::vector<uint64_t> globals;
            globals.push_back(global_);
            for (uint64_t g : ChainGlobals()) {
                if (g != global_) globals.push_back(g);
            }
            for (uint64_t g : globals) {
                uint8_t one = 1;
                Write(g + 0x10, &one, 1);
            }
            uint8_t pbuf[0xF0] = {};
            if (!Read(dproto, pbuf, sizeof(pbuf))) {
                diag = "cannot read dispatcher proto";
                return false;
            }
            auto pq = [&](size_t off) { return Qword(pbuf, sizeof(pbuf), off); };
            auto pw = [&](size_t off, uint64_t v) { std::memcpy(pbuf + off, &v, 8); };
            const uint64_t pb = dproto;
            const uint64_t lineinfo = (pb + 0x20) - pq(0x20);
            const uint64_t absline = (pb + 0x30) - pq(0x30);
            const uint64_t dbgname = (pb + 0x40) + pq(0x40);
            const uint64_t source = (pb + 0x68) ^ pq(0x68);
            const uint64_t udata = (pb + 0x70) - pq(0x70);
            const uint64_t locvars = pq(0x78) - (pb + 0x78);
            const uint64_t typeinfo = (pb + 0x80) + pq(0x80);
            const uint64_t upvalues = pq(0x88) - (pb + 0x88);
            const uint64_t debuginsn = (pb + 0x90) + pq(0x90);
            const uint64_t remote = process_.AllocRemote(0xF0);
            if (!remote) {
                diag = "cannot allocate foreign proto";
                return false;
            }
            pw(0x20, (remote + 0x20) - lineinfo);
            pw(0x30, (remote + 0x30) - absline);
            pw(0x40, dbgname - (remote + 0x40));
            pw(0x68, source ^ (remote + 0x68));
            pw(0x70, (remote + 0x70) - udata);
            pw(0x78, locvars + (remote + 0x78));
            pw(0x80, typeinfo - (remote + 0x80));
            pw(0x88, upvalues + (remote + 0x88));
            pw(0x90, debuginsn - (remote + 0x90));
            pw(0x08, 0);  
            pw(0x10, 0);  
            pw(0x28, 0);  
            pw(0x38, 0);  
            pw(0x60, 0);  
            pw(0xC0, 0);  
            pw(0xC8, 0);  
            pw(0xD0, 0);  
            pw(0xD8, 0);  
            if (!Write(remote, pbuf, sizeof(pbuf))) {
                diag = "cannot write foreign proto";
                return false;
            }
            writeProto = remote;
            rec.remoteProto = remote;
        }
        rec.hookHdr[0] = dhdr[3];
        rec.hookHdr[1] = dhdr[4];
        rec.hookHdr[2] = 0;
        rec.hookHdr[3] = 0;
        rec.hookEnv = env;
        rec.hookProto = writeProto;
        if (!writeFields(target, rec.hookHdr, rec.hookEnv, rec.hookProto)) {
            diag = "hook write failed";
            return false;
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "{\"ok\":true,\"addr\":\"0x%llx\"}",
                      static_cast<unsigned long long>(target));
        body = buf;
        return true;
    }
    uint64_t target = 0;
    if (rawTarget) target = rawTarget;
    else if (!DecodeHostPointer(targetEnc, target, diag)) return false;
    auto it = closureHooks_.find(target);
    if (it == closureHooks_.end()) {
        body = "{\"ok\":true,\"missing\":true}";
        return true;
    }
    ClosureHookRec& rec = it->second;
    if (action == "tempRestore" || action == "unhook") {
        if (!writeFields(target, rec.origHdr, rec.origEnv, rec.origProto)) {
            diag = "restore write failed";
            return false;
        }
        if (action == "unhook") {
            closureHooks_.erase(it);
            body = "{\"ok\":true,\"remaining\":" + std::to_string(closureHooks_.size()) + "}";
            return true;
        }
        body = "{\"ok\":true}";
        return true;
    }
    if (action == "tempReapply") {
        if (!writeFields(target, rec.hookHdr, rec.hookEnv, rec.hookProto)) {
            diag = "reapply write failed";
            return false;
        }
        body = "{\"ok\":true}";
        return true;
    }
    diag = "unknown hook action";
    return false;
}

bool LuaBridge::LocateStackFrame(uint64_t threadEnc, const std::string& marker, int level, uint64_t& slotBase,
                                 uint64_t& slotTop, std::string& diag, uint64_t* resolvedThread) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    if (threadEnc == 0) { diag = "stack: missing thread"; return false; }
    if (level < 0) level = 0;
    auto decodeWith = [&](uint64_t keyGlobal, uint64_t enc, uint64_t& ptr) -> bool {
        uint64_t keys[8] = {};
        uint8_t active = 0;
        if (!Read(keyGlobal + kGcPtrEncKeys, keys, sizeof(keys)) || !Read(keyGlobal + kGcPtrEncActive, &active, 1))
            return false;
        if (!active) { ptr = enc; return true; }
        const uint64_t mask = 0xffffffffULL;
        uint64_t l = enc & mask;
        uint64_t r = (enc >> 32) & mask;
        for (int i = 3; i >= 0; --i) {
            const uint64_t ri = l;
            const uint64_t f = SipHash24(keys[i * 2], keys[i * 2 + 1], static_cast<uint32_t>(ri)) & mask;
            const uint64_t li = r ^ f;
            l = li;
            r = ri;
        }
        ptr = (r << 32) | l;
        return true;
    };
    std::vector<uint64_t> keyGlobals;
    keyGlobals.push_back(global_);
    for (uint64_t g : ChainGlobals()) {
        if (g != global_) keyGlobals.push_back(g);
    }
    uint8_t sbuf[kStateSnapshot] = {};
    bool foundState = false;
    for (uint64_t kg : keyGlobals) {
        uint64_t cand = 0;
        if (!decodeWith(kg, threadEnc, cand)) continue;
        if (!PlausiblePointer(cand, layout_.base)) continue;
        uint8_t buf[kStateSnapshot] = {};
        if (!Read(cand, buf, sizeof(buf))) continue;
        uint64_t dummy = 0;
        if (!ValidateState(cand, buf, sizeof(buf)) && !BasicStateOk(buf, sizeof(buf), layout_.base, &dummy)) continue;
        std::memcpy(sbuf, buf, sizeof(sbuf));
        foundState = true;
        break;
    }
    if (!foundState) { diag = "stack: cannot resolve thread"; return false; }
    if (resolvedThread) {
        
        for (uint64_t kg : keyGlobals) {
            uint64_t cand = 0;
            if (!decodeWith(kg, threadEnc, cand)) continue;
            if (!PlausiblePointer(cand, layout_.base)) continue;
            uint8_t b2[kStateSnapshot] = {};
            if (!Read(cand, b2, sizeof(b2))) continue;
            uint64_t dummy = 0;
            if (!ValidateState(cand, b2, sizeof(b2)) && !BasicStateOk(b2, sizeof(b2), layout_.base, &dummy)) continue;
            *resolvedThread = cand;
            break;
        }
    }
    const uint64_t ci = Qword(sbuf, sizeof(sbuf), 0x40);
    const uint64_t baseCi = Qword(sbuf, sizeof(sbuf), 0x80);
    if (ci < baseCi || ((ci - baseCi) % 0x30) != 0) { diag = "stack: bad ci chain"; return false; }
    uint64_t foundCi = 0;
    for (uint64_t c = ci; c >= baseCi; c -= 0x30) {
        uint64_t funcPtr = 0;
        if (Read(c + 8, &funcPtr, sizeof(funcPtr)) && PlausiblePointer(funcPtr, layout_.base)) {
            uint8_t fv[16] = {};
            if (Read(funcPtr, fv, sizeof(fv))) {
                int tt = 0;
                std::memcpy(&tt, fv + 12, 4);
                if (tt == 7) {
                    uint64_t cl = Qword(fv, sizeof(fv), 0);
                    uint64_t proto = 0;
                    if (PlausiblePointer(cl, layout_.base) && Read(cl + 0x18, &proto, 8) &&
                        PlausiblePointer(proto, layout_.base)) {
                        uint64_t enc = 0;
                        if (Read(proto + 0x40, &enc, 8)) {
                            uint64_t np = (proto + 0x40) + enc;
                            uint32_t len = 0;
                            if (PlausiblePointer(np, layout_.base) && Read(np + 0x14, &len, 4) && len > 0 && len < 128) {
                                std::string nm(len, '\0');
                                if (Read(np + 0x18, nm.data(), len) && nm == marker) { foundCi = c; break; }
                            }
                        }
                    }
                }
            }
        }
        if (c == baseCi) break;
    }
    if (!foundCi) { diag = "stack: marker frame not found"; return false; }
    {
        int fi = 0;
        for (uint64_t c = foundCi; c >= baseCi; c -= 0x30) {
            uint64_t funcPtr = 0; std::string nm = "?";
            if (Read(c + 8, &funcPtr, sizeof(funcPtr)) && PlausiblePointer(funcPtr, layout_.base)) {
                uint8_t fv[16] = {};
                if (Read(funcPtr, fv, sizeof(fv))) {
                    int tt = 0; std::memcpy(&tt, fv + 12, 4);
                    if (tt == 7) {
                        uint64_t cl = Qword(fv, sizeof(fv), 0);
                        uint64_t proto = 0;
                        if (PlausiblePointer(cl, layout_.base) && Read(cl + 0x18, &proto, 8) && PlausiblePointer(proto, layout_.base)) {
                            uint64_t enc = 0;
                            if (Read(proto + 0x40, &enc, 8)) {
                                uint64_t np = (proto + 0x40) + enc;
                                uint32_t len = 0;
                                if (PlausiblePointer(np, layout_.base) && Read(np + 0x14, &len, 4) && len > 0 && len < 128) {
                                    std::string nm2(len, (char)0);
                                    if (Read(np + 0x18, nm2.data(), len)) nm = nm2;
                                }
                            }
                        }
                    } else {
                        nm = "C" + std::to_string(tt);
                    }
                }
            }
            std::string sinfo;
            {
                uint64_t fp2 = 0;
                if (Read(c + 8, &fp2, sizeof(fp2)) && PlausiblePointer(fp2, layout_.base)) {
                    uint8_t fv2[16] = {};
                    if (Read(fp2, fv2, sizeof(fv2))) {
                        int tt2 = 0; std::memcpy(&tt2, fv2 + 12, 4);
                        if (tt2 == 7) {
                            uint64_t cl2 = Qword(fv2, sizeof(fv2), 0);
                            uint64_t p2 = 0;
                            if (PlausiblePointer(cl2, layout_.base) && Read(cl2 + 0x18, &p2, 8) && PlausiblePointer(p2, layout_.base)) {
                                uint64_t se = 0; int ld = -1;
                                if (Read(p2 + 0x68, &se, 8)) {
                                    uint64_t sp2 = (p2 + 0x68) ^ se;
                                    uint32_t sl = 0;
                                    if (PlausiblePointer(sp2, layout_.base) && Read(sp2 + 0x14, &sl, 4) && sl > 0 && sl < 256) {
                                        std::string ss(sl, (char)0);
                                        if (Read(sp2 + 0x18, ss.data(), sl)) sinfo = ss;
                                    }
                                }
                                Read(p2 + 0xA0, &ld, 4);
                                sinfo += "#" + std::to_string(ld);
                            }
                        }
                    }
                }
            }
            
            ++fi;
            if (c == baseCi) break;
        }
    }
    auto frameProtoName = [&](uint64_t c) -> std::string {
        uint64_t funcPtr = 0;
        if (!Read(c + 8, &funcPtr, sizeof(funcPtr)) || !PlausiblePointer(funcPtr, layout_.base)) return {};
        uint8_t fv[16] = {};
        if (!Read(funcPtr, fv, sizeof(fv))) return {};
        int tt = 0;
        std::memcpy(&tt, fv + 12, 4);
        if (tt != 7) return {};
        uint64_t cl = Qword(fv, sizeof(fv), 0);
        uint64_t proto = 0;
        if (!PlausiblePointer(cl, layout_.base) || !Read(cl + 0x18, &proto, 8) ||
            !PlausiblePointer(proto, layout_.base)) return {};
        uint64_t enc = 0;
        if (!Read(proto + 0x40, &enc, 8)) return {};
        uint64_t np = (proto + 0x40) + enc;
        uint32_t len = 0;
        if (!PlausiblePointer(np, layout_.base) || !Read(np + 0x14, &len, 4) || len == 0 || len >= 64) return {};
        std::string t(len, (char)0);
        if (!Read(np + 0x18, t.data(), len)) return {};
        return t;
    };
        if (foundCi < baseCi + 0x30) { diag = "stack: level out of range"; return false; }
    uint64_t scan = foundCi - 2 * 0x30;
    int remaining = level <= 0 ? 1 : level;
    uint64_t target = 0;
    while (true) {
        std::string nm = frameProtoName(scan);
        if (nm != "tiHookDispatch") {
            if (remaining <= 1) { target = scan; break; }
            remaining--;
        }
        if (scan == baseCi) break;
        scan -= 0x30;
    }
    if (!target) { diag = "stack: level out of range"; return false; }
    if (marker == "tiDebugSetstack") {
        char tb[160];
        std::snprintf(tb, sizeof(tb), "stack target frame nm=%s ci=0x%llx found=0x%llx base=0x%llx", frameProtoName(target).c_str(), (unsigned long long)target, (unsigned long long)foundCi, (unsigned long long)baseCi);
        
    }
    uint8_t cbuf[0x30] = {};
    if (!Read(target, cbuf, sizeof(cbuf))) { diag = "stack: cannot read frame"; return false; }
    slotBase = Qword(cbuf, sizeof(cbuf), 0x0);
    slotTop = Qword(cbuf, sizeof(cbuf), 0x10);
    if (!PlausiblePointer(slotBase, layout_.base) || !PlausiblePointer(slotTop, layout_.base) ||
        slotTop < slotBase) {
        diag = "stack: bad frame pointers";
        return false;
    }
    return true;
}


bool LuaBridge::StackReadJson(uint64_t threadEnc, int level, uint64_t poolEnc, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    
    auto decodeAll = [&](uint64_t enc) {
        std::vector<uint64_t> out;
        if (!enc) return out;
        out.push_back(enc);
        for (uint64_t g : ChainGlobals()) {
            uint64_t keys[8] = {};
            uint8_t active = 0;
            if (!Read(g + kGcPtrEncKeys, keys, sizeof(keys))) continue;
            Read(g + kGcPtrEncActive, &active, 1);
            uint64_t d = DecodeEncWith(enc, keys, active != 0);
            if (d != enc) out.push_back(d);
        }
        return out;
    };
    uint64_t base = 0, top = 0;
    uint64_t threadPtr = 0;
    if (!LocateStackFrame(threadEnc, "tiDebugGetstack", level, base, top, diag, &threadPtr)) {
        
        return false;
    }
    {
        char b[128];
        std::snprintf(b, sizeof(b), "frame ok thread=0x%llx", static_cast<unsigned long long>(threadPtr));
        
    }
    uint64_t threadGlobal = 0;
    if (!Read(threadPtr + 0x20, &threadGlobal, 8) || !PlausiblePointer(threadGlobal, layout_.base)) {
        char b[128];
        std::snprintf(b, sizeof(b), "thread global missing tg=0x%llx", static_cast<unsigned long long>(threadGlobal));
        
        diag = "getstack: thread global missing";
        return false;
    }
    uint64_t tkeys[8] = {};
    uint8_t tactive = 0;
    if (!Read(threadGlobal + kGcPtrEncKeys, tkeys, sizeof(tkeys))) {
        diag = "getstack: thread keys missing";
        return false;
    }
    Read(threadGlobal + kGcPtrEncActive, &tactive, 1);
    uint64_t pool = DecodeEncWith(poolEnc, tkeys, tactive != 0);
    {
        char b[160];
        std::snprintf(b, sizeof(b), "tg=0x%llx active=%d poolEnc=0x%llx pool=0x%llx", static_cast<unsigned long long>(threadGlobal), static_cast<int>(tactive), static_cast<unsigned long long>(poolEnc), static_cast<unsigned long long>(pool));
        
    }
    uint8_t thdr[0x30] = {};
    if (!Read(pool, thdr, sizeof(thdr))) {  diag = "getstack: cannot read pool"; return false; }
    int32_t sizearray = 0;
    std::memcpy(&sizearray, thdr + 0x08, 4);
    const uint64_t arrayPtr = Qword(thdr, sizeof(thdr), 0x28);
    if (sizearray < 240 || sizearray > 512 || !PlausiblePointer(arrayPtr, layout_.base) || !Read(arrayPtr, thdr, 16)) {
        char b[160];
        std::snprintf(b, sizeof(b), "bad pool sa=%d ap=0x%llx", sizearray, static_cast<unsigned long long>(arrayPtr));
        
        diag = "getstack: pool has no array";
        return false;
    }
    
    uint64_t slots = (top - base) / kTValueSize;
    if (slots > 250) slots = 250;
    if (slots > static_cast<uint64_t>(sizearray)) slots = static_cast<uint64_t>(sizearray);
    std::vector<uint8_t> out(static_cast<size_t>(sizearray) * kTValueSize, 0);
    std::string stringEntries;
    static const char* hexDigits = "0123456789abcdef";
    for (uint64_t i = 0; i < slots; ++i) {
        uint8_t tv[16] = {};
        if (!Read(base + i * kTValueSize, tv, sizeof(tv))) break;
        int tt = 0;
        std::memcpy(&tt, tv + 0x0c, 4);
        uint8_t* dst = out.data() + i * kTValueSize;
        if (tt == 5) {
            uint64_t sp = Qword(tv, sizeof(tv), 0);
            uint32_t len = 0;
            if (!PlausiblePointer(sp, layout_.base) || !Read(sp + 0x14, &len, 4) || len > 4096) continue;
            std::string content(len, '\0');
            if (len && !Read(sp + 0x18, content.data(), len)) continue;
            if (!stringEntries.empty()) stringEntries += ",";
            stringEntries += "{\"i\":" + std::to_string(static_cast<unsigned long long>(i + 1)) + ",\"b\":\"";
            for (unsigned char c : content) {
                stringEntries += hexDigits[c >> 4];
                stringEntries += hexDigits[c & 0xF];
            }
            stringEntries += "\"}";
            
            
        } else if (tt == 3 || tt == 1) {
            std::memcpy(dst, tv, 16);
        }
    }
    if (!Write(arrayPtr, out.data(), out.size())) {
        diag = "getstack: pool write failed";
        return false;
    }
    body = "{\"ok\":true,\"n\":" + std::to_string(static_cast<unsigned long long>(slots)) +
           ",\"strings\":[" + stringEntries + "]}";
    return true;
}

bool LuaBridge::ThreadsJson(uint32_t setIdentity, uint64_t setCapabilities, bool apply, std::string& body, std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uint8_t mainBuf[0x90] = {};
    if (!Read(mainthread_ ? mainthread_ : state_, mainBuf, sizeof(mainBuf))) {
        diag = "threads: cannot read main state";
        return false;
    }
    const uint64_t mainExtra = Qword(mainBuf, sizeof(mainBuf), 0x10);
    uint8_t mainXb[0xC0] = {};
    if (!PlausiblePointer(mainExtra, layout_.base) || !Read(mainExtra, mainXb, sizeof(mainXb))) {
        diag = "threads: cannot read main ExtraSpace";
        return false;
    }
    const uint64_t mainShared = Qword(mainXb, sizeof(mainXb), 0x18);
    std::string out = "{\"mainthread\":\"0x";
    char b[512];
    std::snprintf(b, sizeof(b), "%llx\",\"mainExtra\":\"0x%llx\",\"shared\":\"0x%llx\",\"threads\":[",
                  static_cast<unsigned long long>(mainthread_), static_cast<unsigned long long>(mainExtra),
                  static_cast<unsigned long long>(mainShared));
    out += b;
    int total = 0, listed = 0, wrote = 0;
    bool first = true;
    std::string walkDiag;
    
    static int hist[0xC0 / 4] = {};
    std::string samples;
    WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
        if (tt != 9 || size < 0x90) return true;
        const uint64_t extra = Qword(data, size, 0x10);
        if (!PlausiblePointer(extra, layout_.base)) return true;
        uint8_t xb[0xC0] = {};
        if (!Read(extra, xb, sizeof(xb))) return true;
        if (Qword(xb, sizeof(xb), 0x18) != mainShared) return true;
        ++total;
                if (!apply) for (int off = 0; off < 0xC0; off += 4) {
            uint32_t v = 0;
            std::memcpy(&v, xb + off, 4);
            if (v > 0 && v <= 16) hist[off / 4]++;
        }
        if (!apply && samples.size() < 5000) {
            char sb[400];
            int p = std::snprintf(sb, sizeof(sb), "{\"extra\":\"0x%llx\",\"bytes\":\"", static_cast<unsigned long long>(extra));
            for (int off = 0; off < 0xA8 && p < static_cast<int>(sizeof(sb)) - 4; ++off) p += std::snprintf(sb + p, sizeof(sb) - p, "%02x", xb[off]);
            p += std::snprintf(sb + p, sizeof(sb) - p, "\"},");
            samples += sb;
        }
        if (apply && setIdentity > 0) {
            const uint64_t id64 = setIdentity;
            if (Write(extra + 0x58, &id64, sizeof(id64))) {
                if (setCapabilities) Write(extra + 0x80, &setCapabilities, sizeof(setCapabilities));
                ++wrote;
            }
            Read(extra, xb, sizeof(xb));
        }
        if (listed >= 40) return true;
        ++listed;
        if (!first) out += ",";
        first = false;
        uint32_t id30 = 0, id38 = 0, id50 = 0, id58 = 0;
        std::memcpy(&id30, xb + 0x30, 4);
        std::memcpy(&id38, xb + 0x38, 4);
        std::memcpy(&id50, xb + 0x50, 4);
        std::memcpy(&id58, xb + 0x58, 4);
        out += "{\"gco\":\"0x";
        std::snprintf(b, sizeof(b), "%llx\",\"extra\":\"0x%llx\",\"i30\":%u,\"i38\":%u,\"i50\":%u,\"i58\":%u,\"q28\":\"0x%llx\",\"q40\":\"0x%llx\",\"q48\":\"0x%llx\",\"q60\":\"0x%llx\",\"q68\":\"0x%llx\"}",
                     static_cast<unsigned long long>(gco), static_cast<unsigned long long>(extra), id30, id38, id50, id58,
                     static_cast<unsigned long long>(Qword(xb, sizeof(xb), 0x28)),
                     static_cast<unsigned long long>(Qword(xb, sizeof(xb), 0x40)),
                     static_cast<unsigned long long>(Qword(xb, sizeof(xb), 0x48)),
                     static_cast<unsigned long long>(Qword(xb, sizeof(xb), 0x60)),
                     static_cast<unsigned long long>(Qword(xb, sizeof(xb), 0x68)));
        out += b;
        return true;
    }, walkDiag);
    std::snprintf(b, sizeof(b), "],\"total\":%d,\"listed\":%d,\"wrote\":%d,\"hist\":{", total, listed, wrote);
    out += b;
    bool hfirst = true;
    for (int i = 0; i < 0xC0 / 4; ++i) {
        if (!hist[i]) continue;
        std::snprintf(b, sizeof(b), "%s\"%x\":%d", hfirst ? "" : ",", i * 4, hist[i]);
        hfirst = false;
        out += b;
    }
    out += "},\"samples\":[";
    out += samples;
    while (!out.empty() && out.back() == ',') out.pop_back();
    out += "]}";
    body = out;
    return true;
}

bool LuaBridge::StackWriteJson(uint64_t threadEnc, int level, int index, const std::string& kind,
                               const std::string& hexBytes, double num, bool booleanVal, std::string& body,
                               std::string& diag) {
    if (!state_) {
        if (!Locate(diag)) return false;
    }
    uint64_t base = 0, top = 0;
    uint64_t threadPtr = 0;
    if (!LocateStackFrame(threadEnc, "tiDebugSetstack", level, base, top, diag, &threadPtr)) return false;
    uint64_t threadGlobal = 0;
    if (threadPtr) Read(threadPtr + 0x20, &threadGlobal, 8);
    if (index < 1 || index > 1000) { diag = "setstack: bad index"; return false; }
    const uint64_t addr = base + static_cast<uint64_t>(index - 1) * kTValueSize;
    if (addr + kTValueSize > top) { diag = "setstack: index out of range"; return false; }
    uint8_t tv[16] = {};
    if (kind == "s") {
        std::vector<uint8_t> bytes;
        auto hv = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return 0;
        };
        for (size_t i = 0; i + 1 < hexBytes.size(); i += 2)
            bytes.push_back(static_cast<uint8_t>((hv(hexBytes[i]) << 4) | hv(hexBytes[i + 1])));
        uint64_t strPtr = 0;
        bool found = false;
        std::vector<uint64_t> searchGlobals;
        if (threadGlobal) searchGlobals.push_back(threadGlobal);
        for (uint64_t g : ChainGlobals()) {
            if (g != threadGlobal) searchGlobals.push_back(g);
        }
        {
            char gb[256];
            std::snprintf(gb, sizeof(gb), "setstack search threadGlobal=0x%llx hostGlobal=0x%llx nglobals=%zu", (unsigned long long)threadGlobal, (unsigned long long)global_, searchGlobals.size());
            
        }
        for (size_t gi = 0; gi < searchGlobals.size(); ++gi) {
            uint64_t g = searchGlobals[gi];
            if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                    if (tt != 5) return true;
                    if (size < 0x18) return true;
                    uint32_t len = 0;
                    std::memcpy(&len, data + 0x14, 4);
                    if (len != bytes.size()) return true;
                    if (0x18 + size_t(len) <= size) {
                        if (len == 0 || std::memcmp(data + 0x18, bytes.data(), len) == 0) {
                            strPtr = gco;
                            found = true;
                            return false;
                        }
                    } else {
                        std::string s(len, '\0');
                        if (Read(gco + 0x18, s.data(), len) &&
                            (len == 0 || std::memcmp(s.data(), bytes.data(), len) == 0)) {
                            strPtr = gco;
                            found = true;
                            return false;
                        }
                    }
                    return true;
                }, diag)) {
                if (found) break;
            }
            if (found) {
                char fb[160];
                std::snprintf(fb, sizeof(fb), "setstack string found gi=%zu g=0x%llx str=0x%llx", gi, (unsigned long long)g, (unsigned long long)strPtr);
                
                break;
            }
        }
        if (!found) { diag = "setstack: string not found in GC"; return false; }
        std::memcpy(tv, &strPtr, 8);
        int tt = 5;
        std::memcpy(tv + 12, &tt, 4);
    } else if (kind == "n") {
        std::memcpy(tv, &num, 8);
        int tt = 3;
        std::memcpy(tv + 12, &tt, 4);
    } else if (kind == "b") {
        int b = booleanVal ? 1 : 0;
        std::memcpy(tv, &b, 4);
        int tt = 1;
        std::memcpy(tv + 12, &tt, 4);
    } else if (kind == "nil") {
        int tt = 0;
        std::memcpy(tv + 12, &tt, 4);
    } else {
        diag = "setstack: bad kind";
        return false;
    }
    {
        char lb[256];
        std::snprintf(lb, sizeof(lb), "setstack level=%d idx=%d base=0x%llx top=0x%llx addr=0x%llx kind=%s", level, index,
                      (unsigned long long)base, (unsigned long long)top, (unsigned long long)addr, kind.c_str());
        
    }
    {
        uint8_t oldv[16] = {};
        Read(addr, oldv, sizeof(oldv));
        int ott = 0; std::memcpy(&ott, oldv + 12, 4);
        uint64_t oval = Qword(oldv, sizeof(oldv), 0);
        char ob[256];
        std::snprintf(ob, sizeof(ob), "setstack oldtt=%d val=0x%llx", ott, (unsigned long long)oval);
        
        if (ott == 5) {
            uint32_t len = 0;
            if (PlausiblePointer(oval, layout_.base) && Read(oval + 0x14, &len, 4) && len < 200) {
                std::string os(len, static_cast<char>(0));
                if (Read(oval + 0x18, os.data(), len)) {
                    std::string o2 = "setstack oldstr=" + os;
                    
                }
            }
        }
    }
    if (!Write(addr, tv, sizeof(tv))) { diag = "setstack: write failed"; return false; }
    body = "{\"ok\":true}";
    return true;
}

bool LuaBridge::FillGc(const std::string& token, uint64_t capacity, bool includeTables, uint64_t& filled,
                       std::string& diag, uintptr_t* outArray, uint64_t findPtr, int64_t* outFindIndex,
                       const std::string& encToken, uint64_t encCapacity) {
    filled = 0;
    if (outFindIndex) *outFindIndex = -1;
    if (token.empty() || token.size() > 512 || capacity < 16 || capacity > 20000000ULL) {
        diag = "invalid fill request";
        return false;
    }
    struct Candidate {
        uintptr_t table;
        uintptr_t array;
        int sizeArray;
    };
    auto findCarrier = [&](const std::string& tok, uint64_t cap, uintptr_t& tableOut, uintptr_t& arrayOut,
                           int& sizeOut) -> bool {
        uintptr_t stringAddr = 0;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTString)) return true;
                if (size < 0x18) return true;
                uint32_t len = 0;
                std::memcpy(&len, data + 0x14, 4);
                if (len != tok.size()) return true;
                if (0x18 + size_t(len) <= size) {
                    if (std::memcmp(data + 0x18, tok.data(), len) == 0) {
                        stringAddr = gco;
                        return false;
                    }
                } else {
                    std::string text(len, '\0');
                    if (Read(gco + 0x18, text.data(), text.size()) && text == tok) {
                        stringAddr = gco;
                        return false;
                    }
                }
                return true;
            }, diag)) {
            return false;
        }
        if (!stringAddr) {
            diag = "carrier token string not found";
            return false;
        }
        std::vector<Candidate> candidates;
        if (!WalkGc([&](uintptr_t gco, int tt, const uint8_t* data, size_t size) {
                if (tt != static_cast<int>(kLuaTTable)) return true;
                if (size < kLuaTableSize) return true;
                int sizeArray = 0;
                std::memcpy(&sizeArray, data + 0x08, 4);
                if (static_cast<uint64_t>(sizeArray) != cap) return true;
                uintptr_t array = 0;
                std::memcpy(&array, data + 0x28, 8);
                if (!PlausiblePointer(array, layout_.base)) return true;
                candidates.push_back({gco, array, sizeArray});
                return true;
            }, diag)) {
            return false;
        }
        for (const Candidate& candidate : candidates) {
            uint8_t slot[kTValueSize] = {};
            if (!Read(candidate.array, slot, sizeof(slot))) continue;
            int ttSlot = 0;
            std::memcpy(&ttSlot, slot + 0x0c, 4);
            if (ttSlot == static_cast<int>(kLuaTString) && Qword(slot, sizeof(slot), 0) == stringAddr) {
                tableOut = candidate.table;
                arrayOut = candidate.array;
                sizeOut = candidate.sizeArray;
                return true;
            }
        }
        diag = "carrier table not found (candidates=" + std::to_string(candidates.size()) + ")";
        return false;
    };
    uintptr_t tableAddr = 0, arrayAddr = 0;
    int arraySize = 0;
    if (!findCarrier(token, capacity, tableAddr, arrayAddr, arraySize)) return false;

    uintptr_t encTableAddr = 0, encArrayAddr = 0;
    int encArraySize = 0;
    const bool wantEnc = !encToken.empty() && encCapacity >= capacity * 2;
    if (wantEnc && !findCarrier(encToken, encCapacity, encTableAddr, encArrayAddr, encArraySize)) return false;

    std::vector<uint8_t> buffer;
    std::vector<uint8_t> encBuffer;
    buffer.reserve(static_cast<size_t>(capacity / 2) * kTValueSize);
    auto pushNum = [&](double value) {
        uint8_t slot[kTValueSize] = {};
        std::memcpy(slot, &value, 8);
        int tt = 3;
        std::memcpy(slot + 0x0c, &tt, 4);
        encBuffer.insert(encBuffer.end(), slot, slot + kTValueSize);
    };
    auto appendSlot = [&](uint64_t value, int tt, bool hasEnc, uint64_t enc) {
        if (buffer.size() / kTValueSize >= capacity) return;
        if (findPtr && value == findPtr && outFindIndex && *outFindIndex < 0) {
            *outFindIndex = static_cast<int64_t>(buffer.size() / kTValueSize) + 2;
        }
        uint8_t slot[kTValueSize] = {};
        std::memcpy(slot, &value, 8);
        std::memcpy(slot + 0x0c, &tt, 4);
        buffer.insert(buffer.end(), slot, slot + kTValueSize);
        if (wantEnc) {
            if (hasEnc) {
                pushNum(static_cast<double>(static_cast<uint32_t>(enc >> 32)));
                pushNum(static_cast<double>(static_cast<uint32_t>(enc & 0xffffffffULL)));
            } else {
                pushNum(0.0);
                pushNum(0.0);
            }
        }
    };
    const uint64_t primary = global_;
    for (uint64_t g : ChainGlobals()) {
        const bool isPrimary = (g == primary);
        uint64_t keys[8] = {};
        uint8_t active = 0;
        bool haveKey = false;
        if (!isPrimary) {
            haveKey = Read(g + kGcPtrEncKeys, keys, sizeof(keys)) && Read(g + kGcPtrEncActive, &active, 1);
        }
        auto encode = [&](uint64_t ptr) -> uint64_t {
            if (!haveKey || !active) return ptr;
            const uint64_t mask = 0xffffffffULL;
            uint64_t l0 = ptr & mask;
            uint64_t r0 = ptr >> 32;
            for (int i = 0; i < 4; ++i) {
                const uint64_t f = SipHash24(keys[i * 2 + 0], keys[i * 2 + 1], static_cast<uint32_t>(r0)) & mask;
                const uint64_t rnext = l0 ^ f;
                l0 = r0;
                r0 = rnext;
            }
            return (r0 << 32) | l0;
        };
        if (!WalkGcFor(g, [&](uintptr_t gco, int tt, const uint8_t* data, size_t) {
                if (IsDeadObject(g, data)) return true;
                if (tt == 7) {
                    if (isPrimary) {
                        appendSlot(gco, 7, false, 0);
                    } else {
                        appendSlot(gco, 2, true, encode(gco));
                    }
                } else if (isPrimary && includeTables && (tt == 6 || tt == 8)) {
                    appendSlot(gco, tt, false, 0);
                }
                return true;
            }, diag)) {
            return false;
        }
    }
    if (buffer.empty()) {
        diag = "no GC objects collected";
        return false;
    }
    const size_t slots = buffer.size() / kTValueSize;
    if (slots > static_cast<size_t>(arraySize)) {
        diag = "carrier array too small (" + std::to_string(slots) + ">" + std::to_string(arraySize) + ")";
        return false;
    }
    if (wantEnc && encBuffer.size() > static_cast<size_t>(encArraySize) * kTValueSize) {
        diag = "enc carrier too small";
        return false;
    }
    DisableGcForRawWrite();
    if (!Write(arrayAddr, buffer.data(), buffer.size())) {
        diag = "carrier array write failed";
        return false;
    }
    if (wantEnc && !Write(encArrayAddr, encBuffer.data(), encBuffer.size())) {
        diag = "enc array write failed";
        return false;
    }
    BarrierCarrierTable(tableAddr);
    filled = slots;
    if (outArray) *outArray = arrayAddr;
    return true;
}

bool LuaBridge::ClosureDebugJson(uint64_t targetEnc, uint64_t rawTarget, std::string& body, std::string& diag) {
    if (!state_) { if (!Locate(diag)) return false; }
    uint64_t closure = 0;
    if (rawTarget) closure = rawTarget;
    else {
        uint64_t decoded = 0;
        std::string d2;
        if (DecodeHostPointer(targetEnc, decoded, d2)) {
            uint8_t h1[8] = {};
            if (Read(decoded, h1, sizeof(h1)) && h1[0] == 7 && h1[5] == 0) closure = decoded;
        }
        if (!closure && PlausiblePointer(targetEnc, layout_.base)) {
            uint8_t h2[8] = {};
            if (Read(targetEnc, h2, sizeof(h2)) && h2[0] == 7 && h2[5] == 0) closure = targetEnc;
        }
        if (!closure) { diag = "cannot resolve closure pointer"; return false; }
    }
    uint8_t hdr[8] = {};
    if (!Read(closure, hdr, sizeof(hdr)) || hdr[0] != 7 || hdr[5] != 0) {
        diag = "target is not a Lua closure";
        return false;
    }
    uint64_t proto = 0;
    if (!Read(closure + 0x18, &proto, sizeof(proto)) || !PlausiblePointer(proto, layout_.base)) {
        diag = "cannot read closure proto";
        return false;
    }
    uint8_t ph[0xC0] = {};
    if (!ReadProtoHeader(0, proto, ph)) {
        diag = "cannot read proto header";
        return false;
    }
    auto& caches = ThreadGcCache();
    auto cit = caches.find(global_);
    GcCache emptyCache;
    auto& cache = cit != caches.end() ? cit->second : emptyCache;
    auto jsonEscape = [](const std::string& in) {
        std::string out;
        for (unsigned char c : in) {
            if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back((char)c); }
            else if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); out += buf; }
            else out.push_back((char)c);
        }
        return out;
    };
    auto emitValue = [&](const uint8_t* tv, std::string& out) {
        int tt = 0;
        std::memcpy(&tt, tv + 0x0c, 4);
        if (tt == 0 || tt == 4) { out += "\"__NIL__\""; return; }
        if (tt == 3) {
            double d = 0;
            std::memcpy(&d, tv, 8);
            if (d != d) out += "\"__NIL__\"";
            else { char buf[64]; std::snprintf(buf, sizeof(buf), "%.17g", d); out += buf; }
        } else if (tt == 1) {
            int b = 0; std::memcpy(&b, tv, 4);
            out += b ? "true" : "false";
        } else if (tt == 5) {
            uint64_t ptr = 0; std::memcpy(&ptr, tv, 8);
            uint64_t keys[8] = {}; uint8_t active = 0;
            if (Read(global_ + kGcPtrEncKeys, keys, sizeof(keys)) &&
                Read(global_ + kGcPtrEncActive, &active, 1) && active) {
                for (int i = 0; i < 8 && !PlausiblePointer(ptr, layout_.base); ++i) {
                    uint64_t k[8] = {}; uint8_t a = 0;
                    if (Read(ChainGlobals()[i % ChainGlobals().size()] + kGcPtrEncKeys, k, sizeof(k)) &&
                        Read(ChainGlobals()[i % ChainGlobals().size()] + kGcPtrEncActive, &a, 1))
                        ptr = DecodeEncWith(ptr, k, a != 0);
                }
            }
            std::string text;
            if (PlausiblePointer(ptr, layout_.base) && LookupCachedString(cache, ptr, text)) {
                out += "\"" + jsonEscape(text) + "\"";
            } else out += "null";
        } else if (tt == 7 || tt == 6 || tt == 8 || tt == 9) {
            // Function/table/userdata/thread upvalues: return their pointer so
            // the Luau layer can resolve the exact live object by identity.
            uint64_t ptr = 0; std::memcpy(&ptr, tv, 8);
            uint64_t keys[8] = {}; uint8_t active = 0;
            if (Read(global_ + kGcPtrEncKeys, keys, sizeof(keys)) &&
                Read(global_ + kGcPtrEncActive, &active, 1) && active) {
                auto globals = ChainGlobals();
                for (size_t i = 0; i < globals.size() && i < 8 && !PlausiblePointer(ptr, layout_.base); ++i) {
                    uint64_t k[8] = {}; uint8_t a = 0;
                    if (Read(globals[i] + kGcPtrEncKeys, k, sizeof(k)) &&
                        Read(globals[i] + kGcPtrEncActive, &a, 1))
                        ptr = DecodeEncWith(ptr, k, a != 0);
                }
            }
            char buf[48];
            std::snprintf(buf, sizeof(buf), "\"__FN__%llx\"", static_cast<unsigned long long>(ptr));
            out += buf;
        } else {
            out += "null";
        }
    };

    body = "{";
    uint64_t kAddr = 0;
    int sizek = 0;
    std::memcpy(&kAddr, ph + 0x48, sizeof(kAddr));
    std::memcpy(&sizek, ph + 0xA4, 4);
    body += "\"constants\":[";
    if (sizek > 0 && sizek <= 100000 && PlausiblePointer(kAddr, layout_.base)) {
        std::vector<uint8_t> kbuf(static_cast<size_t>(sizek) * 16);
        if (Read(kAddr, kbuf.data(), kbuf.size())) {
            for (int i = 0; i < sizek; ++i) {
                if (i) body += ',';
                emitValue(kbuf.data() + static_cast<size_t>(i) * 16, body);
            }
        }
    }
    body += "],\"upvalues\":[";
    uint8_t nup = hdr[6];
    if (nup > 64) nup = 0;
    if (nup) {
        std::vector<uint8_t> ubuf(static_cast<size_t>(nup) * 16);
        if (Read(closure + 0x20, ubuf.data(), ubuf.size())) {
            for (int i = 0; i < nup; ++i) {
                if (i) body += ',';
                const uint8_t* tv = ubuf.data() + static_cast<size_t>(i) * 16;
                int utt = 0;
                std::memcpy(&utt, tv + 0x0c, 4);
                if (utt == 15) {
                    uint64_t upv = 0, vptr = 0;
                    std::memcpy(&upv, tv, 8);
                    uint8_t val[16] = {};
                    if (PlausiblePointer(upv, layout_.base) && Read(upv + 0x8, &vptr, 8) &&
                        PlausiblePointer(vptr, layout_.base) && Read(vptr, val, 16)) {
                        emitValue(val, body);
                    } else body += "null";
                } else emitValue(tv, body);
            }
        }
    }
    body += "],";
    // decode XOR-encoded debugname/source (Roblox patched Luau)
    uint64_t dbgEnc = 0, srcEnc = 0;
    std::memcpy(&dbgEnc, ph + 0x40, sizeof(dbgEnc));
    std::memcpy(&srcEnc, ph + 0x68, sizeof(srcEnc));
    uint64_t dbgAddr = (proto + 0x40) + dbgEnc;
    uint64_t srcAddr = (proto + 0x68) ^ srcEnc;
    std::string nm, src;
    if (PlausiblePointer(dbgAddr, layout_.base)) LookupCachedString(cache, dbgAddr, nm);
    if (PlausiblePointer(srcAddr, layout_.base)) LookupCachedString(cache, srcAddr, src);
    int32_t linedefined = 0;
    std::memcpy(&linedefined, ph + 0xA0, 4);
    body += "\"name\":\"" + jsonEscape(nm) + "\",\"source\":\"" + jsonEscape(src) +
            "\",\"linedefined\":" + std::to_string(linedefined) + "}";
    return true;
}
}  
