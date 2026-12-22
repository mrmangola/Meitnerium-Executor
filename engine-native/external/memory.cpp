// Built by C-Master
#include <cctype>
#include "memory.h"

#include <TlHelp32.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>

namespace exeki {

RuntimeOffsets& Offsets() {
    static RuntimeOffsets offsets;
    return offsets;
}

namespace {

constexpr uintptr_t kPlayerListManagerSpoof = 0x08;

void SkipJsonSpace(const std::string& text, size_t& pos) {
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n')) ++pos;
}

bool JsonKeyValuePos(const std::string& text, const char* key, size_t& valuePos) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        size_t p = pos + needle.size();
        SkipJsonSpace(text, p);
        if (p < text.size() && text[p] == ':') {
            ++p;
            SkipJsonSpace(text, p);
            valuePos = p;
            return true;
        }
        pos += needle.size();
    }
    return false;
}

bool JsonScalarText(const std::string& text, const char* key, std::string& out) {
    size_t pos = 0;
    if (!JsonKeyValuePos(text, key, pos) || pos >= text.size()) return false;
    if (text[pos] == '"') {
        ++pos;
        out.clear();
        while (pos < text.size() && text[pos] != '"') {
            if (text[pos] == '\\' && pos + 1 < text.size()) ++pos;
            out.push_back(text[pos++]);
        }
        return true;
    }
    size_t start = pos;
    while (pos < text.size() && text[pos] != ',' && text[pos] != '}' && text[pos] != ']' &&
           text[pos] != ' ' && text[pos] != '\t' && text[pos] != '\r' && text[pos] != '\n') ++pos;
    out = text.substr(start, pos - start);
    return !out.empty();
}

bool JsonOffset(const std::string& text, const char* key, uint64_t& out) {
    std::string token;
    if (!JsonScalarText(text, key, token)) return false;
    if (token.empty() || token[0] == '{' || token[0] == '[') return false;
    char* end = nullptr;
    const unsigned long long value = std::strtoull(token.c_str(), &end, 0);
    if (!end || end == token.c_str()) return false;
    out = static_cast<uint64_t>(value);
    return true;
}

bool JsonChainArray(const std::string& text, const char* key, std::vector<std::pair<uint32_t, uint32_t>>& out) {
    size_t pos = 0;
    if (!JsonKeyValuePos(text, key, pos) || pos >= text.size() || text[pos] != '[') return false;
    int depth = 0;
    std::vector<uint32_t> values;
    while (pos < text.size()) {
        const char c = text[pos];
        if (c == '[') {
            ++depth;
            ++pos;
            continue;
        }
        if (c == ']') {
            --depth;
            ++pos;
            if (depth <= 0) break;
            continue;
        }
        if (c == '"' || (c >= '0' && c <= '9') || c == '-') {
            std::string token;
            if (c == '"') {
                ++pos;
                while (pos < text.size() && text[pos] != '"') token.push_back(text[pos++]);
                if (pos < text.size()) ++pos;
            } else {
                while (pos < text.size() && text[pos] != ',' && text[pos] != ']' && text[pos] != '[' &&
                       text[pos] != ' ' && text[pos] != '\r' && text[pos] != '\n' && text[pos] != '\t') {
                    token.push_back(text[pos++]);
                }
            }
            char* end = nullptr;
            const unsigned long long v = std::strtoull(token.c_str(), &end, 0);
            if (end && end != token.c_str()) values.push_back(static_cast<uint32_t>(v));
            continue;
        }
        ++pos;
    }
    if (values.empty() || (values.size() % 2) != 0) return false;
    out.clear();
    for (size_t i = 0; i + 1 < values.size(); i += 2) out.emplace_back(values[i], values[i + 1]);
    return true;
}

uintptr_t ModuleBase(DWORD pid) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    uintptr_t base = 0;
    if (Module32FirstW(snapshot, &entry)) {
        base = reinterpret_cast<uintptr_t>(entry.modBaseAddr);
    }
    CloseHandle(snapshot);
    return base;
}

bool ValidPointer(uintptr_t value) {
    return value >= 0x10000 && value < 0x7FFFFFFFFFFFULL;
}

}  

RobloxProcess::~RobloxProcess() { Close(); }

bool RobloxProcess::Open(DWORD pid, std::string& error) {
    Close();
    pid_ = pid;
    handle_ = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                              PROCESS_QUERY_INFORMATION | SYNCHRONIZE,
                          FALSE, pid);
    if (!handle_) {
        error = "OpenProcess failed (" + std::to_string(GetLastError()) + ").";
        return false;
    }
    base_ = ModuleBase(pid);
    if (!base_) {
        error = "Could not resolve RobloxPlayerBeta.exe base address.";
        Close();
        return false;
    }
    return true;
}

bool RobloxProcess::IsAlive() const {
    if (!handle_) return false;
    return WaitForSingleObject(handle_, 0) == WAIT_TIMEOUT;
}

void RobloxProcess::Close() {
    if (handle_) {
        CloseHandle(handle_);
        handle_ = nullptr;
    }
    base_ = 0;
    pid_ = 0;
}

bool RobloxProcess::Read(uintptr_t addr, void* out, size_t size) const {
    if (!handle_ || !addr) return false;
    SIZE_T read = 0;
    return ReadProcessMemory(handle_, reinterpret_cast<LPCVOID>(addr), out, size, &read) &&
           read == size;
}

bool RobloxProcess::Write(uintptr_t addr, const void* data, size_t size) const {
    if (!handle_ || !addr) return false;
    SIZE_T written = 0;
    return WriteProcessMemory(handle_, reinterpret_cast<LPVOID>(addr), data, size, &written) &&
           written == size;
}

uint64_t RobloxProcess::ReadQword(uintptr_t addr) const {
    uint64_t value = 0;
    if (!Read(addr, &value, sizeof(value))) return 0;
    return value;
}

bool RobloxProcess::WriteQword(uintptr_t addr, uint64_t value) const {
    return Write(addr, &value, sizeof(value));
}

bool RobloxProcess::ReadBytes(uintptr_t addr, std::vector<uint8_t>& out, size_t size) const {
    out.resize(size);
    return size == 0 || Read(addr, out.data(), size);
}

std::string RobloxProcess::ReadString(uintptr_t addr) const {
    if (!ValidPointer(addr)) return {};
    uint8_t header[0x20] = {};
    if (!Read(addr, header, sizeof(header))) return {};
    uint64_t length = 0;
    std::memcpy(&length, header + 0x10, sizeof(length));
    if (length == 0 || length > 256) return {};
    std::string result;
    if (length <= 15) {
        result.assign(reinterpret_cast<const char*>(header), static_cast<size_t>(length));
    } else {
        uint64_t dataPtr = 0;
        std::memcpy(&dataPtr, header, sizeof(dataPtr));
        if (!ValidPointer(dataPtr)) return {};
        result.resize(static_cast<size_t>(length));
        if (!Read(dataPtr, result.data(), result.size())) return {};
    }
    for (unsigned char ch : result) {
        if (ch < 0x20 || ch > 0x7e) return {};
    }
    return result;
}

std::string RobloxProcess::InstanceName(uintptr_t inst) const {
    if (!ValidPointer(inst)) return {};
    uintptr_t namePtr = ReadQword(inst + Offsets().instance_name_ptr);
    if (!ValidPointer(namePtr)) return {};
    return ReadString(namePtr);
}

std::string RobloxProcess::ClassName(uintptr_t inst) const {
    if (!ValidPointer(inst)) return {};
    uintptr_t descriptor = ReadQword(inst + Offsets().class_descriptor);
    if (!ValidPointer(descriptor)) return {};
    uintptr_t namePtr = ReadQword(descriptor + Offsets().class_name_ptr);
    if (!ValidPointer(namePtr)) return {};
    return ReadString(namePtr);
}

std::vector<uintptr_t> RobloxProcess::Children(uintptr_t inst) const {
    std::vector<uintptr_t> result;
    if (!ValidPointer(inst)) return result;
    uintptr_t container = ReadQword(inst + Offsets().children_container);
    if (!ValidPointer(container)) return result;
    uint64_t start = ReadQword(container);
    uint64_t end = ReadQword(container + 8);
    if (!ValidPointer(start) || end <= start || end - start > 0x200000) return result;
    size_t count = static_cast<size_t>((end - start) / 16);
    if (count > 4000) count = 4000;
    std::vector<uint8_t> buffer;
    if (!ReadBytes(start, buffer, count * 16)) return result;
    result.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        uint64_t child = 0;
        std::memcpy(&child, buffer.data() + i * 16, sizeof(child));
        if (ValidPointer(child)) result.push_back(static_cast<uintptr_t>(child));
    }
    return result;
}

uintptr_t RobloxProcess::FindChildByName(uintptr_t parent, const std::string& name) const {
    for (uintptr_t child : Children(parent)) {
        if (InstanceName(child) == name) return child;
    }
    return 0;
}

uintptr_t RobloxProcess::FindChildByClass(uintptr_t parent, const std::string& cls) const {
    for (uintptr_t child : Children(parent)) {
        if (ClassName(child) == cls) return child;
    }
    return 0;
}

std::vector<uintptr_t> RobloxProcess::WalkModules(uintptr_t root) const {
    std::vector<uintptr_t> out;
    struct Frame {
        uintptr_t inst;
        int depth;
    };
    std::vector<Frame> stack;
    stack.push_back({root, 0});
    while (!stack.empty()) {
        Frame frame = stack.back();
        stack.pop_back();
        if (frame.depth > 8) continue;
        for (uintptr_t child : Children(frame.inst)) {
            std::string cls = ClassName(child);
            if (cls == "ModuleScript") {
                out.push_back(child);
            } else if (cls == "Folder" || cls == "Configuration") {
                stack.push_back({child, frame.depth + 1});
            }
        }
    }
    return out;
}

uintptr_t RobloxProcess::AllocRemote(size_t size) const {
    if (!handle_ || size == 0) return 0;
    void* remote = VirtualAllocEx(handle_, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    return reinterpret_cast<uintptr_t>(remote);
}

bool FindLayout(RobloxProcess& process, RobloxLayout& layout, std::string& error) {
    layout.pid = process.pid();
    layout.base = process.base();
    uintptr_t fake = process.ReadQword(layout.base + Offsets().fake_datamodel_pointer);
    if (!ValidPointer(fake)) {
        error = "FakeDataModel pointer not readable.";
        return false;
    }
    uintptr_t dataModel = process.ReadQword(fake + Offsets().real_datamodel);
    if (!ValidPointer(dataModel)) {
        error = "Real DataModel pointer not readable.";
        return false;
    }
    layout.dataModel = dataModel;
    layout.coreGui = process.FindChildByClass(dataModel, "CoreGui");
    if (!layout.coreGui) {
        error = "CoreGui not found under DataModel.";
        return false;
    }
    layout.robloxGui = process.FindChildByName(layout.coreGui, "RobloxGui");
    if (!layout.robloxGui) {
        error = "RobloxGui not found under CoreGui.";
        return false;
    }
    layout.modules = process.FindChildByName(layout.robloxGui, "Modules");
    if (!layout.modules) {
        error = "Modules folder not found.";
        return false;
    }
    layout.playerList = process.FindChildByName(layout.modules, "PlayerList");
    if (!layout.playerList) {
        error = "PlayerList folder not found.";
        return false;
    }
    layout.playerListManager = process.FindChildByName(layout.playerList, "PlayerListManager");
    if (!layout.playerListManager) {
        error = "PlayerListManager not found.";
        return false;
    }
    return true;
}

bool FindUnloadedModule(const RobloxProcess& process, uintptr_t coreGui, uintptr_t modules,
                        uintptr_t playerList, const std::set<uintptr_t>& used, uintptr_t& outModule,
                        std::string& outName) {
    auto isUnloaded = [&](uintptr_t m) {
        return !used.count(m) && process.ReadQword(m + 0x130) == 1 && process.ReadQword(m + 0x148) == 0;
    };
    
    
    
    auto looksSafe = [](const std::string& raw) {
        std::string n;
        n.reserve(raw.size());
        for (char c : raw) n.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        return n.find("jest") != std::string::npos || n.find("test") != std::string::npos ||
               n.find("mock") != std::string::npos || n.find("dummy") != std::string::npos ||
               n.find("storybook") != std::string::npos ||
               n.find("spec") != std::string::npos || n.find("fixture") != std::string::npos ||
               n.find("stub") != std::string::npos || n.find("fake") != std::string::npos;
    };
    auto collect = [&](uintptr_t root, std::vector<uintptr_t>& out, bool safeOnly) {
        if (!root) return;
        for (uintptr_t m : process.WalkModules(root)) {
            if (!isUnloaded(m)) continue;
            std::string nm = process.InstanceName(m);
            if (safeOnly && !looksSafe(nm)) continue;
            out.push_back(m);
        }
    };
    std::vector<uintptr_t> candidates;
    collect(playerList, candidates, true);
    for (uintptr_t m : candidates) {
        if (process.InstanceName(m) == "jest.config") {
            outModule = m;
            outName = "jest.config";
            return true;
        }
    }
    if (!candidates.empty()) {
        outModule = candidates.front();
        outName = process.InstanceName(outModule);
        return true;
    }
    std::vector<uintptr_t> fallback;
    collect(modules, fallback, true);
    if (!fallback.empty()) {
        outModule = fallback.front();
        outName = process.InstanceName(outModule);
        return true;
    }
    
    if (coreGui) {
        std::vector<uintptr_t> deep;
        std::set<uintptr_t> visited;
        struct Frame {
            uintptr_t inst;
            int depth;
            bool settings;
        };
        std::vector<Frame> stack;
        stack.push_back({coreGui, 0, false});
        size_t steps = 0;
        while (!stack.empty() && steps < 200000 && deep.size() < 128) {
            Frame frame = stack.back();
            stack.pop_back();
            ++steps;
            if (!frame.inst || frame.depth > 14 || !visited.insert(frame.inst).second) continue;
            const std::string cls = process.ClassName(frame.inst);
            const std::string name = process.InstanceName(frame.inst);
            const bool settings = frame.settings || name == "Settings" || name == "SettingsHub";
            if (cls == "ModuleScript" && !settings && looksSafe(name) && isUnloaded(frame.inst)) deep.push_back(frame.inst);
            for (uintptr_t child : process.Children(frame.inst)) {
                stack.push_back({child, frame.depth + 1, settings});
            }
        }
        if (!deep.empty()) {
            outModule = deep.front();
            outName = process.InstanceName(outModule);
            return true;
        }
    }
    return false;
}

bool FindInstancePath(const RobloxProcess& process, uintptr_t root, uintptr_t target,
                      std::vector<std::string>& path) {
    path.clear();
    if (!ValidPointer(root) || !ValidPointer(target)) return false;
    std::set<uintptr_t> visited;
    struct Frame {
        uintptr_t inst;
        size_t depth;
    };
    std::function<bool(uintptr_t, size_t)> dfs = [&](uintptr_t inst, size_t depth) -> bool {
        if (depth > 12 || !visited.insert(inst).second) return false;
        path.push_back(process.InstanceName(inst));
        if (inst == target) return true;
        for (uintptr_t child : process.Children(inst)) {
            if (dfs(child, depth + 1)) return true;
        }
        path.pop_back();
        return false;
    };
    return dfs(root, 0);
}

bool InjectBytecode(const RobloxProcess& process, uintptr_t module, const std::vector<uint8_t>& payload,
                    ModulePatch& patch, std::string& error) {
    if (!ValidPointer(module) || payload.empty()) {
        error = "Invalid module or payload.";
        return false;
    }
    patch = ModulePatch{};
    patch.module = module;
    patch.embedded = process.ReadQword(module + Offsets().module_bytecode);
    if (!ValidPointer(patch.embedded)) {
        error = "Module bytecode object not found.";
        return false;
    }
    patch.origPtr = process.ReadQword(patch.embedded + Offsets().bytecode_pointer);
    patch.origSize = process.ReadQword(patch.embedded + Offsets().bytecode_size);
    patch.origCapacity = process.ReadQword(patch.embedded + Offsets().bytecode_capacity);
    patch.origCapabilities = process.ReadQword(module + Offsets().module_capabilities);
    uintptr_t remote = process.AllocRemote(payload.size());
    if (!remote) {
        error = "VirtualAllocEx failed.";
        return false;
    }
    if (!process.Write(remote, payload.data(), payload.size())) {
        error = "WriteProcessMemory failed for bytecode.";
        return false;
    }
    if (!process.WriteQword(patch.embedded + Offsets().bytecode_pointer, remote) ||
        !process.WriteQword(patch.embedded + Offsets().bytecode_size, payload.size()) ||
        !process.WriteQword(patch.embedded + Offsets().bytecode_capacity, payload.size()) ||
        !process.WriteQword(module + Offsets().module_capabilities, 0x3FFFFFFF)) {
        error = "Failed to patch module bytecode fields.";
        return false;
    }
    return true;
}

void RestoreModule(const RobloxProcess& process, const ModulePatch& patch) {
    if (!patch.module || !patch.embedded) return;
    process.WriteQword(patch.embedded + Offsets().bytecode_pointer, patch.origPtr);
    process.WriteQword(patch.embedded + Offsets().bytecode_size, patch.origSize);
    process.WriteQword(patch.embedded + Offsets().bytecode_capacity, patch.origCapacity);
    process.WriteQword(patch.module + Offsets().module_capabilities, patch.origCapabilities);
}

bool ApplySpoof(const RobloxProcess& process, uintptr_t playerListManager, uintptr_t target,
                ModulePatch& patch, std::string& error) {
    if (!ValidPointer(playerListManager) || !ValidPointer(target)) {
        error = "Invalid spoof target.";
        return false;
    }
    if (!patch.spoofed) {
        patch.origSpoof = process.ReadQword(playerListManager + kPlayerListManagerSpoof);
        patch.spoofed = true;
    }
    if (!process.WriteQword(playerListManager + kPlayerListManagerSpoof, target)) {
        error = "Failed to apply PlayerListManager spoof.";
        return false;
    }
    return true;
}

void RevertSpoof(const RobloxProcess& process, uintptr_t playerListManager, ModulePatch& patch) {
    if (!patch.spoofed || !playerListManager) return;
    process.WriteQword(playerListManager + kPlayerListManagerSpoof, patch.origSpoof);
    patch.spoofed = false;
}

HWND FindRobloxWindow(DWORD pid) {
    struct Context {
        DWORD pid;
        HWND hwnd;
    } context{pid, nullptr};
    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
            auto* ctx = reinterpret_cast<Context*>(lparam);
            DWORD windowPid = 0;
            GetWindowThreadProcessId(hwnd, &windowPid);
            if (windowPid != ctx->pid || !IsWindowVisible(hwnd)) return TRUE;
            wchar_t title[256] = {};
            if (GetWindowTextW(hwnd, title, 256) <= 0) return TRUE;
            ctx->hwnd = hwnd;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&context));
    return context.hwnd;
}

void SendEscKey(HWND hwnd) {
    if (!hwnd) return;
    ShowWindow(hwnd, SW_SHOW);
    for (int attempt = 0; attempt < 20; ++attempt) {
        SetForegroundWindow(hwnd);
        if (GetForegroundWindow() == hwnd) break;
        Sleep(50);
    }
    Sleep(150);
    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_ESCAPE;
    inputs[0].ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_ESCAPE, 0));
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_ESCAPE;
    inputs[1].ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_ESCAPE, 0));
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

bool SetClipboardText(const std::string& utf8) {
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wideLen <= 0) return false;
    std::wstring wide(static_cast<size_t>(wideLen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), wideLen);
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool ok = false;
    if (global) {
        void* data = GlobalLock(global);
        if (data) {
            std::memcpy(data, wide.c_str(), bytes);
            GlobalUnlock(global);
            ok = SetClipboardData(CF_UNICODETEXT, global) != nullptr;
        }
        if (!ok) GlobalFree(global);
    }
    CloseClipboard();
    return ok;
}

bool LoadRuntimeOffsetsFromProfile(const std::string& path, std::string& error) {
    if (path.empty()) return true;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open profile: " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    RuntimeOffsets loaded;
    auto apply = [&](const char* key, uint64_t& field) {
        uint64_t value = 0;
        if (JsonOffset(text, key, value)) field = value;
    };
    
    
    uint64_t v = 0;
    if (JsonOffset(text, "fake_datamodel_pointer", v)) loaded.fake_datamodel_pointer = v;
    if (JsonOffset(text, "real_datamodel", v)) loaded.real_datamodel = v;
    if (JsonOffset(text, "children_container", v)) loaded.children_container = v;
    if (JsonOffset(text, "instance_name_ptr", v)) loaded.instance_name_ptr = v;
    if (JsonOffset(text, "class_descriptor", v)) loaded.class_descriptor = v;
    if (JsonOffset(text, "class_name_ptr", v)) loaded.class_name_ptr = v;
    if (JsonOffset(text, "module_bytecode", v)) loaded.module_bytecode = v;
    if (JsonOffset(text, "module_capabilities", v)) loaded.module_capabilities = v;
    if (JsonOffset(text, "bytecode_pointer", v)) loaded.bytecode_pointer = v;
    if (JsonOffset(text, "bytecode_size", v)) loaded.bytecode_size = v;
    if (JsonOffset(text, "bytecode_capacity", v)) loaded.bytecode_capacity = v;
    
    apply("global_state_gcdisabled", reinterpret_cast<uint64_t&>(loaded.global_state_gcdisabled));
    apply("global_state_gcgoal", reinterpret_cast<uint64_t&>(loaded.global_state_gcgoal));
    apply("global_state_gcstepmul", reinterpret_cast<uint64_t&>(loaded.global_state_gcstepmul));
    apply("global_state_gcstepsize", reinterpret_cast<uint64_t&>(loaded.global_state_gcstepsize));
    apply("global_state_allgcopages", reinterpret_cast<uint64_t&>(loaded.global_state_allgcopages));
    apply("global_state_allgcopages_cage", reinterpret_cast<uint64_t&>(loaded.global_state_allgcopages_cage));
    apply("global_state_taggedpagesets", reinterpret_cast<uint64_t&>(loaded.global_state_taggedpagesets));
    apply("global_state_taggedpageset_stride", reinterpret_cast<uint64_t&>(loaded.global_state_taggedpageset_stride));
    apply("global_state_taggedpageset_count", reinterpret_cast<uint64_t&>(loaded.global_state_taggedpageset_count));
    apply("global_state_mainthread", reinterpret_cast<uint64_t&>(loaded.global_state_mainthread));
    apply("global_state_ptrenckeynew", reinterpret_cast<uint64_t&>(loaded.global_state_ptrenckeynew));
    apply("global_state_ptrencactive", reinterpret_cast<uint64_t&>(loaded.global_state_ptrencactive));
    apply("global_state_gcstats", reinterpret_cast<uint64_t&>(loaded.global_state_gcstats));
    apply("lua_state_size", reinterpret_cast<uint64_t&>(loaded.lua_state_size));
    apply("lua_state_userdata", reinterpret_cast<uint64_t&>(loaded.lua_state_userdata));
    apply("lua_state_top", reinterpret_cast<uint64_t&>(loaded.lua_state_top));
    apply("lua_state_global", reinterpret_cast<uint64_t&>(loaded.lua_state_global));
    apply("lua_state_stack_last", reinterpret_cast<uint64_t&>(loaded.lua_state_stack_last));
    apply("lua_state_base", reinterpret_cast<uint64_t&>(loaded.lua_state_base));
    apply("lua_state_stack", reinterpret_cast<uint64_t&>(loaded.lua_state_stack));
    apply("lua_state_ci", reinterpret_cast<uint64_t&>(loaded.lua_state_ci));
    apply("lua_state_gt", reinterpret_cast<uint64_t&>(loaded.lua_state_gt));
    apply("lua_state_end_ci", reinterpret_cast<uint64_t&>(loaded.lua_state_end_ci));
    apply("lua_state_base_ci", reinterpret_cast<uint64_t&>(loaded.lua_state_base_ci));
    apply("gc_page_header_size", reinterpret_cast<uint64_t&>(loaded.gc_page_header_size));
    apply("gc_page_data_offset", reinterpret_cast<uint64_t&>(loaded.gc_page_data_offset));
    apply("gc_page_next", reinterpret_cast<uint64_t&>(loaded.gc_page_next));
    apply("gc_page_size", reinterpret_cast<uint64_t&>(loaded.gc_page_size));
    apply("gc_page_block_size", reinterpret_cast<uint64_t&>(loaded.gc_page_block_size));
    apply("gc_page_free_next", reinterpret_cast<uint64_t&>(loaded.gc_page_free_next));
    apply("gc_page_busy_blocks", reinterpret_cast<uint64_t&>(loaded.gc_page_busy_blocks));
    apply("gc_page_flags", reinterpret_cast<uint64_t&>(loaded.gc_page_flags));
    apply("gc_page_typed_data", reinterpret_cast<uint64_t&>(loaded.gc_page_typed_data));
    apply("tvalue_size", reinterpret_cast<uint64_t&>(loaded.tvalue_size));
    apply("tvalue_tag", reinterpret_cast<uint64_t&>(loaded.tvalue_tag));
    apply("table_array_size", reinterpret_cast<uint64_t&>(loaded.table_array_size));
    apply("table_array_ptr", reinterpret_cast<uint64_t&>(loaded.table_array_ptr));
    apply("table_size", reinterpret_cast<uint64_t&>(loaded.table_size));
    apply("tstring_len", reinterpret_cast<uint64_t&>(loaded.tstring_len));
    apply("tstring_data", reinterpret_cast<uint64_t&>(loaded.tstring_data));
    apply("closure_is_c", reinterpret_cast<uint64_t&>(loaded.closure_is_c));
    apply("closure_env", reinterpret_cast<uint64_t&>(loaded.closure_env));
    apply("closure_proto", reinterpret_cast<uint64_t&>(loaded.closure_proto));
    apply("closure_c_func", reinterpret_cast<uint64_t&>(loaded.closure_c_func));
    apply("closure_size", reinterpret_cast<uint64_t&>(loaded.closure_size));
    apply("proto_debugname_xor", reinterpret_cast<uint64_t&>(loaded.proto_debugname_xor));
    apply("proto_source_xor", reinterpret_cast<uint64_t&>(loaded.proto_source_xor));
    apply("proto_linedefined", reinterpret_cast<uint64_t&>(loaded.proto_linedefined));
    apply("scriptcontext_scan_outer_max", reinterpret_cast<uint64_t&>(loaded.scriptcontext_scan_outer_max));
    apply("scriptcontext_scan_inner_max", reinterpret_cast<uint64_t&>(loaded.scriptcontext_scan_inner_max));
    std::vector<std::pair<uint32_t, uint32_t>> chains;
    if (JsonChainArray(text, "scriptcontext_vm_chain", chains)) loaded.vm_chains = chains;
    Offsets() = loaded;
    return true;
}

}  
