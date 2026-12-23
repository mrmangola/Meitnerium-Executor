// Built by C-Master
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <map>
#include <unordered_map>
#include <vector>

#include "memory.h"

namespace exeki {



class LuaBridge {
  public:
    LuaBridge(RobloxProcess& process, RobloxLayout& layout);

    bool Locate(std::string& diag);
    bool Ready() const { return state_ != 0; }
    void BeginRequest();

    uintptr_t scriptContext() const { return scriptContext_; }
    uintptr_t state() const { return state_; }
    uintptr_t global() const { return global_; }
    uintptr_t mainthread() const { return mainthread_; }

    bool Read(uintptr_t addr, void* out, size_t size);
    bool Write(uintptr_t addr, const void* data, size_t size);
    uint64_t ReadQword(uintptr_t addr);
    bool WriteQword(uintptr_t addr, uint64_t value);

    
    
    bool WalkGc(const std::function<bool(uintptr_t gco, int tt, const uint8_t* data, size_t size)>& visitor,
                std::string& diag);
    bool GcStatsJson(std::string& body, std::string& diag);
    
    
    bool ScanVmsJson(std::string& body, std::string& diag);
    
    bool FindNamedClosures(const std::string& name, std::string& body, std::string& diag);
    
    bool EncodePointerJson(uint64_t global, uint64_t ptr, std::string& body, std::string& diag);
    
    bool FindEncodedClosure(uint64_t enc, std::string& body, std::string& diag);
    bool SetGcDisabledJson(bool disable, std::string& body, std::string& diag);
    bool SyncPtrKeyJson(std::string& body, std::string& diag);
    bool RestorePtrKeyJson(std::string& body, std::string& diag);
    
    
    bool ProbeToken(const std::string& token, std::string& body, std::string& diag);
    
    
    bool DecodeHostPointer(uint64_t enc, uint64_t& ptr, std::string& diag);

    bool FilterFuncsText(const std::string& name, const std::string& constSpec, const std::string& upSpec, const std::string& token, uint64_t capacity, std::string& body, std::string& diag);
    bool SetReadonlyJson(const std::string& token, bool readonly, std::string& body, std::string& diag);
    bool FilterTablesJson(const std::string& keysSpec, const std::string& valsSpec, const std::string& kvSpec, uint64_t metatablePtr, const std::string& mtToken, const std::string& token, uint64_t capacity, std::string& body, std::string& diag);
    bool ForeignNamesText(std::string& body, std::string& diag);
    bool FindClosureJson(uint64_t childPtr, const std::string& token, uint64_t capacity, std::string& body, std::string& diag);
    // Read real closure constants/upvalues for UNC debug APIs.
    bool ClosureDebugJson(uint64_t targetEnc, uint64_t rawTarget, std::string& body, std::string& diag);

    bool HookClosureJson(const std::string& action, uint64_t targetEnc, uint64_t rawTarget, uint64_t envEnc, uint64_t dispatcherEnc, std::string& body, std::string& diag);
    bool FunctionHashJson(uint64_t targetEnc, uint64_t rawPtr, std::string& body, std::string& diag);
    bool StackReadJson(uint64_t threadEnc, int level, uint64_t poolEnc, std::string& body, std::string& diag);
    bool StackWriteJson(uint64_t threadEnc, int level, int index, const std::string& kind, const std::string& hexBytes, double num, bool booleanVal, std::string& body, std::string& diag);
    
    
    bool ThreadsJson(uint32_t setIdentity, uint64_t setCapabilities, bool apply, std::string& body, std::string& diag);

    bool FillGc(const std::string& token, uint64_t capacity, bool includeTables, uint64_t& filled,
                std::string& diag, uintptr_t* outArray = nullptr, uint64_t findPtr = 0,
                int64_t* outFindIndex = nullptr, const std::string& encToken = std::string(),
                uint64_t encCapacity = 0);

  private:
    struct GcCache {
        struct Object {
            uint64_t addr;
            int tt;
            uint32_t offset;
            uint32_t size;
        };
        std::vector<Object> objects;
        std::vector<uint8_t> arena;
        uint64_t pageCount = 0;
        uint64_t busySum = 0;
        uint8_t gcState = 0;
        uint8_t currentWhite = 0;
        bool stringsBuilt = false;
        std::unordered_map<uint64_t, std::string> strings;
        bool protosBuilt = false;
        std::unordered_map<uint64_t, uint32_t> protos;
    };
    struct ProtoExtra {
        uint8_t header[0xC0] = {};
        int sizek = 0;
        uint64_t kAddr = 0;
        std::vector<uint8_t> constants;
    };
    GcCache* GetGcCache(uintptr_t global, std::string& diag);
    void DisableGcForRawWrite();
    void BarrierCarrierTable(uintptr_t table);
    bool IsDeadObject(uint64_t global, const uint8_t* data);
    bool LookupCachedString(GcCache& cache, uint64_t ptr, std::string& out);
    bool ReadProtoHeader(uintptr_t global, uint64_t proto, uint8_t* hdr);
    static std::map<uint64_t, GcCache>& ThreadGcCache();
    static std::unordered_map<uint64_t, ProtoExtra>& ThreadProtoExtras();
    bool WalkGcFor(uintptr_t global,
                   const std::function<bool(uintptr_t, int, const uint8_t*, size_t)>& visitor,
                   std::string& diag);
    std::vector<uint64_t> ChainGlobals();
    bool ValidateState(uintptr_t addr, const uint8_t* buf, size_t size) const;
    bool LocateStackFrame(uint64_t threadEnc, const std::string& marker, int level, uint64_t& slotBase, uint64_t& slotTop, std::string& diag, uint64_t* resolvedThread = nullptr);
    bool TryChain(uint32_t outer, uint32_t inner, uintptr_t& outState);

    RobloxProcess& process_;
    RobloxLayout& layout_;
    uintptr_t scriptContext_ = 0;
    uintptr_t state_ = 0;
    uintptr_t global_ = 0;
    uintptr_t mainthread_ = 0;
    uint64_t lastPageCount_ = 0;
    uint64_t lastBusySum_ = 0;
    bool ptrKeySaved_ = false;
    int ptrKeyCount_ = 0;
    uint64_t ptrKeyBackupGlobals_[8] = {};
    uint64_t ptrKeyBackup_[8][8] = {};
    uint8_t ptrKeyActiveBackup_[8] = {};
    struct ClosureHookRec {
        uint8_t origHdr[4] = {};
        uint8_t hookHdr[4] = {};
        uint64_t origEnv = 0;
        uint64_t origProto = 0;
        uint64_t hookEnv = 0;
        uint64_t hookProto = 0;
        uint64_t remoteProto = 0;
    };
    std::map<uint64_t, ClosureHookRec> closureHooks_;
};

}  
