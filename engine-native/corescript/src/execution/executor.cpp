#include "execution/executor.h"

#include <string>

// Static member definitions (single-definition rule)
bool ScriptExecutor::sInjected = false;
DWORD ScriptExecutor::sRobloxPid = 0;
uintptr_t ScriptExecutor::sCachedPLManager = 0;
uintptr_t ScriptExecutor::sCachedModules = 0;
uintptr_t ScriptExecutor::sCachedCoreGui = 0;
std::set<uintptr_t> ScriptExecutor::sUsedModules;
std::vector<uintptr_t> ScriptExecutor::sRemoteAllocs;
std::mutex ScriptExecutor::sStateMutex;
std::vector<ScriptExecutor::ModifiedModule> ScriptExecutor::sModifiedModules;
HANDLE ScriptExecutor::sLastProcessHandle = nullptr;
int ScriptExecutor::s_ModuleIndex = 0;

std::string ScriptExecutor::GetInitScript() {
    std::string initPart1 = R"LUA(
local HttpService = game:FindService("HttpService")
local CoreGui = game:GetService("CoreGui")

local SERVER = "http://127.0.0.1:9753"
local EXEC_NAME = "Syntax"

-- Clean up previous session if any
local existing = CoreGui:FindFirstChild(EXEC_NAME)
if existing then existing:Destroy() end
print("[INIT] Starting init script...")

-- Container setup
local container = Instance.new("Folder")
container.Name = EXEC_NAME
container.Parent = CoreGui

-- Anchor this module script to CoreGui to keep context alive
script.Parent = container
script.Name = "_init"

local lsContainer = Instance.new("Folder")
lsContainer.Name = "Loadstring"
lsContainer.Parent = container

task.spawn(function()
    pcall(function()
        game:GetService("StarterGui"):SetCore("SendNotification", {
            Title = EXEC_NAME .. " Executor",
            Text = "Successfully attached to game!",
            Icon = "rbxassetid://118289455769601",
            Duration = 10,
            Button1 = "OK"
        })
    end)
end)

-- HTTP helper using RequestInternal (CoreScript-only API)
local function SendRequest(options, timeout)
    local timeoutTime = timeout or 10
    local startTime = tick()
    local result = nil

    HttpService:RequestInternal(options):Start(function(success, response)
        response.Success = success
        result = response
    end)

    while not result do
        task.wait()
        if tick() - startTime > timeoutTime then
            return nil
        end
    end
    return result
end

-- Environment globals
local genv = {}
local Syntax = {}

function Syntax.loadstring(content, chunkName)
    if type(content) ~= "string" then return nil, "invalid argument #1 to 'loadstring'" end
    if content:sub(1,1) == "\0" or content:sub(1,1) == "\27" then return nil, "bytecode not supported" end
    
    local lsResult = SendRequest({
        Url = SERVER .. "/ls",
        Body = content,
        Method = "POST",
        Headers = {["Content-Type"] = "text/plain"}
    }, 10)

    if not lsResult or not lsResult.Success or lsResult.StatusCode ~= 200 then
        local err = lsResult and lsResult.Body or "Server unreachable"
        warn("[Loadstring] Compilation failed: " .. tostring(err))
        return nil, err
    end

    local data = HttpService:JSONDecode(lsResult.Body)
    local moduleParts = data.path
    
    local function resolve(parts)
        local cur = game
        local startIndex = 2
        if parts[1] ~= "game" and parts[1] ~= "Game" and parts[1] ~= "App" then
            startIndex = 1
        end

        for i = startIndex, #parts do
            local name = parts[i]
            local nextObj = cur:FindFirstChild(name)
            
            if not nextObj and cur == game then
                pcall(function() nextObj = game:GetService(name) end)
            end
            
            if not nextObj then
                for _, v in ipairs(cur:GetChildren()) do
                    if v.Name == name then
                        nextObj = v
                        break
                    end
                end
            end
            
            cur = nextObj
            if not cur then return nil end
        end
        return cur
    end

    local module = resolve(moduleParts)
    if not module or not module:IsA("ModuleScript") then
        return nil, "Failed to resolve loaded module: " .. table.concat(moduleParts, ".")
    end

    local env = genv

    local start = tick()
    while true do
        local ok, result = pcall(function() return require(module) end)
        
        if not ok then
            -- Fallback error logging if require actually errors
            if tick() - start > 1 then
                warn("[Loadstring] Error executing module: " .. tostring(result))
            end
        end

        if ok and type(result) == "table" and type(result[EXEC_NAME]) == "function" then
            local func = result[EXEC_NAME]
            setfenv(func, env)
            return func
        end
        if tick() - start > 5 then
            return nil, "Timeout waiting for require"
        end
        task.wait(0.1)
    end
end

function Syntax.request(options)
    assert(type(options) == "table", "invalid argument #1 to 'request'")
    assert(type(options.Url) == "string", "invalid option 'Url'")
    options.Method = options.Method or "GET"

    local reqHeaders = options.Headers or {}
    if not reqHeaders["User-Agent"] and not reqHeaders["user-agent"] then
        reqHeaders["User-Agent"] = "Syntax"
    end

    local result = SendRequest({
        Url = SERVER .. "/req",
        Body = HttpService:JSONEncode({
            url = options.Url,
            method = options.Method,
            headers = reqHeaders,
            body = options.Body or ""
        }),
        Method = "POST",
        Headers = {["Content-Type"] = "application/json"}
    }, 30)

    if not result or not result.Success then
        error("HTTP request failed", 2)
    end

    local data = HttpService:JSONDecode(result.Body)
    local status = type(data.StatusCode) == "number" and data.StatusCode or 0
    return {
        Success = status >= 200 and status < 300,
        StatusCode = status,
        StatusMessage = "OK",
        Body = data.Body or data.message or "",
        Headers = data.Headers or {}
    }
end

function Syntax.httpget(url)
    assert(type(url) == "string", "invalid argument #1 to 'HttpGet'")
    local resp = Syntax.request({Url = url, Method = "GET"})
    if not resp.Success then
        warn("[HttpGet] Error fetching " .. url .. " (Status: " .. tostring(resp.StatusCode) .. ")")
        warn("[HttpGet] Body: " .. tostring(resp.Body))
        error("HTTP request failed: " .. tostring(resp.StatusCode), 2)
    end
    return resp.Body
end

function Syntax.getgenv() return genv end
function Syntax.getrenv() return getfenv(0) end
function Syntax.identifyexecutor() return "Syntax", "1.0.0" end
function Syntax.getexecutorname() return "Syntax" end

-- Identity functions (return true identity 8 now that we are natively 8!)
function Syntax.getidentity() return 8 end
function Syntax.getthreadidentity() return 8 end
function Syntax.setthreadidentity(n) end
function Syntax.getthreadcontext() return 8 end

-- Global gethui container
local huiContainer = nil

-- We return a REAL Folder instance named "CoreGui" to prevent "Instance expected, got table" errors
function Syntax.gethui()
    if not huiContainer or not huiContainer.Parent then
        pcall(function()
            huiContainer = Instance.new("Folder")
            huiContainer.Name = "CoreGui" -- Spoofed name for security checks
            
            -- We MUST parent the GUI container to PlayerGui, NOT CoreGui!
            local playerGui = game:GetService("Players").LocalPlayer:WaitForChild("PlayerGui", 5)
            if playerGui then
                huiContainer.Parent = playerGui
            else
                huiContainer.Parent = game:GetService("CoreGui")
            end
        end)
    end
    return huiContainer
end

-- Install into genv
genv.loadstring = Syntax.loadstring
genv.request = Syntax.request
genv.http_request = Syntax.request
genv.http = { request = Syntax.request }
genv.HttpGet = Syntax.httpget
genv.httpget = Syntax.httpget
genv.getgenv = Syntax.getgenv
genv.getrenv = Syntax.getrenv
genv.identifyexecutor = Syntax.identifyexecutor
genv.getexecutorname = Syntax.getexecutorname
genv.getidentity = Syntax.getidentity
genv.getthreadidentity = Syntax.getthreadidentity
genv.setthreadidentity = Syntax.setthreadidentity
genv.getthreadcontext = Syntax.getthreadcontext
genv.gethui = Syntax.gethui

-- Ensure raw metatable access is unlocked for sandbox interactions
pcall(function() setreadonly(getrawmetatable(game), false) end)

-- Game proxy to intercept CoreGui and HTTP calls invisibly
local realGame = game
local realGetService = realGame.GetService
local gameProxy = setmetatable({}, {
    __index = function(_, k)
        if k == "HttpGet" or k == "httpget" then
            return function(_, url) return Syntax.httpget(url) end
        end
        if k == "CoreGui" then return Syntax.gethui() end
        if k == "GetService" or k == "getService" then
            return function(self, service)
                if service == "CoreGui" then return Syntax.gethui() end
                return realGetService(realGame, service)
            end
        end
        local ok, v = pcall(function() return realGame[k] end)
        if not ok then return nil end
        if type(v) == "function" then
            return function(_, ...) 
                -- We wrap function calls in pcall to suppress random errors 
                local args = {...}
                local success, result = pcall(function() return v(realGame, unpack(args)) end)
                return success and result or nil
            end
        end
        return v
    end,
    __newindex = function(_, k, v) pcall(function() realGame[k] = v end) end,
    __tostring = function() return tostring(realGame) end
})

local basenv = getfenv(print) or getfenv(0)
setmetatable(genv, {
    __index = basenv
})

genv.game = gameProxy
genv.Game = gameProxy
genv.workspace = basenv.workspace
genv.Workspace = basenv.Workspace
genv.script = nil

-- Store in shared
shared._rblx_genv = genv
shared._rblx_Null = Syntax
shared._rblx_http = SendRequest
shared._rblx_game_proxy = gameProxy

-- Cleanup signal: tell C++ to restore modules before server tears down
local function signalCleanup()
    pcall(function()
        SendRequest({Url = SERVER .. "/cleanup", Method = "POST", Body = "leave"}, 2)
    end)
end

-- Fire cleanup on server leave/teleport
pcall(function() game:BindToClose(function() signalCleanup() task.wait(0.5) end) end)
pcall(function() game.Close:Connect(signalCleanup) end)
pcall(function()
    game:GetPropertyChangedSignal("GameId"):Connect(signalCleanup)
end)
)LUA";

    std::string initPart2 = R"LUA(
print("[INIT] Environment ready")

-- ExecutionListener: polls C++ HTTP server for scripts to execute
print("[INIT] ExecutionListener started (HTTP polling)...")

while task.wait(0.1) do
    local ok, err = pcall(function()
        local result = SendRequest({
            Url = SERVER .. "/poll",
            Method = "GET"
        }, 2)

        if result and result.Success and result.StatusCode == 200 and result.Body and #result.Body > 0 then
            print("[EXEC] Got script (" .. #result.Body .. " bytes), compiling...")
            local fn, loadErr = Syntax.loadstring(result.Body)
            if fn then
                pcall(function() setfenv(fn, genv) end) -- ENFORCE SANDBOX ENVIRONMENT!
                task.spawn(fn)
            else
                warn("[EXEC] loadstring error: " .. tostring(loadErr))
            end
        end
    end)
    if not ok then
        warn("[EXEC] Listener error: " .. tostring(err))
    end
end
)LUA";
    return initPart1 + std::string(unc_payload) + initPart2;
}

int ScriptExecutor::Execute(HANDLE hProcess, uintptr_t base, uintptr_t dataModel,
                           const std::string& source, std::string& errorOut) {
    std::lock_guard<std::mutex> lock(sStateMutex);
    if (!hProcess) { errorOut = "Not connected"; return ERR_NOT_CONNECTED; }
    if (!dataModel) { errorOut = "No DataModel"; return ERR_NO_DATAMODEL; }

    // Cache navigation on first call
    if (!sCachedModules || !sCachedCoreGui) {
        std::cout << "[EXEC] Running CacheNavigation...\n";
        if (!CacheNavigation(hProcess, base, dataModel, errorOut)) return ERR_INJECT_FAILED;
    }

    // Ensure HTTP server is running and callback is set
    HttpServer::Start(
        FindUnloadedModule,
        []() { RestoreAllModules(); },
        [](uintptr_t moduleAddr, uintptr_t embeddedAddr, uintptr_t origPtr, uint64_t origSize, uint64_t origCaps, HANDLE h) {
            ModifiedModule m;
            m.moduleAddr = moduleAddr;
            m.embeddedAddr = embeddedAddr;
            m.originalBytecodePtr = origPtr;
            m.originalSize = origSize;
            m.originalCapabilities = origCaps;
            sModifiedModules.push_back(m);
            sLastProcessHandle = h;
        }
    );
    HttpServer::SetContext(hProcess, base, dataModel);

    // Phase 1: First execution — inject init script via SpoofWith
    if (!sInjected) {
        // Check for existing session recovery
        if (sCachedCoreGui && rblx::FindChildByName(hProcess, sCachedCoreGui, "Syntax")) {
            std::cout << "[EXEC] Existing Syntax session found in CoreGui — recovering...\n";
            sInjected = true;
        }

        if (!sInjected) {
            std::cout << "[EXEC] Applying RequireBypass to ScriptContext...\n";
            uintptr_t scriptContext = rblx::FindChildByClassName(hProcess, dataModel, "ScriptContext");
            if (scriptContext) {
                std::cout << "[EXEC] ScriptContext found, RequireBypass skipped (offset outdated).\n";
            } else {
                std::cout << "[EXEC] ScriptContext not found for RequireBypass.\n";
            }

            std::cout << "[EXEC] First execution — injecting init script...\n";
            std::string initSource = GetInitScript();
            int result = InjectViaSpoof(hProcess, initSource, "init", errorOut);
            if (result != SUCCESS) return result;
            sInjected = true;

            // Wait for init script to set up env and start listener
            std::cout << "[EXEC] Waiting for ExecutionListener to start...\n";
            bool ready = false;
            for (int i = 0; i < 60 && !ready; i++) {
                if (sCachedCoreGui && rblx::FindChildByName(hProcess, sCachedCoreGui, "Syntax")) {
                    ready = true;
                } else {
                    Sleep(100);
                }
            }
            if (!ready)
                std::cout << "[EXEC] Warning: init listener did not signal within 6s\n";
        }
    }

    // Phase 2: Queue user script for Lua to pick up via HTTP polling
    if (!source.empty()) {
        std::cout << "[EXEC] Queuing user script (" << source.size() << " bytes)...\n";
        HttpServer::QueueScript(source);
        std::cout << "[EXEC] Script queued — listener will pick it up\n";
    }
    return SUCCESS;
}

uintptr_t ScriptExecutor::FindCoreGui(HANDLE hProcess, uintptr_t base, uintptr_t dataModel) {
    uintptr_t result = rblx::FindChildByName(hProcess, dataModel, "CoreGui");
    if (result) return result;
    result = rblx::FindChildByClassName(hProcess, dataModel, "CoreGui");
    if (result) return result;

    const uintptr_t serviceListOffsets[] = {
        0x150, 0x158, 0x160, 0x168,
        0x170, 0x178, 0x180, 0x188,
        0x190, 0x198, 0x1A0, 0x1A8
    };

    for (auto off : serviceListOffsets) {
        uintptr_t listStart = ProcessScanner::Read<uintptr_t>(hProcess, dataModel + off);
        uintptr_t listEnd   = ProcessScanner::Read<uintptr_t>(hProcess, dataModel + off + 8);
        if (!listStart || !listEnd || listEnd <= listStart) continue;
        size_t count = (listEnd - listStart) / 8;
        if (count < 3 || count > 256) continue;
        for (size_t i = 0; i < count; i++) {
            uintptr_t svc = ProcessScanner::Read<uintptr_t>(hProcess, listStart + i * 8);
            if (svc < 0x10000 || svc > 0x7FFFFFFFFFFF) continue;
            uintptr_t cd = ProcessScanner::Read<uintptr_t>(hProcess, svc + offsets::Instance::ClassDescriptor);
            if (cd < 0x10000 || cd > 0x7FFFFFFFFFFF) continue;
            uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(hProcess, cd + offsets::Instance::ClassDescriptorToClassName);
            if (namePtr < 0x10000 || namePtr > 0x7FFFFFFFFFFF) continue;
            std::string cn = InternalReadString(hProcess, namePtr);
            if (cn == "CoreGui") {
                std::cout << "[NAV] CoreGui found via service list at DM+0x"
                          << std::hex << off << " index " << std::dec << i << "\n";
                return svc;
            }
        }
    }

    std::cout << "[NAV] All CoreGui strategies failed — dumping DM children:\n";

    // Print DataModel name and address for context
    std::string dmName = rblx::ReadInstanceName(hProcess, dataModel);
    std::cout << "  DataModel name=" << dmName << " addr=0x" << std::hex << dataModel << std::dec << "\n";

    auto children = rblx::GetChildren(hProcess, dataModel);
    if (children.empty()) {
        std::cout << "  GetChildren returned 0 children; dumping children pointer info:\n";
        uintptr_t ptr1 = ProcessScanner::Read<uintptr_t>(hProcess, dataModel + offsets::Instance::Children);
        std::cout << "    ptr1 (0x70) = 0x" << std::hex << ptr1 << std::dec << "\n";
        if (ptr1) {
            uintptr_t start1 = ProcessScanner::Read<uintptr_t>(hProcess, ptr1);
            uintptr_t end1 = ProcessScanner::Read<uintptr_t>(hProcess, ptr1 + offsets::Instance::ChildrenEnd);
            std::cout << "    SINGLE: start=0x" << std::hex << start1 << " end=0x" << end1 << std::dec << "\n";
            uintptr_t ptr2 = ProcessScanner::Read<uintptr_t>(hProcess, ptr1);
            uintptr_t start2 = 0, end2 = 0;
            if (ptr2 >= 0x10000 && ptr2 <= 0x7FFFFFFFFFFF) {
                start2 = ProcessScanner::Read<uintptr_t>(hProcess, ptr2);
                end2 = ProcessScanner::Read<uintptr_t>(hProcess, ptr2 + offsets::Instance::ChildrenEnd);
            }
            std::cout << "    DOUBLE: ptr2=0x" << std::hex << ptr2 << " start=0x" << start2 << " end=0x" << end2 << std::dec << "\n";
        }

        // Probe a wider set of alternate child offsets
        const uintptr_t childOffsets[] = { 0x50, 0x60, 0x68, 0x70, 0x78, 0x88, 0x98, 0xF8, 0x100, 0x108, 0x110, 0x118, 0x120 };
        for (auto off : childOffsets) {
            uintptr_t s = ProcessScanner::Read<uintptr_t>(hProcess, dataModel + off);
            uintptr_t e = ProcessScanner::Read<uintptr_t>(hProcess, dataModel + off + 8);
            if (!s || !e || e <= s) continue;
            if ((e - s) % 8 != 0) continue;
            size_t cCount = (e - s) / 8;
            if (cCount < 3 || cCount > 200000) continue;
            std::cout << "  Probe DM+0x" << std::hex << off << ": start=0x" << s << " end=0x" << e << " count=" << std::dec << cCount << "\n";
            size_t readCount = (std::min)(cCount, (size_t)50000);
            std::vector<uintptr_t> cand(readCount);
            if (!ProcessScanner::ReadMemory(hProcess, s, cand.data(), readCount * 8)) continue;
            for (size_t i = 0; i < readCount; i++) {
                uintptr_t c = cand[i];
                if (!c) continue;

                // Try to resolve candidate that may be tagged or indirect
                uintptr_t resolved = 0;

                if (rblx::IsValidInstance(hProcess, c)) {
                    resolved = c;
                }

                // Apply common low-bit masks (pointer tagging) and 48-bit mask
                if (!resolved) {
                    const uintptr_t masks[] = { ~((uintptr_t)0x7), ~((uintptr_t)0xF), ~((uintptr_t)0xFF), (uintptr_t)0x0000FFFFFFFFFFFFULL };
                    for (auto m : masks) {
                        uintptr_t mptr = c & m;
                        if (mptr >= 0x10000 && mptr <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, mptr)) {
                            resolved = mptr;
                            break;
                        }
                    }
                }

                // Try reading candidate as a wrapper and dereferencing common offsets
                if (!resolved) {
                    const uintptr_t probeOffsets[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64 };
                    for (auto po : probeOffsets) {
                        uintptr_t p = ProcessScanner::Read<uintptr_t>(hProcess, c + po);
                        uintptr_t pMasked = p & 0x0000FFFFFFFFFFFFULL;
                        if (p >= 0x10000 && p <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, p)) { resolved = p; break; }
                        if (pMasked >= 0x10000 && pMasked <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, pMasked)) { resolved = pMasked; break; }
                    }
                }

                // Try double-deref (and masked double-deref)
                if (!resolved) {
                    uintptr_t p1 = ProcessScanner::Read<uintptr_t>(hProcess, c);
                    uintptr_t p1m = p1 & 0x0000FFFFFFFFFFFFULL;
                    if (p1 >= 0x10000 && p1 <= 0x7FFFFFFFFFFF) {
                        uintptr_t p2 = ProcessScanner::Read<uintptr_t>(hProcess, p1);
                        uintptr_t p2m = p2 & 0x0000FFFFFFFFFFFFULL;
                        if (p2 >= 0x10000 && p2 <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, p2)) {
                            resolved = p2;
                        } else if (p2m >= 0x10000 && p2m <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, p2m)) {
                            resolved = p2m;
                        }
                    }
                }

                uintptr_t use = resolved ? resolved : c;
                std::string cc = rblx::ReadClassName(hProcess, use);
                std::string in = rblx::ReadInstanceName(hProcess, use);
                std::cout << "    [" << i << "] name=" << in << " class=" << cc << " addr=0x" << std::hex << use << std::dec;
                if (use != c) std::cout << " (resolved from 0x" << std::hex << c << ")" << std::dec;
                std::cout << "\n";
                if (cc == "CoreGui") {
                    std::cout << "[NAV] CoreGui found via fallback at DM+0x" << std::hex << off << std::dec << "\n";
                    return use;
                }
            }
        }
    }

    // If children present, list them
    for (uintptr_t child : children) {
        std::string cn = rblx::ReadClassName(hProcess, child);
        std::string nm = rblx::ReadInstanceName(hProcess, child);
        std::cout << "  name=" << nm << " class=" << cn
                  << " addr=0x" << std::hex << child << std::dec << "\n";
    }

    // Pattern-scan fallback: search for literal 'CoreGui' in module sections
    PatternScanner ps(hProcess, base);
    uintptr_t strAddr = ProcessScanner::FindStringInProcess(hProcess, "CoreGui");
    if (strAddr) {
        std::cout << "[NAV] Found literal 'CoreGui' at 0x" << std::hex << strAddr << std::dec << " (process-wide)\n";
        std::cout << "[NAV] after-found-literal (continuing)\n";

        // Diagnostic: dump nearby bytes for offline analysis when pointers not found
        const size_t dumpRange = 0x100;
        std::vector<uint8_t> nearby(dumpRange * 2 + 1);
        uintptr_t dumpStart = (strAddr > dumpRange) ? (strAddr - dumpRange) : strAddr;
        if (ProcessScanner::ReadMemory(hProcess, dumpStart, nearby.data(), nearby.size())) {
            std::cout << "[NAV] Hex dump around literal (addr=0x" << std::hex << dumpStart << "):\n";
            for (size_t i = 0; i < nearby.size(); i += 16) {
                std::cout << std::hex << (dumpStart + i) << ": ";
                for (size_t j = 0; j < 16 && i + j < nearby.size(); ++j) {
                    std::cout << std::setw(2) << std::setfill('0') << (int)nearby[i + j] << " ";
                }
                std::cout << std::dec << "\n";
            }
        } else {
            std::cout << "[NAV] Failed to read memory around literal for diagnostics\n";
        }

        // Find pointers to the string and convert to ClassDescriptor candidates
        auto ptrs = ProcessScanner::FindPointersInProcess(hProcess, strAddr, 4096, 30.0);
        std::cout << "[NAV] FindPointersInProcess returned " << ptrs.size() << " candidates\n";
        for (auto pointerAddr : ptrs) {
            uintptr_t cdCandidate = pointerAddr - offsets::Instance::ClassDescriptorToClassName;
            if (cdCandidate < 0x10000 || cdCandidate > 0x7FFFFFFFFFFF) continue;
            uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(hProcess, cdCandidate + offsets::Instance::ClassDescriptorToClassName);
            if (namePtr < 0x10000 || namePtr > 0x7FFFFFFFFFFF) continue;
            std::string name = InternalReadString(hProcess, namePtr);
            if (name != "CoreGui") continue;

            std::cout << "[NAV] Candidate ClassDescriptor at 0x" << std::hex << cdCandidate << std::dec << "\n";

            // Find instances referencing this class descriptor
            auto instPtrLocs = ProcessScanner::FindPointersInProcess(hProcess, cdCandidate, 8192, 30.0);
            for (auto loc : instPtrLocs) {
                // Probe nearby offsets in case pointers are stored in small wrapper structs
                for (int delta = -32; delta <= 32; delta += 8) {
                    intptr_t cand = (intptr_t)loc - (intptr_t)offsets::Instance::ClassDescriptor + delta;
                    if (cand < (intptr_t)0x10000 || cand > (intptr_t)0x7FFFFFFFFFFF) continue;
                    uintptr_t inst = (uintptr_t)cand;
                    if (!rblx::IsValidInstance(hProcess, inst)) continue;

                    std::string instName = rblx::ReadInstanceName(hProcess, inst);
                    std::string instClass = rblx::ReadClassName(hProcess, inst);

                    // Prefer instances that are actually named or classed correctly and parented under DataModel
                    uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
                    size_t depth = 0;
                    while (parent && parent != dataModel && depth < 20) {
                        parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                        depth++;
                    }
                    if (parent == dataModel && (instClass == "CoreGui" || instName == "CoreGui")) {
                        std::cout << "[NAV] CoreGui instance found @ 0x" << std::hex << inst << " name=" << instName << " class=" << instClass << std::dec << "\n";
                        return inst;
                    }
                }
            }
        }

        // If the global pointer scan found nothing, scan a small local region around the literal.
        if (ptrs.empty()) {
            std::cout << "[NAV] No global pointer candidates; scanning local region around literal\n";
            const intptr_t localRange = 0x400; // ±1KB window
            uintptr_t startLocal = (strAddr > (uintptr_t)localRange) ? (strAddr - localRange) : strAddr;
            uintptr_t endLocal = strAddr + localRange;
            for (uintptr_t probe = startLocal; probe <= endLocal; probe += 8) {
                uint64_t val = 0;
                if (!ProcessScanner::ReadMemory(hProcess, probe, &val, sizeof(val))) continue;

                const uint64_t masks[] = { ~((uint64_t)0x0), ~((uint64_t)0x7), ~((uint64_t)0xF), ~((uint64_t)0xFF), (uint64_t)0x0000FFFFFFFFFFFFULL };
                bool matched = false;
                for (auto m : masks) {
                    if ((val & m) == (uint64_t)strAddr) { matched = true; break; }
                }
                if (!matched) continue;

                std::cout << "[NAV-LOCAL] pointer-like value at 0x" << std::hex << probe << " -> 0x" << val << std::dec << "\n";

                // Treat this probe as a Name pointer location: inst = probe - Name
                uintptr_t instCand = probe - offsets::Instance::Name;
                if (instCand >= 0x10000 && instCand <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, instCand)) {
                    uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, instCand + offsets::Instance::Parent);
                    size_t depth = 0;
                    while (parent && parent != dataModel && depth < 20) {
                        parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                        depth++;
                    }
                    if (parent == dataModel) {
                        std::string instName = rblx::ReadInstanceName(hProcess, instCand);
                        std::string instClass = rblx::ReadClassName(hProcess, instCand);
                        if (instClass == "CoreGui" || instName == "CoreGui") {
                            std::cout << "[NAV-LOCAL] CoreGui instance via local name-pointer @ 0x" << std::hex << instCand << " name=" << instName << " class=" << instClass << std::dec << "\n";
                            return instCand;
                        }
                    }
                }

                // Treat this probe as a pointer inside a ClassDescriptor->Name (cdCandidate = probe - ClassDescriptorToClassName)
                uintptr_t cdCandidate2 = probe - offsets::Instance::ClassDescriptorToClassName;
                if (cdCandidate2 >= 0x10000 && cdCandidate2 <= 0x7FFFFFFFFFFF) {
                    uintptr_t namePtr2 = ProcessScanner::Read<uintptr_t>(hProcess, cdCandidate2 + offsets::Instance::ClassDescriptorToClassName);
                    if (namePtr2 >= 0x10000 && namePtr2 <= 0x7FFFFFFFFFFF) {
                        std::string nm2 = InternalReadString(hProcess, namePtr2);
                        if (nm2 == "CoreGui") {
                            std::cout << "[NAV-LOCAL] Candidate ClassDescriptor at 0x" << std::hex << cdCandidate2 << std::dec << "\n";

                            // Scan a small window around the probe for pointers to this class descriptor
                            const intptr_t instProbeRange = 0x500;
                            uintptr_t startInstProbe = (probe > (uintptr_t)instProbeRange) ? (probe - instProbeRange) : probe;
                            uintptr_t endInstProbe = probe + instProbeRange;
                            for (uintptr_t q = startInstProbe; q <= endInstProbe; q += 8) {
                                uint64_t vv = 0;
                                if (!ProcessScanner::ReadMemory(hProcess, q, &vv, sizeof(vv))) continue;
                                if (vv == cdCandidate2 || ((vv & ~((uint64_t)0x7)) == cdCandidate2) || ((vv & 0x0000FFFFFFFFFFFFULL) == cdCandidate2)) {
                                    uintptr_t instLoc = q - offsets::Instance::ClassDescriptor;
                                    if (instLoc >= 0x10000 && instLoc <= 0x7FFFFFFFFFFF && rblx::IsValidInstance(hProcess, instLoc)) {
                                        uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, instLoc + offsets::Instance::Parent);
                                        size_t depth = 0;
                                        while (parent && parent != dataModel && depth < 20) {
                                            parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                                            depth++;
                                        }
                                        if (parent == dataModel) {
                                            std::string instName = rblx::ReadInstanceName(hProcess, instLoc);
                                            std::cout << "[NAV-LOCAL] CoreGui instance via local ClassDescriptor @ 0x" << std::hex << instLoc << " name=" << instName << std::dec << "\n";
                                            return instLoc;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Additional fallback: find instances whose Name pointer points at the 'CoreGui' string
    std::cout << "[NAV] Entering name-pointer/inline scan for CoreGui\n";
    uintptr_t nameStr = ProcessScanner::FindStringInProcess(hProcess, "CoreGui");
    if (nameStr) {
        std::cout << "[NAV] Searching for instances with Name->'CoreGui'...\n";

        // 1) Locate std::string objects that contain the bytes 'CoreGui' (handles SSO and heap buffers)
        auto occs = ProcessScanner::FindStringOccurrencesInProcess(hProcess, "CoreGui", 4096, 30.0);
        for (auto occ : occs) {
            bool handledOcc = false;
            // Try scanning backward a small amount to find the containing std::string object
            for (int back = 0; back <= 64 && !handledOcc; ++back) {
                uintptr_t candObj = (occ > (uintptr_t)back) ? (occ - back) : 0;
                if (candObj < 0x10000 || candObj > 0x7FFFFFFFFFFF) continue;
                std::string s = ProcessScanner::ReadString(hProcess, candObj);
                if (s != "CoreGui") continue;

                handledOcc = true;
                std::cout << "[NAV] Found std::string object for 'CoreGui' @ 0x" << std::hex << candObj << std::dec << "\n";

                // Find pointers to this std::string object (these pointers are likely stored in Instance::Name fields)
                auto ptrsToObj = ProcessScanner::FindPointersInProcess(hProcess, candObj, 8192, 20.0);
                for (auto namePtrLoc : ptrsToObj) {
                    for (int delta2 = -32; delta2 <= 32; delta2 += 8) {
                        intptr_t candBase = (intptr_t)namePtrLoc - (intptr_t)offsets::Instance::Name + delta2;
                        if (candBase < (intptr_t)0x10000 || candBase > (intptr_t)0x7FFFFFFFFFFF) continue;
                        uintptr_t inst = (uintptr_t)candBase;
                        if (!rblx::IsValidInstance(hProcess, inst)) continue;

                        uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
                        size_t depth = 0;
                        while (parent && parent != dataModel && depth < 20) {
                            parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                            depth++;
                        }
                        if (parent == dataModel) {
                            std::cout << "[NAV] CoreGui instance found via std::string->pointer @ 0x" << std::hex << inst << std::dec << "\n";
                            return inst;
                        }
                    }
                }
            }
        }

        // 2) Fallback: explicit pointer references to the raw string address (heap-backed direct pointers)
        auto namePtrs = ProcessScanner::FindPointersInProcess(hProcess, nameStr, 8192, 30.0);
        for (auto namePtrLoc : namePtrs) {
            for (int delta2 = -32; delta2 <= 32; delta2 += 8) {
                intptr_t candBase = (intptr_t)namePtrLoc - (intptr_t)offsets::Instance::Name + delta2;
                if (candBase < (intptr_t)0x10000 || candBase > (intptr_t)0x7FFFFFFFFFFF) continue;
                uintptr_t inst = (uintptr_t)candBase;
                if (!rblx::IsValidInstance(hProcess, inst)) continue;

                uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
                size_t depth = 0;
                while (parent && parent != dataModel && depth < 20) {
                    parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                    depth++;
                }
                if (parent == dataModel) {
                    std::cout << "[NAV] CoreGui instance found via name-pointer @ 0x" << std::hex << inst << std::dec << "\n";
                    return inst;
                }
            }
        }

        // 3) Finally, broader inline SSO probing already present below (keeps parity with previous heuristics)
    }

    // Extra fallback: scan process for instances whose ClassName == 'CoreGui'
    std::cout << "[NAV] Performing global instance-scan for class 'CoreGui'...\n";
    InstanceWalker globalWalker(hProcess, base);
    auto classMatches = globalWalker.FindInstancesByClassName("CoreGui", 1024, 45.0);
    std::cout << "[NAV] global instance-scan returned " << classMatches.size() << " candidates\n";
    for (auto inst : classMatches) {
        uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
        size_t depth = 0;
        while (parent && parent != dataModel && depth < 20) {
            parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
            depth++;
        }
        if (parent == dataModel) {
            std::cout << "[NAV] CoreGui found via global instance-scan @ 0x" << std::hex << inst << std::dec << "\n";
            return inst;
        }
    }

    // Also try scanning by instance Name == 'CoreGui'
    std::cout << "[NAV] Performing global instance-name-scan for 'CoreGui'...\n";
    auto nameMatches = globalWalker.FindInstancesByName("CoreGui", 1024, 45.0);
    std::cout << "[NAV] global name-scan returned " << nameMatches.size() << " candidates\n";
    for (auto inst : nameMatches) {
        uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
        size_t depth = 0;
        while (parent && parent != dataModel && depth < 20) {
            parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
            depth++;
        }
        if (parent == dataModel) {
            std::cout << "[NAV] CoreGui found via global name-scan @ 0x" << std::hex << inst << std::dec << "\n";
            return inst;
        }
    }

    // Fallback: locate RobloxGui and climb to CoreGui (RobloxGui is typically a child under CoreGui)
    uintptr_t robloxStr = ProcessScanner::FindStringInProcess(hProcess, "RobloxGui");
    if (robloxStr) {
        std::cout << "[NAV] Searching for RobloxGui to locate CoreGui parent...\n";
        auto ptrs = ProcessScanner::FindPointersInProcess(hProcess, robloxStr, 2048, 20.0);
        for (auto pointerAddr : ptrs) {
            uintptr_t cdCandidate = pointerAddr - offsets::Instance::ClassDescriptorToClassName;
            if (cdCandidate < 0x10000 || cdCandidate > 0x7FFFFFFFFFFF) continue;
            uintptr_t namePtr = ProcessScanner::Read<uintptr_t>(hProcess, cdCandidate + offsets::Instance::ClassDescriptorToClassName);
            std::string name = InternalReadString(hProcess, namePtr);
            if (name != "RobloxGui") continue;

            auto instPtrLocs = ProcessScanner::FindPointersInProcess(hProcess, cdCandidate, 8192, 30.0);
            for (auto loc : instPtrLocs) {
                for (int delta = -32; delta <= 32; delta += 8) {
                    intptr_t cand = (intptr_t)loc - (intptr_t)offsets::Instance::ClassDescriptor + delta;
                    if (cand < (intptr_t)0x10000 || cand > (intptr_t)0x7FFFFFFFFFFF) continue;
                    uintptr_t inst = (uintptr_t)cand;
                    if (!rblx::IsValidInstance(hProcess, inst)) continue;

                    // Walk up parent chain to find CoreGui
                    uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, inst + offsets::Instance::Parent);
                    size_t steps = 0;
                    while (parent && steps < 10) {
                        std::string pName = rblx::ReadInstanceName(hProcess, parent);
                        std::string pClass = rblx::ReadClassName(hProcess, parent);
                        if (pName == "CoreGui" || pClass == "CoreGui") {
                            std::cout << "[NAV] CoreGui found as parent of RobloxGui @ 0x" << std::hex << parent << std::dec << "\n";
                            return parent;
                        }
                        parent = ProcessScanner::Read<uintptr_t>(hProcess, parent + offsets::Instance::Parent);
                        steps++;
                    }
                }
            }
        }
    }

    return 0;
}

bool ScriptExecutor::CacheNavigation(HANDLE hProcess, uintptr_t base, uintptr_t dataModel, std::string& errorOut) {
    sCachedCoreGui = FindCoreGui(hProcess, base, dataModel);
    if (!sCachedCoreGui) { errorOut = "CoreGui not found"; return false; }
    std::cout << "[NAV] CoreGui @ 0x" << std::hex << sCachedCoreGui << std::dec << "\n";

    uintptr_t robloxGui = rblx::FindChildByName(hProcess, sCachedCoreGui, "RobloxGui");
    if (!robloxGui) { errorOut = "RobloxGui not found"; return false; }

    sCachedModules = rblx::FindChildByName(hProcess, robloxGui, "Modules");
    if (!sCachedModules) { errorOut = "Modules not found"; return false; }

    uintptr_t playerList = rblx::FindChildByName(hProcess, sCachedModules, "PlayerList");
    if (!playerList) { errorOut = "PlayerList not found"; return false; }

    sCachedPLManager = rblx::FindChildByName(hProcess, playerList, "PlayerListManager");
    if (!sCachedPLManager) { errorOut = "PlayerListManager not found"; return false; }

    std::cout << "[NAV] PlayerListManager @ 0x" << std::hex << sCachedPLManager << std::dec << "\n";
    return true;
}

uintptr_t ScriptExecutor::FindUnloadedModule(HANDLE hProcess, std::string& outName) {
    if (!sCachedModules) return 0;
    
    std::vector<uintptr_t> validModules;

    auto trySearchFolder = [&](uintptr_t folder) {
        if (!folder) return;
        for (uintptr_t child : rblx::GetChildren(hProcess, folder)) {
            if (rblx::ReadClassName(hProcess, child) != "ModuleScript") continue;
            
            uint8_t loadedStatus = ProcessScanner::Read<uint8_t>(hProcess, child + 0x188);
            if (loadedStatus == 0x00) {
                uintptr_t parent = ProcessScanner::Read<uintptr_t>(hProcess, child + 0x68);
                if (parent && rblx::IsValidInstance(hProcess, parent)) {
                    uintptr_t parentOfParent = ProcessScanner::Read<uintptr_t>(hProcess, parent + 0x68);
                    if (parentOfParent && rblx::IsValidInstance(hProcess, parentOfParent)) {
                        validModules.push_back(child);
                    }
                }
            }
        }
    };

    // Scan all folders in Modules
    for (uintptr_t folder : rblx::GetChildren(hProcess, sCachedModules)) {
        trySearchFolder(folder);
        
        // Deep scan for nested folders (e.g., Common/Util)
        if (rblx::ReadClassName(hProcess, folder) == "Folder") {
            for (uintptr_t subfolder : rblx::GetChildren(hProcess, folder)) {
                trySearchFolder(subfolder);
            }
        }
    }
    
    if (validModules.empty()) {
        std::cout << "[WARN] No more unloaded modules found in CoreGui!\n";
        return 0;
    }

    uintptr_t selected = validModules[s_ModuleIndex % validModules.size()];
    s_ModuleIndex++;
    
    std::vector<std::string> pathParts;
    uintptr_t current = selected;
    while (current) {
        std::string name = rblx::ReadInstanceName(hProcess, current);
        pathParts.push_back(name);
        if (name == "CoreGui") break;
        current = ProcessScanner::Read<uintptr_t>(hProcess, current + offsets::Instance::Parent);
    }
    std::string fullPath;
    for (auto it = pathParts.rbegin(); it != pathParts.rend(); ++it) {
        fullPath += *it;
        if (it + 1 != pathParts.rend()) fullPath += ".";
    }
    outName = fullPath;
    
    sUsedModules.insert(selected);
    return selected;
}

int ScriptExecutor::InjectViaSpoof(HANDLE hProcess, const std::string& luaSource,
                                  const std::string& label, std::string& errorOut) {
    std::string targetName;
    uintptr_t targetModule = FindUnloadedModule(hProcess, targetName);
    if (!targetModule) { errorOut = "No init module found"; return ERR_INJECT_FAILED; }
    std::cout << "[INJECT-" << label << "] Target: " << targetName
              << " @ 0x" << std::hex << targetModule << std::dec << "\n";

    sUsedModules.insert(targetModule);

    // Wrap: task.spawn the code, return dummy table for require
    std::string wrapped =
        "task.spawn(function() " + luaSource + "\nend);"
        "return setmetatable({}, {__index = function() return function() end end})";

    auto [ok, bytecodeOrErr] = LuauCompiler::Compile(wrapped);
    if (!ok) { errorOut = label + " compile error: " + bytecodeOrErr; return ERR_COMPILE_FAILED; }

    std::string rsb1 = RSB1Encoder::Encode(bytecodeOrErr);
    if (rsb1.empty()) { errorOut = "RSB1 encoding failed"; return ERR_COMPILE_FAILED; }

    std::cout << "[INJECT-" << label << "] Compiled: " << rsb1.size() << " bytes RSB1\n";

    if (!SetBytecode(hProcess, targetModule, rsb1)) {
        errorOut = "Failed to write bytecode";
        return ERR_WRITE_FAILED;
    }

    // --- Save-and-Revert Spoof Strategy ---
    // 1. Save the original pointer
    uintptr_t originalTarget = 0;
    ProcessScanner::ReadMemory(hProcess, sCachedPLManager + offsets::PlayerListManager::SpoofTarget, &originalTarget, sizeof(uintptr_t));

    // 2. Apply the spoof
    ProcessScanner::WriteMemory(hProcess, sCachedPLManager + offsets::PlayerListManager::SpoofTarget, &targetModule, sizeof(uintptr_t));
    std::cout << "[INJECT-" << label << "] Spoof applied\n";

    // 3. Trigger the script via menu simulation
    SimulateEscKey();  // Open menu — triggers require of our module
    
    std::cout << "[INJECT-" << label << "] Waiting for init signal (Syntax folder in CoreGui)...\n";
    bool signaled = false;
    for (int i = 0; i < 40; i++) { // Max 4 seconds (40 * 100ms)
        if (sCachedCoreGui && rblx::FindChildByName(hProcess, sCachedCoreGui, "Syntax")) {
            signaled = true;
            break;
        }
        Sleep(100);
    }

    if (signaled) {
        std::cout << "[INJECT-" << label << "] Signal received! Restoring memory headers.\n";
    } else {
        std::cout << "[INJECT-" << label << "] WARNING: Init signal timeout. Restoring memory anyway.\n";
    }

    SimulateEscKey();  // Close menu
    Sleep(200);

    // 4. IMMEDIATELY restore the original pointer
    ProcessScanner::WriteMemory(hProcess, sCachedPLManager + offsets::PlayerListManager::SpoofTarget, &originalTarget, sizeof(uintptr_t));
    std::cout << "[INJECT-" << label << "] Spoof reverted (Restore 0x" << std::hex << originalTarget << std::dec << ")\n";

    std::cout << "[INJECT-" << label << "] Complete!\n";
    return SUCCESS;
}

bool ScriptExecutor::SetBytecode(HANDLE hProcess, uintptr_t moduleScript, const std::string& rsb1Data) {
    uintptr_t embedded = ProcessScanner::Read<uintptr_t>(hProcess, moduleScript + offsets::ModuleScript::ModuleScriptByteCode);
    if (embedded < 0x10000 || embedded > 0x7FFFFFFFFFFF) {
        std::cout << "[BC] ERROR: Invalid embedded bytecode pointer 0x" << std::hex << embedded << std::dec << "\n";
        return false;
    }

    // Save originals BEFORE overwriting so we can restore on leave
    ModifiedModule saved;
    saved.moduleAddr = moduleScript;
    saved.embeddedAddr = embedded;
    saved.originalBytecodePtr = ProcessScanner::Read<uintptr_t>(hProcess, embedded + 0x10);
    saved.originalSize = ProcessScanner::Read<uint64_t>(hProcess, embedded + 0x20);
    saved.originalCapabilities = ProcessScanner::Read<uint64_t>(hProcess, moduleScript + offsets::Instance::InstanceCapabilities);
    sModifiedModules.push_back(saved);
    sLastProcessHandle = hProcess;

    uintptr_t remoteData = AllocateRemote(hProcess, rsb1Data.size());
    if (!remoteData) {
        std::cout << "[BC] ERROR: Failed to allocate remote memory\n";
        sModifiedModules.pop_back(); // undo tracking
        return false;
    }

    if (!ProcessScanner::WriteMemory(hProcess, remoteData, rsb1Data.data(), rsb1Data.size())) {
        std::cout << "[BC] ERROR: Failed to write remote memory\n";
        sModifiedModules.pop_back();
        return false;
    }

    std::cout << "[BC] Redirecting BytecodePointer (0x" << std::hex << embedded + 0x10 << ") -> 0x" << remoteData << std::dec << "\n";
    ProcessScanner::WriteMemory(hProcess, embedded + 0x10, &remoteData, sizeof(uintptr_t));
    uint64_t newSize = rsb1Data.size();
    ProcessScanner::WriteMemory(hProcess, embedded + 0x20, &newSize, sizeof(uint64_t));
    
    // Patch SecurityCapabilities to maximum (Spoofing identity/permissions)
    uint64_t maxCapabilities = 0x3FFFFFFF;
    ProcessScanner::WriteMemory(hProcess, moduleScript + offsets::Instance::InstanceCapabilities, &maxCapabilities, sizeof(maxCapabilities));

    return true;
}

void ScriptExecutor::SimulateEscKey() {
    HWND hwnd = NULL;
    EnumWindows([](HWND h, LPARAM lParam) -> BOOL {
        DWORD wPid = 0;
        GetWindowThreadProcessId(h, &wPid);
        if (wPid == sRobloxPid && IsWindowVisible(h)) {
            char title[256];
            GetWindowTextA(h, title, sizeof(title));
            if (strlen(title) > 0) {
                *reinterpret_cast<HWND*>(lParam) = h;
                return FALSE;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&hwnd));

    if (!hwnd) hwnd = FindWindowA(NULL, "Roblox");
    if (!hwnd) { std::cout << "[ESC] Window not found\n"; return; }

    SetForegroundWindow(hwnd);
    int tries = 0;
    while (GetForegroundWindow() != hwnd && tries++ < 20) {
        SetForegroundWindow(hwnd);
        Sleep(50);
    }

    INPUT inputs[2] = {};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_ESCAPE;
    inputs[0].ki.wScan = (WORD)MapVirtualKey(VK_ESCAPE, 0);
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_ESCAPE;
    inputs[1].ki.wScan = (WORD)MapVirtualKey(VK_ESCAPE, 0);
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(ARRAYSIZE(inputs), inputs, sizeof(INPUT));
    std::cout << "[ESC] Key sent\n";
}

uintptr_t ScriptExecutor::AllocateRemote(HANDLE h, size_t size) {
    void* addr = nullptr;
    SIZE_T rs = size;
    if (syscall::NtAllocateVirtualMemory(h, &addr, 0, &rs,
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) != 0)
        return 0;
    uintptr_t result = reinterpret_cast<uintptr_t>(addr);
    sRemoteAllocs.push_back(result);
    return result;
}
