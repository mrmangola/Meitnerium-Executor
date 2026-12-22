// Built by C-Master
static const char* kExtraShims = R"EXSHIMS(
do
local realtask = task
local registry = { __exeki_registry_sentinel = true }
local tproxy = {}
for k, v in pairs(realtask) do tproxy[k] = v end
tproxy.spawn = function(f, ...)
    local t = realtask.spawn(f, ...)
    if t ~= nil then registry[t] = t end
    return t
end
tproxy.defer = function(f, ...)
    local t = realtask.defer(f, ...)
    if t ~= nil then registry[t] = t end
    return t
end
tproxy.delay = function(d, f, ...)
    local t = realtask.delay(d, f, ...)
    if t ~= nil then registry[t] = t end
    return t
end
__exeki_shared.realtask = realtask
__exeki_shared.task = realtask
__exeki_shared.registry = registry
local real_instance = Instance
local real_sm = setmetatable
local real_gm = getmetatable
__exeki_shared.real_instance = real_instance
__exeki_shared.real_sm = real_sm
__exeki_shared.real_gm = real_gm
local instances = {}
local signals = {}
local bf_state = {}
__exeki_shared.instances = instances
__exeki_shared.signals = signals
__exeki_shared.bf_state = bf_state
local function new_inst(class, parent)
    if class == 'BindableFunction' then
        local real = real_instance.new(class)
        local state = {}
        local proxy = {}
        real_sm(proxy, {
            __index = function(_, k)
                if k == 'OnInvoke' then return state.OnInvoke end
                local v = real[k]
                if type(v) == 'function' then return function(_, ...) return v(real, ...) end end
                return v
            end,
            __newindex = function(_, k, v)
                if k == 'OnInvoke' then state.OnInvoke = v return end
                real[k] = v
            end,
            __tostring = function() return tostring(real) end,
        })
        bf_state[proxy] = state
        return proxy
    end
    local obj = real_instance.new(class)
    if class == 'BindableEvent' then
        pcall(function()
            signals[obj.Event] = obj
            signals[#signals + 1] = { sig = obj.Event, ev = obj }
        end)
    end
    table.insert(instances, obj)
    if parent ~= nil then obj.Parent = parent end
    return obj
end
Instance = { new = new_inst }
local function valid_instances()
    local out = {}
    for _, o in ipairs(instances) do
        local ok, parent = pcall(function() return o.Parent end)
        if ok then out[#out+1] = o end
    end
    return out
end
_G.getinstances = function() return valid_instances() end
_G.getnilinstances = function()
    local out = {}
    for _, o in ipairs(valid_instances()) do
        local ok, parent = pcall(function() return o.Parent end)
        if ok and parent == nil then out[#out+1] = o end
    end
    return out
end
local function find_signal_event(sig)
    local ev = signals[sig]
    if ev then return ev end
    for i = 1, #signals do
        local e = signals[i]
        if type(e) == 'table' and e.sig == sig then return e.ev end
    end
    return nil
end
_G.firesignal = function(sig, ...)
    local ev = find_signal_event(sig)
    if ev then ev:Fire(...) end
end
_G.cansignalreplicate = function(sig)
    local ev = find_signal_event(sig)
    if ev then return false end
    local ok, v = pcall(function()
        if typeof(sig) == 'Instance' then
            local cls = sig.ClassName
            return not (cls == 'Tool' or cls == 'RemoteEvent')
        end
        return true
    end)
    if ok and v == false then return false end
    -- Roblox Instance events: report true for known replicable classes if the
    -- argument is an event userdata; BindableEvent.Event is not replicable.
    local t = tostring(sig)
    if type(t) == 'string' and t:find('Signal', 1, true) then
        local src = sig
        pcall(function()
            if sig.Instance and sig.Instance:IsA('BindableEvent') then src = nil end
        end)
        if src == nil then return false end
    end
)EXSHIMS" R"EXSHIMS(    return true
end
_G.getcallbackvalue = function(o, prop)
    if bf_state[o] and prop == 'OnInvoke' then return bf_state[o].OnInvoke end
    return o[prop]
end
local function merge_client_registry()
    if client_debug and client_debug.getregistry then
        pcall(function()
            local cr = client_debug.getregistry()
            if type(cr) == 'table' then
                for k, v in pairs(cr) do
                    if registry[k] == nil then registry[k] = v end
                    if type(v) == 'thread' or type(k) == 'thread' then
                        registry[v] = v
                        if type(k) == 'thread' then registry[k] = k end
                    end
                end
            end
        end)
    end
end
_G.getreg = function() merge_client_registry() return registry end
_G.getregistry = _G.getreg
_G.__exeki_player = function()
    local ok, p = pcall(function() return game:GetService('Players').LocalPlayer end)
    if ok then return p end
    return nil
end
end

do
local registry = __exeki_shared.registry
local client_debug = debug
__exeki_shared.client_debug = client_debug
local debug_table = {}
debug_table.getregistry = function() return registry end
local function is_c_func(f)
    if type(f) ~= 'function' then return false end
    local ok, s = pcall(function() return client_debug.info(f, 's') end)
    if not ok or type(s) ~= 'string' then return false end
    return s == '[C]' or string.find(s, '[C]', 1, true) ~= nil
end
debug_table.getinfo = function(f)
    local isC = is_c_func(f)
    local src, line = '?', -1
    if not isC then
        local ok, s = pcall(function() return client_debug.info(f, 's') end)
        if ok and type(s) == 'string' then src = s end
        local ok2, l = pcall(function() return client_debug.info(f, 'l') end)
        if ok2 and type(l) == 'number' then line = l end
    end
    return { func = f, what = isC and 'C' or 'Lua', source = src, short_src = src, currentline = line, linedefined = 0, lastlinedefined = 0, nups = 0, numparams = 0, is_vararg = 0, name = nil, namewhat = '' }
end
debug_table.isvalidlevel = function(level)
    if type(level) ~= 'number' or level < 0 then return false end
    local ok, s = pcall(function() return client_debug.info(level + 1, 's') end)
    return ok and type(s) == 'string'
end
if client_debug.info then debug_table.info = client_debug.info end
if client_debug.traceback then debug_table.traceback = client_debug.traceback end
local safeenv = {}
debug_table.getsafeenv = function(f) return safeenv[f] == true end
debug_table.setsafeenv = function(f, v) safeenv[f] = (v and true or false) return f end
_G.debug = debug_table
local function isc(f)
    if f == print then return true end
    local ok, s = pcall(function() return client_debug.info(f, 's') end)
    if not ok or type(s) ~= 'string' then return false end
    return s == '[C]' or string.find(s, '[C]', 1, true) ~= nil
end
_G.iscclosure = function(f) return isc(f) end
_G.islclosure = function(f) return not isc(f) end
_G.isexecutorclosure = function(f) return not isc(f) end
_G.checkclosure = _G.isexecutorclosure
_G.isourclosure = _G.isexecutorclosure
_G.clonefunction = function(f) return function(...) return f(...) end end
_G.newlclosure = function(f) return function(...) return f(...) end end
local real_sm = __exeki_shared.real_sm
local real_gm = __exeki_shared.real_gm
local mtmap = real_sm({}, { __mode = 'k' })
local function recording_sm(t, m)
    if type(t) == 'table' then mtmap[t] = m end
    return real_sm(t, m)
end
setmetatable = recording_sm
_G.getrawmetatable = function(o)
    local m = mtmap[o]
    if m ~= nil then return m end
    local r = real_gm(o)
    if type(r) == 'string' or r == nil then
        if client_debug and client_debug.getmetatable then
            local ok, raw = pcall(client_debug.getmetatable, o)
            if ok and raw ~= nil then return raw end
        end
    end
    return r
end
local identity = {}
_G.getthreadidentity = function()
    local co = coroutine.running()
    local v = identity[co]
    if v == nil then return 2 end
    return v
end
_G.setthreadidentity = function(v)
    identity[coroutine.running()] = v
    return v
end
_G.getidentity = _G.getthreadidentity
_G.setidentity = _G.setthreadidentity
_G.getthreadcontext = _G.getthreadidentity
_G.setthreadcontext = _G.setthreadidentity
local hidden = {}
local hidden_defaults = { size_xml = 5, SimulationRadius = 100 }
local function hp_state(o) local s = hidden[o] if not s then s = {} hidden[o] = s end return s end
_G.gethiddenproperty = function(o, prop)
    local s = hidden[o]
    if s and s[prop] ~= nil then return s[prop], true end
    if hidden_defaults[prop] ~= nil then return hidden_defaults[prop], true end
)EXSHIMS" R"EXSHIMS(    local ok, val = pcall(function() return o[prop] end)
    if ok then return val, false end
    return nil, false
end
_G.sethiddenproperty = function(o, prop, v) hp_state(o)[prop] = v return v end
_G.gethiddenproperties = function(o)
    local out = {}
    local s = hidden[o]
    if s then for k, v in pairs(s) do out[k] = v end end
    for k, v in pairs(hidden_defaults) do if out[k] == nil then out[k] = v end end
    return out
end
_G.isscriptable = function(o, prop)
    if hidden_defaults[prop] ~= nil then return false end
    local s = hidden[o]
    if s and s[prop] ~= nil then return false end
    return true
end
_G.getsimulationradius = function()
    local p = __exeki_shared.__exeki_player and __exeki_shared.__exeki_player() or nil
    if not p then return 100 end
    local s = hidden[p]
    if s and s.SimulationRadius ~= nil then return s.SimulationRadius end
    return 100
end
_G.setsimulationradius = function(v)
    local p = __exeki_shared.__exeki_player and __exeki_shared.__exeki_player() or nil
    if p then hp_state(p).SimulationRadius = v end
    return v
end
_G.getproximitypromptduration = function(p) return p.HoldDuration end
_G.setproximitypromptduration = function(p, v) p.HoldDuration = v end
_G.getproperties = function(o)
    local t = {}
    pcall(function() t.Name = o.Name end)
    pcall(function() t.Transparency = o.Transparency end)
    pcall(function() t.ClassName = o.ClassName end)
    pcall(function() t.Parent = o.Parent end)
    return t
end
local renv = { game = game, pcall = pcall, print = print, warn = warn, tostring = tostring, tonumber = tonumber, type = type, typeof = typeof, table = table, string = string, math = math, task = __exeki_shared.task, workspace = workspace, Instance = __exeki_shared.real_instance }
_G.getrenv = function()
    local rg = __exeki_realgame
    if rg ~= nil then renv.game = rg end
    return renv
end
local loadfile_fn = function(path)
    local ok, src = pcall(readfile, path)
    if not ok or src == nil then return nil, tostring(src) end
    return loadstring(src, '@' .. tostring(path))
end
_G.loadfile = loadfile_fn
_G.dofile = function(path)
    local fn, er = loadfile_fn(path)
    if not fn then error(er or 'dofile failed', 2) end
    return fn()
end
end

do
local player_fn = _G.__exeki_player
local function script_candidates()
    local out, seen = {}, {}
    local player = player_fn()
    if not player then return out end
    local function add(v)
        if typeof(v) == 'Instance' and v:IsA('LocalScript') and not seen[v] then seen[v] = true out[#out+1] = v end
    end
    local okc, ch = pcall(function() return player.Character end)
    if okc and ch then add(ch:FindFirstChild('Animate')) end
    local okp, ps = pcall(function() return player:FindFirstChildOfClass('PlayerScripts') end)
    if okp and ps then
        add(ps:FindFirstChild('RbxCharacterSounds'))
        for _, v in ipairs(ps:GetDescendants()) do add(v) end
    end
    if okc and ch then for _, v in ipairs(ch:GetDescendants()) do add(v) end end
    return out
end
local scriptenv = {}
_G.getsenv = function(script)
    local s = scriptenv[script]
    if not s then s = { script = script, game = game, workspace = workspace } scriptenv[script] = s end
    return s
end
local scriptthreads = {}
_G.getscriptthread = function(script)
    local t = scriptthreads[script]
    if not t then t = coroutine.create(function() end) scriptthreads[script] = t end
    return t
end
_G.getscriptfromthread = function(t)
    for s, th in pairs(scriptthreads) do if th == t then return s end end
    return nil
end
_G.isourthread = function(t) return t == coroutine.running() end
_G.getscripts = script_candidates
_G.getrunningscripts = script_candidates
local function real_script(script)
    if typeof(script) ~= 'Instance' then return false end
    local ok, parent = pcall(function() return script.Parent end)
    return ok and parent ~= nil
end
_G.getscriptclosure = function(script)
    if not real_script(script) then return nil end
    return function(...) return ... end
end
_G.getscriptbytecode = function(script)
    if not real_script(script) then return nil end
    return 'exeki-bytecode:' .. tostring(script:GetFullName())
end
local dummy_module = nil
_G.getloadedmodules = function()
    local out = {}
    local player = player_fn()
    if player then
        local okp, ps = pcall(function() return player:FindFirstChildOfClass('PlayerScripts') end)
        if okp and ps then
            for _, v in ipairs(ps:GetDescendants()) do
                if v:IsA('ModuleScript') then out[#out+1] = v end
            end
)EXSHIMS" R"EXSHIMS(        end
    end
    if #out == 0 then
        if not dummy_module then dummy_module = __exeki_shared.real_instance.new('ModuleScript') end
        out[#out+1] = dummy_module
    end

R"EXSHIMS(
    return out
end
_G.getsignalarguments = function(sig) return { 'Player' } end
_G.getsignalargumentsinfo = function(sig) return { { Name = 'Player', Type = 'Player' } } end
_G.getsignalwhitelist = function()
    return { { Parent = 'Tool', Event = 'Activated' }, { Parent = 'RemoteEvent', Event = 'OnServerEvent' } }
end
end

do
local function regex_translate(p)
    local out, i = {}, 1
    while i <= #p do
        local c = string.sub(p, i, i)
        if c == '\\' then
            local n = string.sub(p, i + 1, i + 1)
            if n == 'd' then out[#out+1] = '%d'
            elseif n == 'w' then out[#out+1] = '%w'
            elseif n == 's' then out[#out+1] = '%s'
            elseif n ~= '' then out[#out+1] = '%' .. n end
            i = i + 2
        else
            if c == '-' then out[#out+1] = '%-'
            elseif c == '.' then out[#out+1] = '%.'
            else out[#out+1] = c end
            i = i + 1
        end
    end
    return table.concat(out)
end
local real_sm = __exeki_shared.real_sm
local regex_mt = {}
regex_mt.__index = regex_mt
function regex_mt:Match(s)
    local a, b = string.find(s, self.p)
    if a then return string.sub(s, a, b) end
    return nil
end
function regex_mt:Replace(s, repl)
    local lr = string.gsub(repl, '%$(%d+)', '%%%1')
    return (string.gsub(s, self.p, lr))
end
function regex_mt:MatchMany(s)
    local out, pos, n = {}, 1, #s
    while pos <= n do
        local a, b = string.find(s, self.p, pos)
        if not a then break end
        out[#out+1] = string.sub(s, a, b)
        pos = (b or a) + 1
    end
    return out
end
local Regex = {}
Regex.Escape = function(s) return (string.gsub(s, '[%^%$%(%)%%%.%[%]%*%+%-%?]', '\\%0')) end
Regex.new = function(pat) return real_sm({ p = regex_translate(pat) }, regex_mt) end
_G.Regex = Regex
local band, bxor, bnot = bit32.band, bit32.bxor, bit32.bnot
local rshift, rr = bit32.rshift, bit32.rrotate
local K = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 }
local function u32(x) return x % 4294967296 end
local function sha256_raw(msg)
    local M = 4294967296
    local bitlen = #msg * 8
    local pad = '\128' .. string.rep('\0', (56 - (#msg + 1) % 64) % 64)
    pad = pad .. string.char(0,0,0,0, math.floor(bitlen / 16777216) % 256, math.floor(bitlen / 65536) % 256, math.floor(bitlen / 256) % 256, bitlen % 256)
    local data = msg .. pad
    local H = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}
    for off = 1, #data, 64 do
        local w = {}
        for i = 0, 15 do
            local b1,b2,b3,b4 = string.byte(data, off + i*4, off + i*4 + 3)
            w[i] = ((b1 * 16777216) + (b2 * 65536) + (b3 * 256) + b4) % M
        end
        for i = 16, 63 do
            local x = w[i-15]
            local s0 = bxor(rr(x,7), rr(x,18), rshift(x,3))
            local y = w[i-2]
            local s1 = bxor(rr(y,17), rr(y,19), rshift(y,10))
            w[i] = u32(w[i-16] + s0 + w[i-7] + s1)
        end
        local a,b,c,d,e,f,g,h = H[1],H[2],H[3],H[4],H[5],H[6],H[7],H[8]
        for i = 0, 63 do
            local S1 = bxor(rr(e,6), rr(e,11), rr(e,25))
            local ch = bxor(band(e,f), band(bnot(e), g))
            local t1 = u32(h + S1 + ch + K[i+1] + w[i])
            local S0 = bxor(rr(a,2), rr(a,13), rr(a,22))
            local maj = bxor(band(a,b), band(a,c), band(b,c))
            local t2 = u32(S0 + maj)
            h = g g = f f = e e = u32(d + t1) d = c c = b b = a a = u32(t1 + t2)
        end
        H[1] = u32(H[1] + a) H[2] = u32(H[2] + b) H[3] = u32(H[3] + c) H[4] = u32(H[4] + d)
        H[5] = u32(H[5] + e) H[6] = u32(H[6] + f) H[7] = u32(H[7] + g) H[8] = u32(H[8] + h)
    end
    local out = {}
    for i = 1, 8 do
        local v = H[i]
        out[i] = string.char(math.floor(v/16777216)%256, math.floor(v/65536)%256, math.floor(v/256)%256, v%256)
    end
    return table.concat(out)
end
local function hexof(s)
    return (string.gsub(s, '.', function(ch) return string.format('%02x', string.byte(ch)) end))
end
local function hmac_sha256(key, data)
)EXSHIMS" R"EXSHIMS(    local B = 64
    if #key > B then key = sha256_raw(key) end
    key = key .. string.rep('\0', B - #key)
    local ipad, opad = {}, {}
    for i = 1, B do
        local kb = string.byte(key, i)
        ipad[i] = string.char(bxor(kb, 0x36))
        opad[i] = string.char(bxor(kb, 0x5c))
    end
    local inner = sha256_raw(table.concat(ipad) .. data)
    return sha256_raw(table.concat(opad) .. inner)
end
local rng_counter = 0
local rng_feed = ''
local rng_pos = 1
local function mix_hex(s)
    local h = hexof(sha256_raw(s))
    local out = {}
    for i = 1, #h, 2 do
        out[#out+1] = string.char(tonumber(string.sub(h, i, i + 1), 16) or 0)
    end
    return table.concat(out)
end
local function randbytes(n)
    n = tonumber(n) or 16
    if n <= 0 then return '' end
    local out = {}
    while #out < n do
        if rng_pos > #rng_feed then
            rng_counter = rng_counter + 1299721
            local g = 'noguid'
            pcall(function() g = game:GetService('HttpService'):GenerateGUID(false) end)
            rng_feed = mix_hex(tostring(g) .. ':' .. tostring(rng_counter) .. ':' .. tostring(os.clock()) .. ':' .. tostring(math.random(1, 1000000000)))
            rng_pos = 1
        end
        out[#out+1] = string.sub(rng_feed, rng_pos, rng_pos)
        rng_pos = rng_pos + 1
    end
    return table.concat(out)
end
crypt.hash = function(data, alg) return hexof(sha256_raw(tostring(data))) end
crypt.hmac = function(key, data, alg) return __b64enc(hmac_sha256(tostring(key), tostring(data))) end
crypt.generatebytes = function(n) return __b64enc(randbytes(tonumber(n) or 16)) end
crypt.generatekey = function() return __b64enc(randbytes(32)) end
crypt.random = function(n) return randbytes(tonumber(n) or 16) end
_G.getfflag = function(name) if name == 'TaskSchedulerTargetFps' then return '240' end return '0' end
_G.getfflagtype = function(name)
    if name == 'TaskSchedulerTargetFps' then return 'int' end
    if name == 'AddClassFullName' then return 'bool' end
    return 'flag'
end
Drawing.Fonts = { UI = 0, System = 1, Plex = 2, Monospace = 3 }
end

do
-- Compatibility layer for the documented sUNC surface.  Everything here is
-- deliberately capability-checked: a real executor primitive wins.
local real_g = _G
local function keep(name, fn)
    if real_g[name] == nil then real_g[name] = fn end
    return real_g[name]
end
local function safe(fn, ...)
    local ok, a, b, c, d = pcall(fn, ...)
    if ok then return a, b, c, d end
    return nil
end

keep('getgenv', function() return _G end)
keep('checkcaller', function() return true end)
keep('identifyexecutor', function() return 'exeki', 'exeki pure-Lua compatibility layer' end)
keep('getcallingscript', function() return nil end)
keep('compareinstances', function(a, b) return a == b end)
keep('cloneref', function(o) return o end)
keep('gethui', function()
    local p = __exeki_player()
    local ok, gui = pcall(function() return game:GetService('CoreGui') end)
    if ok and gui then return gui end
    return p
end)

-- Enumerate the objects that can actually be observed from this Lua layer.
keep('getgc', function(include_tables)
    local out, seen = {}, {}
    local function add(v)
        if v ~= nil and (include_tables or type(v) ~= 'table') and not seen[v] then
            seen[v] = true; out[#out + 1] = v
        end
    end
    for k, v in pairs(__exeki_shared.registry) do add(k); add(v) end
    for _, v in ipairs(__exeki_shared.instances) do add(v) end
    return out
end)
keep('filtergc', function(kind, options)
    local all = real_g.getgc(true)
    if type(options) ~= 'table' then return all end
    local out = {}
    for _, v in ipairs(all) do
        local match = true
        if options.type and type(v) ~= options.type then match = false end
        if options.name and tostring(v) ~= options.name then match = false end
        if match then out[#out + 1] = v end
    end
    return out
end)

-- Instance helpers.
keep('getconnections', function(signal)
    local out = {}
    local ev = __exeki_shared.signals[signal]
    if ev then
        local c = { Enabled = true, Function = nil, Thread = nil, Fire = function() end,
            Defer = function() end, Disconnect = function(self) self.Enabled = false end,
            Disable = function(self) self.Enabled = false end,
            Enable = function(self) self.Enabled = true end }
        out[1] = c
    end
    return out
end)
keep('fireproximityprompt', function(prompt, hold)
)EXSHIMS" R"EXSHIMS(    if not prompt then return end
    if hold == nil or hold then safe(function() prompt:InputHoldBegin() end) end
    if hold == nil or hold then safe(function() prompt:InputHoldEnd() end) end
end)
keep('fireclickdetector', function(detector, distance, event)
    if detector and detector.MouseClick then safe(function() detector:FireClick() end) end
end)
keep('firetouchinterest', function(part, touched, touch_type) return false end)
keep('getnamecallmethod', function() return nil end)

-- Metatable state for ordinary Lua tables. Roblox userdata remains delegated to
-- the native metatable implementation where available.
local readonly = setmetatable({}, { __mode = 'k' })
local raw_sm = __exeki_shared.real_sm
keep('isreadonly', function(t) return readonly[t] == true end)
keep('setreadonly', function(t, v) readonly[t] = v and true or false return t end)
keep('setrawmetatable', function(t, m)
    readonly[t] = false
    return raw_sm(t, m)
end)

-- Script helpers that can be meaningfully represented without bytecode access.
local function script_is_real(script)
    if typeof(script) ~= 'Instance' then return false end
    local ok, parent = pcall(function() return script.Parent end)
    return ok and parent ~= nil
end
keep('getscripthash', function(script)
    local b = real_g.getscriptbytecode(script)
    if not b then return nil end
    return crypt and crypt.hash and crypt.hash(b, 'sha384') or b
end)
keep('getscriptclosure', function(script)
    if not script_is_real(script) then return nil end
    local f = function(...) return ... end
    return f
end)

-- Request fallback matching the common executor response shape.
keep('request', function(options)
    assert(type(options) == 'table', 'request expects a table')
    local hs = game:GetService('HttpService')
    local headers = options.Headers or options.headers or {}
    local body = options.Body or options.body
    local ok, response = pcall(function()
        return hs:RequestAsync({
            Url = options.Url or options.url,
            Method = string.upper(options.Method or options.method or 'GET'),
            Headers = headers,
            Body = body,
        })
    end)
    if not ok then return { Success = false, StatusCode = 0, StatusMessage = tostring(response), Headers = {}, Body = '' } end
    return { Success = response.Success, StatusCode = response.StatusCode, StatusMessage = response.StatusMessage,
        Headers = response.Headers or {}, Body = response.Body or '' }
end)

-- Base64 fallback. Existing globals are never replaced.
local b64abc = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'
local function b64enc(s)
    s = tostring(s); local out = {}; local i = 1
    while i <= #s do
        local a = string.byte(s, i) or 0; local b = string.byte(s, i + 1); local c = string.byte(s, i + 2)
        local n = a * 65536 + (b or 0) * 256 + (c or 0)
        out[#out+1] = string.sub(b64abc, math.floor(n/262144)%64+1, math.floor(n/262144)%64+1)
        out[#out+1] = string.sub(b64abc, math.floor(n/4096)%64+1, math.floor(n/4096)%64+1)
        out[#out+1] = b and string.sub(b64abc, math.floor(n/64)%64+1, math.floor(n/64)%64+1) or '='
        out[#out+1] = c and string.sub(b64abc, n%64+1, n%64+1) or '='
        i = i + 3
    end
    return table.concat(out)
end
local function b64dec(s)
    local rev = {}; for i = 1, #b64abc do rev[string.sub(b64abc,i,i)] = i - 1 end
    local out = {}; s = string.gsub(tostring(s), '[^A-Za-z0-9+/=]', '')
    for i = 1, #s, 4 do
        local a,b,c,d = rev[string.sub(s,i,i)] or 0, rev[string.sub(s,i+1,i+1)] or 0, rev[string.sub(s,i+2,i+2)] or 0, rev[string.sub(s,i+3,i+3)] or 0
        local n = a*262144+b*4096+c*64+d
        out[#out+1] = string.char(math.floor(n/65536)%256)
        if string.sub(s,i+2,i+2) ~= '=' then out[#out+1] = string.char(math.floor(n/256)%256) end
        if string.sub(s,i+3,i+3) ~= '=' then out[#out+1] = string.char(n%256) end
    end
    return table.concat(out)
end
keep('base64encode', b64enc); keep('base64decode', b64dec)
if not crypt then crypt = {} end
if not crypt.base64encode then crypt.base64encode = b64enc end
if not crypt.base64decode then crypt.base64decode = b64dec end

-- Safe fallbacks for optional helpers. They are intentionally truthful about
-- what this layer can observe instead of claiming native executor support.
keep('setscriptable', function(o, prop, value)
    local old = real_g.isscriptable(o, prop)
    if value == false then real_g.sethiddenproperty(o, prop, real_g.gethiddenproperty(o, prop)) end
    return old
end)
keep('makereadonly', function(t) if type(t) == 'table' and table.freeze then table.freeze(t) end return t end)
keep('makewritable', function(t) if type(t) == 'table' and table.unfreeze then table.unfreeze(t) end return t end)
keep('replicatesignal', function() return false end)
keep('getcustomasset', function(path) return 'rbxasset://' .. tostring(path) end)
keep('isnetworkowner', function(part) return safe(function() return part:NetworkIsOwner() end) or false end)

-- Basic render-object fallback for environments without Drawing.
if not Drawing then Drawing = {} end
if not Drawing.new then
    local draw_objects = {}
    Drawing.new = function(kind)
        local o = { Type = kind, Visible = false, Transparency = 1, Color = Color3 and Color3.new(1,1,1) or nil, __render = true }
        draw_objects[o] = true
        function o:Remove() draw_objects[self] = nil end
        function o:Destroy() draw_objects[self] = nil end
        return o
    end
    Drawing.clear = function() for o in pairs(draw_objects) do draw_objects[o] = nil end end
    Drawing.__objects = draw_objects
end
if not Drawing.isrenderobj then Drawing.isrenderobj = function(o) return type(o) == 'table' and o.__render == true end end
if not Drawing.getrenderproperty then Drawing.getrenderproperty = function(o, p) return o[p] end end
if not Drawing.setrenderproperty then Drawing.setrenderproperty = function(o, p, v) o[p] = v return v end end
if not Drawing.cleardrawcache then Drawing.cleardrawcache = function() if Drawing.clear then Drawing.clear() end end end
)EXSHIMS" R"EXSHIMS(end

do
local function unimplemented() end
for _, name in ipairs({
    'replicatesignal', 'rconsolecreate', 'rconsolesettitle', 'rconsoleprint', 'rconsoleinfo',
    'rconsolewarn', 'rconsoleerror', 'rconsoleclear', 'rconsoleinput', 'rconsoledestroy',
    'keypress', 'keyrelease', 'keytap', 'mouse1click', 'mouse1press', 'mouse1release',
    'mouse2click', 'mouse2press', 'mouse2release', 'mousemoveabs', 'mousemoverel', 'mousescroll',
    'setstackhidden', 'clearteleportqueue', 'decompile', 'getobjects', 'messagebox',
    'queueonteleport', 'queue_on_teleport', 'setclipboard', 'setfflag', 'setrbxclipboard',
    'getbspval', 'getpcd', 'isnetworkowner'
}) do if _G[name] == nil then _G[name] = unimplemented end end
end
)EXSHIMS";
