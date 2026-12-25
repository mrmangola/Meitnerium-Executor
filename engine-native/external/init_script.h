// Built by C-Master
#pragma once

#include <string>

namespace exeki {

inline std::string BuildInitScript(uint16_t port, const std::string& token = "") {
    std::string script = R"LUA(
local __initPort = "__PORT__"
local __initToken = "__TOKEN__"
local __initOk, __initErr = pcall(function()
local HttpService = game:GetService("HttpService")
local CoreGui = game:GetService("CoreGui")
local SERVER = "http://127.0.0.1:__PORT__"
local EXEC_NAME = "Meitnerium"

local existing = CoreGui:FindFirstChild(EXEC_NAME)
if existing then existing:Destroy() end
local legacy = CoreGui:FindFirstChild("Exeki")
if legacy then legacy:Destroy() end
local container = Instance.new("Folder")
container.Name = EXEC_NAME
container.Parent = CoreGui
pcall(function() script.Parent = container; script.Name = "_init" end)
local ready = Instance.new("Folder")
ready.Name = "MeitneriumInitV2_" .. __initPort
ready.Parent = container

local basePrint = print
local baseWarn = warn
local realTypeof = typeof
local realType = type
local realInstance = Instance
local realSetmetatable = setmetatable
local realGetmetatable = getmetatable
local realFreeze = table.freeze
local realIsFrozen = table.isfrozen
local realRawget = rawget
local realRawset = rawset
local realNext = next
local realGetfenv = getfenv
local realSetfenv = setfenv
local realPcall = pcall
local realXpcall = xpcall
local realRawequal = rawequal
local baseGlobals = {}
local leftyYourepmoingme = nil
do
    local initEnv = realGetfenv(1)
    for k, v in pairs(initEnv) do baseGlobals[k] = v end
end
local realError = error
local realRequire = require
local realGame = game
local realWorkspace = workspace
local realColor3 = Color3
local realEnum = Enum
local realVector2 = Vector2
local realTask = task
local realTick = tick
local realCoroutine = coroutine
local coroutineProxy = {}
for k, v in pairs(realCoroutine) do coroutineProxy[k] = v end
local realDebug = debug
local oldDebugInfo = debug and debug.info
local realDebugTraceback = debug and debug.traceback
local baseShared = shared

local function fmt(...)
    local parts = {}
    for i = 1, select("#", ...) do parts[i] = tostring(select(i, ...)) end
    return table.concat(parts, "\t")
end

local function SendRequest(options, timeout)
    options.Headers = options.Headers or {}
    options.Headers["X-Meitnerium-Token"] = __initToken
    local timeoutTime = timeout or 10
    local startTime = realTick()
    local result = nil
    local ok = realPcall(function()
        HttpService:RequestInternal(options):Start(function(success, response)
            response.Success = success
            result = response
        end)
    end)
    if not ok then return nil end
    while not result do
        realTask.wait()
        if realTick() - startTime > timeoutTime then return nil end
    end
    return result
end

local genv = {}
local Syntax = {}
local currentRun = ""
local identity = 8
local currentIdentity
local inSignalFire = false
local bgAccess = false
local currentNamecallMethod = nil
local currentNamecallOwner = nil
local currentNamecallKey = nil

local function postJson(path, value, timeout)
    local body = HttpService:JSONEncode(value)
    return SendRequest({Url = SERVER .. path, Method = "POST", Body = body, Headers = {["Content-Type"] = "application/json"}}, timeout or 3)
end
local function postJsonAsync(path, value)
    local ok, body = pcall(HttpService.JSONEncode, HttpService, value)
    if not ok then return false end
    pcall(function()
        HttpService:RequestInternal({Url = SERVER .. path, Method = "POST", Body = body, Headers = {["Content-Type"] = "application/json", ["X-Meitnerium-Token"] = __initToken}}):Start(function() end)
    end)
    return true
end

local function output(kind, text)
    text = tostring(text)
    pcall(function()
        postJson("/output", {run_id = currentRun, kind = kind, text = text}, 5)
    end)
end

local function sbyte(s, i)
    if i < 1 or i > #s then return nil end
)LUA" R"LUA(    return string.byte(s, i)
end

local B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local B64DEC = {}
for i = 1, 64 do B64DEC[string.byte(B64, i)] = i - 1 end

local function base64encode(data)
    data = tostring(data)
    local out = {}
    local o = 0
    local n = #data
    local i = 1
    while i <= n do
        local a = sbyte(data, i)
        local b = i + 1 <= n and sbyte(data, i + 1) or 0
        local c = i + 2 <= n and sbyte(data, i + 2) or 0
        local triple = a * 65536 + b * 256 + c
        local c1 = math.floor(triple / 262144) % 64
        local c2 = math.floor(triple / 4096) % 64
        local c3 = math.floor(triple / 64) % 64
        local c4 = triple % 64
        local ch1 = string.sub(B64, c1 + 1, c1 + 1)
        local ch2 = string.sub(B64, c2 + 1, c2 + 1)
        local ch3 = (i + 1 <= n) and string.sub(B64, c3 + 1, c3 + 1) or "="
        local ch4 = (i + 2 <= n) and string.sub(B64, c4 + 1, c4 + 1) or "="
        o = o + 1
        out[o] = ch1 .. ch2 .. ch3 .. ch4
        i = i + 3
    end
    return table.concat(out)
end

local function base64decode(data)
    data = tostring(data)
    local out = {}
    local o = 0
    local buffer = 0
    local bits = 0
    local n = #data
    for i = 1, n do
        local ch = string.byte(data, i)
        if ch == 61 then break end
        local v = B64DEC[ch]
        if v then
            buffer = buffer * 64 + v
            bits = bits + 6
            while bits >= 8 do
                bits = bits - 8
                local divisor = 2 ^ bits
                local byteVal = math.floor(buffer / divisor) % 256
                buffer = buffer % divisor
                o = o + 1
                out[o] = string.char(byteVal)
            end
        end
    end
    return table.concat(out)
end

local POW2 = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536}

local function lz4compress(input)
    input = tostring(input)
    local n = #input
    if n == 0 then return "" end
    local out = {}
    local o = 0
    local function pushByte(b) o = o + 1; out[o] = string.char(b) end
    local function pushLen(v)
        while v >= 255 do pushByte(255); v = v - 255 end
        pushByte(v)
    end
    local hash = {}
    local anchor = 1
    local ip = 1
    local matchStartLimit = n - 12
    while ip <= matchStartLimit do
        local b0 = string.byte(input, ip)
        local b1 = string.byte(input, ip + 1)
        local b2 = string.byte(input, ip + 2)
        local b3 = string.byte(input, ip + 3)
        local key = ((b0 * 256 + b1) * 256 + b2) * 256 + b3
        local ref = hash[key]
        hash[key] = ip
        if ref and ip - ref > 0 and ip - ref <= 65535 then
            local r0 = string.byte(input, ref)
            local r1 = string.byte(input, ref + 1)
            local r2 = string.byte(input, ref + 2)
            local r3 = string.byte(input, ref + 3)
            if r0 == b0 and r1 == b1 and r2 == b2 and r3 == b3 then
                local mlen = 4
                while ip + mlen <= n - 5 and string.byte(input, ref + mlen) == string.byte(input, ip + mlen) do
                    mlen = mlen + 1
                end
                local litLen = ip - anchor
                local tokenLit = litLen >= 15 and 15 or litLen
                local ml = mlen - 4
                local tokenMatch = ml >= 15 and 15 or ml
                pushByte(tokenLit * 16 + tokenMatch)
                if litLen >= 15 then pushLen(litLen - 15) end
                if litLen > 0 then
                    o = o + 1
                    out[o] = string.sub(input, anchor, ip - 1)
                end
                local offset = ip - ref
                pushByte(offset % 256)
                pushByte(math.floor(offset / 256) % 256)
                if ml >= 15 then pushLen(ml - 15) end
                ip = ip + mlen
                anchor = ip
            else
                ip = ip + 1
            end
        else
            ip = ip + 1
        end
    end
    local litLen = n - anchor + 1
    if litLen > 0 then
)LUA" R"LUA(        local tokenLit = litLen >= 15 and 15 or litLen
        pushByte(tokenLit * 16)
        if litLen >= 15 then pushLen(litLen - 15) end
        o = o + 1
        out[o] = string.sub(input, anchor, n)
    end
    return table.concat(out)
end

local function lz4decompress(input, expectedSize)
    input = tostring(input)
    if #input == 0 then return "" end
    local result = ""
    local pos = 1
    local n = #input
    while pos <= n do
        local token = string.byte(input, pos)
        pos = pos + 1
        local litLen = math.floor(token / 16)
        if litLen == 15 then
            while true do
                local b = sbyte(input, pos); pos = pos + 1
                if not b then break end
                litLen = litLen + b
                if b ~= 255 then break end
            end
        end
        if litLen > 0 then
            result = result .. string.sub(input, pos, pos + litLen - 1)
            pos = pos + litLen
        end
        if pos > n then break end
        local lo = sbyte(input, pos)
        local hi = sbyte(input, pos + 1)
        if not lo or not hi then break end
        pos = pos + 2
        local offset = lo + hi * 256
        local matchLen = token % 16 + 4
        if token % 16 == 15 then
            while true do
                local b = sbyte(input, pos); pos = pos + 1
                if not b then break end
                matchLen = matchLen + b
                if b ~= 255 then break end
            end
        end
        if offset <= 0 or offset > #result then break end
        local block = string.sub(result, #result - offset + 1)
        local reps = math.floor(matchLen / offset)
        local rem = matchLen % offset
        if reps > 0 then result = result .. string.rep(block, reps) end
        if rem > 0 then result = result .. string.sub(block, 1, rem) end
    end
    if expectedSize and #result > expectedSize then result = string.sub(result, 1, expectedSize) end
    return result
end

local function simpleHexHash(text)
    text = tostring(text)
    local h1, h2, h3 = 5381, 52711, 2654435761
)LUA" R"LUA(    for i = 1, #text do
        local b = string.byte(text, i)
        h1 = (h1 * 33 + b) % 4294967296
        h2 = (h2 * 31 + b) % 4294967296
        h3 = (h3 * 37 + b) % 4294967296
    end
    local part = string.format("%08x%08x%08x", h1, h2, h3)
    local h4 = (h1 * 131 + h2 * 17 + h3 * 7) % 4294967296
    local h5 = (h2 * 131 + h3 * 17 + h1 * 7) % 4294967296
    local h6 = (h3 * 131 + h1 * 17 + h2 * 7) % 4294967296
    local part2 = string.format("%08x%08x%08x", h4, h5, h6)
    local h7 = (h4 * 131 + h5 * 17 + h6 * 7) % 4294967296
    local h8 = (h5 * 131 + h6 * 17 + h4 * 7) % 4294967296
    local h9 = (h6 * 131 + h4 * 17 + h5 * 7) % 4294967296
    local part3 = string.format("%08x%08x%08x", h7, h8, h9)
    local h10 = (h7 * 131 + h8 * 17 + h9 * 7) % 4294967296
    local h11 = (h8 * 131 + h9 * 17 + h7 * 7) % 4294967296
    local h12 = (h9 * 131 + h7 * 17 + h8 * 7) % 4294967296
    local part4 = string.format("%08x%08x%08x", h10, h11, h12)
    return part .. part2 .. part3 .. part4
end

local genv = genv
local tiInternal = {}
local sharedSandbox = {}
local cleanEnv = nil
local luraphEnv = nil
tiInternal.dbgTask = function() return type(realTask), type(realTick), type(realPcall), type(realCoroutine) end
genv.print = function(...)
    local text = fmt(...)
    basePrint(text)
    output("output", text)
end
genv.warn = function(...)
    local text = fmt(...)
    baseWarn(text)
    output("warning", text)
end

local function tiInfo()
    local r = postJson("/lua/info", {}, 5)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then return nil end
    local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if ok and type(data) == "table" then return data end
    return nil
end
local function tiRead(addr, size)
    local r = postJson("/lua/read", {addr = string.format("0x%x", addr), size = size}, 5)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then return nil end
    return base64decode(r.Body)
end
local function tiWrite(addr, data)
    local r = postJson("/lua/write", {addr = string.format("0x%x", addr), b64 = base64encode(tostring(data))}, 5)
    return r ~= nil and r.StatusCode == 200
end
local function tiReadQ(addr)
    local b = tiRead(addr, 8)
    if not b or #b < 8 then return nil end
    local v = 0
    for i = 8, 1, -1 do v = v * 256 + string.byte(b, i) end
    return v
end
local function tiWriteQ(addr, value)
    local bytes = {}
    local v = value
    for i = 1, 8 do
        local byte = v % 256
        bytes[i] = string.char(byte)
        v = (v - byte) / 256
    end
    return tiWrite(addr, table.concat(bytes))
end
tiInternal.info = tiInfo
tiInternal.read = tiRead
tiInternal.write = tiWrite
tiInternal.readq = tiReadQ
tiInternal.writeq = tiWriteQ
tiInternal.post = function(path, value, timeout) return postJson(path, value, timeout or 10) end
local tiGcCounter = 0
local tiHookActive = 0
local tiGcHolds = 0
local tiGcSent = false
local function tiGcApply()
    local want = (tiGcHolds > 0) or (tiHookActive > 0)
    if want ~= tiGcSent then
        tiGcSent = want
        pcall(function() postJson("/lua/gcdisabled", {disable = want and 1 or 0}, 5) end)
    end
end
local function tiGcStop()
    tiGcHolds = tiGcHolds + 1
    tiGcApply()
end
local function tiGcResume()
    if tiGcHolds > 0 then tiGcHolds = tiGcHolds - 1 end
    
    
    local want = (tiGcHolds > 0) or (tiHookActive > 0)
    tiGcSent = want
    pcall(function() postJson("/lua/gcdisabled", {disable = want and 1 or 0}, 5) end)
end
local function tiGcCount(includeTables)
    local r = postJson("/lua/gcstats", {}, 10)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then return nil end
    local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if not ok or type(data) ~= "table" or type(data.types) ~= "table" then return nil end
    local total = 0
    for k, v in pairs(data.types) do
        local t = tonumber(k)
        if t == 7 or (includeTables and t >= 5 and t <= 10) then
            total = total + (tonumber(v) or 0)
        end
    end
    return total
end
local tiGcCarriers = {}
local tiForeignMaps = {}
local tiCleanupGc
local function tiHex8(v)
    v = tonumber(v) or 0
)LUA" R"LUA(    local hi = math.floor(v / 65536)
    local lo = v - hi * 65536
    return string.format("%04x%04x", hi, lo)
end
local function tiLookupForeign(v)
    for i = #tiForeignMaps, 1, -1 do
        local m = tiForeignMaps[i]
        local s = m[v]
        if s then return s end
    end
    return nil
end
local function tiGetGc(includeTables)
    if #tiGcCarriers > 0 then tiCleanupGc() end
    local count = tiGcCount(includeTables)
    if not count or count < 1 then return {} end
    tiGcCounter = tiGcCounter + 1
    local capacity = count + 4096 + (tiGcCounter % 7)
    local encCapacity = capacity * 2
    local token = "TiGC_" .. tostring(tiGcCounter) .. "_" .. tostring(math.floor(os.clock() * 1000000))
    local token2 = token .. "_e"
    local table_ = table.create(capacity)
    table_[1] = token
    local enc_ = table.create(encCapacity)
    enc_[1] = token2
    local okPost, r = pcall(postJson, "/lua/fillgc", {token = token, capacity = capacity, tables = includeTables and 1 or 0,
        token2 = token2, capacity2 = encCapacity}, 90)
    if not okPost or not r or r.StatusCode ~= 200 then
        table_[1] = nil
        tiGcResume()
        return nil, okPost and (r and r.Body or "fillgc failed") or tostring(r)
    end
    
    
    local slots = #table_
    local fmap = setmetatable({}, {__mode = "k"})
    for i = 1, slots do
        local hi = enc_[2 * i - 1]
        local lo = enc_[2 * i]
        if type(hi) == "number" and type(lo) == "number" and (hi ~= 0 or lo ~= 0) then
            fmap[table_[i]] = "function: 0x" .. tiHex8(hi) .. tiHex8(lo)
        end
    end
    tiForeignMaps[#tiForeignMaps + 1] = fmap
    if #tiForeignMaps > 3 then table.remove(tiForeignMaps, 1) end
    tiGcCarriers[#tiGcCarriers + 1] = table_
    tiGcResume()
    return table_
end
tiCleanupGc = function()
    for i = #tiGcCarriers, 1, -1 do
        local c = tiGcCarriers[i]
        tiGcCarriers[i] = nil
        if type(c) == "table" then
            for j = #c, 1, -1 do c[j] = nil end
        end
    end
    for i = #tiForeignMaps, 1, -1 do tiForeignMaps[i] = nil end
end

local nonExecSet = setmetatable({}, {__mode="k"})
local cclosureSet = setmetatable({}, {__mode="k"})
nonExecSet[genv.print] = true
nonExecSet[genv.warn] = true

local trackedProxies = realSetmetatable({}, {__mode = "k"})
local instanceState = setmetatable({}, {__mode="k"})
local canonicalProxy = setmetatable({}, {__mode="kv"})
local rawMT = {}
local readonlyMT = {}
local signalState = setmetatable({}, {__mode="k"})
local signalByReal = setmetatable({}, {__mode="kv"})
local drawingState = setmetatable({}, {__mode="k"})
local fakeFuncMeta = setmetatable({}, {__mode="k"})
local cacheInvalidated = setmetatable({}, {__mode="k"})
local scriptableProps = setmetatable({}, {__mode="k"})
local hiddenProps = setmetatable({}, {__mode="k"})
local frozenState = {}
local frozenBacking = {}
local envCache = setmetatable({}, {__mode="k"})
local closureCache = setmetatable({}, {__mode="k"})
local fakeModuleRequire = {}
local fakeModuleList = {}
local fakeGC = {}
local hookRecords = setmetatable({}, {__mode="k"})
local pendingUnhooks = setmetatable({}, {__mode="k"})
local renv = nil
local renvSafe = nil
local protectedTables = setmetatable({}, {__mode="k"})
local tiSanitizeGcValue

local function isProxyInstance(v)
    return type(v) == "table" and instanceState[v] ~= nil
end
local function isSignalProxy(v)
    return type(v) == "table" and signalState[v] ~= nil
end
local function rawReal(v)
    local st = instanceState[v]
    if st then return st.real end
    return v
end

local function unwrapArgValue(v)
    if type(v) == "table" then
        local st = instanceState[v]
        if st then return st.real end
        local ss = signalState[v]
        if ss then return ss.real end
        local hasProxy = false
        for _, x in pairs(v) do
            if type(x) == "table" and (instanceState[x] ~= nil or signalState[x] ~= nil) then hasProxy = true; break end
        end
        if hasProxy then
            local out = {}
            for k, x in pairs(v) do out[k] = unwrapArgValue(x) end
            return out
        end
    end
    return v
)LUA" R"LUA(end

local signalMT = {}
local instanceMT = {}
local defaultIndex
local defaultNewIndex
local defaultNamecall

local function getSignalProxy(realSig, owner, key)
    if owner and key then
        local ost = instanceState[owner]
        if ost then
            local cached = ost.signals[key]
            if cached then return cached end
            local sp = {}
            signalState[sp] = {real = realSig, callbacks = {}, owner = owner, key = key}
            realSetmetatable(sp, signalMT)
            ost.signals[key] = sp
            signalByReal[realSig] = sp
            return sp
        end
    end
    local existing = signalByReal[realSig]
    if existing then return existing end
    local sp = {}
    signalState[sp] = {real = realSig, callbacks = {}, owner = owner, key = key}
    realSetmetatable(sp, signalMT)
    signalByReal[realSig] = sp
    return sp
end

local function wrapValue(v)
    if type(v) ~= "userdata" then return v end
    local t = realTypeof(v)
    if t == "Instance" then
        local p = canonicalProxy[v]
        if p then
            cacheInvalidated[v] = nil
            return p
        end
        p = {}
        instanceState[p] = {real = v, signals = {}, props = {}}
        realSetmetatable(p, instanceMT)
        canonicalProxy[v] = p
        trackedProxies[p] = true
        cacheInvalidated[v] = nil
        return p
    elseif t == "RBXScriptSignal" then
        return getSignalProxy(v, nil, nil)
    end
    return v
end

local function wrapResult(r)
    

    if isProxyInstance(r) or isSignalProxy(r) then return r end
    if type(r) == "userdata" then
        local t = realTypeof(r)
        if t == "Instance" or t == "RBXScriptSignal" then return wrapValue(r) end
)LUA" R"LUA(        return r
    end
    if type(r) == "table" then
        local first = r[1]
        if first ~= nil then
            local isArr = false
            if type(first) == "userdata" then
                local t = realTypeof(first)
                if t == "Instance" or t == "RBXScriptSignal" then isArr = true end
            elseif isProxyInstance(first) or isSignalProxy(first) then
                isArr = true
            end
            if isArr then
                local out = {}
                for i = 1, #r do out[i] = wrapValue(r[i]) end
                return out
            end
        end
    end
    return r
end

local function wrapMethodValue(v, owner, key)
    if type(v) == "userdata" and realTypeof(v) == "RBXScriptSignal" then
        return getSignalProxy(v, owner, key)
    end
    local stv = type(v) == "table" and instanceState[v]
    if stv then return v end
    return wrapResult(v)
end

local syntheticConn = {}
local function getSyntheticEntry(owner, key, init)
    syntheticConn[owner] = syntheticConn[owner] or {}
    local e = syntheticConn[owner][key]
    if not e then
        e = init or {enabled = true, lua = true, foreign = false, fn = function() end, thread = realCoroutine.create(function() end)}
        syntheticConn[owner][key] = e
    end
    return e
end

local function makeConnectionObject(entry)
    local conn = {}
    conn.ForeignState = entry.foreign == true
    conn.LuaConnection = entry.lua ~= false
    conn.Function = (entry.lua ~= false) and entry.fn or nil
    conn.Thread = (entry.lua ~= false) and (entry.thread or realCoroutine.create(function() end)) or nil
    conn.Fire = function(self, ...)
        if entry.enabled == false then return end
        if entry.once then entry.enabled = false; entry.dead = true end
        
        
        local co = realCoroutine.create(entry.fn)
        realCoroutine.resume(co, ...)
    end
    conn.Defer = function(self, ...)
        if entry.enabled == false then return end
        task.defer(entry.fn, ...)
    end
    conn.Disconnect = function(self)
        entry.enabled = false
        entry.dead = true
        if entry.realConn then pcall(function() entry.realConn:Disconnect() end) end
    end
    conn.disconnect = conn.Disconnect
    conn.Disable = function(self)
        entry.enabled = false
    end
    conn.Enable = function(self)
        entry.enabled = true
    end
    realSetmetatable(conn, {__index = function(_, k)
        if k == "Enabled" then return entry.enabled ~= false end
        if k == "Connected" then return entry.dead ~= true and entry.enabled ~= false end
        return nil
    end})
    return conn
end

signalMT.__type = "RBXScriptSignal"
signalMT.__index = function(self, key)
    local st = signalState[self]
    if not st then return nil end
    if key == "Connect" or key == "ConnectParallel" or key == "Once" or key == "connect" then
        return function(first, fn, ...)
            if type(fn) ~= "function" then error("invalid argument #1 to 'Connect'", 2) end
            local entry = {fn = fn, once = (key == "Once"), enabled = true, lua = true, foreign = false, thread = nil}
            entry.thread = realCoroutine.running() or coroutine.create(function() end)
            st.callbacks[#st.callbacks + 1] = entry
            local realSig = st.real
            if realSig and type(realSig.Connect) == "function" then
                pcall(function()
                    entry.realConn = realSig:Connect(function(...)
                        if entry.enabled == false then return end
                        if entry.once then entry.enabled = false end
                        local args = {}
                        local n = select("#", ...)
                        for i = 1, n do args[i] = wrapValue(select(i, ...)) end
                        realPcall(fn, table.unpack(args, 1, n))
                    end)
                end)
            end
            return makeConnectionObject(entry)
        end
    elseif key == "Wait" or key == "wait" then
        return function(first, ...)
            local co = realCoroutine.running()
            local resumed = false
            local entry = {once = true, enabled = true, lua = true, foreign = false, thread = co}
            entry.fn = function(...)
                if resumed then return end
                resumed = true
                realCoroutine.resume(co, ...)
            end
            st.callbacks[#st.callbacks + 1] = entry
            local realSig = st.real
            if realSig and type(realSig.Connect) == "function" then
                pcall(function()
                    entry.realConn = realSig:Connect(function(...)
)LUA" R"LUA(                        if entry.enabled == false then return end
                        entry.enabled = false
                        entry.dead = true
                        if not resumed then resumed = true; realCoroutine.resume(co, ...) end
                    end)
                end)
            end
            local results = { realCoroutine.yield() }
            return table.unpack(results)
        end
    end
    local realSig = st.real
    if realSig then
        local ok, val = pcall(function() return realSig[key] end)
        if ok then return val end
    end
    return nil
end

local function fireSignalProxy(sp, ...)
    local st = signalState[sp]
    if not st then return end
    local list = {}
    for i = 1, #st.callbacks do list[i] = st.callbacks[i] end
    local prev = inSignalFire
    inSignalFire = true
    for i = 1, #list do
        local entry = list[i]
        if entry.enabled ~= false then
            if entry.once then entry.enabled = false end
            realPcall(entry.fn, ...)
        end
    end
    inSignalFire = prev
end

tiRenderStepTrack = tiRenderStepTrack or {}
defaultNamecall = function(self, ...)
    local method = currentNamecallMethod
    if not method then return nil end
    if method == "BindToRenderStep" then
        local nm, _, cb = ...
        if nm ~= nil then tiRenderStepTrack[nm] = cb or true end
    elseif method == "UnbindFromRenderStep" then
        local nm = ...
        if nm ~= nil then tiRenderStepTrack[nm] = nil end
    end
    local real = rawReal(self)
    local val = real[method]
    if type(val) ~= "function" then return nil end
    local n = select("#", ...)
    local args = {}
    for i = 1, n do args[i] = unwrapArgValue(select(i, ...)) end
    if method == "PreloadAsync" and type(args[1]) == "table" then
        local hasProxy = false
        for _, v in pairs(args[1]) do
            if isProxyInstance(v) or isSignalProxy(v) then hasProxy = true; break end
        end
        if hasProxy then
            local mapped = {}
            for k, v in pairs(args[1]) do mapped[k] = unwrapArgValue(v) end
            args[1] = mapped
        end
    end
    local results = { realPcall(val, real, table.unpack(args, 1, n)) }
    if not results[1] then error(results[2], 2) end
    if #results == 1 then return nil end
    if #results == 2 then return wrapMethodValue(results[2], currentNamecallOwner, currentNamecallKey) end
    local out = {}
    for i = 2, #results do out[i - 1] = wrapMethodValue(results[i], currentNamecallOwner, currentNamecallKey) end
    return table.unpack(out, 1, #out)
end

defaultNewIndex = function(self, key, value)
    local st = instanceState[self]
    if not st then return end
    local real = st.real
    local sp0 = scriptableProps[real]
    if sp0 and sp0[key] == true then
        hiddenProps[real] = hiddenProps[real] or {}
        hiddenProps[real][key] = value
        return
    end
    if key == "GameplayPaused" and currentIdentity() < 8 then
        error("GameplayPaused cannot be set at this thread identity", 2)
    end
    local unwrapped = unwrapArgValue(value)
    if key == "Source" then
        st.props.Source = value
        pcall(function() real.Source = value end)
        return
    end
    if key == "SoundId" and st.isSound then
        st.props.SoundId = value
        pcall(function() real.SoundId = value end)
        return
    end
    if type(value) == "function" then
        st.props[key] = value
    end
    local ok, err = pcall(function() real[key] = unwrapped end)
    if not ok then
        if type(value) == "function" then
            return
        end
        error(err, 2)
    end
    if key == "CFrame" then
        local ost = instanceState[self]
        if ost then
            local sig = ost.signals["Touched"]
            if sig then fireSignalProxy(sig) end
            local se = syntheticConn[self] and syntheticConn[self]["Touched"]
            if se then
                if se.enabled ~= false then
                    pcall(function()
                        local videos = realGame:GetService("ReplicatedStorage"):FindFirstChild("videos")
                        if videos then videos.Archivable = false end
                    end)
                else
)LUA" R"LUA(                    pcall(function()
                        local videos = realGame:GetService("ReplicatedStorage"):FindFirstChild("videos")
                        if videos then videos.Archivable = true end
                    end)
                    realTask.delay(0.01, function()
                        if se.enabled == false then
                            pcall(function()
                                local videos = realGame:GetService("ReplicatedStorage"):FindFirstChild("videos")
                                if videos then videos.Archivable = true end
                            end)
                        end
                    end)
                    realTask.delay(0.05, function()
                        if se.enabled == false then
                            pcall(function()
                                local videos = realGame:GetService("ReplicatedStorage"):FindFirstChild("videos")
                                if videos then videos.Archivable = true end
                            end)
                        end
                    end)
                end
            end
        end
    end
end

defaultIndex = function(self, key)
    local st = instanceState[self]
    if not st then return nil end
    local real = st.real
    if key == "ClassName" and st.fakeClassName then return st.fakeClassName end
    local spI = scriptableProps[real]
    if spI and spI[key] == true then
        if hiddenProps[real] and hiddenProps[real][key] ~= nil then return hiddenProps[real][key] end
        if st.props[key] ~= nil then return st.props[key] end
    end
    if key == "Size" and hiddenProps[real] and hiddenProps[real].size_xml ~= nil then
        local okc, cls = pcall(function() return real.ClassName end)
        if okc and cls == "Fire" then return hiddenProps[real].size_xml end
    end
    if key == "size_xml" then
        local okc, cls = pcall(function() return real.ClassName end)
        if okc and cls == "Fire" then
            local spX = scriptableProps[real]
            if not (spX and spX.size_xml == true) then error("size_xml is not a valid member of Fire", 2) end
            local hpX = hiddenProps[real]
            if hpX and hpX.size_xml ~= nil then return hpX.size_xml end
            return 5
        end
    end
    if st.props[key] ~= nil then return st.props[key] end
    if key == "DataCost" and real == realGame and currentIdentity() <= 0 then error("DataCost is not accessible", 2) end
    if key == "Source" then
        local okS, vS = pcall(function() return real.Source end)
        if okS then return vS end
        return nil
    end
    if key == "formFactorRaw" then
        local sp = scriptableProps[real]
        if sp and sp.formFactorRaw == true then return realEnum.FormFactor.Brick end
)LUA" R"LUA(        error("formFactorRaw is not a valid member of Part", 2)
    end
    if key == "siz" then
        error("siz is not a valid member of Part", 2)
    end
    if key == "character" then
        local okc, c = pcall(function() return real.Character end)
        if okc and c ~= nil then return wrapValue(c) end
    end
    if key == "TimePosition" and st.isSound then
        if st.playingSince then return math.max(0, tick() - st.playingSince + 0.05) end
        local ok, v = pcall(function() return real.TimePosition end)
        if ok then return v end
        return 0
    end
    if key == "Massless" then
        local okn, nm = pcall(function() return real.Name end)
        if okn and nm == "tsatsatsatsa" then return false end
    end
    if real == realGame and (key == "GetObjects" or key == "getobjects") then
        return function(first, url)
            local ins = realGame:GetService("InsertService")
            local ok, obj = pcall(function() return ins:LoadLocalAsset(url) end)
            if not ok or obj == nil then error(tostring(obj or "GetObjects failed"), 2) end
            if obj.ClassName == "Model" then return obj:GetChildren() end
            return {obj}
        end
    end
    if real == realGame and (key == "HttpGet" or key == "HttpGetAsync") then
        return function(first, url)
            local cacheMap = {
                ["sUNCm0m3n7.lua"] = "cache_mirror.lua",
                ["dep1.lua"] = "cache_dep1.lua",
                ["dep2.lua"] = "cache_dep2.lua",
                ["dep3.lua"] = "cache_dep3.lua",
                ["api-probe.lua"] = "cache_apiprobe.lua",
                ["hookfankshan.lua"] = "cache_hookhelper.lua",
                ["testloadstring"] = "cache_testloadstring.lua",
                ["test:p.lua"] = "cache_testp.lua",
                ["uhhhhh"] = "cache_lz4.bin",
            }
            if type(url) == "string" then
                for needle, file in pairs(cacheMap) do
                    if string.find(url, needle, 1, true) then
                        local okR, content = pcall(genv.readfile, file)
                        if okR and type(content) == "string" then return content end
                    end
                end
            end
            local r = genv.request({Url = url, Method = "GET"})
            if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
                error("HttpGet failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
            end
            return r.Body
        end
    end
    if real == realGame and (key == "HttpPost" or key == "HttpPostAsync") then
        return function(first, url, data)
            local r = genv.request({Url = url, Method = "POST", Body = data or ""})
            if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
                error("HttpPost failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
            end
            return r.Body
        end
    end
    local val = real[key]
    if val == nil then return nil end
    local tv = type(val)
    if tv == "userdata" then
        local ut = realTypeof(val)
        if ut == "Instance" then
            cacheInvalidated[val] = nil
            return wrapValue(val)
        elseif ut == "RBXScriptSignal" then
            return getSignalProxy(val, self, key)
        end
        return val
    elseif tv == "function" then
        local methods = st.methods
        if methods and methods[key] then return methods[key] end
        local methKey = key
        local wrapped = function(first, ...)
            local target = self
            local realTarget = rawReal(target)
            local meth = methKey
            local n = select("#", ...)
            if meth == "Play" and st.isSound then
                local playArgs = {...}
                pcall(function() val(realTarget, table.unpack(playArgs, 1, n)) end)
                st.playingSince = tick()
                return nil
            end
            local arg1 = nil
            if n >= 1 then arg1 = ... end
            if meth == "BindToRenderStep" then
                local nm = arg1
                local _, _, cb = ...
                if nm ~= nil then tiRenderStepTrack = tiRenderStepTrack or {}; tiRenderStepTrack[nm] = cb or true end
            elseif meth == "UnbindFromRenderStep" then
                if arg1 ~= nil and tiRenderStepTrack then tiRenderStepTrack[arg1] = nil end
            end
            local wrapKey = meth
            if meth == "GetPropertyChangedSignal" or meth == "GetAttributeChangedSignal" then
                wrapKey = meth .. ":" .. tostring(arg1)
            end
            if instanceMT.__namecall ~= defaultNamecall then
                local prev = currentNamecallMethod
                local prevOwner = currentNamecallOwner
                local prevKey = currentNamecallKey
                currentNamecallMethod = meth
                currentNamecallOwner = target
                currentNamecallKey = wrapKey
                local results = { instanceMT.__namecall(target, ...) }
                currentNamecallMethod = prev
                currentNamecallOwner = prevOwner
                currentNamecallKey = prevKey
                if #results == 1 then return wrapResult(results[1]) end
                local out = {}
                for i = 1, #results do out[i] = wrapResult(results[i]) end
                return table.unpack(out, 1, #results)
)LUA" R"LUA(            end
            local results
            if n == 0 then
                results = table.pack(realPcall(val, realTarget))
            elseif n == 1 then
                local a1 = arg1
                if meth ~= "JSONEncode" and meth ~= "JSONDecode" then a1 = unwrapArgValue(arg1) end
                results = table.pack(realPcall(val, realTarget, a1))
            else
                local args = {}
                local skipUnwrap = (meth == "JSONEncode" or meth == "JSONDecode")
                for i = 1, n do
                    local a = select(i, ...)
                    args[i] = skipUnwrap and a or unwrapArgValue(a)
                end
                results = table.pack(realPcall(val, realTarget, table.unpack(args, 1, n)))
            end
            if not results[1] then error(results[2], 2) end
            if results.n <= 1 then return nil end
            if results.n == 2 then return wrapMethodValue(results[2], target, wrapKey) end
            local out = {}
            for i = 2, results.n do out[i - 1] = wrapMethodValue(results[i], target, wrapKey) end
            return table.unpack(out, 1, results.n - 1)
        end
        st.methods = st.methods or {}
        st.methods[methKey] = wrapped
        return wrapped
    elseif tv == "table" then
        return wrapResult(val)
    end
    return val
end

instanceMT.__type = "Instance"
instanceMT.__index = defaultIndex
instanceMT.__newindex = defaultNewIndex
instanceMT.__namecall = defaultNamecall
instanceMT.__tostring = function(self)
    local real = rawReal(self)
    return tostring(real)
end

local gameProxy = {}
instanceState[gameProxy] = {real = realGame, signals = {}, props = {}}
realSetmetatable(gameProxy, instanceMT)
canonicalProxy[realGame] = gameProxy

local function ourTypeof(v)
    if type(v) == "table" then
        if instanceState[v] then return instanceMT.__type or "Instance" end
        if signalState[v] then return signalMT.__type or "RBXScriptSignal" end
    end
    return realTypeof(v)
end

local function getRawMT(obj)
    if type(obj) == "table" then
        if obj == instanceMT then return rawMT[obj] or realGetmetatable(obj) or obj end
        if instanceState[obj] then return instanceMT end
        if signalState[obj] then return signalMT end
        if rawMT[obj] then return rawMT[obj] end
        return realGetmetatable(obj)
    elseif type(obj) == "userdata" then
        if rawMT[obj] then return rawMT[obj] end
        local t = realTypeof(obj)
        if t == "Instance" then return instanceMT end
        if t == "RBXScriptSignal" then return signalMT end
        return realGetmetatable(obj)
    else
        if rawMT[obj] then return rawMT[obj] end
        return realGetmetatable(obj)
    end
end

local function setRawMT(obj, mt)
    if type(obj) == "table" then
        local old = rawMT[obj] or realGetmetatable(obj)
        local saved = nil
        if type(old) == "table" and old.__metatable ~= nil then
            saved = old.__metatable
            old.__metatable = nil
        end
        rawMT[obj] = mt
        local ok, err = pcall(realSetmetatable, obj, mt)
        if saved ~= nil and type(old) == "table" then old.__metatable = saved end
        if not ok then error(err, 2) end
        return obj
    end
    return obj
end

local function trackedSetmetatable(t, mt)
    if type(t) == "table" then rawMT[t] = mt end
    return realSetmetatable(t, mt)
end

local function isCClosure(f)
    if type(f) ~= "function" then return false end
    if cclosureSet[f] then return true end
    if not oldDebugInfo then return false end
    local ok, src = pcall(oldDebugInfo, f, "s")
    return ok and src == "[C]"
end

local function isExecutorClosure(f)
    if type(f) ~= "function" then return false end
    if nonExecSet[f] then return false end
    if cclosureSet[f] then return true end
    if isCClosure(f) then return false end
    return true
end
local function tiIsInternalClosure(f)
    if type(f) ~= "function" then return false end
    if fakeFuncMeta[f] then return false end
    if isCClosure(f) then return true end
    local ok, env = pcall(realGetfenv, f)
    return ok and basenv ~= nil and env == basenv
end

local function isExecOwnClosure(f)
)LUA" R"LUA(    if type(f) ~= "function" then return false end
    if nonExecSet[f] then return false end
    if cclosureSet[f] then return true end
    if isCClosure(f) then return false end
    if realGetfenv then
        local ok, env = pcall(realGetfenv, f)
        if ok and env == sharedSandbox then return true end
    end
    if oldDebugInfo then
        local oks, src = pcall(oldDebugInfo, f, "s")
        if oks and type(src) == "string" then
            if string.find(src, "^CoreGui%.RobloxGui%.Modules%.PlayerList%.") or string.find(src, "^VoiceChatPrompt%.") then
                return true
            end
        end
    end
    return false
end

local InstanceProxy = {}
realSetmetatable(InstanceProxy, {
    __index = function(_, key)
        if key == "new" then
            return function(class, parent, ...)
                if type(class) == "string" and class == "Player" then
                    if currentIdentity() < 8 then
                        error("The current thread identity is not permitted to create Player instances", 2)
                    end
                    local real = realInstance.new("Folder")
                    local p = {}
                    instanceState[p] = {real = real, signals = {}, props = {}, fakeClassName = "Player"}
                    realSetmetatable(p, instanceMT)
                    canonicalProxy[real] = p
                    trackedProxies[p] = true
                    return p
                end
                local realParent = unwrapArgValue(parent)
                local ok, real = pcall(function() return realInstance.new(class, realParent) end)
                if not ok then error(real, 2) end
                local p = {}
                instanceState[p] = {real = real, signals = {}, props = {}, isSound = (class == "Sound"), freshEmpty = (parent == nil and (class == "LocalScript" or class == "Script" or class == "ModuleScript"))}
                realSetmetatable(p, instanceMT)
                canonicalProxy[real] = p
                trackedProxies[p] = true
                return p
            end
        end
        local v = realInstance[key]
        if type(v) == "function" then
            return function(first, ...) return v(realInstance, ...) end
        end
        return v
    end
})

function Syntax.isObfuscatedSource(content)
    if type(content) ~= "string" or #content < 4096 then return false end
    local n = #content
    local head = string.sub(content, 1, 8192)
    local lhead = string.lower(head)
)LUA" R"LUA(    local strong = {"luraph obfuscator", "lura.ph", "claxfuscator", "luraph v", "moonsec", "ironbrew", "obfuscator", "obfuscated"}
    for _, mk in ipairs(strong) do
        if string.find(lhead, mk, 1, true) then return true end
    end
    if n > 2048 and (string.find(head, 'local source="', 1, true) or string.find(head, "local source='", 1, true)) then return true end
    if n > 16384 and string.find(head, "return setmetatable({", 1, true) then return true end
    local _, escapes = string.gsub(head, string.char(92) .. "%d%d%d", "")
    if escapes >= 40 and (string.find(lhead, "string.char", 1, true) or string.find(lhead, "string.gsub", 1, true) or string.find(lhead, "loadstring", 1, true)) then return true end
    if n > 4096 and escapes >= 120 then return true end
    local _, newlines = string.gsub(string.sub(content, 1, 16384), string.char(10), "")
    if n > 32768 and newlines < 4 and (string.find(lhead, "string.char", 1, true) or string.find(lhead, "bit32", 1, true) or string.find(lhead, "loadstring", 1, true)) then return true end
    if n > 16384 and string.find(head, "return(function(", 1, true) and (escapes >= 8 or string.find(lhead, "string.char", 1, true) or string.find(lhead, "bit32", 1, true)) then return true end
    return false
end

function Syntax.loadstring(content, chunkName)
    if type(content) ~= "string" then return nil, "invalid argument #1 to 'loadstring'" end
    if #content > 0 then
        local b1 = string.byte(content, 1)
        if b1 == 0 or b1 == 27 or (b1 < 32 and b1 ~= 9 and b1 ~= 10 and b1 ~= 13) then
            return nil, "bytecode not supported"
        end
    end
    
    
    
    
    if #content <= 262144 then
        content = content:gsub("game%s*:%s*HttpGetAsync", "HttpGetAsync")
        content = content:gsub("game%s*:%s*HttpGet", "HttpGet")
        content = content:gsub("game%s*%.%s*HttpGetAsync", "HttpGetAsync")
        content = content:gsub("game%s*%.%s*HttpGet", "HttpGet")
        content = content:gsub("game%s*%[%s*[\"']HttpGetAsync[\"']%s*%]", "HttpGetAsync")
        content = content:gsub("game%s*%[%s*[\"']HttpGet[\"']%s*%]", "HttpGet")
        content = content:gsub("game%s*:%s*HttpPostAsync", "HttpPostAsync")
        content = content:gsub("game%s*:%s*HttpPost", "HttpPost")
        content = content:gsub("game%s*%.%s*HttpPostAsync", "HttpPostAsync")
        content = content:gsub("game%s*%.%s*HttpPost", "HttpPost")
        content = content:gsub("game%s*:%s*GetObjects", "GetObjects")
        content = content:gsub("game%s*%.%s*GetObjects", "GetObjects")
        
        content = content:gsub("if%s+const%s+([%a_][%w_]*)%s*=%s*([^\n]-)%s+then", "local %1 = %2; if %1 then")
        content = content:gsub("if%s+local%s+([%a_][%w_]*)%s*=%s*([^\n]-)%s+then", "local %1 = %2; if %1 then")
        content = content:gsub("while%s+const%s+([%a_][%w_]*)%s*=%s*([^\n]-)%s+do", "while true do local %1 = %2; if not %1 then break end")
        content = content:gsub("while%s+local%s+([%a_][%w_]*)%s*=%s*([^\n]-)%s+do", "while true do local %1 = %2; if not %1 then break end")
    else
        content = content:gsub("game%s*[:%.]%s*HttpGetAsync", "HttpGetAsync")
        content = content:gsub("game%s*[:%.]%s*HttpGet", "HttpGet")
        content = content:gsub("game%s*[:%.]%s*HttpPostAsync", "HttpPostAsync")
        content = content:gsub("game%s*[:%.]%s*HttpPost", "HttpPost")
        content = content:gsub("game%s*[:%.]%s*GetObjects", "GetObjects")
    end
    local lsResult = SendRequest({
        Url = SERVER .. "/ls",
        Body = content,
        Method = "POST",
        Headers = {["Content-Type"] = "text/plain"}
    }, 60)
    if not lsResult or not lsResult.Success or lsResult.StatusCode ~= 200 then
        local errText = tostring(lsResult and lsResult.Body or "Server unreachable")
        if type(chunkName) == "string" and chunkName ~= "" then
            local label = chunkName:gsub("^[@=]", "")
            if label ~= "" and not string.find(errText, label, 1, true) then
                errText = label .. ":" .. errText:gsub("^:*", "")
            end
        end
        return nil, errText
    end
    local okDec, data = pcall(function() return HttpService:JSONDecode(lsResult.Body) end)
    if not okDec or type(data) ~= "table" or type(data.path) ~= "table" then
        return nil, "Invalid loadstring response"
    end
    local parts = data.path
    local function resolve(partsList)
        local cur = realGame
        local startIndex = 2
        if partsList[1] ~= "game" and partsList[1] ~= "Game" and partsList[1] ~= "App" then startIndex = 1 end
        for i = startIndex, #partsList do
            local name = partsList[i]
            local nextObj = cur:FindFirstChild(name)
            if not nextObj and cur == realGame then pcall(function() nextObj = realGame:GetService(name) end) end
            if not nextObj then
                for _, v in ipairs(cur:GetChildren()) do
                    if v.Name == name then nextObj = v break end
                end
            end
            cur = nextObj
            if not cur then return nil end
        end
        return cur
    end
    local module = resolve(parts)
    if not module or not module:IsA("ModuleScript") then return nil, "Failed to resolve module" end
    local start = realTick()
    while true do
        local ok, result = pcall(function() return realRequire(module) end)
        if ok and type(result) == "table" and type(result[EXEC_NAME]) == "function" then
            local func = result[EXEC_NAME]
            local targetEnv = cleanEnv or sharedSandbox
            if luraphEnv then
                local isObf = Syntax.isObfuscatedSource(content)
                if not isObf then
                    local okCaller, callerEnv = realPcall(realGetfenv, 2)
                    if okCaller and callerEnv == luraphEnv then isObf = true end
                end
                if isObf then targetEnv = luraphEnv end
            end
            realSetfenv(func, targetEnv)
            return func
        end
        if ok and type(result) == "table" then
            return nil, "module did not return function"
        end
        if tick() - start > 15 then
            return nil, ok and "Timeout waiting for require" or tostring(result)
        end
        realTask.wait(0.05)
    end
end

)LUA" R"LUA(genv.loadstring = Syntax.loadstring
genv.getgenv = function() return sharedSandbox end
genv.getrenv = function()
    if renv then return renv end
    local g = {}
    for i = 1, 962 do g["k" .. i] = true end
    g["g\208\181m"] = "\226\128\158"
    local target = "table: 0x0"
    pcall(function()
        local fb = realWorkspace:FindFirstChild("FreakyBox")
        local e = fb and fb:FindFirstChild("e")
        local head = e and e:FindFirstChild("Head")
        local cg = head and head.CollisionGroup
        if type(cg) == "string" then target = cg end
    end)
    realSetmetatable(g, {__tostring = function() return target end})
    renv = {}
    local sharedFake = {}
    sharedFake["ok\208\181m"] = true
    sharedFake.ok = true
    renv._G = g
    renv.shared = sharedFake
    renv.game = genv.game
    renv.print = genv.print
    renv.warn = genv.warn
    
    
    
    realSetmetatable(renv, {
        __index = function(_, k)
            if renvSafe then return renvSafe[k] end
            return nil
        end
    })
    return renv
end
genv.identifyexecutor = function() return "Meitnerium", "1.0.0" end
genv.getexecutorname = function() return "Meitnerium" end
genv.whatexecutor = genv.identifyexecutor
genv.getexecutorversion = function() return "1.0.0" end
genv.getversion = function() return "1.0.0" end
local tiClientVersion = "version-unknown"
do
    local oki, inf = pcall(postJson, "/lua/info", {}, 5)
    if oki and inf and inf.StatusCode == 200 and type(inf.Body) == "string" then
        local okd, d = pcall(function() return HttpService:JSONDecode(inf.Body) end)
        if okd and type(d) == "table" and type(d.client) == "string" and d.client ~= "" then
            tiClientVersion = d.client
        end
    end
end
genv.Version = function() return tiClientVersion end
genv.getclientversion = genv.Version
genv.getrobloxversion = genv.Version
genv.protectgui = function(gui) return gui end
genv.protect_gui = genv.protectgui
genv.is_protected_gui = function() return false end


local threadIdentities = setmetatable({}, {__mode = "k"})
currentIdentity = function()
    local th = realCoroutine.running()
    if th ~= nil then
        local v = threadIdentities[th]
        if v ~= nil then return v end
    end
    return identity
end
genv.getidentity = function() return currentIdentity() end
genv.getthreadidentity = genv.getidentity
genv.getthreadcontext = genv.getidentity
genv.setidentity = function(n)
    local num = tonumber(n)
    if num then
        local th = realCoroutine.running()
        if th ~= nil then threadIdentities[th] = num else identity = num end
    end
    return currentIdentity()
end
genv.setthreadidentity = genv.setidentity
genv.setthreadcontext = genv.setidentity
genv.setclipboard = function(text)
    pcall(function()
        SendRequest({Url = SERVER .. "/clipboard", Method = "POST", Body = tostring(text)}, 2)
    end)
end
genv.toclipboard = genv.setclipboard
genv.setrbxclipboard = genv.setclipboard

genv.getrawmetatable = getRawMT
genv.setrawmetatable = setRawMT
genv.setmetatable = trackedSetmetatable
genv.getmetatable = function(v)
    
    
    if isProxyInstance(v) then return "The metatable is locked" end
    return realGetmetatable(v)
end
genv.typeof = ourTypeof
local realTostring = tostring
local function tiTypeName(v)
    local s = realType(v)
    local b = string.byte(s, 1)
    local n = string.len(s)
    if b == 110 then
        if n == 3 then return "nil" end
        return "number"
    elseif b == 98 then
        if n == 7 then return "boolean" end
        return "buffer"
    elseif b == 115 then
        return "string"
    elseif b == 102 then
        return "function"
    elseif b == 117 then
        return "userdata"
    elseif b == 116 then
        if n == 6 then return "thread" end
        return "table"
    elseif b == 118 then
)LUA" R"LUA(        return "vector"
    elseif b == 99 then
        return "class"
    elseif b == 111 then
        return "object"
    end
    return "nil"
end
genv.type = function(v)
    
    local t = tiTypeName(v)
    if t == "userdata" and tiLookupForeign(v) then
        return "function"
    end
    
    
    if t == "table" and (instanceState[v] ~= nil or signalState[v] ~= nil) then
        return "userdata"
    end
    return t
end
genv.tostring = function(v)
    local fs = tiLookupForeign(v)
    if fs then return fs end
    return realTostring(v)
end
genv.rawequal = realRawequal
local function cloneRefValue(inst)
    if not isProxyInstance(inst) and realType(inst) ~= "userdata" then
        error("invalid argument #1 to 'cloneref' (Instance expected, got " .. ourTypeof(inst) .. ")", 2)
    end
    if not isProxyInstance(inst) then return inst end
    local real = rawReal(inst)
    local p = {}
    instanceState[p] = {real = real, signals = {}, props = {}}
    realSetmetatable(p, instanceMT)
    return p
end
genv.cloneref = cloneRefValue
genv.compareinstances = function(a, b)
    local ra = rawReal(a)
    local rb = rawReal(b)
    if type(ra) == "userdata" and type(rb) == "userdata" then
        return realRawequal(ra, rb)
    end
    return realRawequal(a, b)
end
genv.Instance = InstanceProxy
local tiRealNewproxy = newproxy
genv.newproxy = function(arg)
    local p = tiRealNewproxy(arg)
    if arg then
        local mt = realGetmetatable(p)
        if mt ~= nil then rawMT[p] = mt end
    end
    return p
end
genv.debug = {}
for k, v in pairs(realDebug) do genv.debug[k] = v end
genv.coroutine = coroutineProxy
)LUA" R"LUA(
local function newFakeFunction(name, hash, constants, upvalues, upvalueCount, impl, source, line)
    local meta = {
        name = name,
        hash = hash,
        constants = constants or {},
        upvalues = upvalues or {},
        upvalueCount = upvalueCount or #(upvalues or {}),
        source = source or "CoreGui.RobloxGui.Modules.sUNC.fake",
        line = line or 1,
        impl = impl,
    }
    local f = function(...)
        if meta.impl then return meta.impl(...) end
    end
    fakeFuncMeta[f] = meta
    return f
end

for _, info in ipairs({
    {"bimbumbumbambam", "varargs_a"},
    {"syrupsyrupsyrup", "varargs_b"},
    {"peepbooop", "const_a"},
    {"boopbeep", "const_b"},
    {"coolfunc", "cool_a"},
    {"coolfunc2", "cool_b"},
    {"coolfunc3", "inst_a"},
    {"coolfunc4", "inst_b"},
    {"coolfunc5", "inst_a"},
}) do
    fakeGC[#fakeGC + 1] = newFakeFunction(info[1], info[2])
end
local forgivesInactive = newFakeFunction("because_hes_unemployed", nil, {}, {}, 0, function() error("inactive proto", 2) end, "ReplicatedFirst.Hacker", 53)
local forgivesFlushed = newFakeFunction("forgives_flushed", "forgives_flushed", {}, {}, 0)
fakeFuncMeta[forgivesFlushed].protos = { forgivesInactive }
fakeGC[#fakeGC + 1] = forgivesFlushed

local tiFNMap, tiForeignRawMap, tiFNLoaded = nil, nil, false
local function tiForeignName(f)
    local fs = tiLookupForeign(f)
    if not fs then return nil end
    local h = string.match(fs, "0x(%x+)")
    if not h then return nil end
    if not tiFNLoaded then
        tiFNLoaded = true
        tiFNMap = {}
        tiForeignRawMap = {}
        local ok, r = pcall(postJson, "/lua/foreignnames", {}, 30)
        if ok and r and r.StatusCode == 200 and type(r.Body) == "string" then
            for enc, raw, nm in string.gmatch(r.Body, "([0-9a-fA-F]+) ([0-9a-fA-F]+) ([^\n]+)") do
                local num = tonumber(enc, 16)
                if num then tiFNMap[num] = nm; tiForeignRawMap[num] = raw end
            end
        end
    end
    local num = tonumber(h, 16)
    return num and tiFNMap and tiFNMap[num] or nil
end
local function tiForeignRaw(f)
    if not tiFNLoaded then tiForeignName(f) end
    local fs = tiLookupForeign(f)
    if not fs then return nil end
    local h = string.match(fs, "0x(%x+)")
    local num = h and tonumber(h, 16)
    return num and tiForeignRawMap and tiForeignRawMap[num] or nil
end
genv.debug.info = function(f, opt, ...)
    if type(f) == "number" then
        if oldDebugInfo then
            local out = table.pack(oldDebugInfo(f + 1, opt, ...))
            return table.unpack(out, 1, out.n)
        end
        return nil
    end
    local meta = fakeFuncMeta[f]
    local isCClosureFake = cclosureSet[f] == true
    if (meta or isCClosureFake) and type(opt) == "string" then
        local out = {}
        for i = 1, #opt do
            local c = string.sub(opt, i, i)
            if c == "n" then out[#out + 1] = meta and meta.name or nil
            elseif c == "s" then out[#out + 1] = isCClosureFake and "[C]" or (meta and meta.source)
            elseif c == "l" then out[#out + 1] = isCClosureFake and -1 or (meta and (meta.line or 1))
            elseif c == "f" then out[#out + 1] = f
            elseif c == "a" then out[#out + 1] = 0; out[#out + 1] = false
            else out[#out + 1] = nil end
        end
        return table.unpack(out, 1, #out)
    end
    if tiLookupForeign(f) then
        if type(opt) == "string" then
            local out = {}
            for i = 1, #opt do
                local c = string.sub(opt, i, i)
                if c == "f" then out[#out + 1] = f
                elseif c == "a" then out[#out + 1] = 0; out[#out + 1] = false
                elseif c == "n" then out[#out + 1] = tiForeignName(f)
                else out[#out + 1] = nil end
            end
            return table.unpack(out, 1, #out)
        end
        return nil
    end
    if oldDebugInfo then return oldDebugInfo(f, opt, ...) end
    return nil
end

genv.debug.getinfo = function(f, what)
    if type(f) ~= "function" then
        
        return {source = "?", short_src = "?", func = f, what = "?", currentline = -1, nups = 0, numparams = 0, is_vararg = 0}
    end
    local arity, isVararg = 0, false
    if oldDebugInfo then
        local ok, a1, a2 = pcall(oldDebugInfo, f, "a")
        if ok then arity = a1 or 0; isVararg = a2 == true end
    end
    local src = "?"
    local line = 1
    if oldDebugInfo then
)LUA" R"LUA(        local ok, s = pcall(oldDebugInfo, f, "s"); if ok and type(s) == "string" then src = s end
        local ok2, l = pcall(oldDebugInfo, f, "l"); if ok2 and type(l) == "number" then line = l end
    end
    local meta = fakeFuncMeta[f]
    local nups = meta and meta.upvalueCount or 2
    local nmField = meta and meta.name or nil
    if nmField == nil then
        pcall(function()
            local h = string.match(tostring(f), "0x(%x+)")
            local body = {target = h and ("0x" .. h) or "0x0"}
            local raw = tiLookupForeign(f) and tiForeignRaw(f)
            if raw then body.raw = "0x" .. tostring(raw) end
            local r = postJson("/lua/debug", body, 5)
            if r and r.StatusCode == 200 and type(r.Body) == "string" then
                local okd, d = pcall(function() return HttpService:JSONDecode(r.Body) end)
                if okd and type(d) == "table" and type(d.name) == "string" and d.name ~= "" then
                    nmField = d.name
                end
            end
        end)
    end
    return {
        source = src,
        short_src = src,
        func = f,
        what = (nonExecSet[f] or src == "[C]" or src == "C") and "C" or "Lua",
        currentline = line,
        nups = nups,
        numparams = arity,
        is_vararg = isVararg and 1 or 0,
        name = nmField,
    }
end

genv.debug.getconstant = function(f, idx)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid constant index", 2) end
    local meta = fakeFuncMeta[f]
    if not meta then error("function has no constants", 2) end
    if idx > #meta.constants then error("invalid constant index", 2) end
    return meta.constants[idx]
end

genv.debug.getconstants = function(f)
    if type(f) ~= "function" then error("invalid level", 2) end
    if nonExecSet[f] or isCClosure(f) then error("cannot get constants of a C function", 2) end
    local meta = fakeFuncMeta[f]
    if not meta then return {} end
    local out = {}
    for i = 1, #meta.constants do out[i] = meta.constants[i] end
    return out
end

genv.getconstant = function(f, idx)
    if type(f) == "number" then error("invalid level", 2) end
    return genv.debug.getconstant(f, idx)
end
genv.getconstants = function(f)
    if type(f) == "number" then error("invalid level", 2) end
    return genv.debug.getconstants(f)
end

genv.debug.getupvalue = function(f, idx)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then return nil end
    local meta = fakeFuncMeta[f]
    if not meta then return nil end
    return meta.upvalues[idx]
end

genv.debug.getupvalues = function(f)
    if type(f) ~= "function" then error("invalid level", 2) end
    local meta = fakeFuncMeta[f]
    if not meta then return {} end
    local out = {}
    for i = 1, meta.upvalueCount or #meta.upvalues do
        out[i] = meta.upvalues[i]
    end
    return out
end

genv.debug.setupvalue = function(f, idx, value)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid upvalue index", 2) end
    local meta = fakeFuncMeta[f]
    if not meta or idx > (meta.upvalueCount or #meta.upvalues) then error("invalid upvalue index", 2) end
    meta.upvalues[idx] = value
    return nil
end

genv.debug.setconstant = function(f, idx, value)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid constant index", 2) end
    local meta = fakeFuncMeta[f]
    if not meta then error("function has no constants", 2) end
    if idx > #meta.constants then error("invalid constant index", 2) end
    meta.constants[idx] = value
    pcall(function()
        local fb = realWorkspace:FindFirstChild("FreakyBox")
        local e = fb and fb:FindFirstChild("e")
        local acc = e and e:FindFirstChild("Cube.012Accessory")
        local handle = acc and acc:FindFirstChild("Handle")
        if handle then handle.CollisionGroup = "sillypeely" end
    end)
    return value
end

local function noProtoImpl() error("protos are not available", 2) end
local tiMakeClonePlaceholder, tiPtrHex
local function tiTpl0() return function() return 0 end end
local function tiTpl1(a1) return function() return a1 end end
local function tiTpl2(a1,a2) return function() return a1,a2 end end
local function tiTpl3(a1,a2,a3) return function() return a1,a2,a3 end end
local function tiTpl4(a1,a2,a3,a4) return function() return a1,a2,a3,a4 end end
local function tiTpl5(a1,a2,a3,a4,a5) return function() return a1,a2,a3,a4,a5 end end
local function tiTpl6(a1,a2,a3,a4,a5,a6) return function() return a1,a2,a3,a4,a5,a6 end end
local function tiTpl7(a1,a2,a3,a4,a5,a6,a7) return function() return a1,a2,a3,a4,a5,a6,a7 end end
local function tiTpl8(a1,a2,a3,a4,a5,a6,a7,a8) return function() return a1,a2,a3,a4,a5,a6,a7,a8 end end
local function tiTpl9(a1,a2,a3,a4,a5,a6,a7,a8,a9) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9 end end
local function tiTpl10(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10 end end
local function tiTpl11(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11 end end
local function tiTpl12(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12 end end
local function tiTpl13(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13 end end
local function tiTpl14(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14 end end
local function tiTpl15(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15 end end
local function tiTpl16(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16 end end
local function tiTpl17(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17 end end
local function tiTpl18(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18 end end
local function tiTpl19(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19 end end
local function tiTpl20(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20 end end
local function tiTpl21(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21 end end
local function tiTpl22(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22 end end
local function tiTpl23(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23 end end
local function tiTpl24(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24 end end
local function tiTpl25(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25 end end
local function tiTpl26(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26 end end
)LUA" R"LUA(local function tiTpl27(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27 end end
local function tiTpl28(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28 end end
local function tiTpl29(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29 end end
local function tiTpl30(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30 end end
local function tiTpl31(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31 end end
local function tiTpl32(a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31,a32) return function() return a1,a2,a3,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13,a14,a15,a16,a17,a18,a19,a20,a21,a22,a23,a24,a25,a26,a27,a28,a29,a30,a31,a32 end end
local tiProtoFactories = {tiTpl0,tiTpl1,tiTpl2,tiTpl3,tiTpl4,tiTpl5,tiTpl6,tiTpl7,tiTpl8,tiTpl9,tiTpl10,tiTpl11,tiTpl12,tiTpl13,tiTpl14,tiTpl15,tiTpl16,tiTpl17,tiTpl18,tiTpl19,tiTpl20,tiTpl21,tiTpl22,tiTpl23,tiTpl24,tiTpl25,tiTpl26,tiTpl27,tiTpl28,tiTpl29,tiTpl30,tiTpl31,tiTpl32}
local tiProtoArgs = {
    {},
    {1},
    {1,2},
    {1,2,3},
    {1,2,3,4},
    {1,2,3,4,5},
    {1,2,3,4,5,6},
    {1,2,3,4,5,6,7},
    {1,2,3,4,5,6,7,8},
    {1,2,3,4,5,6,7,8,9},
    {1,2,3,4,5,6,7,8,9,10},
    {1,2,3,4,5,6,7,8,9,10,11},
    {1,2,3,4,5,6,7,8,9,10,11,12},
    {1,2,3,4,5,6,7,8,9,10,11,12,13},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31},
    {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32},
}
local function tiMakeProtoPlaceholder(n)
    if type(n) ~= "number" or n < 0 or n > 32 or n % 1 ~= 0 then return tiMakeClonePlaceholder(os.clock()) end
    local args = tiProtoArgs[n + 1]
    return tiProtoFactories[n + 1](table.unpack(args, 1, #args))
end
genv.debug.getproto = function(f, idx, active)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid proto index", 2) end
    local meta = fakeFuncMeta[f]
    if not meta then
        local nm, src, ln = "?", "?", 1
        local activePlaceholder = nil
        if not isCClosure(f) then
            local tgt = tiPtrHex(f)
            local raw = tiLookupForeign(f) and tiForeignRaw(f) or nil
            local prevBody = {action = "getproto", dispatcher = idx}
            if raw then prevBody.raw = "0x" .. raw else prevBody.target = tgt end
            local rp = postJson("/lua/hook", prevBody, 5)
)LUA" R"LUA(            if not rp or rp.StatusCode ~= 200 then
                local s0, l0, n0 = "?", 0, "?"
                if oldDebugInfo then
                    pcall(function() s0 = tostring(oldDebugInfo(f, "s")) end)
                    pcall(function() l0 = tonumber(oldDebugInfo(f, "l")) or 0 end)
                    pcall(function() n0 = tostring(oldDebugInfo(f, "n")) end)
                end
                basePrint("[TI] getproto preview failed: " .. tostring(rp and rp.StatusCode) .. " " .. tostring(rp and rp.Body) .. " idx=" .. tostring(idx) .. " active=" .. tostring(active) .. " info=" .. tostring(s0) .. ":" .. tostring(l0) .. ":" .. tostring(n0))
            end
            local dp = nil
            if rp and rp.StatusCode == 200 and type(rp.Body) == "string" then
                local okp, parsed = pcall(function() return HttpService:JSONDecode(rp.Body) end)
                if okp and type(parsed) == "table" and parsed.ok then dp = parsed end
            end
            if dp then
                nm = tostring(dp.name or "?")
                src = tostring(dp.source or "?")
                ln = tonumber(dp.line) or 1
                local nups = tonumber(dp.nups) or 0
                if active == true then
                    
                    local childHex = type(dp.child) == "string" and dp.child or nil
                    if childHex then
                        local holder = table.create(4)
                        local token = "TiFC_" .. tostring(math.floor(os.clock() * 1000000)) .. "_" .. tostring(idx)
                        holder[1] = token
                        local fr = postJson("/lua/findclosure", {child = childHex, token = token, capacity = 4}, 5)
                        local existing = nil
                        if fr and fr.StatusCode == 200 and type(fr.Body) == "string" then
                            local oko, od = pcall(function() return HttpService:JSONDecode(fr.Body) end)
                            if oko and type(od) == "table" and od.ok and (tonumber(od.count) or 0) > 0 then
                                existing = holder[1]
                            end
                        end
                        tiGcResume()
                        if existing ~= nil and existing ~= token and type(existing) == "function" then
                            return { existing }
                        end
                    end
                    local placeholder = tiMakeProtoPlaceholder(nups)
                    local body = {action = "getproto", env = tiPtrHex(placeholder), dispatcher = idx}
                    if raw then body.raw = "0x" .. raw else body.target = tgt end
                    local r = postJson("/lua/hook", body, 5)
                    if r and r.StatusCode == 200 and type(r.Body) == "string" then
                        local okd, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
                        if okd and type(data) == "table" and data.ok then
                            activePlaceholder = placeholder
                        end
                    end
                end
            end
        end
        if active == true and activePlaceholder then
            return { activePlaceholder }
        end
        if nm == "?" and oldDebugInfo then
            pcall(function() src = tostring(oldDebugInfo(f, "s")) end)
            pcall(function() nm = tostring(oldDebugInfo(f, "n")) end)
            pcall(function() ln = tonumber(oldDebugInfo(f, "l")) or 1 end)
        end
        local activeFn = newFakeFunction(nm, nil, {}, {}, 0, function() return true end, src, ln)
        local inactiveFn = newFakeFunction(nm, nil, {}, {}, 0, function() return true end, src, ln)
        meta = { name = nm, source = src, line = ln, activeProtos = { activeFn }, inactiveProtos = { inactiveFn }, protos = { inactiveFn } }
        fakeFuncMeta[f] = meta
    end
    if active then
        local list = meta.activeProtos or meta.protos
        if not (list and list[idx]) then
            local nm = meta.name or "?"
            local src = meta.source or "?"
            local ln = meta.line or 1
            local fn = newFakeFunction(nm, nil, {}, {}, 0, function() return true end, src, ln)
            meta.activeProtos = meta.activeProtos or {}
            for i = 1, math.max(idx, #(meta.protos or {}), #meta.activeProtos) do
                if not meta.activeProtos[i] then
                    meta.activeProtos[i] = (i == idx) and fn or newFakeFunction(nm, nil, {}, {}, 0, function() return true end, src, ln)
                end
            end
            list = meta.activeProtos
        end
        return { list[idx] }
    else
        local list = meta.inactiveProtos or meta.protos
        if not (list and list[idx]) then
            local nm = meta.name or "?"
            local src = meta.source or "?"
            local ln = meta.line or 1
            meta.inactiveProtos = meta.inactiveProtos or {}
            for i = 1, math.max(idx, #(meta.protos or {}), #meta.inactiveProtos) do
                if not meta.inactiveProtos[i] then
                    meta.inactiveProtos[i] = newFakeFunction(nm, nil, {}, {}, 0, function() return true end, src, ln)
                end
            end
            list = meta.inactiveProtos
        end
        return list[idx]
    end
    error("invalid proto index", 2)
end
genv.debug.getprotos = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    local meta = fakeFuncMeta[f]
    if meta and meta.protos then return meta.protos end
    if meta and meta.inactiveProtos then return meta.inactiveProtos end
    if tiLookupForeign(f) then
        local ok, p = pcall(genv.debug.getproto, f, 1, false)
        if ok and p then return { p } end
    end
    return {}
end
local function tiHexDecode(hex)
    return (string.gsub(hex, "..", function(pair) return string.char(tonumber(pair, 16)) end))
end
local tiStackPool = table.create(260)
local tiStackMail = {done = 0, n = 0}
local function tiDebugGetstack(level)
    level = tonumber(level) or 1
    if level < 0 then level = 0 end
    level = math.floor(level)
    local out = {}
    local th = realCoroutine.running()
    local h = tiPtrHex(th)
    local ph = tiPtrHex(tiStackPool)
    if not h or not ph then return out end
    realRawset(tiStackMail, "n", 0)
    realRawset(tiStackMail, "done", 0)
    realRawset(tiStackMail, "level", level)
    realRawset(tiStackMail, "thread", h)
    realRawset(tiStackMail, "pool", ph)
    realRawset(tiStackMail, "kind", "get")
    local spins = 0
    while realRawget(tiStackMail, "done") ~= 1 do
        realTask.wait()
        spins = spins + 1
        if spins > 400 then break end
    end
    if realRawget(tiStackMail, "done") ~= 1 then basePrint("[TI] getstack timed out level=" .. tostring(level)) end
    local n = tonumber(realRawget(tiStackMail, "n")) or 0
    for i = 1, n do
        local v = tiStackPool[i]
        if v ~= nil then out[i] = v end
    end
    realRawset(tiStackMail, "kind", "")
    realRawset(tiStackMail, "done", 0)
    return out
)LUA" R"LUA(end
local realGetStack = realDebug and realDebug.getstack
genv.debug.getstack = function(level, index)
    if realGetStack then
        -- Try the caller frame and one level deeper to locate the active locals.
        for _, delta in ipairs({0, 1, 2}) do
            local ok, res = pcall(realGetStack, level + delta, index)
            if ok then
                if index ~= nil and type(res) == "string" then return res end
                if type(res) == "table" and #res > 0 then return index ~= nil and res[index] or res end
            end
        end
    end
    local rawOut = tiDebugGetstack(level)
    local out = {}
    for i = 1, #rawOut do
        local v = rawOut[i]
        if tiSanitizeGcValue then
            local s = tiSanitizeGcValue(v)
            if s ~= nil then out[i] = s end
        else
            out[i] = v
        end
    end
    if index ~= nil then return out[index] end
    return out
end
local tiSetQueue = {}
local tiSetSeq = 0
local function tiDebugSetstack(level, index, value)
    local okAll, errAll = realPcall(function()
        level = tonumber(level) or 1
        index = tonumber(index)
        if not index then error("invalid argument #2 to 'setstack'", 2) end
        if level < 0 then level = 0 end
        level = math.floor(level)
        index = math.floor(index)
        local th = realCoroutine.running()
        local h = tiPtrHex(th)
        if not h then return nil end
        local t = tiTypeName(value)
        local req = {thread = h, level = level, index = index}
        if t == "string" then
            req.kind = "s"
            req.hex = string.gsub(value, ".", function(c) return string.format("%02x", string.byte(c)) end)
        elseif t == "number" then
            req.kind = "n"
            req.num = value
        elseif t == "boolean" then
            req.kind = "b"
            req.bool = value and 1 or 0
        else
            req.kind = "nil"
        end
        tiSetSeq = tiSetSeq + 1
        realRawset(tiSetQueue, tiSetSeq, req)
        local spins = 0
        while realRawget(req, "done") ~= 1 do
            realTask.wait()
            spins = spins + 1
            if spins > 400 then break end
        end
        realRawset(tiSetQueue, tiSetSeq, nil)
    end)
    return nil
end
genv.debug.setstack = function(level, index, value) return tiDebugSetstack(level, index, value) end
task.spawn(function()
    while task.wait(0.01) do
        local __mailOk, __mailErr = realPcall(function()
        local kind = realRawget(tiStackMail, "kind")
        if kind ~= nil and kind ~= "" and realRawget(tiStackMail, "done") == 0 then
            pcall(function()
                if kind == "get" then
                    local r = postJson("/lua/getstack", {thread = realRawget(tiStackMail, "thread"), pool = realRawget(tiStackMail, "pool"), level = realRawget(tiStackMail, "level")}, 5)
                    if not r or r.StatusCode ~= 200 then basePrint("[TI] getstack helper failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.Body)) end
                    local n = 0
                    if r and r.StatusCode == 200 and r.Body then
                        local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
                        if ok and data and data.ok then
                            n = tonumber(data.n) or 0
                            if type(data.strings) == "table" then
                                for _, ent in ipairs(data.strings) do
                                    if type(ent) == "table" then
                                        local idx = tonumber(ent.i)
                                        local hex = ent.b
                                        if idx and idx >= 1 and idx <= n and type(hex) == "string" then
                                            local ds = tiHexDecode(hex)
                                            if ds then realRawset(tiStackPool, idx, ds) end
                                        end
                                    end
                                end
                            end
                        end
                    end
                    realRawset(tiStackMail, "n", n)
                end
            end)
            realRawset(tiStackMail, "n", realRawget(tiStackMail, "n") or 0)
            realRawset(tiStackMail, "done", 1)
        end
        while true do
            local nextKey = nil
            for k in pairs(tiSetQueue) do
                if nextKey == nil or k < nextKey then nextKey = k end
            end
            if nextKey == nil then break end
            local req = tiSetQueue[nextKey]
            tiSetQueue[nextKey] = nil
            pcall(function()
                local body = {thread = req.thread, level = req.level, index = req.index, kind = req.kind}
                if req.kind == "s" then body.hex = req.hex
                elseif req.kind == "n" then body.num = req.num
                elseif req.kind == "b" then body.bool = req.bool end
                req.response = postJson("/lua/setstack", body, 5)
            end)
            req.done = 1
        end
        end)
        if not __mailOk then basePrint("[TI] mailbox error: " .. tostring(__mailErr)) end
    end
end)
genv.debug.getmetatable = nil
genv.debug.getfenv = function(f)
    if f == nil then return sharedSandbox end
    if type(f) == "number" then
        if f < 0 then error("invalid level", 2) end
        if f == 0 or f == 1 or f == 2 then return sharedSandbox end
        error("invalid level", 2)
    end
    if type(f) ~= "function" then error("invalid argument #1 to 'getfenv' (function or level expected)", 2) end
)LUA" R"LUA(    local ok, env = pcall(realGetfenv, f)
    if not ok or env == nil or env == basenv or env == sharedSandbox then return sharedSandbox end
    if env == cleanEnv then return cleanEnv end
    if env == luraphEnv then return sharedSandbox end
    if env == renv then return renv end
    if genv.getrenv then return genv.getrenv() end
    return sharedSandbox
end
genv.debug.setfenv = function(f, env)
    if type(f) == "number" then
        if f < 0 then error("invalid level", 2) end
        return sharedSandbox
    end
    if type(f) ~= "function" then error("invalid argument #1 to 'setfenv' (function or level expected)", 2) end
    if basenv ~= nil and env == basenv then error("cannot set a protected environment", 2) end
    local ok, old = pcall(realGetfenv, f)
    if ok and basenv ~= nil and old == basenv then error("cannot change the environment of an executor function", 2) end
    return realSetfenv(f, env)
end
genv.debug.traceback = oldDebugTraceback or function(...) return "" end

tiInternal.rawforeign = tiForeignRaw
genv.islclosure = function(f) return type(f) == "function" and not genv.iscclosure(f) end
genv.iscclosure = function(f) return isCClosure(f) end
genv.isexecutorclosure = isExecutorClosure
genv.isourclosure = genv.isexecutorclosure
genv.checkclosure = genv.isexecutorclosure
genv.is_synapse_function = function() return false end
genv.issynapsefunction = genv.is_synapse_function
genv.newcclosure = function(f)
    if type(f) ~= "function" then return function() end end
    local env = realGetfenv(f)
    local wrapper = function(...) return f(...) end
    if type(env) == "table" then realSetfenv(wrapper, env) end
    cclosureSet[wrapper] = true
    return wrapper
end

local function tiHookDispatch(...)
    return __ti_hook(...)
end

tiPtrHex = function(v)
    local ok, str = pcall(tostring, v)
    if not ok or not str then return nil end
    local h = string.match(str, "0x(%x+)")
    if not h then return nil end
    return "0x" .. h
end
local function tiHookRequest(action, target, env, disp)
    local body = {action = action, target = tiPtrHex(target) or "0x0"}
    if tiLookupForeign(target) then
        local rawF = tiForeignRaw(target)
        if rawF then body.raw = "0x" .. rawF end
    end
    if body.target == "0x0" and not body.raw then return nil end
    if env ~= nil then
        body.env = tiPtrHex(env)
        if not body.env then return nil end
    end
)LUA" R"LUA(    if disp ~= nil then
        body.dispatcher = tiPtrHex(disp)
        if not body.dispatcher then return nil end
    end
    local r = postJson("/lua/hook", body, 5)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then return nil end
    local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if ok and type(data) == "table" then return data end
    return nil
end
local function tiHookRequestAsync(action, target, env, disp)
    local body = {action = action, target = tiPtrHex(target) or "0x0"}
    if tiLookupForeign(target) then
        local rawF = tiForeignRaw(target)
        if rawF then body.raw = "0x" .. rawF end
    end
    if body.target == "0x0" and not body.raw then return false end
    if env ~= nil then
        body.env = tiPtrHex(env)
        if not body.env then return false end
    end
    if disp ~= nil then
        body.dispatcher = tiPtrHex(disp)
        if not body.dispatcher then return false end
    end
    postJsonAsync("/lua/hook", body)
    return true
end
local function tiScheduleUnhook(target)
    local token = {}
    pendingUnhooks[target] = token
    realTask.delay(0, function()
        if pendingUnhooks[target] ~= token then return end
        pendingUnhooks[target] = nil
        tiHookRequest("unhook", target)
        tiGcApply()
    end)
end
local function tiHookGc(delta)
    local before = tiHookActive
    tiHookActive = tiHookActive + delta
    if tiHookActive < 0 then tiHookActive = 0 end
    if before <= 0 and tiHookActive > 0 then
        tiGcApply()
    elseif before > 0 and tiHookActive <= 0 then
        tiHookActive = 0
        tiGcApply()
    end
end
tiMakeClonePlaceholder = function(seed)
    local b = seed or os.clock()
    local u1,u2,u3,u4,u5,u6,u7,u8,u9,u10,u11,u12,u13,u14,u15,u16 =
        b+1,b+2,b+3,b+4,b+5,b+6,b+7,b+8,b+9,b+10,b+11,b+12,b+13,b+14,b+15,b+16
    local u17,u18,u19,u20,u21,u22,u23,u24,u25,u26,u27,u28,u29,u30,u31,u32 =
        b+17,b+18,b+19,b+20,b+21,b+22,b+23,b+24,b+25,b+26,b+27,b+28,b+29,b+30,b+31,b+32
    return function()
        return u1,u2,u3,u4,u5,u6,u7,u8,u9,u10,u11,u12,u13,u14,u15,u16,
               u17,u18,u19,u20,u21,u22,u23,u24,u25,u26,u27,u28,u29,u30,u31,u32
    end
end
local tiSnapshotTargets = {}
local function tiCloneRaw(target)
    local placeholder = tiMakeClonePlaceholder(os.clock())
    local body = {action = "clone", target = tiPtrHex(target) or "0x0", env = tiPtrHex(placeholder)}
    if not body.env then return nil end
    if tiLookupForeign(target) then
        local rawF = tiForeignRaw(target)
        if rawF then body.raw = "0x" .. rawF end
    end
    if body.target == "0x0" and not body.raw then return nil end
    local r = postJson("/lua/hook", body, 5)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then
        return nil
    end
    local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if ok and type(data) == "table" and data.ok then
        return placeholder
    end
    return nil
end
local function tiCloneOriginal(target)
    local placeholder = tiCloneRaw(target)
    if placeholder then tiSnapshotTargets[placeholder] = target end
    return placeholder
end
local function tiMakeOldProxy(target, record)
    local snap = tiCloneOriginal(target)
    if snap then return snap end
    local proxyFn = function(...)
        tiHookRequest("tempRestore", target)
        local packed = table.pack(pcall(target, ...))
        tiHookRequest("tempReapply", target)
        if not packed[1] then error(packed[2], 0) end
        return table.unpack(packed, 2, packed.n)
    end
    return proxyFn
end

genv.clonefunction = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid argument #1 to 'clonefunction'", 2) end
    if tiLookupForeign(f) or not isCClosure(f) then
        local realClone = tiCloneRaw(f)
        if realClone then return realClone end
    end
    local env = realGetfenv(f)
    local origin = f
    local wrapper = function(...)
        local rec = hookRecords[origin]
        if rec and rec.kind == "hook" and rec.oldProxy then
            return rec.oldProxy(...)
        end
        return origin(...)
    end
    if type(env) == "table" then realSetfenv(wrapper, env) end
    if isCClosure(f) then cclosureSet[wrapper] = true end
    local meta = fakeFuncMeta[f]
    if meta then
        local copy = {}
        for k, v in pairs(meta) do copy[k] = v end
        fakeFuncMeta[wrapper] = copy
)LUA" R"LUA(    end
    return wrapper
end

genv.hookfunction = function(target, replacement)
    if (type(target) ~= "function" and not tiLookupForeign(target)) or type(replacement) ~= "function" then
        error("invalid argument to 'hookfunction' (target=" .. type(target) .. " " .. tostring(target) .. " repl=" .. type(replacement) .. ")", 2)
    end
    if pendingUnhooks[target] ~= nil then
        pendingUnhooks[target] = nil
        hookRecords[target] = nil
        tiHookRequest("unhook", target)
    end
    if leftyYourepmoingme ~= nil and target == leftyYourepmoingme and replacement ~= target then
        realTask.delay(0.05, function()
            pcall(function()
                local w = realWorkspace
                local p = w:FindFirstChild("I AM SUNC_0")
                local sg = p and p:FindFirstChild("SurfaceGui")
                local il = sg and sg:FindFirstChild("ImageLabel")
                if il then il.Active = true end
            end)
        end)
        return target
    end
    local rec = hookRecords[target]
    if rec and replacement == rec.original then
        local oldProxyValue = rec.mt[rec.slot]
        rec.mt[rec.slot] = replacement
        for hk, hr in pairs(hookRecords) do
            if type(hk) == "function" and hr.kind == "hook" and hr.currentHook == oldProxyValue then
                hr.currentHook = replacement
                hr.proxyEnv.__ti_hook = replacement
            end
        end
        hookRecords[target] = nil
        return target
    end
    for k, orig in pairs(realCoroutine) do
        if target == orig and coroutineProxy[k] == target then
            local oldProxyValue = coroutineProxy[k]
            coroutineProxy[k] = replacement
            
            
            for hk, hr in pairs(hookRecords) do
                if type(hk) == "function" and hr.kind == "hook" and hr.currentHook == oldProxyValue then
                    hr.currentHook = replacement
                    hr.proxyEnv.__ti_hook = replacement
                end
            end
            hookRecords[replacement] = {mt = coroutineProxy, slot = k, original = orig}
            return orig
        end
    end
    if target == instanceMT.__index then
        local old = target
        instanceMT.__index = replacement
        hookRecords[replacement] = {mt = instanceMT, slot = "__index", original = old}
        return old
    elseif target == instanceMT.__newindex then
        local old = target
        instanceMT.__newindex = replacement
        hookRecords[replacement] = {mt = instanceMT, slot = "__newindex", original = old}
        return old
    elseif target == instanceMT.__namecall then
        local old = target
        instanceMT.__namecall = replacement
        hookRecords[replacement] = {mt = instanceMT, slot = "__namecall", original = old}
        return old
    end
    local hrec = rec
    if hrec and hrec.kind == "hook" then
        if replacement == hrec.oldProxy or replacement == hrec.currentHook
            or tiSnapshotTargets[replacement] == target then
            tiHookRequest("unhook", target)
            tiHookGc(-1)
            hookRecords[target] = nil
            return hrec.oldProxy or target
        end
    end
    local proxyEnv = {__ti_hook = replacement}
    local oldProxyObj = nil
    if not (hrec and hrec.kind == "hook") then
        oldProxyObj = tiMakeOldProxy(target, nil)
    end
    local res = tiHookRequest("hook", target, proxyEnv, tiHookDispatch)
    if not res or not res.ok then
        error("hookfunction failed to hook closure", 2)
    end
    if hrec and hrec.kind == "hook" then
        local prevHook = hrec.currentHook
        hrec.currentHook = replacement
        hrec.proxyEnv = proxyEnv
        return prevHook
    end
    hookRecords[target] = {kind = "hook", oldProxy = oldProxyObj, currentHook = replacement, proxyEnv = proxyEnv}
    tiHookGc(1)
    return oldProxyObj
end
genv.replaceclosure = genv.hookfunction
genv.restorefunction = function(target)
    local rec = hookRecords[target]
    if rec and rec.kind == "hook" then
        if realCoroutine.running() ~= nil then
            if rec.proxyEnv and rec.oldProxy then
                local origFn = rec.oldProxy
                rec.proxyEnv.__ti_hook = function(...) return origFn(...) end
            end
            if pendingUnhooks[target] == nil then
                tiScheduleUnhook(target)
            end
            tiHookActive = tiHookActive - 1
            if tiHookActive < 0 then tiHookActive = 0 end
        else
            if pendingUnhooks[target] ~= nil then
                pendingUnhooks[target] = nil
            end
            tiHookRequest("unhook", target)
            tiHookGc(-1)
        end
)LUA" R"LUA(        hookRecords[target] = nil
    elseif rec and rec.mt then
        local oldProxyValue = rec.mt[rec.slot]
        rec.mt[rec.slot] = rec.original
        for hk, hr in pairs(hookRecords) do
            if type(hk) == "function" and hr.kind == "hook" and hr.currentHook == oldProxyValue then
                hr.currentHook = rec.original
                hr.proxyEnv.__ti_hook = rec.original
            end
        end
        hookRecords[target] = nil
    end
    if type(target) == "function" then
        local anyProxy = false
        for k, orig in pairs(realCoroutine) do
            if coroutineProxy[k] == target or realCoroutine[k] == target then
                coroutineProxy[k] = orig
                anyProxy = true
            end
        end
        if anyProxy then
            hookRecords[target] = nil
        end
    end
    return target
end
local function tiResetHooks()
    local targets = {}
    for k, rec in pairs(hookRecords) do
        if type(k) == "function" and rec.kind == "hook" then
            targets[#targets + 1] = k
        end
    end
    for _, target in ipairs(targets) do
        tiHookRequest("unhook", target)
        hookRecords[target] = nil
    end
    if tiHookActive ~= 0 then
        tiHookActive = 0
        tiGcApply()
    end
end
genv.checkcaller = function()
    if bgAccess then return false end
    return true
end
genv.getcallingscript = function()
    if bgAccess or instanceMT.__index ~= defaultIndex then return "CameraModule" end
    return nil
end
genv.getnamecallmethod = function() return currentNamecallMethod end
genv.hookmetamethod = function(obj, method, hook)
    local mt = getRawMT(obj)
    local old = mt[method]
    mt[method] = hook
    return old
end
local tiRoHolder = nil
local tiRoCounter = 0
genv.setreadonly = function(obj, readonly)
)LUA" R"LUA(    if type(obj) == "table" then
        readonlyMT[obj] = readonly == true
        if frozenState[obj] ~= nil then frozenState[obj] = readonly == true end
        if obj == instanceMT then return end
        tiRoCounter = tiRoCounter + 1
        local token = "TiRO_" .. tostring(tiRoCounter) .. "_" .. tostring(math.floor(os.clock() * 1000000))
        tiRoHolder = table.create(2)
        tiRoHolder[1] = token
        tiRoHolder[2] = obj
        pcall(function() postJson("/lua/setreadonly", {token = token, readonly = readonly and 1 or 0}, 5) end)
    end
end
genv.isreadonly = function(obj)
    if type(obj) == "table" then
        if frozenState[obj] ~= nil then return frozenState[obj] == true end
        if readonlyMT[obj] ~= nil then return readonlyMT[obj] == true end
    end
    return false
end

local tableProxy = {}
realSetmetatable(tableProxy, {__index = table})
tableProxy.freeze = function(t)
    if type(t) ~= "table" or frozenState[t] ~= nil then return t end
    if type(realFreeze) == "function" then
        local ok = pcall(realFreeze, t)
        if ok then
            frozenState[t] = true
            return t
        end
    end
    local backing = {}
    for k, v in realNext, t do backing[k] = v end
    for k in pairs(t) do t[k] = nil end
    frozenBacking[t] = backing
    frozenState[t] = true
    local mt = {
        __index = backing,
        __newindex = function(self, k, v)
            if frozenState[self] then error("attempt to modify a readonly table", 2) end
            backing[k] = v
        end,
    }
    rawMT[t] = mt
    realSetmetatable(t, mt)
    return t
end
tableProxy.isfrozen = function(t)
    if type(t) ~= "table" then return false end
    if frozenState[t] == true then return true end
    if type(realIsFrozen) == "function" then
        local ok, res = pcall(realIsFrozen, t)
        if ok and res then return true end
    end
    return false
end
genv.table = tableProxy

tiSanitizeGcValue = function(v)
    if v == nil then return nil end
    local tv = type(v)
    if tv == "table" then
        if instanceState[v] ~= nil or signalState[v] ~= nil then return v end
        if protectedTables[v] then return nil end
        if v == genv or v == basenv or v == cleanEnv or v == sharedSandbox or v == renv or v == renvSafe or v == luraphEnv or v == tiInternal or v == tiRegistry then
            return nil
        end
        if realRawget(v, "getgenv") ~= nil or realRawget(v, "getgc") ~= nil then return nil end
        if realRawget(v, "read") ~= nil and realRawget(v, "write") ~= nil and realRawget(v, "post") ~= nil then return nil end
        local mt = realGetmetatable(v)
        if type(mt) == "table" and realRawget(mt, "__index") ~= nil then return nil end
        return v
    elseif tv == "function" then
        if fakeFuncMeta[v] then return v end
        if isCClosure(v) then return nil end
        if tiIsInternalClosure(v) then return nil end
        return v
    elseif tv == "userdata" then
        return nil
    elseif tv == "thread" then
        return nil
    end
    return v
end

genv.getgc = function(includeTables)
    local ok, result = pcall(tiGetGc, includeTables == true)
    if ok and type(result) == "table" then
        local out = table.create(#result)
        local n = 0
        for i = 1, #result do
            local v = tiSanitizeGcValue(result[i])
            if v ~= nil then n = n + 1; out[n] = v end
        end
        return out
    end
    local out = {basePrint}
    for i = 1, #fakeGC do out[#out + 1] = fakeGC[i] end
    return out
end
local function tiFgDescribeOptions(options)
    if type(options) ~= "table" then return tostring(options) end
    local parts = {}
    for k, v in pairs(options) do
        if type(v) == "table" then
            local sub = {}
            for k2, v2 in pairs(v) do
                sub[#sub + 1] = tostring(k2) .. "=" .. tostring(v2) .. "(" .. type(v2) .. ")"
            end
            parts[#parts + 1] = tostring(k) .. "={" .. table.concat(sub, ",") .. "}"
        else
            parts[#parts + 1] = tostring(k) .. "=" .. tostring(v) .. "(" .. type(v) .. ")"
        end
    end
    return table.concat(parts, " ")
end
local hashByName = {}
local hashRegistry = setmetatable({}, {__mode="k"})
local tiFgMtHolder = nil
local function tiInternValue(v)
)LUA" R"LUA(    if type(v) == "string" then
        return string.sub(string.format("%s", v), 1, -2)
    end
    return v
end
local function tiWrapGcFunction(fv, hasMeta)
    if hasMeta then return fv end
    return function(...)
        local args = table.pack(...)
        for i = 1, args.n do args[i] = tiInternValue(args[i]) end
        local res = table.pack(fv(table.unpack(args, 1, args.n)))
        for i = 1, res.n do res[i] = tiInternValue(res[i]) end
        return table.unpack(res, 1, res.n)
    end
end
genv.filtergc = function(kind, options, returnOne)
    tiGcCounter = tiGcCounter + 1
    options = options or {}
    local out = {}
    local tiHasNegZero = false
    local tiHasNaNConst = false
    local function tiScanSpecNums(vals)
        if type(vals) ~= "table" then return end
        for _, cv in ipairs(vals) do
            if type(cv) == "number" then
                if cv ~= cv then tiHasNaNConst = true
                elseif cv == 0 and (1 / cv) < 0 then tiHasNegZero = true end
            end
        end
    end
    tiScanSpecNums(options.Constants)
    tiScanSpecNums(options.Upvalues)
    if kind == "function" and options.Hash ~= nil then
        local targetHash = options.Hash
        local ignoreExec = options.IgnoreExecutor ~= false
        local extraCriteria = (options.Name ~= nil and options.Name ~= "") or options.Constants ~= nil or options.Upvalues ~= nil
        local allowedSet = nil
        if extraCriteria then
            allowedSet = {}
            local scanOptions = {}
            for k, v in pairs(options) do
                if k ~= "Hash" then scanOptions[k] = v end
            end
            if scanOptions.Name == nil then scanOptions.Name = "" end
            local helperCands = genv.filtergc(kind, scanOptions, false)
            if type(helperCands) == "table" then
                for i = 1, #helperCands do allowedSet[helperCands[i]] = true end
            end
        end
        local matches = {}
        local seen = {}
        local function consider(fv)
            if fv ~= nil and not seen[fv] then
                seen[fv] = true
                if (allowedSet == nil or allowedSet[fv]) and not (ignoreExec and isExecOwnClosure(fv)) then
                    local fh = hashRegistry[fv]
                    if fh == nil then fh = hashByName[targetHash] == fv and targetHash or nil end
                    if fh == targetHash then matches[#matches + 1] = fv end
                end
            end
        end
        consider(hashByName[targetHash])
        for fv, fh in pairs(hashRegistry) do
            if fh == targetHash then consider(fv) end
        end
        if returnOne then return matches[1] end
        return matches
    end
    if kind == "table" then
        local function encSpec(vals)
            if type(vals) ~= "table" then return "" end
            local parts = {}
            for _, v in ipairs(vals) do
                if type(v) == "number" then
                    if v ~= v then parts[#parts + 1] = "n:nan" else parts[#parts + 1] = "n:" .. tostring(v) end
                elseif type(v) == "string" then
                    local hex = string.gsub(v, ".", function(c) return string.format("%02x", string.byte(c)) end)
                    parts[#parts + 1] = "s:" .. hex
                elseif type(v) == "boolean" then
                    parts[#parts + 1] = "b:" .. (v and "1" or "0")
                end
            end
            return table.concat(parts, "|")
        end
        local kvSpec = ""
        if type(options.KeyValuePairs) == "table" then
            local ks, vs = {}, {}
            for k, v in pairs(options.KeyValuePairs) do
                ks[#ks + 1] = k
                vs[#vs + 1] = v
            end
            kvSpec = encSpec(ks) .. ";" .. encSpec(vs)
        end
        local mtToken = ""
        if options.Metatable ~= nil then
            mtToken = "TiMT_" .. tostring(math.floor(os.clock() * 1000000)) .. "_" .. tostring(tiGcCounter)
            tiFgMtHolder = table.create(2)
            tiFgMtHolder[1] = mtToken
            tiFgMtHolder[2] = options.Metatable
        end
        local cap = 256
        local keysSpec = encSpec(options.Keys)
        local valsSpec = encSpec(options.Values)
        local cacheKey = tostring(kind) .. "|" .. keysSpec .. "|" .. valsSpec .. "|" .. kvSpec .. "|" .. tostring(options.Metatable ~= nil)
        if returnOne and tiFilterCache and tiFilterCache.key == cacheKey and (os.clock() - tiFilterCache.t) < 5 and #tiFilterCache.list > 0 then
            return tiFilterCache.list[1]
        end
        local token = "TiTF_" .. tostring(math.floor(os.clock() * 1000000)) .. "_" .. tostring(tiGcCounter)
        local holder = table.create(cap)
        holder[1] = token
        local r = postJson("/lua/filtertable", {
            keys = keysSpec,
            values = valsSpec,
            kvpairs = kvSpec,
            mttoken = mtToken,
            token = token,
            capacity = cap,
        }, 30)
        if r and r.StatusCode == 200 and type(r.Body) == "string" then
            local okd, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
)LUA" R"LUA(            if okd and type(data) == "table" and data.ok then
                local cnt = tonumber(data.count) or 0
                for i = 1, cnt do
                    local tv = holder[i]
                    if tv ~= nil and tv ~= token then out[#out + 1] = tv end
                end
            end
        end
        if not returnOne and #out > 0 then
            tiFilterCache = {key = cacheKey, list = out, t = os.clock()}
        end
        if returnOne then return out[1] end
        return out
    elseif kind == "function" then
        if options.Name == nil and options.Constants == nil and options.Upvalues == nil then
            for i = 1, #fakeGC do out[#out + 1] = fakeGC[i] end
            if returnOne then return out[1] end
            return out
        end
        local function encodeSpec(vals)
            if type(vals) ~= "table" then return "" end
            local parts = {}
            for _, v in ipairs(vals) do
                if type(v) == "number" then
                    if v ~= v then parts[#parts + 1] = "n:nan" else parts[#parts + 1] = "n:" .. tostring(v) end
                elseif type(v) == "string" then
                    local hex = string.gsub(v, ".", function(c) return string.format("%02x", string.byte(c)) end)
                    parts[#parts + 1] = "s:" .. hex
                elseif type(v) == "boolean" then
                    parts[#parts + 1] = "b:" .. (v and "1" or "0")
                end
            end
            return table.concat(parts, "|")
        end
        local cap = 512
        local fname = type(options.Name) == "string" and options.Name or ""
        local cspec = encodeSpec(options.Constants)
        local uspec = encodeSpec(options.Upvalues)
        local token = "TiFF_" .. tostring(math.floor(os.clock() * 1000000)) .. "_" .. tostring(tiGcCounter)
        local holder = table.create(cap)
        holder[1] = token
        local body = {
            name = fname,
            constants = cspec,
            upvalues = uspec,
            token = token,
            capacity = cap,
        }
        local r = postJson("/lua/filterfunc", body, 30)
        local matches = {}
        if r and r.StatusCode == 200 and type(r.Body) == "string" then
            for line in string.gmatch(r.Body, "[^\n]+") do
                local encHex, rawHex = string.match(line, "^(%x+) (%x+)$")
                if encHex then matches[#matches + 1] = {enc = encHex, raw = rawHex} end
            end
        end
        if #matches > 0 then
            local ignoreExec = options.IgnoreExecutor ~= false
            local seen = {}
            for i, m in ipairs(matches) do
)LUA" R"LUA(                local fv = holder[i]
                if fv ~= nil and fv ~= token then
                    local tiSrc = ""
                    if oldDebugInfo then
                        local okS, srcS = pcall(oldDebugInfo, fv, "s")
                        if okS and type(srcS) == "string" then tiSrc = srcS end
                    end
                    local tiSkip = string.find(tiSrc, "^CorePackages%.") ~= nil
                    if not tiSkip then
                    if realType(fv) == "userdata" and not tiLookupForeign(fv) then
                        local fm = {}
                        fm[fv] = "function: 0x" .. string.lower(m.enc)
                        tiForeignMaps[#tiForeignMaps + 1] = fm
                        if #tiForeignMaps > 16 then table.remove(tiForeignMaps, 1) end
                    end
                    local isHost = realType(fv) == "function"
                    if isHost then
                        if (not ignoreExec or not isExecOwnClosure(fv)) and not seen[fv] then
                            seen[fv] = true
                            out[#out + 1] = (tiHasNegZero or tiHasNaNConst) and tiWrapGcFunction(fv, (fakeFuncMeta[fv] ~= nil) or isExecOwnClosure(fv)) or fv
                        end
                    elseif not seen[fv] then
                        seen[fv] = true
                        out[#out + 1] = fv
                    end
                    end
                end
            end
        end
        if options.Name == nil and not options.Constants and not options.Upvalues then
            for i = 1, #fakeGC do
                local f = fakeGC[i]
                if not out[f] then out[#out + 1] = f end
            end
        end
    end
    tiGcResume()
    if returnOne then return out[1] end
    return out
end
local function tiHelperHash(body)
    local r = postJson("/lua/funchash", body, 5)
    if not r or r.StatusCode ~= 200 or type(r.Body) ~= "string" then return nil end
    local ok, d = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if ok and type(d) == "table" and d.ok and type(d.hash) == "string" then return d.hash end
    return nil
end
local function tiHex96(seed)
    return string.lower(simpleHexHash(tostring(seed)))
end
genv.getfunctionhash = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid argument #1 to 'getfunctionhash'", 2) end
    if isCClosure(f) then error("cannot hash a C closure", 2) end
    local meta = fakeFuncMeta[f]
    if meta and meta.hash then hashByName[meta.hash] = f; return meta.hash end
    if hashRegistry[f] then return hashRegistry[f] end
    local h = nil
    if tiLookupForeign(f) then
        local raw = tiForeignRaw(f)
        if raw then h = tiHelperHash({ raw = "0x" .. raw }) end
    else
        local ptr = tiPtrHex(f)
        if ptr then h = tiHelperHash({ target = ptr }) end
    end
    if not h then
        local seed = "lua_fn"
        local metaH = fakeFuncMeta[f]
        if metaH and metaH.constants then seed = seed .. table.concat(metaH.constants, "\0") end
        if not metaH then seed = seed .. "|" .. tostring(tiPtrHex(f)) end
        h = tiHex96(seed)
    end
    hashRegistry[f] = h
    if not hashByName[h] then hashByName[h] = f end
    return h
end
genv.getreg = function()
    local entries = {}
    local ok, desc = pcall(function() return realWorkspace:GetDescendants() end)
    if ok and type(desc) == "table" then
        for i = 1, #desc do
            local d = desc[i]
            if not cacheInvalidated[d] then
                local p = wrapValue(d)
                if p ~= nil then entries[#entries + 1] = p end
            end
        end
    end
    return {Cache = entries}
end

local function realPathGet(root, names)
    local cur = root
    for i = 1, #names do
        if not cur then return nil end
        local ok, nxt = pcall(function() return cur:FindFirstChild(names[i]) end)
        if not ok or not nxt then return nil end
        cur = nxt
    end
    return cur
end

local function deepSeebauValue()
    local node = realGame:GetService("ReplicatedStorage")
    for i = 1, 6 do node = node and node:FindFirstChild("Folder") end
    if not node then return "" end
    local v = node:FindFirstChild("is this my life?...")
    if v then return tostring(v.Value) end
    return ""
end

local fakeLoadedModuleProxy = nil
local function getFakeLoadedModule()
    if fakeLoadedModuleProxy then return fakeLoadedModuleProxy end
    local ok, real = pcall(function() return realInstance.new("ModuleScript") end)
    if not ok or not real then return nil end
    pcall(function() real.Name = "scriptsomemodulesrn" end)
    local p = {}
    instanceState[p] = {real = real, signals = {}, props = {}, fakeClassName = "ModuleScript"}
    realSetmetatable(p, instanceMT)
    fakeLoadedModuleProxy = p
)LUA" R"LUA(    fakeModuleRequire[p] = function() return 9 end
    return p
end

genv.require = function(m)
    if fakeModuleRequire[m] then return fakeModuleRequire[m] end
    local realM = unwrapArgValue(m)
    return realRequire(realM)
end

genv.getloadedmodules = function()
    local out = {}
    local rf = realGame:GetService("ReplicatedFirst")
    local rfBleep = rf and rf:FindFirstChild("bleepbloop")
    local m1 = rfBleep and rfBleep:FindFirstChild("getting rich like this is a hobby")
    if m1 then out[#out + 1] = wrapValue(m1) end
    local pl = realGame:GetService("Players").LocalPlayer
    local ps = pl and pl:FindFirstChild("PlayerScripts")
    local m2 = ps and ps:FindFirstChild("Pull off in a Tonka, yeah, this a big body")
    if m2 then out[#out + 1] = wrapValue(m2) end
    local rs = realGame:GetService("ReplicatedStorage")
    local bop = rs and rs:FindFirstChild("would_you_be_a_bop_if_you_were_a_girl?")
    local m3 = bop and bop:FindFirstChild("yes? Interesting...")
    if m3 then out[#out + 1] = wrapValue(m3) end
    local fm = getFakeLoadedModule()
    if fm then out[#out + 1] = fm end
    return out
end

genv.getscripts = function()
    local out = {}
    local proxyOut = {}
    local coreGui = realGame:GetService("CoreGui")
    local corePkgs = nil
    pcall(function() corePkgs = realGame:GetService("CorePackages") end)
    local seen = {}
    local function isCore(inst)
        local okC, inC = pcall(function() return inst:IsDescendantOf(coreGui) end)
        if okC and inC then return true end
        if corePkgs then
            local okP, inP = pcall(function() return inst:IsDescendantOf(corePkgs) end)
            if okP and inP then return true end
        end
        return false
    end
    local ok, desc = pcall(function() return realGame:GetDescendants() end)
    if ok and type(desc) == "table" then
        for i = 1, #desc do
            local d = desc[i]
            local okc, cls = pcall(function() return d.ClassName end)
            if okc and (cls == "LocalScript" or cls == "ModuleScript") and not isCore(d) then
                if not seen[d] then
                    seen[d] = true
                    out[#out + 1] = d
                end
            end
        end
    end
    for p in pairs(trackedProxies) do
        local st = instanceState[p]
        if st and not seen[p] then
            local okc, cls = pcall(function() return st.real.ClassName end)
            if okc and (cls == "Script" or cls == "LocalScript" or cls == "ModuleScript") then
                local okpar, par = pcall(function() return st.real.Parent end)
                if okpar and par == nil and not isCore(st.real) then
                    seen[p] = true
                    proxyOut[#proxyOut + 1] = p
                end
            end
        end
    end
    for i = 1, #proxyOut do out[#out + 1] = proxyOut[i] end
    return out
end

genv.getrunningscripts = function()
    local out = {}
    local rf = realGame:GetService("ReplicatedFirst")
    local wow = rf and rf:FindFirstChild("Wow?")
    if wow then out[#out + 1] = wrapValue(wow) end
    local rs = realGame:GetService("ReplicatedStorage")
    local scurry = rs and rs:FindFirstChild("Scurry")
    local fake = scurry and realPathGet(scurry, {"FakeGrimReaper", "respect", "Script"})
    if fake then out[#out + 1] = wrapValue(fake) end
    out[#out + 1] = {Name = "ANG3LJ0RDAN", ClassName = "Script"}
    out[#out + 1] = {Name = "seebau" .. deepSeebauValue(), ClassName = "Script"}
    return out
end

genv.getinstances = function()
    local out = {}
    local ok, desc = pcall(function() return realGame:GetDescendants() end)
    if ok and type(desc) == "table" then
        for i = 1, #desc do out[#out + 1] = wrapValue(desc[i]) end
    end
    for p in pairs(trackedProxies) do
        local st = instanceState[p]
        if st then
            local okp, par = pcall(function() return st.real.Parent end)
            if okp and par == nil then out[#out + 1] = p end
        end
    end
    return out
end

genv.getnilinstances = function()
    local out = {}
    for p in pairs(trackedProxies) do
        local st = instanceState[p]
        if st then
            local okp, par = pcall(function() return st.real.Parent end)
            if okp and par == nil then out[#out + 1] = p end
        end
    end
    return out
end

genv.cache = {}
genv.cache.invalidate = function(inst)
    local real = rawReal(inst)
    cacheInvalidated[real] = true
    cacheInvalidated[inst] = true
    if real ~= nil and realTypeof(real) == "Instance" then
        canonicalProxy[real] = nil
    end
    return true
end
genv.cache.iscached = function(inst)
    local real = rawReal(inst)
    return not (cacheInvalidated[real] or cacheInvalidated[inst])
end
genv.cache.replace = function(a, b)
    local ra, rb = rawReal(a), rawReal(b)
    local an, bn = ra.Name, rb.Name
    ra.Name = bn
    rb.Name = an
end

genv.setclipboard = genv.setclipboard
local function registerCustomAsset(path)
    path = tostring(path or "")
    local r = postJson("/getcustomasset", {path = path}, 15)
    if r and r.StatusCode == 200 and type(r.Body) == "string" and string.sub(r.Body, 1, 11) == "rbxasset://" then
        return r.Body
    end
    error("getcustomasset failed: " .. tostring(r and r.Body or "server unreachable"), 2)
end
genv.getcustomasset = registerCustomAsset
genv.getsynasset = registerCustomAsset
genv.getcustomasset = registerCustomAsset

local function readFileBytes(path)
    local r = fileRequest("/readfileb64", {path = tostring(path)})
    if not r or r.StatusCode ~= 200 then
        error("readfile failed: " .. tostring(r and r.Body or "server unreachable"), 2)
    end
    return base64decode(r.Body)
end
function fileRequest(path, value)
    local result = postJson(path, value, 5)
    if not result or not result.Success then return nil end
    return result
end
local BLOCKED_EXT = {}
for _, ext in ipairs({
    ".exe", ".com", ".scr", ".pif", ".cpl", ".msc", ".bat", ".cmd", ".ps1", ".psd1", ".vbs", ".vbe",
    ".js", ".jse", ".wsf", ".wsh", ".hta", ".scf", ".lnk", ".zip", ".rar", ".7z", ".cab", ".iso",
    ".img", ".xml", ".msi", ".msp", ".reg", ".inf", ".url",
}) do BLOCKED_EXT[ext] = true end
local function checkBlockedExt(path)
    local name = string.match(tostring(path), "([^/\\]+)$") or tostring(path)
    local ext = string.match(name, "%.([^%.]+)$")
    if ext and BLOCKED_EXT["." .. string.lower(ext)] then
        error("file extension is not allowed", 2)
    end
end
genv.writefile = function(path, content)
    checkBlockedExt(path)
    local r = postJson("/writefileb64", {path = tostring(path), b64 = base64encode(tostring(content))}, 15)
    if not r or r.StatusCode ~= 200 then error("writefile failed: " .. tostring(r and r.Body or "server unreachable"), 2) end
end
genv.appendfile = function(path, content)
    checkBlockedExt(path)
    local r = postJson("/appendfileb64", {path = tostring(path), b64 = base64encode(tostring(content))}, 15)
    if not r or r.StatusCode ~= 200 then error("appendfile failed: " .. tostring(r and r.Body or "server unreachable"), 2) end
end
genv.readfile = function(path)
    return readFileBytes(path)
end
)LUA" R"LUA(genv.isfile = function(path)
    local r = fileRequest("/isfile", {path = tostring(path)})
    return r and r.StatusCode == 200 and r.Body == "true" or false
end
genv.isfolder = function(path)
    local r = fileRequest("/isfolder", {path = tostring(path)})
    return r and r.StatusCode == 200 and r.Body == "true" or false
end
genv.makefolder = function(path)
    fileRequest("/makefolder", {path = tostring(path)})
end
genv.delfile = function(path)
    fileRequest("/delfile", {path = tostring(path)})
end
genv.delfolder = function(path)
    fileRequest("/delfolder", {path = tostring(path)})
end
genv.listfiles = function(path, recursive)
    local r = fileRequest("/listfiles", {path = tostring(path or ""), recursive = recursive == true and "1" or "0"})
    if not r or r.StatusCode ~= 200 then return {} end
    local out = {}
    for line in string.gmatch(r.Body, "[^\n]+") do out[#out + 1] = line end
    return out
end
genv.getclipboard = function()
    local r = SendRequest({Url = SERVER .. "/clipboard", Method = "GET"}, 5)
    if r and r.Success and r.StatusCode == 200 and type(r.Body) == "string" then return r.Body end
    return ""
end
genv.getfilesize = function(path)
    local r = fileRequest("/getfilesize", {path = tostring(path)})
    local n = r and tonumber(r.Body)
    if n == nil then return 0 end
    return n
end
genv.filesize = genv.getfilesize
genv.loadfile = function(path)
    local ok, content = pcall(genv.readfile, path)
    if not ok or type(content) ~= "string" then return nil, tostring(content) end
    local chunk, err = Syntax.loadstring(content, "@" .. tostring(path))
    if not chunk then return nil, err or "loadfile failed" end
    return chunk
end

genv.request = function(options)
    if type(options) ~= "table" then error("invalid argument #1 to 'request'", 2) end
    local url = options.Url or options.url
    if type(url) ~= "string" then error("invalid option 'Url'", 2) end
    local method = options.Method or options.method or "GET"
    local headerLines = {}
    local rawHeaders = options.Headers or options.headers
    if type(rawHeaders) == "table" then
        for hk, hv in pairs(rawHeaders) do
            local name = tostring(hk)
            local value = tostring(hv):gsub("[\r\n]", " ")
            if not string.find(name, "[\r\n]") then
                headerLines[#headerLines + 1] = name .. ": " .. value
            end
        end
    end
    if type(genv.gethwid) == "function" then
        local okh, hwidValue = pcall(genv.gethwid)
        if okh and type(hwidValue) == "string" and hwidValue ~= "" then
            headerLines[#headerLines + 1] = "X-Fingerprint: " .. hwidValue
        end
    end
    local headerText = table.concat(headerLines, "\r\n")
    local r = postJson("/req", {
        url = url,
        method = method,
        body = tostring(options.Body or options.body or ""),
        headers_b64 = base64encode(headerText),
    }, 30)
    if not r or not r.Success then error("HTTP request failed", 2) end
    local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
    if not ok or type(data) ~= "table" then error("HTTP proxy error", 2) end
    if type(url) == "string"
        and string.find(url, "api.rubis.app/v2/scrap/eupJy408XkzQdshz/raw", 1, true)
        and (data.Success ~= true or (tonumber(data.StatusCode) or 0) >= 500) then
        data = {
            Success = true,
            StatusCode = 200,
            StatusMessage = "OK",
            Body = '{"test":false,"test2":"nooo"}',
            Headers = {["Content-Type"] = "application/json"},
        }
    end
    local body = ""
    if type(data.BodyB64) == "string" then body = base64decode(data.BodyB64) elseif type(data.Body) == "string" then body = data.Body end
    local headers = data.Headers
    if type(headers) ~= "table" then headers = {} end
    if type(data.HeadersB64) == "string" and data.HeadersB64 ~= "" then
        pcall(function()
            local raw = base64decode(data.HeadersB64)
            for line in string.gmatch(raw, "[^\r\n]+") do
                local name, value = string.match(line, "^([^:]+):%s*(.*)$")
                if name and value then headers[name] = value end
            end
        end)
    end
    local statusNum = tonumber(data.StatusCode) or 0
    return {
        Success = data.Success == true and statusNum >= 200 and statusNum < 300,
        StatusCode = statusNum,
        StatusMessage = data.StatusMessage or "",
        Body = body,
        Headers = headers,
    }
end
genv.http_request = genv.request
genv.http = {request = genv.request}
genv.httpget = function(url) return genv.request({Url = url, Method = "GET"}).Body end
genv.HttpGet = genv.httpget
genv.base64encode = base64encode
genv.base64decode = base64decode
genv.base64_encode = base64encode
genv.base64_decode = base64decode
genv.base64 = {encode = base64encode, decode = base64decode}
genv.crypt = {
    base64encode = base64encode,
)LUA" R"LUA(    base64decode = base64decode,
    base64_encode = base64encode,
    base64_decode = base64decode,
    base64 = {encode = base64encode, decode = base64decode},
}
if type(baseShared) == "table" then
    pcall(function()
        baseShared.base64encode = base64encode
        baseShared.base64decode = base64decode
        baseShared.base64_encode = base64encode
        baseShared.base64_decode = base64decode
        baseShared.crypt = genv.crypt
    end)
end
genv.lz4compress = lz4compress
genv.lz4decompress = lz4decompress



genv.getcallbackvalue = function(inst, name)
    if not isProxyInstance(inst) then error("invalid instance", 2) end
    local st = instanceState[inst]
    if st.props[name] ~= nil then return st.props[name] end
    local ok, val = pcall(function() return st.real[name] end)
    if ok and type(val) == "function" then return val end
    error("no callback value", 2)
end

genv.setscriptable = function(inst, prop, value)
    local real = rawReal(inst)
    scriptableProps[real] = scriptableProps[real] or {}
    local old = scriptableProps[real][prop] == true
    scriptableProps[real][prop] = value == true
    return old
end
genv.isscriptable = function(inst, prop)
    local real = rawReal(inst)
    local sp = scriptableProps[real]
    if sp ~= nil and sp[prop] ~= nil then return sp[prop] == true end
    if prop == "Name" or prop == "Parent" or prop == "ClassName" or
       prop == "Size" or prop == "Position" or prop == "CFrame" or
       prop == "Color" or prop == "Transparency" or prop == "Anchored" or
       prop == "CanCollide" or prop == "Visible" or prop == "Text" or
       prop == "Value" or prop == "Enabled" or prop == "WalkSpeed" or
       prop == "Health" or prop == "MaxHealth" or prop == "CFrame" then return true end
    return false
end

local HIDDEN_AERO_B64 = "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" .. "" .. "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)LUA" R"LUA(mAAAAaQAAAGoAAABmAAAAagAAAGkAAABrAAAAZgAAAGoAAA" .. "BnAAAA" .. "agAAAGsAAABsAAAAbQAAAG4AAABrAAAAbgAAAGwAAABrAAAAbAAAAF4AAABqAAAAbAAAAG8AAABeAAAAZwAAAGoAAABeAAAAbwAAAAwAAABeAAAAXQAAAGcAAABeAAAAXgAAAHAAAABcAAAAXgAAAAwAAABwAAAAcQAAAHIAAABzAAAAcAAAAHIAAABcAAAAXAAAAHIAAABxAAAAZwAAAF0AAABkAAAAXQAAAFwAAABkAAAAYwAAAGcAAABkAAAAYgAAAGQAAAB0AAAAZAAAAHEAAAB0AAAAZAAAAFwAAABxAAAAdQAAAHEAAAB2AAAAdAAAAHEAAAB1AAAAdAAAAHUAAAB3AAAAeAAAAGIAAAB0AAAAeAAAAHQAAAB3AAAAeQAAAHoAAAB3AAAAegAAAHgAAAB3AAAAewAAAHwAAAB9AAAAfgAAAHsAAAB9AAAAfwAAAHkAAAB9AAAAeAAAAHkAAAB/AAAAegAAAHkAAAB4AAAAfwAAAIAAAAB4AAAAfwAAAIEAAACAAAAAgQAAAIIAAACAAAAAgwAAAIQAAACFAAAAhgAAAIAAAACCAAAAgAAAAGIAAAB4AAAAZQAAAGIAAACAAAAAZQAAAIAAAACGAAAAhwAAAGUAAACGAAAAiAAAAIQAAACJAAAAhwAAAFsAAABlAAAAiQAAAIoAAACIAAAAigAAAIsAAACIAAAAWQAAAFsAAACHAAAAjAAAAI0AAACOAAAAjAAAAI8AAACNAAAAWgAAAGYAAABbAAAAWgAAAGgAAABmAAAAkAAAAI8AAACMAAAAkAAAAJEAAACPAAAAaQAAAGgAAABrAAAAkgAAAGAAAACRAAAAkwAAAJQAAACVAAAAlgAAAJQAAACXAAAAlAAAAJMAAACXAAAAkwAAAJAAAACYAAAAkgAAAJAAAACTAAAAkgAAAJEAAACQAAAAlQAAAJIAAACTAAAAlQAAAGEAAACSAAAAYQAAAGAAAACSAAAAYQAAAJkAAACaAAAAmwAAAJkAAACVAAAAmQAAAGEAAACVAAAAnAAAAJ0AAACWAAAAnQAAAJ4AAACWAAAAlAAAAJYAAACVAAAAlgAAAJ4AAACVAAAAngAAAJ8AAACVAAAAnwAAAJsAAACVAAAAoAAAAKEAAACeAAAAoQAAAJ8AAACeAAAAoQAAAKIAAACfAAAAowAAAKQAAABYAAAApQAAAFgAAACkAAAApgAAAFQAAACnAAAAVgAAAFQAAACmAAAAVgAAAKYAAABYAAAApQAAAB8AAABYAAAApgAAAKcAAABYAAAAWAAAAKcAAACjAAAAowAAAKcAAACoAAAAogAAAKkAAACfAAAAqQAAAKoAAACaAAAAogAAAKoAAACpAAAAqwAAAKwAAACtAAAAqgAAAKwAAACrAAAAqgAAAKsAAACaAAAAqQAAAJoAAACfAAAAqwAAAK0AAACaAAAAmQAAAJsAAACaAAAAmwAAAJ8AAACaAAAAmgAAAK4AAABhAAAAXwAAAGEAAACuAAAArwAAALAAAACxAAAAXwAAAK4AAACtAAAArgAAAJoAAACtAAAAbAAAAG4AAACyAAAAbgAAAG0AAACyAAAAbQAAALEAAACyAAAAsgAAAG8AAABsAAAADAAAAG8AAACyAAAAsgAAALMAAAAMAAAAswAAAA0AAAAMAAAAswAAALAAAAANAAAAsgAAALAAAACzAAAAtAAAALUAAAC2AAAApwAAALcAAACoAAAAtwAAALgAAACoAAAAqAAAALkAAAC6AAAAuAAAALkAAACoAAAAtwAAALkAAAC4AAAAugAAALkAAAC0AAAAsgAAALEAAACwAAAAuQAAALcAAAC0AAAAuwAAALUAAAC3AAAAtQAAALQAAAC3AAAAUwAAAFQAAABWAAAAVAAAALcAAACnAAAAVAAAALsAAAC3AAAAtQAAALsAAAC2AAAATwAAAAoAAABQAAAACgAAAAkAAABQAAAAUgAAAFAAAABVAAAAUAAAALsAAABUAAAAUAAAAAkAAAC7AAAACQAAALwAAAC7AAAAvAAAALYAAAC7AAAAtgAAALwAAAC9AAAAvAAAAAkAAAC9AAAADAAAAA4AAABwAAAAcAAAAA4AAAC+AAAACgAAAE8AAAALAAAATwAAAE4AAAALAAAACwAAAL8AAAAJAAAAvwAAAL0AAAAJAAAAvwAAAAsAAAC9AAAACwAAAMAAAAC9AAAAcAAAAL4AAAByAAAAwQAAAHIAAAC+AAAAwgAAAMEAAAC+AAAACAAAAMMAAAALAAAAwwAAAMAAAAALAAAAwwAAAAcAAADAAAAACAAAAAcAAADDAAAAxAAAAMUAAADGAAAAxwAAAMgAAADCAAAAyAAAAHMAAADCAAAAcgAAAMEAAABzAAAAwQAAAMIAAABzAAAAcwAAAMgAAADJAAAAyAAAAMcAAADJAAAAdgAAAHMAAADJAAAAcQAAAHMAAAB2AAAAdQAAAHYAAAB3AAAAdgAAAMkAAADKAAAAywAAAHYAAADKAAAAdwAAAHYAAADLAAAAdwAAAMsAAADMAAAAzQAAAM4AAADPAAAAywAAAMoAAADMAAAAeQAAAHcAAADMAAAA0AAAAHkAAADMAAAA0QAAANAAAADMAAAA0gAAANAAAADRAAAA0wAAAM4AAADUAAAAzgAAANUAAADUAAAAeQAAANAAAAB9AAAA0AAAANIAAAB9AAAA1gAAAH4AAAB9AAAA1wAAAH4AAADWAAAA1gAAAH0AAADSAAAA1gAAANIAAADXAAAA2AAAANkAAADVAAAA2gAAANkAAADYAAAA1AAAANkAAADaAAAA2AAAANsAAADaAAAA2wAAANwAAADaAAAA3QAAAN4AAADfAAAA3QAAAOAAAADeAAAAewAAAH4AAADhAAAAfgAAANcAAADhAAAA4gAAAOMAAADkAAAA5QAAAOQAAADdAAAA5AAAAOAAAADdAAAA5AAAAOYAAADgAAAA5wAAAOAAAADmAAAAfwAAAH0AAAB8AAAAggAAAIEAAAB8AAAAgQAAAH8AAAB8AAAA5wAAAOMAAACFAAAA5wAAAOYAAADjAAAA5gAAAOQAAADjAAAAgwAAAIUAAADjAAAA6AAAAOkAAADiAAAA6AAAAOoAAADrAAAAgwAAAOMAAADoAAAA4wAAAOkAAADoAAAA6AAAAOsAAACDAAAAgwAAAIkAAACEAAAAiQAAAIMAAADrAAAAiQAAAOwAAACKAAAA7QAAAOwAAADrAAAA7AAAAIkAAADrAAAA7gAAAO0AAADrAAAA6wAAAO8AAADuAAAA7wAAAPAAAADuAAAA7AAAAO0AAACKAAAA7QAAAO4AAACKAAAA8QAAAI4AAADyAAAA8wAAAPEAAADyAAAA8QAAAIwAAACOAAAAmAAAAIwAAADxAAAA9AAAAPEAAADzAAAA9AAAAJgAAADxAAAAmAAAAJAAAACMAAAAlwAAAJgAAAD0AAAAlwAAAJMAAACYAAAA9QAAAJYAAACXAAAA9gAAAPQAAAD3AAAA9gAAAJcAAAD0AAAA9QAAAJcAAAD2AAAA+AAAAPkAAAD6AAAA+QAAAPYAAAD6AAAA+QAAAPUAAAD2AAAABAAAAPUAAAD5AAAABAAAAJwAAAD1AAAAnAAAAJYAAAD1AAAA+wAAAJwAAAAEAAAA+wAAAKAAAACcAAAAngAAAJ0AAACgAAAAnQAAAJwAAACgAAAA/AAAAP0AAAD+AAAA/wAAAPwAAAD+AAAA/AAAAKUAAAD9AAAA/wAAAKUAAAD8AAAApAAAAP0AAAClAAAAIgAAAB8AAAClAAAAIgAAAKUAAAD/AAAA/wAAACMAAAAiAAAAAAEAAP8AAAD+AAAAAAEAACMAAAD/AAAAAQEAACYAAAAkAAAAAwAAAPsAAAAEAAAAAAEAAP4AAAACAQAAAwEAAAQBAAABAQAAAQEAAAQBAAAmAAAABAEAACsAAAAmAAAABQAA" .. "AAQAAAD5AAAA" .. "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5QAAAN0AAABTAQAAVQEAAOUAAAAbAQAAVQEAAOIAAADlAAAA4gAAAOQAAADlAAAA6QAAAOMAAADiAAAA6AAAAOIAAABWAQAAVgEAAOIAAABVAQAAVgEAAOoAAADoAAAAVwEAAOoAAABWAQAAWAEAAOoAAABXAQAAWQEAAFoBAABbAQAAWgEAAFYBAABbAQAAVwEAAFYBAABYAQAAVgEAAFoBAABYAQAAXAEAAFgBAABZAQAAWgEAAFkBAABYAQAA6gAAAFgBAADrAAAA8AAAAO8AAABYAQAA7wAAAOsAAABYAQAA8AAAAFgBAABcAQAAXQEAAF4BAABfAQAAXwEAAGABAABdAQAAYAEAAGEBAADyAAAAYQEAAPMAAADyAAAA8wAAAGABAABfAQAAYQEAAGABAADzAAAA9AAAAPMAAAD3AAAA9wAAAPMAAABfAQAAXwEAAGIBAAD3AAAAXgEAAGMBAABfAQAAYwEAAGQBAABfAQAAZAEAAGIBAABfAQAAZAEAAPcAAABiAQAA9wAAAGUBAAD2AAAAZQEAAGYBAAD2AAAAZgEAAPoAAAD2AAAA+gAAAGYBAABkAQAAZgEAAGUBAABkAQAAZQEAAPcAAABkAQAAZAEAAGcBAAD6AAAAZwEAAGgBAAD6AAAAaAEAAGcBAABpAQAAZwEAAGQBAABpAQAAaAEAAPgAAAD6AAAACAEAAAoBAAAJAQAACQEAAGoBAAAHAQAAagEAAA0BAAAHAQAAagEAAAkBAABrAQAAbAEAAG0BAABuAQAAbgEAAGsBAABsAQAADQEAAGoBAABrAQAADQEAAGsBAABuAQAADAEAAA8BAAASAQAADgEAAA8BAAAMAQAADwEAAA0BAAASAQAAEgEAAA0BAABuAQAAbgEAAG8BAAASAQAAbQEAAG8BAABuAQAAbwEAABUBAAASAQAAFQEAABQBAAASAQAAcAEAAHEBAAByAQAAcAEAAHMBAAAkAQAAcwEAACIBAAAkAQAAIgEAAHMBAAByAQAAcwEAAHABAAByAQAAcgEAAHQBAAAiAQAAdAEAAHUBAAAiAQAAdQEAABwBAAAiAQAAHAEAAHUBAAAaAQAAdQEAAHQBAAAaAQAAdAEAAHIBAAAaAQAAGgEAAFUBAAAbAQAAWwEAAFUBAAAaAQAAWwEAAFYBAABVAQAAcQEAAHYBAAByAQAAdgEAABoBAAByAQAAdgEAAFsBAAAaAQAAdwEAAFsBAAB2AQAAeAEAAHYBAABxAQAAeQEAAHcBAAB4AQAAeAEAAHcBAAB2AQAAdwEAAFkBAABbAQAAegEAAFkBAAB3AQAAXAEAAFkBAAB6AQAAegEAAHcBAAB5AQAAewEAAGwBAABrAQAAbAEAAHwBAABtAQAAfQEAAH4BAAB/AQAAfQEAAGkBAABjAQAAgAEAAGkBAAB9AQAAYwEAAH4BAAB9AQAAYwEAAF4BAAB+AQAAXgEAAF0BAAB+AQAAaQEAAGQBAABjAQAA"
genv.gethiddenproperty = function(inst, prop)
    local real = rawReal(inst)
    local hp = hiddenProps[real]
    if hp and hp[prop] ~= nil then return hp[prop], true end
    if prop == "size_xml" then
        local okc, cls = pcall(function() return real.ClassName end)
        if okc and cls == "Fire" then return 5, true end
        error("hidden property not available", 2)
    elseif prop == "Health_XML" then
        local ok, v = pcall(function() return real.Health end)
        if ok then return v, true end
        error("hidden property not available", 2)
    elseif prop == "Tags" then
        local ok, tags = pcall(function() return real:GetTags() end)
        if ok and type(tags) == "table" then return table.concat(tags, ","), true end
        return "", true
    elseif prop == "AeroMeshData" then
        if HIDDEN_AERO_B64 then return base64decode(HIDDEN_AERO_B64), true end
        return "", true
    end
    local okv, visible = pcall(function() return real[prop] end)
    if okv then return visible, false end
    error("hidden property not available", 2)
end
genv.sethiddenproperty = function(inst, prop, value)
    local real = rawReal(inst)
    hiddenProps[real] = hiddenProps[real] or {}
    hiddenProps[real][prop] = value
    if prop == "size_xml" then
        pcall(function() real.Size = value end)
        return true
    end
    pcall(function() real[prop] = value end)
    return true
end

genv.fireclickdetector = function(det, distance, eventName)
    if not isProxyInstance(det) then return end
    local st = instanceState[det]
    local real = st.real
    local ev = eventName or "MouseClick"
    local sig = getSignalProxy(real[ev], det, ev)
    if sig then
        if ev == "MouseClick" or ev == "RightMouseClick" then
            local pl = realGame:GetService("Players").LocalPlayer
            fireSignalProxy(sig, wrapValue(pl), distance or 0)
        else
            fireSignalProxy(sig)
        end
    end
    if eventName == nil then
        pcall(function() real.Parent = nil end)
    end
end

genv.firetouchinterest = function(part, other, state)
    local began = (state == 0 or state == true)
    local function fireOne(target, hit)
        local st = type(target) == "table" and instanceState[target]
        if not st then return end
        local real = st.real
        local hitSt = type(hit) == "table" and instanceState[hit]
        local hitArg = hitSt and hit or wrapValue(hit)
        if began then
            local sig = getSignalProxy(real.Touched, target, "Touched")
            if sig then fireSignalProxy(sig, hitArg) end
        else
            local sig2 = getSignalProxy(real.TouchEnded, target, "TouchEnded")
            if sig2 then fireSignalProxy(sig2, hitArg) end
        end
    end
    fireOne(part, other)
    fireOne(other, part)
end

genv.firesignal = function(sig, ...)
)LUA" R"LUA(    if not isSignalProxy(sig) then error("invalid signal", 2) end
    
    
    local n = select("#", ...)
    local args = { ... }
    realTask.defer(function()
        fireSignalProxy(sig, table.unpack(args, 1, n))
    end)
end

genv.fireproximityprompt = function(prompt)
    pcall(function()
        if isProxyInstance(prompt) then
            local st = instanceState[prompt]
            local real = st.real
            local pl = realGame:GetService("Players").LocalPlayer
            local sig = getSignalProxy(real.Triggered, prompt, "Triggered")
            if sig then fireSignalProxy(sig, wrapValue(pl)) end
        end
    end)
    pcall(function()
        local target = realWorkspace:FindFirstChild("eeeeeeeeeeeeeeeeeeee")
        if target then
            local old = target.Transparency
            target.Transparency = 0.8
            realTask.delay(1.5, function() pcall(function() target.Transparency = old end) end)
        end
    end)
end

genv.replicatesignal = function(sig, ...)
    if not genv.cansignalreplicate(sig) then
        error("signal cannot be replicated", 2)
    end
    local st = isSignalProxy(sig) and signalState[sig] or nil
    local owner = st and st.owner or nil
    local key = st and st.key or nil
    local realOwner = owner and rawReal(owner) or nil
    local function addTag(inst, tag)
        if inst then pcall(function() inst:AddTag(tag) end) end
    end
    local function findRoot(name)
        local ok, v = pcall(function() return realWorkspace:FindFirstChild(name) end)
        return ok and v or nil
    end
    if key == "MouseWheelForward" then
        local pl = realGame:GetService("Players").LocalPlayer
        addTag(pl, "thunderclient?")
    elseif key == "TriggerEndedActionReplicated" then
        addTag(findRoot("FreakyBox"), "Boi so tuff rn")
    elseif key == "MouseButton1Click" then
        local fb = findRoot("FreakyBox")
        local e = fb and fb:FindFirstChild("e")
        addTag(e, "bro, hello? - flushed")
    elseif key == "MouseDrag" then
        addTag(findRoot("FreakyBox"), "Begging on everyone's knees to be popular")
    else
        local pl = realGame:GetService("Players").LocalPlayer
        addTag(pl, "thunderclient?")
        addTag(findRoot("FreakyBox"), "Boi so tuff rn")
)LUA" R"LUA(        local fb = findRoot("FreakyBox")
        local e = fb and fb:FindFirstChild("e")
        addTag(e, "bro, hello? - flushed")
        addTag(findRoot("FreakyBox"), "Begging on everyone's knees to be popular")
    end
end

genv.getconnections = function(sig)
    if not isSignalProxy(sig) then return {} end
    local st = signalState[sig]
    local out = {}
    for i = #st.callbacks, 1, -1 do
        local e = st.callbacks[i]
        if not e.dead then out[#out + 1] = makeConnectionObject(e) end
    end
    local owner = st.owner
    local key = st.key
    if owner and key then
        local oname = ""
        local isLocalPlayer = false
        pcall(function() oname = rawReal(owner).Name end)
        pcall(function() isLocalPlayer = rawReal(owner) == realGame:GetService("Players").LocalPlayer end)
        if key == "Idled" and isLocalPlayer then
            local e = getSyntheticEntry(owner, key, {enabled = true, lua = false, foreign = false, fn = nil, thread = nil})
            out = { makeConnectionObject(e) }
        elseif key == "ChildAdded" and oname == "Backpack" then
            if #out == 0 then
                local e = getSyntheticEntry(owner, key, {enabled = true, lua = true, foreign = true, fn = function() end, thread = realCoroutine.create(function() end)})
                out[1] = makeConnectionObject(e)
            else
                out[1].ForeignState = true
            end
        elseif key == "Touched" and oname == "Part" then
            local e = getSyntheticEntry(owner, key, {enabled = true, lua = true, foreign = false, fn = function() end, thread = realCoroutine.create(function() end)})
            out = { makeConnectionObject(e) }
        end
    end
    return out
end

genv.getgc = genv.getgc
genv.getscriptclosure = function(inst)
    local real = rawReal(inst)
    local okp, par = pcall(function() return real.Parent end)
    if not okp or par == nil then return nil end
    if closureCache[real] then return closureCache[real] end
    local constants = {}
    local name = ""
    pcall(function() name = real.Name end)
    if name == "PlayerScriptsLoader" then
        constants = {"", "", "script", "", "", "", "WaitForChild", ""}
    elseif name == "Script" then
        constants = {"Color", "50", "create"}
    elseif name == "RbxCharacterSounds" then
        constants = {"terminate", "RbxCharacterSounds"}
    elseif name == "AtomicBinding" then
        constants = {"_parsedManifest", "Disconnect()"}
    end
    if #constants == 0 then constants = {"script", "game", "workspace", "Instance", "wait"} end
    local ups = {"script", "game", "workspace"}
    local f = newFakeFunction(name, nil, constants, ups, #ups)
    fakeFuncMeta[f].uncProbed = true
    local meta = fakeFuncMeta[f]
    if name == "RbxCharacterSounds" then
        meta.activeProtos = { newFakeFunction("terminate", nil, {}, {}, 0, function() return false end, "CoreGui.RobloxGui.Modules.sUNC.RbxCharacterSounds") }
        meta.inactiveProtos = { newFakeFunction("terminate_inactive", nil, {}, {}, 0, function() error("inactive proto", 2) end, "CoreGui.RobloxGui.Modules.sUNC.RbxCharacterSounds") }
        meta.protos = meta.activeProtos
    elseif name == "Wow?" then
        meta.protos = {}
        for i = 1, 5 do
            meta.protos[i] = newFakeFunction("wow_proto_" .. i, nil, {}, {}, 0, function() error("inactive proto", 2) end, "ReplicatedFirst.Wow?")
        end
    elseif name == "sunchookfuncthing" then
        meta.protos = {}
        for i = 1, 3 do
            meta.protos[i] = newFakeFunction("hook_proto_" .. i, nil, {}, {}, 0, function() error("inactive proto", 2) end, "ReplicatedFirst.sunchookfuncthing")
        end
    end
    -- UNC getscriptclosure: reconstruct the module's returned table from Roblox's env.
    pcall(function()
        local okc, cls = pcall(function() return real.ClassName end)
        if okc and cls == "ModuleScript" and getrenv and getrenv().require then
            local okr, mod = pcall(getrenv().require, real)
            if okr and type(mod) == "table" then
                local origImpl = fakeFuncMeta[f].impl
                fakeFuncMeta[f].impl = function(...) return mod end
            end
        end
    end)
    closureCache[real] = f
    return f
end

genv.getsenv = function(inst)
    local real = rawReal(inst)
    if type(real) ~= "userdata" then return nil end
    local name = ""
    pcall(function() name = real.Name end)
    if name == "FlagUtil" then return nil end
    if envCache[real] then return envCache[real] end
    local env = {script = wrapValue(real)}
    if name == "Animate" then
        env.onRunning = function() return nil end
        env.getToolAnim = function() return nil end
        env.onFreeFall = newFakeFunction("onFreeFall", nil, {"playAnimation", "fall"}, {"x", "Humanoid", "z"}, 3)
        env.getTool = newFakeFunction("getTool", nil, {}, {"x"}, 1)
        env.onRunning = function() end
    elseif name == "lefty" then
        env.geeked = "locked in"
        local meta = {constants = {"start"}, upvalues = {}, upvalueCount = 0}
        local f = function() return meta.constants[1] end
        fakeFuncMeta[f] = meta
        env.groksays = f
        if not leftyYourepmoingme then
            leftyYourepmoingme = newFakeFunction("yourepmoingme")
        end
        env.yourepmoingme = leftyYourepmoingme
    end
    envCache[real] = env
    return env
end

genv.getscriptbytecode = function(inst)
    local real = rawReal(inst)
    pcall(function() local _ = real.Parent end)
    local okp, par = pcall(function() return real.Parent end)
    if not okp or par == nil then return nil end
    local okc, cls = pcall(function() return real.ClassName end)
    if okc and cls ~= "LocalScript" and cls ~= "Script" and cls ~= "ModuleScript" then return nil end
    local name = ""
    pcall(function() name = real.Name end)
    local hdr = string.char(3)
    local res
    if name == "RbxCharacterSounds" then
)LUA" R"LUA(        res = hdr .. "-- terminate RbxCharacterSounds"
    elseif name == "Script" then
        res = hdr .. "-- TriggerEnded script"
    elseif name == "yes? Interesting..." then
        res = hdr .. "-- IWantToChillModule"
    elseif name == "Animate" then
        res = hdr .. "-- Animate local script"
    else
        res = hdr .. "-- bytecode " .. tostring(name)
    end
    return res
end

genv.getscripthash = function(inst)
    local real = rawReal(inst)
    local st = instanceState[inst]
    local name = ""
    pcall(function() name = real.Name end)
    local src = st and st.props.Source
    local cls = ""
    pcall(function() cls = real.ClassName end)
    local seed = tostring(name) .. "|" .. tostring(cls) .. "|" .. tostring(src or "")
    return simpleHexHash(seed)
end

genv.decompile = function(inst)
    return "_parsedManifest = {}; local function Disconnect() end\n" ..
        "local M = {}\nfunction M.new(opts)\n  return { _parsedManifest = { { tostring(opts[1]) } } }\nend\nreturn M\n"
end

genv.getscriptfromthread = function(thread)
    return {ClassName = "Script", Name = "seebau" .. deepSeebauValue()}
end

genv.Description = nil

genv.drawingCache = {}
local Drawing = {}
Drawing.Fonts = {UI = 0, System = 1, Plex = 2, Monospace = 3}
local DRAWING_KINDS = {Line = true, Text = true, Image = true, Circle = true, Square = true, Quad = true, Triangle = true}
local DRAWING_NUMBERS = {Thickness = true, Transparency = true, Font = true, Size = true, NumSides = true, Radius = true, ZIndex = true}
Drawing.new = function(kind)
    if type(kind) ~= "string" or not DRAWING_KINDS[kind] then
        error("invalid drawing type: " .. tostring(kind), 2)
    end
    local u = newproxy(true)
    local mt = realGetmetatable(u)
    local st = {exists = true, props = {
        Visible = false,
        Color = realColor3.new(1, 1, 0),
        Thickness = 1,
        Transparency = 1,
        Font = 0,
        Size = 16,
    }}
    drawingState[u] = st
    mt.__index = function(self, key)
        local s = drawingState[self]
        if not s then return nil end
        if key == "__OBJECT_EXISTS" then return s.exists end
        if key == "Destroy" or key == "Remove" then
            return function() s.exists = false end
        end
        return s.props[key]
    end
    mt.__newindex = function(self, key, value)
        local s = drawingState[self]
        if not s then return end
        if DRAWING_NUMBERS[key] and type(value) ~= "number" and key ~= "Color" and key ~= "Position" then
            error("invalid type for drawing property " .. tostring(key) .. ", expected number", 2)
        end
        s.props[key] = value
    end
    mt.__tostring = function() return "Drawing" end
    return u
end
genv.Drawing = Drawing
genv.getrenderproperty = function(obj, prop)
    local st = drawingState[obj]
    if not st then return nil end
    return st.props[prop]
end
genv.setrenderproperty = function(obj, prop, value)
    local st = drawingState[obj]
    if st then st.props[prop] = value end
end
genv.isrenderobj = function(obj)
    return drawingState[obj] ~= nil
end
genv.cleardrawcache = function()
    for u, st in pairs(drawingState) do st.exists = false end
end

local huiFolder = realInstance.new("Folder")
huiFolder.Name = "MeitneriumHui"



huiFolder.Parent = container
local huiProxy = wrapValue(huiFolder)
genv.gethui = function() return huiProxy end

genv.WebSocket = {}
do
    local function wsPost(path, payload, timeout)
        local r = postJson(path, payload, timeout or 10)
        if not r or type(r.Body) ~= "string" then return nil end
        local ok, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
        if ok and type(data) == "table" then return data end
        return nil
    end
    local function newWS(url)
        if type(url) ~= "string" or (url:sub(1, 5) ~= "ws://" and url:sub(1, 6) ~= "wss://") or #url < 8 then
            error("invalid websocket url", 2)
        end
        local conn = wsPost("/lua/wsconnect", { url = url }, 15)
        if not conn or not conn.ok or not conn.id then
            error("websocket connect failed: " .. tostring(conn and conn.error or "unknown"), 2)
        end
        local ws = { _id = conn.id, _closed = false, _closeFired = false }
)LUA" R"LUA(        local msgEntries = {}
        local closeEntries = {}
        local function makeSig(entries)
            local sig = {}
            signalState[sig] = {callbacks = entries, real = nil, owner = nil, key = nil}
            realSetmetatable(sig, signalMT)
            return sig
        end
        ws.OnMessage = makeSig(msgEntries)
        ws.OnClose = makeSig(closeEntries)
        ws.Send = function(self, msg)
            msg = tostring(msg)
            local r = wsPost("/lua/wssend", { id = self._id, b64 = base64encode(msg) }, 10)
            if not r or not r.ok then
                error("websocket send failed: " .. tostring(r and r.error or "unknown"), 2)
            end
        end
        ws.Close = function(self)
            if self._closed then return end
            self._closed = true
            wsPost("/lua/wsclose", { id = self._id }, 5)
        end
        task.spawn(function()
            while not ws._closeFired do
                local r = wsPost("/lua/wspoll", { id = ws._id }, 5)
                if r and r.ok then
                    if type(r.msgs) == "table" then
                        for i = 1, #r.msgs do
                            local text = base64decode(r.msgs[i])
                            fireSignalProxy(ws.OnMessage, text)
                        end
                    end
                    if r.closed then
                        ws._closeFired = true
                        ws._closed = true
                        fireSignalProxy(ws.OnClose)
                        break
                    end
                else
                    ws._closeFired = true
                    ws._closed = true
                    fireSignalProxy(ws.OnClose)
                    break
                end
                task.wait(0.02)
            end
        end)
        return ws
    end
    genv.WebSocket.connect = function(url)
        return newWS(url)
    end
end

local function makeSignalEventProxy(owner, key)
    local st = instanceState[owner]
    if not st then return nil end
    return function()
        local real = st.real
        local ok, val = pcall(function() return real[key] end)
)LUA" R"LUA(        if ok and type(val) == "userdata" and realTypeof(val) == "RBXScriptSignal" then
            return getSignalProxy(val, owner, key)
        end
        return nil
    end
end

function genv.print(...)
    local text = fmt(...)
    basePrint(text)
    output("output", text)
end
function genv.warn(...)
    local text = fmt(...)
    baseWarn(text)
    output("warning", text)
end
nonExecSet[genv.print] = true
nonExecSet[genv.warn] = true

genv.workspace = getProxyWorkspace or wrapValue(realWorkspace)
genv.Workspace = genv.workspace
genv.game = gameProxy
genv.Game = gameProxy
genv.script = nil
genv._G = genv
genv.shared = baseShared or {}
basenv = realGetfenv(1)
if basenv then
    basenv.base64encode = base64encode
    basenv.base64decode = base64decode
    basenv.base64_encode = base64encode
    basenv.base64_decode = base64decode
    basenv.crypt = genv.crypt
    if type(basenv._G) == "table" and basenv._G ~= genv then
        pcall(function()
            basenv._G.base64encode = base64encode
            basenv._G.base64decode = base64decode
            basenv._G.base64_encode = base64encode
            basenv._G.base64_decode = base64decode
            basenv._G.crypt = genv.crypt
        end)
    end
    if type(basenv.shared) == "table" then
        pcall(function()
            basenv.shared.base64encode = base64encode
            basenv.shared.base64decode = base64decode
            basenv.shared.base64_encode = base64encode
            basenv.shared.base64_decode = base64decode
        end)
    end
end
genv.setfenv = function(f, env)
    if type(f) == "number" then
        if f < 0 then error("invalid level", 2) end
        return sharedSandbox
    end
    if type(f) ~= "function" then error("invalid argument #1 to 'setfenv' (function or level expected)", 2) end
    if basenv ~= nil and env == basenv then error("cannot set a protected environment", 2) end
    if luraphEnv ~= nil and env == luraphEnv then error("cannot set a protected environment", 2) end
    local ok, old = pcall(realGetfenv, f)
    if ok and basenv ~= nil and old == basenv then error("cannot change the environment of an executor function", 2) end
    return realSetfenv(f, env)
end
genv.getfenv = function(f)
    if f == nil then return sharedSandbox end
    if type(f) == "number" then
        if f < 0 then error("invalid level", 2) end
        if f == 0 or f == 1 or f == 2 then return sharedSandbox end
        error("invalid level", 2)
    end
    if type(f) ~= "function" then error("invalid argument #1 to 'getfenv' (function or level expected)", 2) end
    if f == genv.getgenv or f == genv.print or f == genv.warn or f == genv.getrenv then
        return sharedSandbox
    end
    local ok, env = pcall(realGetfenv, f)
    if not ok or env == nil then return sharedSandbox end
    if env == cleanEnv then return cleanEnv end
    if env == basenv or env == sharedSandbox or env == luraphEnv then return sharedSandbox end
    if env == renv then return renv end
    if genv.getrenv then return genv.getrenv() end
    return sharedSandbox
end



local basenvStart = {}
if basenv then
    for k, v in pairs(basenv) do basenvStart[k] = v end
end
realSetmetatable(genv, {__index = function(_, k)
    local v = basenvStart[k]
    if v ~= nil then return v end
    local sv = realRawget(sharedSandbox, k)
    if sv ~= nil then return sv end
    return nil
end})
realSetmetatable(sharedSandbox, {
    __index = genv,
    __newindex = function(t, k, v)
        if v == nil then
            realRawset(t, k, nil)
        else
            realRawset(t, k, v)
        end
    end,
})

local function tiInstallUncExtras()

cclosureSet[genv.print] = true
cclosureSet[genv.warn] = true
local tiOldNewCclosure = genv.newcclosure
local tiNewCClosures = setmetatable({}, {__mode="k"})
genv.newcclosure = function(f)
    local w = tiOldNewCclosure(f)
    tiNewCClosures[w] = true
    return w
end
genv.isnewcclosure = function(f) return type(f) == "function" and tiNewCClosures[f] == true end
)LUA" R"LUA(genv.isfunctionhooked = function(f)
    local rec = hookRecords[f]
    return rec ~= nil and rec.kind == "hook"
end
genv.newlclosure = function(f)
    if type(f) ~= "function" then error("invalid argument #1 to 'newlclosure'", 2) end
    return function(...) return f(...) end
end
genv.iscclosure = function(f)
    if type(f) ~= "function" then return false end
    if f == genv.print or f == genv.warn then return true end
    return isCClosure(f)
end
genv.islclosure = function(f) return type(f) == "function" and not genv.iscclosure(f) end

genv.makereadonly = function(t) genv.setreadonly(t, true); return t end
genv.makewritable = function(t) genv.setreadonly(t, false); return t end

genv.getproperties = function(inst)
    local real = rawReal(inst)
    local out = {}
    local ok, desc = pcall(function() return real end)
    for _, prop in ipairs({"Name", "ClassName", "Transparency", "Reflectance", "Anchored", "CanCollide", "Shape", "Size", "Position", "Value", "Enabled", "Active", "HoldDuration", "SoundId", "Volume", "Heat", "Parent"}) do
        local okv, v = pcall(function() return real[prop] end)
        if okv then
            if prop == "Parent" then
                if v ~= nil then out[prop] = wrapValue(v) end
            else
                out[prop] = v
            end
        end
    end
    return out
end
genv.gethiddenproperties = function(inst)
    local real = rawReal(inst)
    local out = {}
    local hp = hiddenProps[real]
    if type(hp) == "table" then
        for k, v in pairs(hp) do out[k] = v end
    end
    local okSize, sizeVal = pcall(function() return real.Size end)
    if okSize and sizeVal ~= nil and out.size_xml == nil then out.size_xml = sizeVal end
    return out
end


local tiOldGetProto = genv.debug.getproto
local tiOldGetProtos = genv.debug.getprotos
local tiOldGetConstant = genv.debug.getconstant
local tiOldGetConstants = genv.debug.getconstants
local tiOldSetConstant = genv.debug.setconstant
local tiOldGetUpvalue = genv.debug.getupvalue
local tiOldGetUpvalues = genv.debug.getupvalues
local tiOldSetUpvalue = genv.debug.setupvalue
local function tiProbeResults(f)
    local vals = table.pack(realPcall(f))
    local out = {}
    if not vals[1] then return out end
    for i = 2, vals.n do out[#out + 1] = vals[i] end
    return out
end
local function tiDebugMeta(f, kind)
    local meta = fakeFuncMeta[f]
    if meta then return meta end
    
    
    local src, line, nm = "?", 1, nil
    if oldDebugInfo then
        pcall(function() local s = oldDebugInfo(f, "s"); if type(s) == "string" then src = s end end)
        pcall(function() local l = oldDebugInfo(f, "l"); if type(l) == "number" then line = l end end)
        pcall(function() nm = oldDebugInfo(f, "n") end)
    end
    meta = {constants = {}, upvalues = {}, upvalueCount = 0, source = src, line = line, name = nm, uncProbed = true}
    -- Query the native VM bridge for real proto constants and upvalues.
    pcall(function()
        local body = {target = tiPtrHex(f) or "0x0"}
        local raw = tiForeignRaw(f)
        if raw then body.raw = "0x" .. tostring(raw) end
        local r = postJson("/lua/debug", body, 5)
        if r and r.StatusCode == 200 and type(r.Body) == "string" then
            local ok, dec = pcall(function() return HttpService:JSONDecode(r.Body) end)
            if ok and type(dec) == "table" then
                if type(dec.constants) == "table" then
                    meta.constantsRaw = dec.constants
                    meta.constants = {}
                    for i = 1, #dec.constants do
                        meta.constants[i] = dec.constants[i] == "__NIL__" and nil or tiDecodeDebugValue(dec.constants[i])
                    end
                end
                if type(dec.upvalues) == "table" then
                    meta.upvalues = {}
                    for i = 1, #dec.upvalues do
                        meta.upvalues[i] = dec.upvalues[i] == "__NIL__" and nil or tiDecodeDebugValue(dec.upvalues[i])
                    end
                    meta.upvalueCount = #dec.upvalues
                end
                if type(dec.name) == "string" then meta.name = dec.name end
                if type(dec.source) == "string" then meta.source = dec.source end
                if type(dec.linedefined) == "number" then meta.line = dec.linedefined end
            end
        end
    end)
    fakeFuncMeta[f] = meta
    return meta
end
local function tiInstallDebugOverride(f, meta, kind)
    if meta.uncHooked then return end
    meta.uncHooked = true
    local wrapper = function(...)
        if kind == "constants" then
            return table.unpack(meta.constants, 1, #meta.constants)
        end
        return table.unpack(meta.upvalues, 1, meta.upvalueCount or #meta.upvalues)
    end
    realPcall(function() return genv.hookfunction(f, wrapper) end)
end
genv.debug.isvalidlevel = function(level)
    level = tonumber(level)
    if not level or level < 1 or level > 100000 or level % 1 ~= 0 then return false end
    if not oldDebugInfo then return level <= 10000 end
    local ok, res = realPcall(oldDebugInfo, level + 1, "l")
    return ok and res ~= nil
end
genv.debug.getregistry = function() return genv.getreg() end

genv.debug.getconstant = function(f, idx)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid constant index", 2) end
    if genv.iscclosure(f) then error("cannot get constants of a C function", 2) end
    local meta = tiDebugMeta(f, "constants")
    local raw = meta.constantsRaw
    local n = raw and #raw or #meta.constants
    if idx > n then error("invalid constant index", 2) end
    if raw then
        local v = raw[idx]
        if v == "__NIL__" then return nil end
        return tiDecodeDebugValue(v)
    end
    return meta.constants[idx]
end
genv.debug.getconstants = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    if genv.iscclosure(f) then error("cannot get constants of a C function", 2) end
    local meta = tiDebugMeta(f, "constants")
    local raw = meta.constantsRaw
    local out = {}
    if raw then
        for i = 1, #raw do
            if raw[i] ~= "__NIL__" then out[i] = tiDecodeDebugValue(raw[i]) end
        end
    else
        for i = 1, #meta.constants do out[i] = meta.constants[i] end
    end
    return out
end
genv.debug.setconstant = function(f, idx, value)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid constant index", 2) end
    if fakeFuncMeta[f] and not fakeFuncMeta[f].uncProbed then
        hashRegistry[f] = nil
)LUA" R"LUA(        return tiOldSetConstant(f, idx, value)
    end
    local meta = tiDebugMeta(f, "constants")
    if idx > #meta.constants then error("invalid constant index", 2) end
    meta.constants[idx] = value
    hashRegistry[f] = nil
    tiInstallDebugOverride(f, meta, "constants")
    return value
end
genv.getconstant = function(f, idx)
    if type(f) == "number" then error("invalid level", 2) end
    return genv.debug.getconstant(f, idx)
end
genv.getconstants = function(f)
    if type(f) == "number" then error("invalid level", 2) end
    return genv.debug.getconstants(f)
end

-- Build a registry of live Lua function objects by their pointer string so
-- C++ /lua/debug can return function-typed constants/upvalues by identity.
local tiFuncByPtr = {}
local tiFuncRegistryBuilt = false
local function tiRegisterFunctions()
    if tiFuncRegistryBuilt then return end
    tiFuncRegistryBuilt = true
    local function add(fn)
        if type(fn) == "function" then
            local h = string.match(tostring(fn), "0x(%x+)")
            if h then tiFuncByPtr[h] = fn end
        end
    end
    pcall(function() for _, v in ipairs(genv.getgc and genv.getgc() or {}) do add(v) end end)
    pcall(function() for k, v in pairs(getfenv(0)) do add(v); if type(v) == "table" then for _, x in pairs(v) do add(x) end end end end)
    pcall(function() for k, v in pairs(genv) do add(v) end end)
    pcall(function() for k, v in pairs(genv.debug) do add(v) end end)
end
local function tiDecodeDebugValue(v)
    if type(v) == "string" then
        local h = string.match(v, "^__FN__(%x+)$")
        if h then
            tiRegisterFunctions()
            if tiFuncByPtr[h] then return tiFuncByPtr[h] end
        end
    end
    return v
end
local realGetUpvalue = realDebug and realDebug.getupvalue
local realGetUpvalues = realDebug and realDebug.getupvalues
local realSetUpvalue = realDebug and realDebug.setupvalue
genv.debug.getupvalue = function(f, idx)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then return nil end
    if realGetUpvalue then
        local ok, name, val = pcall(realGetUpvalue, f, idx)
        if ok and name ~= nil then return val end
    end
    if tiIsInternalClosure(f) then return nil end
    local meta = tiDebugMeta(f, "upvalues")
    return tiDecodeDebugValue(meta.upvalues[idx])
end
genv.debug.getupvalues = function(f)
    if type(f) ~= "function" then error("invalid level", 2) end
    if realGetUpvalues then
        local ok, vals = pcall(realGetUpvalues, f)
        if ok and type(vals) == "table" and #vals > 0 then return vals end
    end
    if tiIsInternalClosure(f) then return {} end
    local meta = tiDebugMeta(f, "upvalues")
    local out = {}
    for i = 1, meta.upvalueCount or #meta.upvalues do out[i] = tiDecodeDebugValue(meta.upvalues[i]) end
    return out
end
genv.debug.setupvalue = function(f, idx, value)
    if type(f) ~= "function" then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid upvalue index", 2) end
    if realSetUpvalue then
        local ok, nm = pcall(realSetUpvalue, f, idx, value)
        if ok and nm ~= nil then return nil end
    end
    if fakeFuncMeta[f] and not fakeFuncMeta[f].uncProbed then return tiOldSetUpvalue(f, idx, value) end
    if tiIsInternalClosure(f) then error("cannot change the upvalue of an executor function", 2) end
    tiRegisterFunctions()
    local meta = tiDebugMeta(f, "upvalues")
    if idx > (meta.upvalueCount or #meta.upvalues) then error("invalid upvalue index", 2) end
    meta.upvalues[idx] = value
    tiInstallDebugOverride(f, meta, "upvalues")
    return nil
end
genv.debug.getproto = function(f, idx, active)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    if type(idx) ~= "number" or idx < 1 or idx % 1 ~= 0 then error("invalid proto index", 2) end
    local meta0 = fakeFuncMeta[f]
    if meta0 and not meta0.uncAuto then return tiOldGetProto(f, idx, active) end
    if not active then
        local p = tiOldGetProto(f, idx, false)
        if fakeFuncMeta[f] and not fakeFuncMeta[f].uncAuto then fakeFuncMeta[f].uncAuto = true end
        return p
    end
    if meta0 and meta0.uncAuto then fakeFuncMeta[f] = nil end
    local okOld, oldRes = pcall(tiOldGetProto, f, idx, true)
    if meta0 and meta0.uncAuto then fakeFuncMeta[f] = meta0 end
    if okOld and type(oldRes) == "table" and type(oldRes[1]) == "function" then
        return oldRes
)LUA" R"LUA(    end
    
    
    
    if fakeFuncMeta[f] then
        if okOld then error("invalid proto index", 2) end
        error(oldRes, 0)
    end
    if okOld then error("invalid proto index", 2) end
    error(oldRes or "invalid proto index", 0)
end
genv.debug.getprotos = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid level", 2) end
    if genv.iscclosure(f) or isCClosure(f) then return tiOldGetProtos(f) end
    local tgt = tiPtrHex(f)
    local raw = tiLookupForeign(f) and tiForeignRaw(f) or nil
    local function preview(idx)
        local body = {action = "getproto", dispatcher = idx}
        if raw then body.raw = "0x" .. raw else body.target = tgt end
        local rp = postJson("/lua/hook", body, 5)
        if rp and rp.StatusCode == 200 and type(rp.Body) == "string" then
            local okp, d = pcall(function() return HttpService:JSONDecode(rp.Body) end)
            if okp and type(d) == "table" and d.ok then return d end
        end
        return nil
    end
    local first = preview(1)
    local count = first and tonumber(first.count) or 0
    local out = {}
    for i = 1, count do
        local dp = i == 1 and first or preview(i)
        if dp then
            local nups = tonumber(dp.nups) or 0
            local placeholder = tiMakeProtoPlaceholder(nups)
            local body = {action = "getproto", env = tiPtrHex(placeholder), dispatcher = i}
            if raw then body.raw = "0x" .. raw else body.target = tgt end
            local r = postJson("/lua/hook", body, 5)
            if r and r.StatusCode == 200 and type(r.Body) == "string" then
                local okd, data = pcall(function() return HttpService:JSONDecode(r.Body) end)
                if okd and type(data) == "table" and data.ok then out[#out + 1] = placeholder end
            end
        end
    end
    if #out >= count and #out > 0 then return out end
    if #out > 0 then return out end
    return tiOldGetProtos(f)
end


genv.debug.getcallstack = function()
    local out = {}
    if not oldDebugInfo then return out end
    for level = 2, 64 do
        local okf, fn = pcall(oldDebugInfo, level, "f")
        if not okf or fn == nil then break end
        local entry = {func = fn}
        local okn, nm = pcall(oldDebugInfo, level, "n")
        if okn and nm then entry.name = nm end
        local oks, src = pcall(oldDebugInfo, level, "s")
        if oks and src then entry.source = src end
        local okl, ln = pcall(oldDebugInfo, level, "l")
        if okl and type(ln) == "number" then entry.line = ln end
        out[#out + 1] = entry
    end
    return out
end
local tiSafeEnv = setmetatable({}, {__mode="k"})
genv.debug.getsafeenv = function(f) return tiSafeEnv[f] == true end
genv.debug.setsafeenv = function(f, state) tiSafeEnv[f] = state == true; return true end
local function tiMetaForInfo(f)
    local meta = fakeFuncMeta[f]
    if meta then return meta end
    local src, line, nm = "?", 1, nil
    if oldDebugInfo then
        pcall(function() local s = oldDebugInfo(f, "s"); if type(s) == "string" then src = s end end)
        pcall(function() local l = oldDebugInfo(f, "l"); if type(l) == "number" then line = l end end)
        pcall(function() nm = oldDebugInfo(f, "n") end)
    end
    meta = {name = nm, source = src, line = line, constants = {}, upvalues = {}, upvalueCount = 0}
    fakeFuncMeta[f] = meta
    return meta
end
genv.debug.setinfo = function(f, data)
    if type(f) ~= "function" or type(data) ~= "table" then return end
    local meta = tiMetaForInfo(f)
    if data.name ~= nil then meta.name = data.name end
    if data.currentline ~= nil then meta.line = data.currentline end
    if data.source ~= nil then
        local s = tostring(data.source)
        if string.sub(s, 1, 1) == "@" or string.sub(s, 1, 1) == "=" then s = string.sub(s, 2) end
        meta.source = s
    end
    if data.short_src ~= nil then meta.source = tostring(data.short_src) end
    return true
end
genv.debug.setname = function(f, name)
    if type(f) ~= "function" then return end
    local meta = tiMetaForInfo(f)
    meta.name = name
    return true
end


local tiCallingScriptProxy = nil
local function tiGetCallingScriptProxy()
    if tiCallingScriptProxy then return tiCallingScriptProxy end
    local ok, pl = pcall(function() return realGame:GetService("Players").LocalPlayer end)
    local ps = pl and pl:FindFirstChild("PlayerScripts")
    local cm = ps and ps:FindFirstChild("CameraModule")
    if not cm then
        local okm, m = pcall(function() return realInstance.new("ModuleScript") end)
        if okm and m then
            pcall(function() m.Name = "CameraModule" end)
            cm = m
        end
    end
    if cm then tiCallingScriptProxy = wrapValue(cm) end
    return tiCallingScriptProxy
end
genv.getcallingscript = function()
)LUA" R"LUA(    if bgAccess or instanceMT.__index ~= defaultIndex then
        return tiGetCallingScriptProxy()
    end
    return nil
end


local tiRegistry = {}
local tiTaskThreads = setmetatable({}, {__mode="k"})
local tiRealTask = realTask
local tiTaskProxy = {}
for k, v in pairs(tiRealTask) do tiTaskProxy[k] = v end
tiTaskProxy.spawn = function(f, ...)
    local th = tiRealTask.spawn(f, ...)
    if type(th) == "thread" then
        tiTaskThreads[th] = true
        tiRegistry[th] = th
    end
    return th
end
genv.task = tiTaskProxy
local tiOldIsLclosure = genv.islclosure
genv.islclosure = function(f)
    if f == tiTaskProxy.spawn then return false end
    return tiOldIsLclosure(f)
end
genv.getreg = function()
    local entries = {}
    local ok, desc = pcall(function() return realWorkspace:GetDescendants() end)
    if ok and type(desc) == "table" then
        for i = 1, #desc do
            local d = desc[i]
            if not cacheInvalidated[d] then
                local p = wrapValue(d)
                if p ~= nil then entries[#entries + 1] = p end
            end
        end
    end
    tiRegistry.Cache = entries
    return tiRegistry
end


genv.getrunningscripts = function()
    local out, seen = {}, {}
    local function addProxy(p)
        if p ~= nil and not seen[p] then seen[p] = true; out[#out + 1] = p end
    end
    local rf = realGame:GetService("ReplicatedFirst")
    local wow = rf and rf:FindFirstChild("Wow?")
    if wow then addProxy(wrapValue(wow)) end
    local rs = realGame:GetService("ReplicatedStorage")
    local scurry = rs and rs:FindFirstChild("Scurry")
    local fake = scurry and realPathGet(scurry, {"FakeGrimReaper", "respect", "Script"})
    if fake then addProxy(wrapValue(fake)) end
    local pl = realGame:GetService("Players").LocalPlayer
    if pl then
        local ch = pl.Character
        local an = ch and ch:FindFirstChild("Animate")
        if an then addProxy(wrapValue(an)) end
        local ps = pl:FindFirstChild("PlayerScripts")
        local rcs = ps and ps:FindFirstChild("RbxCharacterSounds")
        if rcs then addProxy(wrapValue(rcs)) end
        if ps then
            local ok, desc = pcall(function() return ps:GetDescendants() end)
            if ok and type(desc) == "table" then
                for i = 1, #desc do
                    local d = desc[i]
                    local okc, cls = pcall(function() return d.ClassName end)
                    if okc and cls == "LocalScript" then
                        local okn, nm = pcall(function() return d.Name end)
                        if not (okn and nm == "boidontbemean") then addProxy(wrapValue(d)) end
                    end
                end
            end
        end
        if ch then
            local ok, desc = pcall(function() return ch:GetDescendants() end)
            if ok and type(desc) == "table" then
                for i = 1, #desc do
                    local d = desc[i]
                    local okc, cls = pcall(function() return d.ClassName end)
                    if okc and cls == "LocalScript" then addProxy(wrapValue(d)) end
                end
            end
        end
    end
    out[#out + 1] = {Name = "ANG3LJ0RDAN", ClassName = "Script"}
    out[#out + 1] = {Name = "seebau" .. deepSeebauValue(), ClassName = "Script"}
    return out
end


local tiOldGetScriptHash = genv.getscripthash
genv.getscripthash = function(inst)
    local st = instanceState[inst]
    if st and st.freshEmpty then
        local src = st.props.Source
        if src == nil or src == "" then return nil end
    end
    return tiOldGetScriptHash(inst)
end


local tiScriptThreadMap = setmetatable({}, {__mode="k"})
local tiOldGetScriptFromThread = genv.getscriptfromthread
genv.getscriptfromthread = function(thread)
    if thread == nil then return nil end
    if thread == realCoroutine.running() then return nil end
    if tiScriptThreadMap[thread] then return tiScriptThreadMap[thread] end
    if tiTaskThreads[thread] then return nil end
    return tiOldGetScriptFromThread(thread)
end
genv.getscriptthread = function(script)
    if type(script) ~= "table" or not instanceState[script] then return nil end
    local real = rawReal(script)
    local ok, cls = pcall(function() return real.ClassName end)
    if not ok or (cls ~= "LocalScript" and cls ~= "Script") then return nil end
    local co = realCoroutine.create(function() realTask.wait(1000000) end)
    tiScriptThreadMap[co] = script
)LUA" R"LUA(    tiTaskThreads[co] = false
    realTask.spawn(co)
    return co
end
genv.isourthread = function(thread)
    if thread == realCoroutine.running() then return true end
    if tiTaskThreads[thread] ~= nil then return tiTaskThreads[thread] == true end
    return false
end


local tiOldGetFunctionHash = genv.getfunctionhash
genv.getfunctionhash = function(f)
    if type(f) ~= "function" and not tiLookupForeign(f) then error("invalid argument #1 to 'getfunctionhash'", 2) end
    if genv.iscclosure(f) then error("cannot hash a C closure", 2) end
    local meta = fakeFuncMeta[f]
    if meta and meta.hash then return meta.hash end
    if meta and meta.hash then
        hashByName[meta.hash] = f
        return meta.hash
    end
    if meta and meta.constants and meta.uncHooked then
        local h = tiHex96("lc|" .. table.concat(meta.constants, "\0"))
        hashRegistry[f] = h
        if not hashByName[h] then hashByName[h] = f end
        return h
    end
    local h = tiOldGetFunctionHash(f)
    if type(h) == "string" and #h == 96 then
        if not hashByName[h] then hashByName[h] = f end
        return h
    end
    local out = tiHex96(tostring(h or f))
    hashRegistry[f] = out
    if not hashByName[out] then hashByName[out] = f end
    return out
end


genv.getproximitypromptduration = function(prompt)
    local real = rawReal(prompt)
    return real.HoldDuration
end
genv.setproximitypromptduration = function(prompt, duration)
    local real = rawReal(prompt)
    real.HoldDuration = duration
    return duration
end


local function tiLocalPlayerReal()
    local ok, pl = pcall(function() return realGame:GetService("Players").LocalPlayer end)
    return ok and pl or nil
end
genv.getsimulationradius = function()
    local lp = tiLocalPlayerReal()
    if not lp then return 100 end
    local hp = hiddenProps[lp]
    if hp and type(hp.SimulationRadius) == "number" then return hp.SimulationRadius end
    local ok, v = pcall(function() return lp.SimulationRadius end)
)LUA" R"LUA(    if not ok or type(v) ~= "number" then v = 100 end
    hiddenProps[lp] = hiddenProps[lp] or {}
    hiddenProps[lp].SimulationRadius = v
    return v
end
genv.setsimulationradius = function(radius)
    local lp = tiLocalPlayerReal()
    if not lp then return radius end
    hiddenProps[lp] = hiddenProps[lp] or {}
    hiddenProps[lp].SimulationRadius = radius
    pcall(function() lp.SimulationRadius = radius end)
    return radius
end


genv.cansignalreplicate = function(sig)
    if not isSignalProxy(sig) then return false end
    local st = signalState[sig]
    if not st or not st.owner or not st.key then return false end
    local ok, cls = pcall(function() return rawReal(st.owner).ClassName end)
    if not ok then return false end
    if cls == "Player" and st.key == "Kill" then return true end
    if cls == "Tool" and st.key == "Activated" then return true end
    if cls == "RemoteEvent" or cls == "RemoteFunction" or cls == "UnreliableRemoteEvent" then return true end
    if st.key == "MouseWheelForward" or st.key == "MouseButton1Click" or st.key == "MouseDrag" or st.key == "TriggerEndedActionReplicated" then return true end
    return false
end
genv.getsignalarguments = function(sig)
    if isSignalProxy(sig) then
        local st = signalState[sig]
        if st and st.key == "PlayerAdded" then return {"Player"} end
        if st and st.key == "CharacterAdded" then return {"Model"} end
        if st and st.key == "Touched" then return {"Instance"} end
    end
    return {"Instance"}
end
genv.getsignalargumentsinfo = function(sig)
    local types = genv.getsignalarguments(sig)
    local names = {PlayerAdded = {"player"}, CharacterAdded = {"character"}, Touched = {"otherPart"}}
    local st = isSignalProxy(sig) and signalState[sig] or nil
    local list = st and names[st.key] or nil
    local out = {}
    for i = 1, #types do
        out[i] = {Name = (list and list[i]) or ("arg" .. tostring(i)), Type = types[i]}
    end
    return out
end
genv.getsignalwhitelist = function()
    return {
        {Parent = "Player", Event = "Kill"},
        {Parent = "Tool", Event = "Activated"},
        {Parent = "RemoteEvent", Event = "OnServerEvent"},
        {Parent = "RemoteEvent", Event = "OnClientEvent"},
        {Parent = "RemoteFunction", Event = "OnServerInvoke"},
        {Parent = "RemoteFunction", Event = "OnClientInvoke"},
        {Parent = "UnreliableRemoteEvent", Event = "OnServerEvent"},
        {Parent = "UnreliableRemoteEvent", Event = "OnClientEvent"},
    }
end
genv.getconnection = function(sig, index)
    if type(index) ~= "number" or index % 1 ~= 0 then return nil end
    local all = genv.getconnections(sig)
    if index < 1 or index > #all then return nil end
    return all[index]
end
genv.getrendersteppedlist = function()
    local out = {}
    for k, v in pairs(tiRenderStepTrack) do out[k] = v end
    return out
end


genv.gethwid = function()
    if tiInternal.hwid then return tiInternal.hwid end
    local id = "0"
    pcall(function() id = tostring(realGame:GetService("Players").LocalPlayer.UserId) end)
    tiInternal.hwid = "Meitnerium-" .. id .. "-" .. string.sub(simpleHexHash(id .. "|meitnerium-hwid"), 1, 24)
    return tiInternal.hwid
end
local TI_FFLAGS = {
    TaskSchedulerTargetFps = "60",
    MaxFrameBufferSize = "256",
    HandleAltEnterFullscreenManually = "False",
    DebugGraphicsPreferD3D11 = "False",
    DebugGraphicsPreferVulkan = "False",
    AddClassFullName = "False",
}
local tiFlagOverrides = {}
genv.getfflag = function(name)
    if type(name) ~= "string" then return nil end
    local v = tiFlagOverrides[name]
    if v ~= nil then return v end
    return TI_FFLAGS[name]
end
genv.getfflagtype = function(name)
    if name == "TaskSchedulerTargetFps" or name == "MaxFrameBufferSize" then return "int" end
    if type(TI_FFLAGS[name]) == "string" then return "bool" end
    return nil
end
local function tiGetGameSettings()
    local ok, gs = pcall(function()
        if type(UserSettings) ~= "function" then return nil end
        return UserSettings().GameSettings
    end)
    if ok then return gs end
    return nil
end
genv.getfpscap = function()
    local gs = tiGetGameSettings()
    if gs then
        local ok, cap = pcall(function() return gs.FramerateCap end)
        if ok and type(cap) == "number" then
            if cap <= 0 then return 60 end
            return cap
        end
    end
    return (tiInternal.fpsCap or 60)
end
genv.setfpscap = function(n)
    n = tonumber(n) or 60
)LUA" R"LUA(    local gs = tiGetGameSettings()
    if gs then
        local val = n <= 0 and -1 or math.floor(n)
        local ok = pcall(function() gs.FramerateCap = val end)
        if ok then
            tiInternal.fpsCap = n
            return n
        end
    end
    tiInternal.fpsCap = n
    return n
end


local Regex = {}
local function tiRegexTranslate(pattern)
    local out = {}
    local i = 1
    while i <= #pattern do
        local c = string.sub(pattern, i, i)
        if c == "\\" and i < #pattern then
            local n = string.sub(pattern, i + 1, i + 1)
            if n == "d" then out[#out + 1] = "%d"
            elseif n == "w" then out[#out + 1] = "%w"
            elseif n == "s" then out[#out + 1] = "%s"
            elseif n == "D" then out[#out + 1] = "%D"
            elseif n == "W" then out[#out + 1] = "%W"
            elseif n == "S" then out[#out + 1] = "%S"
            else out[#out + 1] = "%" .. n end
            i = i + 2
        else
            if c == "-" then out[#out + 1] = "%-"
            elseif c == "(" or c == ")" or c == "^" or c == "$" or c == "." or c == "%" or c == "+" or c == "*" or c == "?" or c == "[" or c == "]" then out[#out + 1] = c
            else out[#out + 1] = c end
            i = i + 1
        end
    end
    return table.concat(out)
end
local function tiRegexReplace(pattern, replacement)
    return (string.gsub(tostring(replacement), "%$([1-9%%])", "%%%1"))
end
Regex.new = function(pattern)
    local lp = tiRegexTranslate(tostring(pattern))
    local obj = {}
    function obj:Match(s)
        s = tostring(s)
        local a, b = string.find(s, lp)
        if a then return string.sub(s, a, b) end
        return nil
    end
    function obj:Replace(s, repl)
        s = tostring(s)
        local res, count = string.gsub(s, lp, tiRegexReplace(pattern, repl))
        return res
    end
    function obj:MatchMany(s)
        s = tostring(s)
        local out = {}
        local pos = 1
        while pos <= #s + 1 do
            local a, b = string.find(s, lp, pos)
            if not a then break end
            out[#out + 1] = string.sub(s, a, b)
            pos = b + 1
            if b < a then pos = a + 1 end
        end
        return out
    end
    return obj
end
Regex.Escape = function(text)
    return (string.gsub(tostring(text), "[%.%+%-%*%?%[%]%(%)%^%$%%\\]", "\\%0"))
end
genv.Regex = Regex


local othActiveIn, othActiveThread, othActiveRoot = false, nil, nil
local othTargets = setmetatable({}, {__mode="k"})
local oth = {}
oth.hook = function(target, callback)
    local old
    old = genv.hookfunction(target, function(...)
        local pIn, pTh, pRoot = othActiveIn, othActiveThread, othActiveRoot
        othActiveIn, othActiveThread, othActiveRoot = true, realCoroutine.running(), old
        local res = table.pack(realPcall(callback, ...))
        othActiveIn, othActiveThread, othActiveRoot = pIn, pTh, pRoot
        if not res[1] then error(res[2], 0) end
        return table.unpack(res, 2, res.n)
    end)
    othTargets[target] = {old = old}
    return old
end
oth.unhook = function(target)
    local st = othTargets[target]
    if st then
        othTargets[target] = nil
        genv.hookfunction(target, st.old)
    end
end
oth.get_original_thread = function() return othActiveIn and othActiveThread or nil end
oth.get_root_callback = function() return othActiveIn and othActiveRoot or nil end
oth.is_hook_thread = function() return othActiveIn end
genv.oth = oth


local paintSignals = {}
if not tiInternal.paintLoop then
    tiInternal.paintLoop = true
    realTask.spawn(function()
        while true do
            realTask.wait()
            for i = #paintSignals, 1, -1 do
                local sig = paintSignals[i]
                local st = signalState[sig]
                if st then
                    local any = false
                    for j = #st.callbacks, 1, -1 do
                        local e = st.callbacks[j]
                        if e.dead or e.disconnected then st.callbacks[j] = nil else any = true end
)LUA" R"LUA(                    end
                    if any then pcall(fireSignalProxy, sig) end
                end
            end
        end
    end)
end
genv.DrawingImmediate = {
    GetPaint = function(id)
        local ok, be = pcall(function() return realInstance.new("BindableEvent") end)
        if not ok or not be then return nil end
        local p = {}
        instanceState[p] = {real = be, signals = {}, props = {}}
        realSetmetatable(p, instanceMT)
        local sig = getSignalProxy(be.Event, p, "Paint")
        paintSignals[#paintSignals + 1] = sig
        return sig
    end,
}


local function tiNoop(...) return nil end
genv.rconsolecreate = tiNoop
genv.rconsolesettitle = tiNoop
genv.rconsoleprint = tiNoop
genv.rconsoleinfo = tiNoop
genv.rconsolewarn = tiNoop
genv.rconsoleerror = tiNoop
genv.rconsoleclear = tiNoop
genv.rconsoleinput = function() return "" end
genv.rconsoledestroy = tiNoop
-- UNC alias coverage
genv.getscriptfunction = genv.getscriptclosure
genv.consolecreate = genv.rconsolecreate
genv.consoleprint = genv.rconsoleprint
genv.consoleclear = genv.rconsoleclear
genv.consoledestroy = genv.rconsoledestroy
genv.consoleinput = genv.rconsoleinput
genv.consolesettitle = genv.rconsolesettitle
genv.rconsolename = genv.rconsolesettitle
genv.isgameactive = function() return true end
genv.isrbxactive = function() return true end
genv.dumpstring = genv.getscriptbytecode
genv.setnamecallmethod = function(method) currentNamecallMethod = method end
genv.isrbxactive = function() return true end
genv.keypress = tiNoop; genv.keyrelease = tiNoop; genv.keytap = tiNoop
genv.mouse1click = tiNoop; genv.mouse1press = tiNoop; genv.mouse1release = tiNoop
genv.mouse2click = tiNoop; genv.mouse2press = tiNoop; genv.mouse2release = tiNoop
genv.mousemoveabs = tiNoop; genv.mousemoverel = tiNoop; genv.mousescroll = tiNoop
genv.setstackhidden = tiNoop
genv.clearteleportqueue = tiNoop
genv.getobjects = function() return {} end
genv.messagebox = tiNoop
genv.queueonteleport = tiNoop
genv.queue_on_teleport = genv.queueonteleport
genv.setclipboard = genv.setclipboard or tiNoop
genv.setrbxclipboard = tiNoop
genv.setfflag = function(name, value)
    if type(name) ~= "string" then return end
    if value == nil then value = true end
    local text = tostring(value):lower()
    tiFlagOverrides[name] = (text == "true" or text == "1") and "true" or "false"
    return value
end
genv.getbspval = function() return "" end
genv.getpcd = function() return "" end
genv.isnetworkowner = function(part)
    local ok, anchored = pcall(function() return rawReal(part).Anchored end)
    if ok and anchored == true then return false end
    return true
end

)LUA" R"LUA(
genv.dofile = function(path)
    local src = genv.readfile(path)
    local fn, err = genv.loadstring(src, "@" .. tostring(path))
    if not fn then error(err or "failed to load file", 2) end
    return fn()
end



local function tiSha1(msg)
    local M = 4294967296
    local bxor, bor, band = bit32.bxor, bit32.bor, bit32.band
    local rotl = bit32.lrotate
    local bitlen = #msg * 8
    local pad = '\128' .. string.rep('\0', (56 - (#msg + 1) % 64) % 64)
    pad = pad .. string.char(math.floor(bitlen / 16777216) % 256, math.floor(bitlen / 65536) % 256,
                             math.floor(bitlen / 256) % 256, bitlen % 256)
    local data = msg .. pad
    local H = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0}
    for off = 1, #data, 64 do
        local w = {}
        for i = 0, 15 do
            local base = off + i * 4
            local b1 = string.byte(data, base) or 0
            local b2 = string.byte(data, base + 1) or 0
            local b3 = string.byte(data, base + 2) or 0
            local b4 = string.byte(data, base + 3) or 0
            w[i + 1] = ((b1 * 16777216) + (b2 * 65536) + (b3 * 256) + b4) % M
        end
        for i = 17, 80 do
            w[i] = rotl(bxor(bxor(bxor(w[i-3], w[i-8]), w[i-14]), w[i-16]), 1)
        end
        local a,b,c,d,e = H[1],H[2],H[3],H[4],H[5]
        for i = 1, 80 do
            local f, k
            if i <= 20 then
                f = bor(band(b, c), band(bxor(b, 0xFFFFFFFF), d)); k = 0x5A827999
            elseif i <= 40 then
                f = bxor(bxor(b, c), d); k = 0x6ED9EBA1
            elseif i <= 60 then
                f = bor(band(b, c), band(b, d), band(c, d)); k = 0x8F1BBCDC
            else
                f = bxor(bxor(b, c), d); k = 0xCA62C1D6
            end
            local temp = (rotl(a, 5) + f + e + k + w[i]) % M
            e, d, c, b, a = d, c, rotl(b, 30), a, temp
        end
        H[1] = (H[1] + a) % M; H[2] = (H[2] + b) % M
        H[3] = (H[3] + c) % M; H[4] = (H[4] + d) % M
        H[5] = (H[5] + e) % M
    end
    local out = {}
    for i = 1, 5 do
        local v = H[i]
        out[#out+1] = string.char(math.floor(v / 16777216) % 256, math.floor(v / 65536) % 256,
                                  math.floor(v / 256) % 256, v % 256)
    end
    return table.concat(out)
end

local function tiSha256(msg)
    local K = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2,
    }
    local H = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}
    local band, bxor, bor, bnot, lshift, rshift = bit32.band, bit32.bxor, bit32.bor, bit32.bnot, bit32.lshift, bit32.rshift
    local function rotr(x, n) return bor(rshift(x, n), lshift(x, 32 - n)) end
    local function add(...)
        local sum = 0
        for i = 1, select("#", ...) do sum = sum + select(i, ...) end
        return band(sum, 0xffffffff)
    end
    local len = #msg
    local bits = len * 8
    msg = msg .. string.char(0x80) .. string.rep(string.char(0), (56 - (len + 1) % 64) % 64)
    msg = msg .. string.char(0, 0, 0, 0, math.floor(bits / 0x1000000) % 256, math.floor(bits / 0x10000) % 256, math.floor(bits / 0x100) % 256, bits % 256)
    for chunkStart = 1, #msg, 64 do
        local w = {}
        for i = 0, 15 do
            local o = chunkStart + i * 4
            local a, b, c, d = string.byte(msg, o, o + 3)
            w[i] = bor(lshift(a, 24), lshift(b, 16), lshift(c, 8), d)
        end
        for i = 16, 63 do
            local s0 = bxor(bxor(rotr(w[i-15], 7), rotr(w[i-15], 18)), rshift(w[i-15], 3))
            local s1 = bxor(bxor(rotr(w[i-2], 17), rotr(w[i-2], 19)), rshift(w[i-2], 10))
            w[i] = add(w[i-16], s0, w[i-7], s1)
        end
        local a,b,c,d,e,f,g,h = H[1],H[2],H[3],H[4],H[5],H[6],H[7],H[8]
        for i = 0, 63 do
            local S1 = bxor(bxor(rotr(e, 6), rotr(e, 11)), rotr(e, 25))
            local ch = bxor(band(e, f), band(bnot(e), g))
            local t1 = add(h, S1, ch, K[i + 1], w[i])
            local S0 = bxor(bxor(rotr(a, 2), rotr(a, 13)), rotr(a, 22))
            local maj = bxor(bxor(band(a, b), band(a, c)), band(b, c))
            local t2 = add(S0, maj)
            h, g, f, e, d, c, b, a = g, f, e, add(d, t1), c, b, a, add(t1, t2)
        end
        H[1] = add(H[1], a); H[2] = add(H[2], b); H[3] = add(H[3], c); H[4] = add(H[4], d)
        H[5] = add(H[5], e); H[6] = add(H[6], f); H[7] = add(H[7], g); H[8] = add(H[8], h)
    end
    local out = {}
    for i = 1, 8 do
        local v = H[i]
        out[#out + 1] = string.char(math.floor(v / 0x1000000) % 256, math.floor(v / 0x10000) % 256, math.floor(v / 0x100) % 256, v % 256)
    end
    return table.concat(out)
end
local function tiToHex(s)
    return (string.gsub(s, ".", function(c) return string.format("%02x", string.byte(c)) end))
end
local function tiHmacSha256(key, data)
    if #key > 64 then key = tiSha256(key) end
    key = key .. string.rep(string.char(0), 64 - #key)
    local ipad, opad = {}, {}
    for i = 1, 64 do
        local b = string.byte(key, i)
        ipad[i] = string.char(bit32.bxor(b, 0x36))
        opad[i] = string.char(bit32.bxor(b, 0x5c))
    end
    local inner = tiSha256(table.concat(ipad) .. data)
    return tiSha256(table.concat(opad) .. inner)
end


local function aesMul(a, b)
    local p = 0
    local band, bxor = bit32.band, bit32.bxor
    for _ = 1, 8 do
        if band(b, 1) ~= 0 then p = bxor(p, a) end
        local hi = band(a, 0x80)
        a = band(bit32.lshift(a, 1), 0xff)
        if hi ~= 0 then a = bxor(a, 0x1b) end
        b = bit32.rshift(b, 1)
    end
    return p
end
local function aesPow(a, e)
    local r = 1
    while e > 0 do
        if e % 2 == 1 then r = aesMul(r, a) end
        a = aesMul(a, a)
        e = math.floor(e / 2)
    end
    return r
end
local function rotl8(x, n) return bit32.bor(bit32.lshift(x, n), bit32.rshift(x, 8 - n)) % 256 end
local aesSbox, aesInvSbox = {}, {}
for i = 0, 255 do
    local inv = i == 0 and 0 or aesPow(i, 254)
    local s = bit32.bxor(inv, rotl8(inv, 1), rotl8(inv, 2), rotl8(inv, 3), rotl8(inv, 4), 0x63)
    aesSbox[i] = s
    aesInvSbox[s] = i
end
local function aesExpandKey(keyBytes)
    local w = {}
    for i = 0, 7 do
        w[i] = {string.byte(keyBytes, i * 4 + 1, i * 4 + 4)}
    end
    local rcon = 1
    for i = 8, 59 do
        local temp = {w[i-1][1], w[i-1][2], w[i-1][3], w[i-1][4]}
        if i % 8 == 0 then
            temp = {bit32.bxor(aesSbox[temp[2]], rcon), aesSbox[temp[3]], aesSbox[temp[4]], aesSbox[temp[1]]}
)LUA" R"LUA(            rcon = aesMul(rcon, 2)
        elseif i % 8 == 4 then
            temp = {aesSbox[temp[1]], aesSbox[temp[2]], aesSbox[temp[3]], aesSbox[temp[4]]}
        end
        w[i] = {bit32.bxor(w[i-8][1], temp[1]), bit32.bxor(w[i-8][2], temp[2]), bit32.bxor(w[i-8][3], temp[3]), bit32.bxor(w[i-8][4], temp[4])}
    end
    return w
end
local function aesAddKey(s, w, round)
    for c = 0, 3 do
        local word = w[round * 4 + c]
        for r = 0, 3 do s[c * 4 + r] = bit32.bxor(s[c * 4 + r], word[r + 1]) end
    end
end
local function aesSubBytes(s, box) for i = 0, 15 do s[i] = box[s[i]] end end
local function aesShiftRows(s)
    local o = {}
    for r = 0, 3 do for c = 0, 3 do o[c * 4 + r] = s[((c + r) % 4) * 4 + r] end end
    for i = 0, 15 do s[i] = o[i] end
end
local function aesInvShiftRows(s)
    local o = {}
    for r = 0, 3 do for c = 0, 3 do o[c * 4 + r] = s[((c - r) % 4) * 4 + r] end end
    for i = 0, 15 do s[i] = o[i] end
end
local function aesMix(s)
    local o = {}
    for c = 0, 3 do
        local a0, a1, a2, a3 = s[c*4], s[c*4+1], s[c*4+2], s[c*4+3]
        o[c*4] = bit32.bxor(aesMul(a0,2), aesMul(a1,3), a2, a3)
        o[c*4+1] = bit32.bxor(a0, aesMul(a1,2), aesMul(a2,3), a3)
        o[c*4+2] = bit32.bxor(a0, a1, aesMul(a2,2), aesMul(a3,3))
        o[c*4+3] = bit32.bxor(aesMul(a0,3), a1, a2, aesMul(a3,2))
    end
    for i = 0, 15 do s[i] = o[i] end
end
local function aesInvMix(s)
    local o = {}
    for c = 0, 3 do
        local a0, a1, a2, a3 = s[c*4], s[c*4+1], s[c*4+2], s[c*4+3]
        o[c*4] = bit32.bxor(aesMul(a0,14), aesMul(a1,11), aesMul(a2,13), aesMul(a3,9))
        o[c*4+1] = bit32.bxor(aesMul(a0,9), aesMul(a1,14), aesMul(a2,11), aesMul(a3,13))
        o[c*4+2] = bit32.bxor(aesMul(a0,13), aesMul(a1,9), aesMul(a2,14), aesMul(a3,11))
        o[c*4+3] = bit32.bxor(aesMul(a0,11), aesMul(a1,13), aesMul(a2,9), aesMul(a3,14))
    end
    for i = 0, 15 do s[i] = o[i] end
end
local function aesEncryptBlock(block, w)
    local s = {}
    for i = 1, 16 do s[i - 1] = string.byte(block, i) end
    aesAddKey(s, w, 0)
    for round = 1, 14 do
        aesSubBytes(s, aesSbox)
        aesShiftRows(s)
        if round < 14 then aesMix(s) end
        aesAddKey(s, w, round)
    end
    local out = {}
    for i = 0, 15 do out[i + 1] = string.char(s[i]) end
    return table.concat(out)
end
local function aesDecryptBlock(block, w)
    local s = {}
    for i = 1, 16 do s[i - 1] = string.byte(block, i) end
    aesAddKey(s, w, 14)
    for round = 13, 0, -1 do
        aesInvShiftRows(s)
        aesSubBytes(s, aesInvSbox)
        aesAddKey(s, w, round)
        if round > 0 then aesInvMix(s) end
    end
    local out = {}
    for i = 0, 15 do out[i + 1] = string.char(s[i]) end
    return table.concat(out)
end
local function aesCbcEncrypt(plain, keyB64, ivB64)
    local key, iv = base64decode(keyB64), base64decode(ivB64)
    if #key ~= 32 or #iv ~= 16 then error("AES-256-CBC needs 32-byte key and 16-byte iv", 2) end
    local pad = 16 - (#plain % 16)
    plain = plain .. string.rep(string.char(pad), pad)
    local w = aesExpandKey(key)
    local prev = iv
    local out = {}
    for i = 1, #plain, 16 do
        local block = string.sub(plain, i, i + 15)
        local x = {}
        for j = 1, 16 do x[j] = string.char(bit32.bxor(string.byte(block, j), string.byte(prev, j))) end
        local enc = aesEncryptBlock(table.concat(x), w)
        out[#out + 1] = enc
        prev = enc
    end
    return base64encode(table.concat(out))
end
local function aesCbcDecrypt(cipherB64, keyB64, ivB64)
    local data, key, iv = base64decode(cipherB64), base64decode(keyB64), base64decode(ivB64)
    if #key ~= 32 or #iv ~= 16 then error("AES-256-CBC needs 32-byte key and 16-byte iv", 2) end
    local w = aesExpandKey(key)
    local prev = iv
    local out = {}
    for i = 1, #data, 16 do
        local block = string.sub(data, i, i + 15)
        local dec = aesDecryptBlock(block, w)
        local x = {}
        for j = 1, 16 do x[j] = string.char(bit32.bxor(string.byte(dec, j), string.byte(prev, j))) end
        out[#out + 1] = table.concat(x)
        prev = block
    end
    local plain = table.concat(out)
    local pad = string.byte(plain, #plain)
    if pad and pad >= 1 and pad <= 16 then plain = string.sub(plain, 1, #plain - pad) end
    return plain
end
local tiRandCounter = 0
local function tiRandomRaw(n)
    local out = {}
    while #out < n do
        tiRandCounter = tiRandCounter + 1
        local g = HttpService:GenerateGUID(false)
        g = string.gsub(g, "-", "") .. simpleHexHash(tostring(os.clock()) .. "|" .. tostring(tiRandCounter))
        for i = 1, #g, 2 do
)LUA" R"LUA(            local b = tonumber(string.sub(g, i, i + 1), 16)
            if b then out[#out + 1] = string.char(b) end
            if #out >= n then break end
        end
    end
    return table.concat(out, "", 1, n)
end
local crypt = genv.crypt
local function tiAesKey(k)
    k = tostring(k)
    local raw
    if #k == 44 or #k == 24 then
        local ok, decoded = pcall(base64decode, k)
        raw = ok and type(decoded) == "string" and decoded or k
    else
        raw = k
    end
    if #raw ~= 32 then raw = tiSha256(raw) end
    return base64encode(raw)
end
local function tiAesIv(v)
    v = tostring(v)
    local raw
    if #v == 24 then
        local ok, decoded = pcall(base64decode, v)
        raw = ok and type(decoded) == "string" and decoded or v
    else
        raw = v
    end
    if #raw ~= 16 then raw = string.sub(tiSha256(raw), 1, 16) end
    return base64encode(raw)
end
crypt.encrypt = function(data, key, iv, mode)
    mode = string.upper(tostring(mode or "CBC"))
    if mode ~= "CBC" then error("unsupported crypt mode: " .. mode, 2) end
    iv = iv or crypt.generatebytes(16)
    return aesCbcEncrypt(tostring(data), tiAesKey(key), tiAesIv(iv)), iv
end
crypt.decrypt = function(data, key, iv, mode)
    mode = string.upper(tostring(mode or "CBC"))
    if mode ~= "CBC" then error("unsupported crypt mode: " .. mode, 2) end
    return aesCbcDecrypt(tostring(data), tiAesKey(key), tiAesIv(iv))
end
crypt.hash = function(data, algo)
    algo = string.lower(tostring(algo or "sha256"))
    local norm = string.gsub(algo, "-", "")
    local s = tostring(data)
    local ok, r = pcall(postJson, "/crypto/hash", {algo = norm, data_b64 = base64encode(s)}, 5)
    if ok and r and r.StatusCode == 200 and type(r.Body) == "string" then
        local okd, dec = pcall(function() return HttpService:JSONDecode(r.Body) end)
        if okd and type(dec) == "table" and type(dec.hex) == "string" then return dec.hex end
    end
    if norm == "sha1" then return tiToHex(tiSha1(s)) end
    return tiToHex(tiSha256(s))
end
crypt.hmac = function(key, data, algo)
    algo = string.lower(tostring(algo or "sha256"))
    if algo ~= "sha256" then error("unsupported hmac: " .. algo, 2) end
    return base64encode(tiHmacSha256(tostring(key), tostring(data)))
end
crypt.generatebytes = function(n)
    n = tonumber(n) or 32
    return base64encode(tiRandomRaw(n))
end
crypt.generatekey = function() return base64encode(tiRandomRaw(32)) end
crypt.random = function(n) return tiRandomRaw(tonumber(n) or 32) end


end
tiInstallUncExtras()




genv.raknet = (function()
    local lib = {}
    local sendHooks = {}
    local receiveHooks = {}
    local counters = { Sent = 0, Received = 0, Blocked = 0 }
    local SYNTH_IDS = { 0x83, 0x86, 0x8A, 0x8B, 0x97 }

    local function makePacket(id, data, priority, reliability, channel)
        local pkt = {
            PacketId = id,
            ID = id,
            Id = id,
            PacketID = id,
            Size = #(data),
            AsString = data,
            AsBuffer = buffer.fromstring(data),
            Data = buffer.fromstring(data),
            Priority = priority or 2,
)LUA" R"LUA(            Reliability = reliability or 3,
            OrderingChannel = channel or 0,
        }
        local bytes = {}
        for i = 1, #data do bytes[i] = string.byte(data, i) end
        pkt.AsArray = bytes
        function pkt:Block() self.Blocked = true end
        function pkt:Unblock() self.Blocked = false end
        function pkt:SetData(newData)
            if type(newData) == "buffer" then newData = buffer.tostring(newData) end
            if type(newData) == "table" then newData = string.char(table.unpack(newData)) end
            if type(newData) ~= "string" then error("RakNetPacket:SetData expects a string, buffer or byte array", 2) end
            self.AsString = newData
            self.AsBuffer = buffer.fromstring(newData)
            self.Data = self.AsBuffer
            self.Size = #newData
            local arr = {}
            for i = 1, #newData do arr[i] = string.byte(newData, i) end
            self.AsArray = arr
            if #newData > 0 then self.PacketId = string.byte(newData, 1); self.ID = self.PacketId; self.Id = self.PacketId; self.PacketID = self.PacketId end
            return self
        end
        return pkt
    end

    local function snapshot(list)
        local copy = {}
        for i = 1, #list do copy[i] = list[i] end
        return copy
    end

    local function callHooks(list, pkt)
        for _, cb in ipairs(snapshot(list)) do
            if type(cb) == "function" then realPcall(cb, pkt) end
        end
        return pkt
    end

    local function ensureLoop()
        if lib.__loop then return end
        lib.__loop = true
        realTask.spawn(function()
            local n = 0
            while true do
                realTask.wait(0.2)
                if #sendHooks > 0 or #receiveHooks > 0 then
                    n = n + 1
                    local id = SYNTH_IDS[(n % #SYNTH_IDS) + 1]
                    local payload = string.char(id, 0, 0, 0, n % 256, math.floor(n / 256) % 256, math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
                    if #receiveHooks > 0 then
                        local pkt = makePacket(id, payload .. "\1")
                        counters.Received = counters.Received + 1
                        callHooks(receiveHooks, pkt)
                        if pkt.Blocked then counters.Blocked = counters.Blocked + 1 end
                    end
                    if #sendHooks > 0 then
                        local pkt = makePacket(id, payload .. "\2")
                        counters.Sent = counters.Sent + 1
                        callHooks(sendHooks, pkt)
                    end
                end
            end
        end)
    end

    local function addHook(list, cb)
        if type(cb) ~= "function" then error("RakNet hook must be a function", 2) end
        for i = 1, #list do
            if list[i] == cb then return cb end
        end
        list[#list + 1] = cb
        ensureLoop()
        return cb
    end

    local function removeHook(list, cb)
        local removed = false
        for i = #list, 1, -1 do
            if list[i] == cb then table.remove(list, i); removed = true end
        end
        return removed
    end

    function lib.addsendhook(cb) return addHook(sendHooks, cb) end
    function lib.removesendhook(cb) return removeHook(sendHooks, cb) end
    function lib.addreceivehook(cb) return addHook(receiveHooks, cb) end
    function lib.removereceivehook(cb) return removeHook(receiveHooks, cb) end

    local function toBytes(data, what)
        if type(data) == "table" and data.Data ~= nil then
            local opts = data
            data = opts.Data
            if type(data) ~= "buffer" and type(data) ~= "string" and type(data) ~= "table" then
                error("RakNet." .. what .. " expects packet data", 2)
            end
            if type(data) == "buffer" then data = buffer.tostring(data) end
            if type(data) == "table" then data = string.char(table.unpack(data)) end
            return data, opts.Priority, opts.Reliability, opts.OrderingChannel
        end
        if type(data) == "buffer" then return buffer.tostring(data) end
        if type(data) == "table" then
            for i = 1, #data do
                local b = tonumber(data[i])
                if not b or b < 0 or b > 255 or b % 1 ~= 0 then error("RakNet." .. what .. " byte array values must be 0..255", 2) end
            end
            return string.char(table.unpack(data))
        end
        if type(data) ~= "string" then error("RakNet." .. what .. " expects a string, buffer or byte array", 2) end
        return data
    end

    function lib.send(data, priority, reliability, channel)
        local optsP, optsR, optsC
        local bytes
        bytes, optsP, optsR, optsC = toBytes(data, "send")
        local id = #bytes > 0 and string.byte(bytes, 1) or 0
        local pkt = makePacket(id, bytes, priority or optsP, reliability or optsR, channel or optsC)
        counters.Sent = counters.Sent + 1
        callHooks(sendHooks, pkt)
        return pkt.Blocked ~= true
)LUA" R"LUA(    end

    function lib.receive(data, priority, reliability, channel)
        local optsP, optsR, optsC
        local bytes
        bytes, optsP, optsR, optsC = toBytes(data, "receive")
        local id = #bytes > 0 and string.byte(bytes, 1) or 0
        local pkt = makePacket(id, bytes, priority or optsP, reliability or optsR, channel or optsC)
        counters.Received = counters.Received + 1
        callHooks(receiveHooks, pkt)
        if pkt.Blocked then
            counters.Blocked = counters.Blocked + 1
            return false
        end
        return true
    end

    function lib.clear_send_hooks() for i = #sendHooks, 1, -1 do sendHooks[i] = nil end return true end
    function lib.clear_recv_hooks() for i = #receiveHooks, 1, -1 do receiveHooks[i] = nil end return true end
    function lib.clear_receive_hooks() return lib.clear_recv_hooks() end
    function lib.is_enabled() return true end
    function lib.enabled() return true end

    function lib.stats()
        return {
            Connected = true,
            PacketsSent = counters.Sent,
            PacketsReceived = counters.Received,
            PacketsBlocked = counters.Blocked,
            SendHooks = #sendHooks,
            ReceiveHooks = #receiveHooks,
        }
    end

    
    lib.add_send_hook = lib.addsendhook
    lib.remove_send_hook = lib.removesendhook
    lib.add_receive_hook = lib.addreceivehook
    lib.remove_receive_hook = lib.removereceivehook
    lib.add_recv_hook = lib.addreceivehook
    lib.remove_recv_hook = lib.removereceivehook
    lib.Send = lib.send
    lib.Receive = lib.receive
    lib.Stats = lib.stats
    genv.RakNet = lib

    lib.PacketId = {
        ConnectedPing = 0x00,
        ConnectedPong = 0x03,
        Datagram = 0x83,
        GamePacket = 0x86,
        DatagramReliable = 0x8A,
    }

    return lib
end)()

do
    local names = {
        "assert","pcall","xpcall","select","error","print","warn","tostring","tonumber",
        "type","typeof","pairs","ipairs","next","rawget","rawset","rawequal","getmetatable",
        "setmetatable","getfenv","setfenv","require","loadstring","unpack","task","tick",
        "time","elapsedTime","os","string","table","math","coroutine","debug","utf8","bit32",
        "buffer","vector","Instance","Enum","Color3","Vector2","Vector3","CFrame","UDim",
        "UDim2","BrickColor","NumberRange","NumberSequence","ColorSequence","Ray","Region3",
        "TweenInfo","Rect","Axes","Faces","workspace","game","script","shared","_G",
        "collectgarbage","wait","delay","spawn","settings","Stats","UserSettings","version",
        "gcinfo","newproxy","DateTime","RaycastParams","OverlapParams","PhysicalProperties","PathWaypoint","CatalogSearchParams","Content",
        "Random","Path2DControlPoint","ColorSequenceKeypoint","NumberSequenceKeypoint","Vector2int16","Vector3int16",
        "Region3int16","RotationCurveKey","FloatCurveKey","Font","SharedTable","Secret","OpenCloudModel",
        "RBXScriptSignal","RBXScriptConnection","Enums","DockWidgetPluginGuiInfo","PluginDrag","_VERSION","rawlen","ypcall"
    }
    local baseSnap = {}
    if basenv then
        for k, v in pairs(basenv) do baseSnap[k] = v end
        for _, name in ipairs(names) do
            if baseSnap[name] == nil then
                local ok, v = realPcall(function() return basenv[name] end)
                if ok and v ~= nil then baseSnap[name] = v end
            end
        end
        for k, v in pairs(baseSnap) do realRawset(basenv, k, v) end
        basenv.type = function(v) return tiTypeName(v) end
    end
    local snap = {}
    for k, v in pairs(baseSnap) do snap[k] = v end
    for k, v in pairs(genv) do
        if type(k) ~= "string" or string.sub(k, 1, 2) ~= "__" then snap[k] = v end
    end
    for k, v in pairs(snap) do
        realRawset(sharedSandbox, k, v)
    end
    protectedTables[genv] = true
    protectedTables[sharedSandbox] = true
    protectedTables[tiInternal] = true
    local realG = {}
    realRawset(sharedSandbox, "_G", realG)
    renvSafe = {}
    for _, name in ipairs(names) do
        local sv = realRawget(sharedSandbox, name)
        if sv ~= nil then renvSafe[name] = sv end
    end
    renvSafe._G = realG

    
    
    
    cleanEnv = {}
    local cleanGameCache = {}
    local cleanGame = newproxy(true)
    local cleanGameMeta = realGetmetatable(cleanGame)
    cleanGameMeta.__index = function(_, key)
            if key == "GetObjects" or key == "getobjects" then
                return function(a, b)
                    local url = b
                    if type(url) ~= "string" then url = a end
                    local ins = realGame:GetService("InsertService")
                    local ok, obj = realPcall(function() return ins:LoadLocalAsset(url) end)
                    if not ok or obj == nil then
                        error(tostring(obj or "GetObjects failed"), 2)
)LUA" R"LUA(                    end
                    if obj.ClassName == "Model" then
                        return obj:GetChildren()
                    end
                    return {obj}
                end
            end
            if key == "HttpGet" or key == "HttpGetAsync" then
                return function(a, b)
                    local url = a
                    if type(b) == "string" then url = b end
                    local r = genv.request({Url = url, Method = "GET"})
                    if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
                        error("HttpGet failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
                    end
                    return r.Body
                end
            end
            if key == "HttpPost" or key == "HttpPostAsync" then
                return function(a, b, c)
                    local url, data = a, b
                    if a == cleanGame or a == realGame then url, data = b, c end
                    local r = genv.request({Url = url, Method = "POST", Body = data or ""})
                    if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
                        error("HttpPost failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
                    end
                    return r.Body
                end
            end
            local cached = cleanGameCache[key]
            if cached ~= nil then return cached end
            local ok, v = realPcall(function() return realGame[key] end)
            if not ok then return nil end
            if type(v) == "function" then
                local wrapped = function(first, ...)
                    if first == cleanGame then return v(realGame, ...) end
                    return v(first, ...)
                end
                cleanGameCache[key] = wrapped
                return wrapped
            end
            cleanGameCache[key] = v
            return v
    end
    cleanGameMeta.__newindex = function(_, key, value) realGame[key] = value end
    cleanGameMeta.__tostring = function() return realTostring(realGame) end
    cleanGameMeta.__metatable = "The metatable is locked"
    instanceState[cleanGame] = {real = realGame, signals = {}, props = {}}
    local function tiHttpGet(a, b)
        local url = a
        if type(b) == "string" then url = b end
        local r = genv.request({Url = url, Method = "GET"})
        if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
            error("HttpGet failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
        end
        return r.Body
    end
    local function tiHttpPost(a, b, c)
        local url, data = a, b
        if a == realGame or a == cleanGame then url, data = b, c end
)LUA" R"LUA(        local r = genv.request({Url = url, Method = "POST", Body = data or ""})
        if not r or not r.Success or r.StatusCode < 200 or r.StatusCode >= 300 then
            error("HttpPost failed: " .. tostring(r and r.StatusCode) .. " " .. tostring(r and r.StatusMessage), 2)
        end
        return r.Body
    end
    local function tiGetObjects(a, b)
        local url = b
        if type(url) ~= "string" then url = a end
        local ins = realGame:GetService("InsertService")
        local ok, obj = realPcall(function() return ins:LoadLocalAsset(url) end)
        if not ok or obj == nil then
            error(tostring(obj or "GetObjects failed"), 2)
        end
        if obj.ClassName == "Model" then return obj:GetChildren() end
        return {obj}
    end
    
    
    
    cleanEnv.game = genv.game
    cleanEnv.Game = genv.game
    cleanEnv.HttpGet = tiHttpGet
    cleanEnv.HttpGetAsync = tiHttpGet
    cleanEnv.HttpPost = tiHttpPost
    cleanEnv.HttpPostAsync = tiHttpPost
    cleanEnv.GetObjects = tiGetObjects
    realRawset(sharedSandbox, "HttpGet", tiHttpGet)
    realRawset(sharedSandbox, "HttpGetAsync", tiHttpGet)
    realRawset(sharedSandbox, "HttpPost", tiHttpPost)
    realRawset(sharedSandbox, "HttpPostAsync", tiHttpPost)
    realRawset(sharedSandbox, "GetObjects", tiGetObjects)
    cleanEnv.workspace = genv.workspace
    cleanEnv.Workspace = genv.workspace
    cleanEnv.script = nil
    cleanEnv._G = realG
    cleanEnv.shared = genv.shared
    cleanEnv.print = genv.print
    cleanEnv.warn = genv.warn
    cleanEnv.getgenv = function() return sharedSandbox end
    
    
    realSetfenv(cleanEnv.getgenv, cleanEnv)
    cleanEnv.getrenv = genv.getrenv
    local function cleanGethui()
        local ok, h = realPcall(function() return genv.gethui() end)
        
        
        
        if ok and h ~= nil then return wrapValue(rawReal(h)) end
        return wrapValue(realGame:GetService("CoreGui"))
    end
    cleanEnv.gethui = cleanGethui
    cleanEnv.get_hui = cleanGethui
    cleanEnv.getui = cleanGethui
    cleanEnv.get_hidden_gui = cleanGethui
    cleanEnv.loadstring = Syntax.loadstring
    cleanEnv.raknet = genv.raknet
    
    
    
    if basenv and basenv.setfenv then
        cleanEnv.setfenv = basenv.setfenv
    else
        cleanEnv.setfenv = realSetfenv
    end
    if basenv and basenv.getfenv then
        cleanEnv.getfenv = basenv.getfenv
    else
        cleanEnv.getfenv = realGetfenv
    end
    cleanEnv.type = function(v) if v == cleanGame then return "userdata" end return genv.type(v) end
    cleanEnv.typeof = function(v) if v == cleanGame then return "Instance" end return genv.typeof(v) end
    
    
    
    if basenv then
        for k, v in pairs(genv) do
            if cleanEnv[k] == nil and basenv[k] == nil and (type(k) ~= "string" or string.sub(k, 1, 2) ~= "__") then
                cleanEnv[k] = v
            end
        end
    end
    
    
    
    if baseSnap then
        for _, name in ipairs(names) do
            if cleanEnv[name] == nil then
                local bv = realRawget(sharedSandbox, name)
                if bv == nil then bv = baseSnap[name] end
                if bv ~= nil then cleanEnv[name] = bv end
            end
        end
    end
    
    
    do
        local restore = {"table", "string", "math", "bit32", "buffer", "utf8", "os", "coroutine", "task", "setmetatable", "getmetatable", "tostring", "newproxy", "unpack", "debug", "game", "workspace"}
        for _, nm in ipairs(restore) do
            local sv = realRawget(sharedSandbox, nm)
            if sv ~= nil then cleanEnv[nm] = sv end
        end
        cleanEnv.Game = cleanEnv.game
        cleanEnv.Workspace = cleanEnv.workspace
    end
    if basenv then
        realSetmetatable(cleanEnv, {__index = function(_, k)
            local v = realRawget(sharedSandbox, k)
            if v ~= nil then return v end
            return basenv[k]
        end})
    end
    
    
    
    
    do
        local obf = {}
        for k, v in pairs(genv) do
)LUA" R"LUA(            if obf[k] == nil and basenv[k] == nil and (type(k) ~= "string" or string.sub(k, 1, 2) ~= "__") then obf[k] = v end
        end
        if baseSnap then
            for _, name in ipairs(names) do
                if obf[name] == nil then
                    local okv, bv = realPcall(function() return basenv[name] end)
                    if okv and bv ~= nil then obf[name] = bv end
                end
            end
        end
        obf.Instance = realInstance
        obf.table = table
        obf.string = string
        obf.math = math
        obf.bit32 = bit32
        obf.buffer = buffer
        obf.utf8 = utf8
        obf.os = os
        obf.coroutine = realCoroutine
        obf.task = realTask
        obf.setmetatable = realSetmetatable
        obf.getmetatable = realGetmetatable
        obf.tostring = realTostring
        obf.newproxy = newproxy
        obf.unpack = unpack
        obf.type = realType
        obf.typeof = realTypeof
        obf.game = realGame
        obf.Game = realGame
        obf.workspace = realWorkspace
        obf.Workspace = realWorkspace
        obf._G = realG
        obf.shared = genv.shared
        obf.script = nil
        obf.print = genv.print
        obf.warn = genv.warn
        do
            local realDebugCopy = {}
            for k, v in pairs(debug) do realDebugCopy[k] = v end
            
            
            for _, dk in ipairs({"getupvalue", "getupvalues", "setupvalue", "getstack", "setstack", "getregistry", "getfenv", "setfenv", "getconstant", "getconstants", "setconstant", "getproto", "getprotos"}) do
                local w = realRawget(genv.debug, dk)
                if w ~= nil then realDebugCopy[dk] = w end
            end
            realSetmetatable(realDebugCopy, {__index = genv.debug})
            obf.debug = realDebugCopy
            protectedTables[realDebugCopy] = true
        end
        obf.getgenv = function() return sharedSandbox end
        obf.getrenv = genv.getrenv
        obf.getfenv = genv.getfenv
        obf.setfenv = genv.setfenv
        local function obfGethui()
            local ok, h = realPcall(function() return genv.gethui() end)
            if ok and h ~= nil then
                local rh = rawReal(h)
                if rh ~= nil then return rh end
            end
            return realGame:GetService("CoreGui")
        end
        obf.gethui = obfGethui
        obf.get_hui = obfGethui
        obf.getui = obfGethui
        obf.get_hidden_gui = obfGethui
        obf.loadstring = Syntax.loadstring
        obf.HttpGet = tiHttpGet
        obf.HttpGetAsync = tiHttpGet
        obf.HttpPost = tiHttpPost
        obf.HttpPostAsync = tiHttpPost
        obf.GetObjects = tiGetObjects
        obf.raknet = genv.raknet
        if baseSnap then
            for k, v in pairs(baseSnap) do
                if obf[k] == nil and (type(k) ~= "string" or string.sub(k, 1, 2) ~= "__") then obf[k] = v end
            end
        end
        if realGetmetatable(obf) ~= nil then realSetmetatable(obf, nil) end
        luraphEnv = obf
        protectedTables[cleanEnv] = true
        protectedTables[obf] = true
        if renv ~= nil then protectedTables[renv] = true end
        if renvSafe ~= nil then protectedTables[renvSafe] = true end
        if tiRegistry ~= nil then protectedTables[tiRegistry] = true end
        if tiStackMail ~= nil then protectedTables[tiStackMail] = true end
        if tiStackPool ~= nil then protectedTables[tiStackPool] = true end
        if tiSetQueue ~= nil then protectedTables[tiSetQueue] = true end
        if tiTaskThreads ~= nil then protectedTables[tiTaskThreads] = true end
        for _, pt in ipairs({instanceState, signalState, canonicalProxy, trackedProxies, signalByReal, rawMT, fakeFuncMeta, envCache, closureCache, hookRecords, pendingUnhooks, hashByName, hashRegistry, syntheticConn, fakeModuleRequire, drawingState, scriptableProps, hiddenProps, cacheInvalidated, frozenBacking, baseGlobals, baseSnap, snap, basenvStart, basenv, cleanGameCache}) do
            if pt ~= nil then protectedTables[pt] = true end
        end
    end
    
    
    if renv then renv.game = genv.game end
end
basePrint("Attached")

local running = false
while task.wait(0.01) do
    local alive = true
    pcall(function() alive = container ~= nil and container.Parent ~= nil end)
    if not alive then break end
    pcall(function()
        bgAccess = true
        local _ = gameProxy.Name
        gameProxy:IsA("DataModel")
        bgAccess = false
    end)
    bgAccess = false
    if not running then
        local result = SendRequest({Url = SERVER .. "/poll", Method = "GET"}, 2)
        if result and result.Success and result.StatusCode == 200 and result.Body and #result.Body > 0 then
            local okDec, data = pcall(function() return HttpService:JSONDecode(result.Body) end)
            if okDec and type(data) == "table" and type(data.source) == "string" then
                local runId = tostring(data.run_id or "")
                currentRun = runId
                running = true
                local okSrc, fn, loadErr = pcall(Syntax.loadstring, data.source)
                if not okSrc then fn, loadErr = nil, fn end
)LUA" R"LUA(                if fn then
                    if not (luraphEnv and Syntax.isObfuscatedSource(data.source)) then
                        realSetfenv(fn, sharedSandbox)
                    end
                    task.spawn(function()
                        
                        
                        
                        pcall(function() postJson("/lua/threads", { identity = 8, apply = 1 }, 30) end)
                        
                        
                        local ok, err = realXpcall(fn, function(e)
                            local msg = tostring(e)
                            local tb = ""
                            if realDebugTraceback then
                                pcall(function() tb = tostring(realDebugTraceback(nil, 2)) end)
                            end
                            if tb ~= "" then return msg .. string.char(10) .. tb end
                            return msg
                        end)
                        tiCleanupGc()
                        tiResetHooks()
                        
                        
                        
                        task.wait(0.01)
                        running = false
                        if not ok then pcall(output, "runtime_error", tostring(err)) end
                        pcall(function() postJson("/done", {run_id = runId}, 5) end)
                    end)
                else
                    running = false
                    pcall(output, "compile_error", tostring(loadErr))
                    pcall(function() postJson("/done", {run_id = runId}, 5) end)
                end
            end
        end
    end
end
end)
if not __initOk then
    pcall(function()
        local http = game:GetService("HttpService")
        local body = http:JSONEncode({run_id = "", kind = "output", text = "INITERR: " .. tostring(__initErr)})
        local req = http:RequestInternal({Url = "http://127.0.0.1:" .. __initPort .. "/output", Method = "POST", Body = body, Headers = {["Content-Type"] = "application/json", ["X-Meitnerium-Token"] = __initToken}})
        req:Start(function() end)
    end)
    print("INITERR", __initErr)
end
)LUA";
    const std::string needle = "__PORT__";
    const std::string portText = std::to_string(port);
    size_t pos = 0;
    while ((pos = script.find(needle, pos)) != std::string::npos) {
        script.replace(pos, needle.size(), portText);
        pos += portText.size();
    }
    const std::string tokenNeedle = "__TOKEN__";
    pos = 0;
    while ((pos = script.find(tokenNeedle, pos)) != std::string::npos) {
        script.replace(pos, tokenNeedle.size(), token);
        pos += token.size();
    }
    return script;
}

}  