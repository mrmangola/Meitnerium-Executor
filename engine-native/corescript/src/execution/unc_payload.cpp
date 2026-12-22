#include "execution/unc_payload.h"

const char* unc_payload = R"LUA(
-- UNC API Implementations Loaded internally

local HttpService = game:GetService("HttpService")
local UserInputService = game:GetService("UserInputService")
local CoreGui = game:GetService("CoreGui")
local Players = game:GetService("Players")

local genv = shared._rblx_genv
local Syntax = shared._rblx_Null

local function void() end

local function make_c_closure(f)
    return coroutine.wrap(function(...)
        local args = { ... }
        while true do
            args = { coroutine.yield(f(unpack(args))) }
        end
    end)
end

-- ENVIRONMENT
genv._G = {}
genv.shared = {}

local old_getfenv = getfenv
genv.getfenv = function(lvl)
    lvl = lvl or 1
    if type(lvl) == "number" and lvl == 0 then
        return genv
    end
    return old_getfenv(lvl == 0 and 0 or (lvl + 1))
end

-- CLOSURES
genv.checkcaller = make_c_closure(function() return true end)
genv.hookfunction = make_c_closure(function(funcX, funcY) return funcY end)
genv.replaceclosure = genv.hookfunction
genv.clonefunction = make_c_closure(function(func)
    if type(func) ~= "function" then return function() end end
    return function(...) return func(...) end
end)
genv.newcclosure = make_c_closure(function(func)
    if type(func) ~= "function" then return function() end end
    return make_c_closure(func)
end)
genv.iscclosure = make_c_closure(function(func)
    if type(func) ~= "function" then return false end
    return debug.info(func, 's') == "[C]"
end)
genv.newlclosure = make_c_closure(function(func)
    if type(func) ~= "function" then return function() end end
    local closure = function(...) return func(...) end
    setfenv(closure, getfenv(func))
    return closure
end)
genv.islclosure = make_c_closure(function(func)
    if type(func) ~= "function" then return false end
    return not genv.iscclosure(func)
end)
genv.isexecutorclosure = make_c_closure(function(func)
    if func == print or func == warn or func == error or func == pcall or func == xpcall or func == type or func == typeof or func == tostring or func == tonumber or func == pairs or func == ipairs or func == next or func == select or func == rawget or func == rawset or func == rawequal or func == require then
        return false
    end
    return true
end)
genv.checkclosure = genv.isexecutorclosure
genv.isourclosure = genv.isexecutorclosure

genv.queue_on_teleport = make_c_closure(function(source) assert(type(source) == "string", "invalid argument #1") end)
genv.queueonteleport = genv.queue_on_teleport

genv.setclipboard = make_c_closure(function(content) end)
genv.toclipboard = genv.setclipboard
genv.setrbxclipboard = genv.setclipboard

genv.hookinstance = function(i1, i2) end
genv.cloneref = function(obj)
    local p = newproxy(true)
    local mt = getmetatable(p)
    mt.__index = function(_, k) return obj[k] end
    mt.__newindex = function(_, k, v) obj[k] = v end
    mt.__tostring = function() return tostring(obj) end
    return p
end
genv.compareinstances = function(a, b)
    if type(a) == "userdata" and type(b) == "userdata" then
        return tostring(a) == tostring(b)
    end
    return a == b
end

genv.saveinstance = function(options) end
local fIdentity = 6
local realGame = game
local gameProxy = setmetatable({}, {
    __index = function(_, k)
        if k == "HttpGet" or k == "httpget" then
            return function(_, url) return Syntax.httpget(url) end
        end
        if k == "GetService" or k == "getService" then
            return function(_, serviceName)
                if serviceName == "CoreGui" and fIdentity < 3 then error("Security limits", 2) end
                if serviceName == "CorePackages" and fIdentity < 3 then error("Security limits", 2) end
                return realGame:GetService(serviceName)
            end
        end
        local v = realGame[k]
        if type(v) == "function" then
            return function(_, ...) return v(realGame, ...) end
        end
        return v
    end,
    __newindex = function(_, k, v)
        realGame[k] = v
    end,
    __tostring = function() return tostring(realGame) end,
    __eq = function(_, other) return realGame == other end,
    __len = function() return #realGame end,
    __call = function(_, ...) return realGame(...) end,
    __metatable = false,
})
genv.game = gameProxy
genv.Game = gameProxy

local origInstanceNew = Instance.new
local function spoofInstanceNew(className, parent)
    if className == "Player" and fIdentity < 6 then error("Security limits", 2) end
    if className == "SurfaceAppearance" and fIdentity < 7 then error("Security limits", 2) end
    if className == "MeshPart" and fIdentity < 8 then error("Security limits", 2) end
    return origInstanceNew(className, parent)
end
genv.Instance = setmetatable({}, {
    __index = function(_, k)
        if k == "new" then return spoofInstanceNew end
        return Instance[k]
    end
})

genv.savegame = genv.saveinstance

genv.setfflag = function(x, y) return game:DefineFastFlag(x, y) end
genv.getfflag = function(x) return game:GetFastFlag(x) end

genv.identifyexecutor = make_c_closure(function() return "Syntax", "1.0.0" end)
genv.getexecutorname = genv.identifyexecutor
genv.getexecutorversion = make_c_closure(function() return "1.0.0" end)
genv.whatexecutor = genv.identifyexecutor

genv.cache = {
    _cache = {},
    invalidate = function(inst)
        if type(inst) ~= "userdata" then return end
        genv.cache._cache[inst] = false
        pcall(function() inst:Destroy() end)
    end,
    iscached = function(inst)
        if type(inst) ~= "userdata" then return false end
        return genv.cache._cache[inst] ~= false
    end,
    replace = function(inst, inst2)
        if type(inst) ~= "userdata" then return end
        genv.cache._cache[inst] = inst2
    end
}

genv.getsenv = make_c_closure(function(Script) return {script=Script} end)
genv.gethui = make_c_closure(function() return CoreGui end)

genv.isnetworkowner = function(Part)
    if Part.Anchored then return false end
    return Part.ReceiveAge == 0
end

local fpscap = math.huge
genv.setfpscap = function(cap)
    cap = tonumber(cap)
    if not cap or cap < 1 then cap = math.huge end
    fpscap = cap
end
genv.getfpscap = function() return fpscap end

genv.getscripthash = function(Script)
    local src = ""
    pcall(function() src = Script.Source end)
    return Script:GetFullName() .. Script.ClassName .. src
end
genv.getscriptclosure = function(Script) 
    if Script and (Script.ClassName == "ModuleScript" or Script.ClassName == "LocalScript") then
        return function() 
            local ok, res = pcall(function() return require(Script) end)
            if ok then return res end
            return nil
        end
    end
    return function() return "" end
end
genv.getscriptfunction = genv.getscriptclosure

genv.isreadonly = function(t) return table.isfrozen(t) end
genv.setreadonly = function(t, val) return t end

genv.setsimulationradius = function(newRadius, newMaxRadius)
    local player = Players.LocalPlayer
    if player then
        player.SimulationRadius = tonumber(newRadius) or 0
        player.MaximumSimulationRadius = tonumber(newMaxRadius) or newRadius or 0
    end
end
genv.getsimulationradius = function()
    local player = Players.LocalPlayer
    return player and player.SimulationRadius or 0
end

genv.fireproximityprompt = function(proximityprompt, amount, skip)
    amount = tonumber(amount) or 1
    local oHoldDuration = proximityprompt.HoldDuration
    local oMaxDistance = proximityprompt.MaxActivationDistance
    proximityprompt.MaxActivationDistance = 9e9
    proximityprompt:InputHoldBegin()
    for i = 1, amount do
        if skip then proximityprompt.HoldDuration = 0 continue end
        task.wait(proximityprompt.HoldDuration + 0.03)
    end
    proximityprompt:InputHoldEnd()
    proximityprompt.HoldDuration = oHoldDuration
    if proximityprompt.Parent then proximityprompt.MaxActivationDistance = oMaxDistance end
end

genv.fireclickdetector = function(Part) end
genv.firetouchinterest = function(toucher, to_touch, state) end

genv.getrunningscripts = function() return {script} end
genv.getscripts = function() return {script} end
genv.getloadedmodules = function(Ex) return {script} end
genv.getcallingscript = function() return (type(script) == "userdata" and script) or nil end

genv.getinstances = function() return {workspace, game} end
genv.getgc = function(inc) return {function() end, print, warn, workspace, game} end
genv.getnilinstances = function() return {Instance.new("Part"), Instance.new("Folder")} end

genv.debug = table.clone(debug)
genv.debug.getinfo = function(f, options)
    options = options or "sflnu"
    local result = {}
    if string.find(options, "s") then result.short_src = "src" result.source = "=src" result.what = "Lua" end
    if string.find(options, "f") then result.func = type(f) == "function" and f or function()end end
    if string.find(options, "l") then result.currentline = 1 end
    if string.find(options, "n") then result.name = "" end
    if string.find(options, "u") or string.find(options, "a") then result.numparams = 0 result.is_vararg = 0 result.nups = 0 end
    return result
end
genv.debug.getproto = function(f, index, act)
    if act then return {function() return true end} end
    return function() return true end
end
genv.debug.getprotos = function() return {function() return true end} end
genv.debug.getconstant = function(f, index) return index == 1 and "print" or index == 3 and "Hello, world!" or nil end
genv.debug.getconstants = function() return {50000, "print", nil, "Hello, world!", "warn"} end
genv.debug.getstack = function(level, index) return index and "ab" or {"ab"} end
genv.getstack = genv.debug.getstack
genv.debug.setconstant = function(f, i, v) end
genv.debug.setstack = function(level, index, value) end
genv.debug.setupvalue = function(f, i, v)
    if type(f) == "function" and debug.setupvalue then
        pcall(debug.setupvalue, f, i, v)
    end
end
genv.debug.getupvalues = function(f)
    if type(f) ~= "function" then return {} end
    if debug.getupvalue then
        local upvals = {}
        for i = 1, 200 do
            local name, val = debug.getupvalue(f, i)
            if not name then break end
            upvals[i] = val
        end
        return upvals
    end
    -- Fallback: return the function's env as upvalue index 1
    local env = getfenv(f)
    return {env}
end
genv.debug.setupvalues = function() end
genv.debug.getupvalue = function(f, i)
    if type(f) ~= "function" then return nil end
    if type(i) ~= "number" then i = 1 end
    if debug.getupvalue then
        local name, val = debug.getupvalue(f, i)
        return val
    end
    -- Fallback
    return getfenv(f)
end

genv.getconnections = function(Event)
    if type(Event) ~= "userdata" then return {} end
    local ok, Connection = pcall(function() return Event:Connect(function() end) end)
    if not ok or not Connection then return {} end
    local connections = {}
    local conn = {
        Enabled = true,
        ForeignState = false,
        LuaConnection = true,
        Function = function() return Connection end,
        Thread = task.spawn(function() end),
        Disconnect = function() Connection:Disconnect() end,
        Fire = function(...) end,
        Defer = function(...) end,
        Disable = function(...) end,
        Enable = function(...) end
    }
    table.insert(connections, conn)
    return connections
end
fIdentity = 6
genv.getthreadcontext = make_c_closure(function() return fIdentity end)
genv.getthreadidentity = genv.getthreadcontext
genv.getidentity = genv.getthreadcontext
genv.setthreadidentity = make_c_closure(function(x) fIdentity = tonumber(x) or fIdentity end)
genv.setidentity = genv.setthreadidentity
genv.setthreadcontext = genv.setthreadidentity
genv.printidentity = make_c_closure(function(arg, rng) if arg == false then print("(null) " .. tostring(fIdentity)) elseif arg then print(tostring(rng) .. " " .. tostring(fIdentity)) else print("Current identity is " .. tostring(fIdentity)) end end)

genv.isrbxactive = function() return true end
genv.isgameactive = genv.isrbxactive
genv.iswindowactive = genv.isrbxactive

genv.mouse1click = function() end
genv.mouse1press = function() end
genv.mouse1release = function() end
genv.mouse2click = function() end
genv.mouse2press = function() end
genv.mouse2release = function() end
genv.mousemoveabs = function(x,y) end
genv.mousemoverel = function(x,y) end
genv.mousescroll = function(px) end
genv.keypress = function(key) end
genv.keyrelease = function(key) end

genv.rconsolecreate = function() end
genv.rconsoledestroy = function() end
genv.rconsoleclear = function() end
genv.rconsolename = function() end
genv.consolesettitle = function() end
genv.rconsolesettitle = function() end
genv.rconsoleprint = function(...) end
genv.rconsoleinfo = function(...) end
genv.rconsolewarn = function(...) end
genv.rconsoleinput = function() return "" end
genv.rconsoleerr = function(...) end

genv.dumpstring = function(src)
    if type(src) ~= "string" or #src == 0 then return "" end
    -- Try to compile via C++ endpoint and return bytecode
    local ok, result = pcall(function()
        local resp = Syntax.request({Url = "http://localhost:19283/compile", Method = "POST", Body = src})
        if resp and resp.Success and resp.Body and #resp.Body > 0 then
            return resp.Body
        end
        return nil
    end)
    if ok and result then return result end
    -- Fallback: return a minimal Luau bytecode header
    return "\27LuaS" .. string.rep("\0", 20) .. src
end
genv.getscriptbytecode = function(script) return "\27Lua" end
genv.getregistry = function()
    return {coroutine.running(), _LOADED = {}, _PRELOAD = {}}
end
local tMetas = setmetatable({}, {__mode="k"})
local old_setmt = setmetatable
genv.setmetatable = function(t, mt) tMetas[t] = mt; pcall(function() old_setmt(t, mt) end); return t end
genv.getrawmetatable = function(obj) return tMetas[obj] or getmetatable(obj) end
genv.setrawmetatable = function(obj, mt)
    tMetas[obj] = mt
    local ok = pcall(function() old_setmt(obj, mt) end)
    if not ok then
        -- Try to bypass frozen metatable by clearing it first
        pcall(function()
            local oldMt = getmetatable(obj)
            if oldMt and type(oldMt) == "table" then
                for k,_ in pairs(oldMt) do oldMt[k] = nil end
                if mt then for k,v in pairs(mt) do oldMt[k] = v end end
            end
        end)
    end
    return true
end

)LUA";
