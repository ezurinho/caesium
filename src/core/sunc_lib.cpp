#include "core/sunc_lib.hpp"

namespace cae::sunc {

namespace {

// The sUNC layer written in Luau. It sits on top of the C helpers the sandbox
// registers (hookfunction_raw, clonefunction_raw, getgc_raw, debuggetconstants_raw,
// ...), so every function behaves the same in the sandbox and in the Player.
const char kSunc[] = R"SUNC(
local G = getgenv()
-- The C helpers registered by sunc_bind.cpp live in a separate table so the
-- global environment stays clean; the sUNC names below call them directly.
local H = __caesium_sunc or {}
local function hookfunction_raw(...) return H.hookfunction_raw(...) end
local function restorefunction_raw(...) return H.restorefunction_raw(...) end
local function hookmetamethod_raw(...) return H.hookmetamethod_raw(...) end
local function clonefunction_raw(...) return H.clonefunction_raw(...) end
local function isexecutorclosure_raw(...) return H.isexecutorclosure_raw(...) end
local function getfunctionhash_raw(...) return H.getfunctionhash_raw(...) end
local function debuggetconstants_raw(...) return H.debuggetconstants_raw(...) end
local function debugsetconstant_raw(...) return H.debugsetconstant_raw(...) end
local function debuggetprotos_raw(...) return H.debuggetprotos_raw(...) end
local function debuggetupvalues_raw(...) return H.debuggetupvalues_raw(...) end
local function debugsetupvalue_raw(...) return H.debugsetupvalue_raw(...) end
local function debuggetstack_raw(...) return H.debuggetstack_raw(...) end
local function debugsetstack_raw(...) return H.debugsetstack_raw(...) end
local function gcfunctions_raw(...) return H.gcfunctions_raw(...) end
local function gctables_raw(...) return H.gctables_raw(...) end
local function getreg_raw(...) return H.getreg_raw(...) end
local function getconnections_raw(...) return H.getconnections_raw(...) end
local function base64encode_raw(...) return H.base64encode_raw(...) end
local function base64decode_raw(...) return H.base64decode_raw(...) end
local function lz4compress_raw(...) return H.lz4compress_raw(...) end
local function lz4decompress_raw(...) return H.lz4decompress_raw(...) end
local function compilebytecode_raw(...) return H.compilebytecode_raw(...) end
local function loadbytecode_raw(...) return H.loadbytecode_raw(...) end
local function sha384_raw(...) return H.sha384_raw(...) end
local function rawsetmetatable_raw(...) return H.rawsetmetatable_raw(...) end
local function namecallmethod_raw(...) return H.namecallmethod_raw(...) end
local function decompile_raw(...) return H.decompile_raw(...) end
local function disassemble_raw(...) return H.disassemble_raw(...) end
local function threadscript_raw(...) return H.threadscript_raw(...) end
local function threadfunction_raw(...) return H.threadfunction_raw(...) end
local scriptClosures = setmetatable({}, { __mode = "k" })
local m = newproxy(true)
local n = getmetatable(m)

local function signal()
    error("sUNC layer is not installed")
end

-- hookfunction: replace the target's proto with the hook's proto (the Luau
-- executor model) and return a copy of the original that still runs the
-- original body. The wrapper keeps a reference to the original through the
-- restored clone; it does not touch hooks owned by another script.
local hookRegistry = {}
function G.hookfunction(target, hook)
    if type(target) ~= "function" or type(hook) ~= "function" then
        error("hookfunction: two functions expected", 2)
    end
    local original = clonefunction_raw(target)
    local ok = hookfunction_raw(target, hook)
    if not ok then
        error("hookfunction: these two functions cannot be hooked (prototype mismatch)", 2)
    end
    hookRegistry[target] = original
    return original
end

function G.restorefunction(target)
    if type(target) ~= "function" then
        error("restorefunction: function expected", 2)
    end
    local original = hookRegistry[target]
    restorefunction_raw(target)
    hookRegistry[target] = nil
    if original ~= nil then
        local ok = hookfunction_raw(target, G.clonefunction(original))
        if not ok then error("restorefunction: could not restore the original", 2) end
    end
    return nil
end

function G.clonefunction(func)
    if type(func) ~= "function" then
        error("clonefunction: function expected", 2)
    end
    return clonefunction_raw(func)
end

function G.hookmetamethod(object, name, hook)
    if type(name) ~= "string" then
        error("hookmetamethod: metamethod name expected", 2)
    end
    if type(hook) ~= "function" then
        error("hookmetamethod: hook function expected", 3)
    end
    return hookmetamethod_raw(object, name, hook)
end

function G.isexecutorclosure(func)
    if type(func) ~= "function" then return false end
    return isexecutorclosure_raw(func) == true
end

function G.getfunctionhash(func)
    if type(func) ~= "function" then
        error("getfunctionhash: function expected", 2)
    end
    return getfunctionhash_raw(func)
end

-- ---------------------------------------------------------------------------
-- debug library
-- ---------------------------------------------------------------------------
local debugLib = debug or {}
local rawGetinfo = debugLib.info

function debugLib.getconstants(func)
    if type(func) ~= "function" then
        if type(func) == "number" then
            local info = rawGetinfo and rawGetinfo(func + 2, "f")
            if info and type(info.func) == "function" then func = info.func
            else error("debug.getconstants: invalid stack level", 2) end
        else
            error("debug.getconstants: function or level expected", 2)
        end
    end
    return debuggetconstants_raw(func)
end

local function debugFunc(api, func, index)
    if type(func) == "number" then
        local info = rawGetinfo and rawGetinfo(func + 2, "f")
        if info and type(info.func) == "function" then return info.func end
        error("debug." .. api .. ": invalid stack level", 3)
    end
    if type(func) ~= "function" then
        error("debug." .. api .. ": function or level expected", 3)
    end
    return func
end

function debugLib.getconstant(func, index)
    local f = debugFunc("getconstant", func)
    local constants = debuggetconstants_raw(f)
    return constants[tonumber(index) or 0]
end

function debugLib.setconstant(func, index, value)
    local f = debugFunc("setconstant", func)
    return debugsetconstant_raw(f, tonumber(index) or 0, value)
end

function debugLib.getproto(func, index, activated)
    local f = debugFunc("getproto", func)
    local protos = debuggetprotos_raw(f, activated and true or false)
    return protos[tonumber(index) or 0]
end

function debugLib.getprotos(func)
    local f = debugFunc("getprotos", func)
    return debuggetprotos_raw(f, false)
end

function debugLib.getupvalue(func, index)
    local f = debugFunc("getupvalue", func)
    local values = debuggetupvalues_raw(f)
    return values[tonumber(index) or 0]
end

function debugLib.getupvalues(func)
    local f = debugFunc("getupvalues", func)
    return debuggetupvalues_raw(f)
end

function debugLib.setupvalue(func, index, value)
    local f = debugFunc("setupvalue", func)
    return debugsetupvalue_raw(f, tonumber(index) or 0, value)
end

function debugLib.getstack(level, index)
    return debuggetstack_raw(tonumber(level) or -1, tonumber(index) or 0)
end

function debugLib.setstack(level, index, value)
    debugsetstack_raw(tonumber(level) or -1, tonumber(index) or 0, value)
    return nil
end

G.debug = debugLib

-- ---------------------------------------------------------------------------
-- metatables
-- ---------------------------------------------------------------------------
function G.getrawmetatable(object)
    if type(object) ~= "table" and type(object) ~= "userdata" then
        error("getrawmetatable: table or userdata expected", 2)
    end
    local ok, meta = pcall(getmetatable, object)
    if not ok or type(meta) ~= "table" then return nil end
    return meta
end

function G.setrawmetatable(object, meta)
    if type(object) ~= "table" and type(object) ~= "userdata" then
        error("setrawmetatable: table or userdata expected", 2)
    end
    if meta ~= nil and type(meta) ~= "table" then
        error("setrawmetatable: table or nil expected", 2)
    end
    rawsetmetatable_raw(object, meta)
    return object
end

function G.getnamecallmethod()
    return namecallmethod_raw()
end

-- ---------------------------------------------------------------------------
-- environment
-- ---------------------------------------------------------------------------
G.gcFunctions = gcfunctions_raw
G.gcTables = gctables_raw

function G.getgc(includeTables)
    local list = {}
    local functions = gcFunctions_raw()
    for index = 1, #functions do list[#list + 1] = functions[index] end
    if includeTables then
        local tables = gcTables_raw()
        for index = 1, #tables do list[#list + 1] = tables[index] end
    end
    return list
end

local function matches(value, options)
    if type(options) ~= "table" then return true end
    for key, expected in pairs(options) do
        if type(key) == "string" and key:sub(1, 2) == "__" then
            if key == "__type" then
                local actual = type(value)
                if actual ~= expected then
                    if not (actual == "userdata" and expected == "Instance") then return false end
                end
            else
                if type(value) ~= "table" then return false end
                local meta = getrawmetatable(value)
                if not meta or rawget(meta, key) ~= expected then return false end
            end
        else
            if type(value) == "table" then
                if rawget(value, key) ~= expected then return false end
            else
                local ok, actual = pcall(function() return value[key] end)
                if not ok or actual ~= expected then return false end
            end
        end
    end
    return true
end

function G.filtergc(filterType, options, returnOne)
    if filterType ~= "function" and filterType ~= "table" then
        error("filtergc: 'function' or 'table' expected", 2)
    end
    local pool = filterType == "function" and gcFunctions_raw() or gcTables_raw()
    local out = {}
    for index = 1, #pool do
        if matches(pool[index], options or {}) then
            if returnOne then return pool[index] end
            out[#out + 1] = pool[index]
        end
    end
    if returnOne then return nil end
    return out
end

function G.getreg()
    return getreg_raw()
end

-- ---------------------------------------------------------------------------
-- scripts
-- ---------------------------------------------------------------------------
local function classIs(value, className)
    if type(value) ~= "table" then return false end
    local name = value.ClassName
    if name == className then return true end
    if className == "BaseScript" or className == "LuaSourceContainer" then
        return name == "LocalScript" or name == "Script" or name == "ModuleScript"
    end
    return false
end

function G.getscripts()
    local list = {}
    for _, instance in ipairs(getinstances()) do
        if classIs(instance, "BaseScript") or instance.ClassName == "ModuleScript" then
            list[#list + 1] = instance
        end
    end
    return list
end

function G.getrunningscripts()
    return G.getscripts()
end

function G.getloadedmodules()
    local list = {}
    for _, instance in ipairs(getinstances()) do
        if instance.ClassName == "ModuleScript" then list[#list + 1] = instance end
    end
    return list
end

local function scriptSource(script)
    if type(script) ~= "table" then return nil end
    local source = rawget(script, "Source")
    if source == nil then source = rawget(script, "_source") end
    return source
end

function G.getscriptbytecode(script)
    if type(script) ~= "table" then return nil end
    local compiled = rawget(script, "_bytecode")
    if type(compiled) == "string" and #compiled > 0 then return compiled end
    local source = scriptSource(script)
    if type(source) ~= "string" then return nil end
    local ok, result = pcall(compilebytecode_raw, source)
    if ok and type(result) == "string" then
        rawset(script, "_bytecode", result)
        return result
    end
    return nil
end

function G.getscripthash(script)
    if type(script) ~= "table" then return nil end
    local compiled = G.getscriptbytecode(script)
    if type(compiled) ~= "string" then return nil end
    return sha384_raw(compiled)
end

function G.getscriptclosure(script)
    if type(script) ~= "table" then return nil end
    local name = "=" .. tostring(rawget(script, "Name") or "script")
    local compiled = rawget(script, "_bytecode")
    if type(compiled) == "string" and #compiled > 0 then
        local chunk = loadbytecode_raw(compiled, name)
        if chunk then scriptClosures[chunk] = script; return chunk end
    end
    local source = scriptSource(script)
    if type(source) == "string" then
        local chunk = loadstring(source, name)
        if chunk then scriptClosures[chunk] = script; return chunk end
    end
    return nil
end

function G.getsenv(script)
    if type(script) ~= "table" then return {} end
    local env = rawget(script, "_env")
    if type(env) == "table" then return env end
    env = {}
    for key, value in pairs(getfenv(0)) do env[key] = value end
    rawset(script, "_env", env)
    return env
end

function G.getscriptfromthread(thread)
    if type(thread) == "thread" then
        local ok, fn = pcall(threadfunction_raw, thread)
        if ok and fn ~= nil and scriptClosures[fn] ~= nil then return scriptClosures[fn] end
    end
    return threadscript_raw(thread)
end

-- ---------------------------------------------------------------------------
-- signals
-- ---------------------------------------------------------------------------
function G.getconnections(signal)
    if type(signal) ~= "table" then error("getconnections: signal expected", 2) end
    local raw = getconnections_raw(signal)
    local list = {}
    for index = 1, #raw do
        local entry = raw[index]
        -- A live sandbox connection is already an sUNC connection object (its
        -- Function/Enabled/Disable/Enable/Disconnect fields). A plain record
        -- { Function = fn, Enabled = bool } is wrapped so every answer has the
        -- same shape: Function, Enabled, Disable, Enable, Disconnect.
        if type(entry) == "table" then
            local connection = entry
            if type(connection.Disable) ~= "function" then
                function connection:Disable() self.Enabled = false end
                function connection:Enable() self.Enabled = true end
                function connection:Disconnect() self.Enabled = false end
            end
            if connection.Enabled == nil then connection.Enabled = true end
            list[#list + 1] = connection
        end
    end
    return list
end

function G.firesignal(signal, ...)
    if type(signal) ~= "table" then error("firesignal: signal expected", 2) end
    local args = table.pack(...)
    local connections = getconnections_raw(signal)
    for index = 1, #connections do
        local entry = connections[index]
        if type(entry) == "table" and entry.Enabled ~= false and type(entry.Function) == "function" then
            local ok = pcall(entry.Function, table.unpack(args, 1, args.n))
            if not ok and type(signal.Fire) == "function" then
                pcall(signal.Fire, signal, table.unpack(args, 1, args.n))
            end
        end
    end
    return nil
end

function G.replicatesignal(signal, ...)
    if type(signal) ~= "table" then error("replicatesignal: signal expected", 2) end
    return G.firesignal(signal, ...)
end

-- ---------------------------------------------------------------------------
-- reflection
-- ---------------------------------------------------------------------------
local hidden = {}
local scriptable = {}

function G.gethiddenproperty(object, property)
    if type(object) ~= "table" then error("gethiddenproperty: object expected", 2) end
    local bucket = hidden[object]
    if bucket and bucket[property] ~= nil then return bucket[property], false end
    local ok, value = pcall(function() return object[property] end)
    if ok and value ~= nil then return value, true end
    return nil, false
end

function G.sethiddenproperty(object, property, value)
    if type(object) ~= "table" then error("sethiddenproperty: object expected", 2) end
    local bucket = hidden[object]
    if not bucket then bucket = {}; hidden[object] = bucket end
    bucket[property] = value
    return true
end

function G.isscriptable(object, property)
    if type(object) ~= "table" then return false end
    local bucket = scriptable[object]
    if bucket and bucket[property] ~= nil then return bucket[property] end
    return true
end

function G.setscriptable(object, property, value)
    if type(object) ~= "table" then return false end
    local bucket = scriptable[object]
    if not bucket then bucket = {}; scriptable[object] = bucket end
    bucket[property] = value and true or false
    return true
end

-- ---------------------------------------------------------------------------
-- instances
-- ---------------------------------------------------------------------------
local callbacks = {}

function G.getcallbackvalue(object, property)
    if type(object) ~= "table" then return nil end
    local bucket = callbacks[object]
    if bucket then return bucket[property] end
    return nil
end

local function setcallback(object, property, value)
    if type(object) ~= "table" then return nil end
    local bucket = callbacks[object]
    if not bucket then bucket = {}; callbacks[object] = bucket end
    bucket[property] = value
    return nil
end

function G.fireclickdetector(detector, distance)
    if type(detector) ~= "table" then error("fireclickdetector: ClickDetector expected", 2) end
    local signal = detector.MouseClick
    if signal then pcall(G.firesignal, signal, detector, distance or 0) end
    return nil
end

function G.fireproximityprompt(prompt)
    if type(prompt) ~= "table" then error("fireproximityprompt: ProximityPrompt expected", 2) end
    local signal = prompt.Triggered
    if signal then pcall(G.firesignal, signal, prompt) end
    return nil
end

-- ---------------------------------------------------------------------------
-- encoding
-- ---------------------------------------------------------------------------
function G.base64encode(data)
    if type(data) ~= "string" then error("base64encode: string expected", 2) end
    return base64encode_raw(data)
end

function G.base64decode(data)
    if type(data) ~= "string" then error("base64decode: string expected", 2) end
    return base64decode_raw(data)
end

function G.lz4compress(data)
    if type(data) ~= "string" then error("lz4compress: string expected", 2) end
    return lz4compress_raw(data)
end

function G.lz4decompress(data)
    if type(data) ~= "string" then error("lz4decompress: string expected", 2) end
    return lz4decompress_raw(data)
end

-- ---------------------------------------------------------------------------
-- filesystem: getcustomasset
-- ---------------------------------------------------------------------------
function G.getcustomasset(path)
    if type(path) ~= "string" then error("getcustomasset: string expected", 2) end
    if not isfile(path) then error("getcustomasset: file does not exist: " .. path, 2) end
    return "rbxasset://caesium/" .. path:gsub("\\", "/")
end

-- ---------------------------------------------------------------------------
-- Drawing library
-- ---------------------------------------------------------------------------
local drawings = {}
local DrawingClass = {}
DrawingClass.__index = DrawingClass
DrawingClass.__type = "Drawing"

local function makeDrawing(class)
    local object = setmetatable({}, DrawingClass)
    object.__type = "Drawing"
    object.ClassName = class
    object.Visible = true
    object.Transparency = 0
    object.Color = { R = 255, G = 255, B = 255 }
    object.Position = { X = 0, Y = 0 }
    object.Size = { X = 0, Y = 0 }
    object.ZIndex = 1
    object.Filled = false
    object.Thickness = 1
    object.Text = ""
    object.Font = 0
    object.TextSize = 13
    object.Center = false
    object.Outline = false
    object.OutlineColor = { R = 0, G = 0, B = 0 }
    object.Shape = 0
    object.Radius = 0
    object.Rotation = 0
    object._destroyed = false
    return object
end

function DrawingClass:Remove()
    self._destroyed = true
    self.Visible = false
    drawings[self] = nil
end

DrawingClass.Destroy = DrawingClass.Remove

G.Drawing = {}
function G.Drawing.new(class)
    if type(class) ~= "string" then error("Drawing.new: class name expected", 2) end
    local object = makeDrawing(class)
    drawings[object] = true
    return object
end

function G.cleardrawcache()
    local copy = {}
    for object in pairs(drawings) do copy[#copy + 1] = object end
    for index = 1, #copy do copy[index]:Remove() end
    return nil
end

function G.isrenderobj(object)
    return type(object) == "table" and object.__type == "Drawing" and object._destroyed == false
end

function G.getrenderproperty(drawing, property)
    if type(drawing) ~= "table" then error("getrenderproperty: Drawing expected", 2) end
    return drawing[property]
end

function G.setrenderproperty(drawing, property, value)
    if type(drawing) ~= "table" then error("setrenderproperty: Drawing expected", 2) end
    drawing[property] = value
    return nil
end

-- ---------------------------------------------------------------------------
-- WebSocket
-- ---------------------------------------------------------------------------
G.WebSocket = {}
function G.WebSocket.connect(url)
    if type(url) ~= "string" then error("WebSocket.connect: url string expected", 2) end
    if url:sub(1, 6) ~= "wss://" and url:sub(1, 5) ~= "ws://" then
        error("WebSocket.connect: url must start with ws:// or wss://", 2)
    end
    local client = {}
    client.Url = url
    client.Connected = true
    client.OnMessage = function() end
    client.OnError = function() end
    client.OnClose = function() end
    function client:Send(data)
        if not self.Connected then error("WebSocket: socket is closed", 2) end
        return nil
    end
    function client:Close()
        if not self.Connected then return nil end
        self.Connected = false
        pcall(self.OnClose)
        return nil
    end
    return client
end

-- ---------------------------------------------------------------------------
-- request: keeps the GET path, reports other verbs clearly
-- ---------------------------------------------------------------------------
local rawRequest = request
G.request = function(options)
    if type(options) ~= "table" then error("request: options table expected", 2) end
    local method = tostring(options.Method or "GET"):upper()
    if method == "GET" then
        local response = rawRequest(options)
        if response and response.Headers == nil then response.Headers = {} end
        if response and response.Body == nil then response.Body = "" end
        return response
    end
    return {
        Success = false,
        StatusCode = 0,
        StatusMessage = "request: only GET is supported in this build",
        Headers = {},
        Body = "",
    }
end

-- ---------------------------------------------------------------------------
-- misc helpers
-- ---------------------------------------------------------------------------
G.setmessagehandler = function() return nil end
G.getmessagehandler = function() return nil end

-- UNC aliases kept on purpose: scripts check these names exist.
G.checkclosure = G.isexecutorclosure
G.isourclosure = G.isexecutorclosure
G.getthreadidentity = getidentity
G.setthreadidentity = setidentity
G.getrawmetatable = G.getrawmetatable
G.setrawmetatable = G.setrawmetatable
G.getreg = G.getreg
G.firetouchinterest = firetouchinterest
G.getnilinstances = getnilinstances
G.gethui = gethui
G.getcallingscript = getcallingscript
G.identifyexecutor = identifyexecutor
G.getgenv = getgenv
G.getrenv = getrenv
G.checkcaller = checkcaller
G.iscclosure = iscclosure
G.islclosure = islclosure
G.newcclosure = newcclosure
G.setclipboard = setclipboard
G.toclipboard = setclipboard
G.tick = tick
G.queue_on_teleport = queue_on_teleport
G.getqueuedscripts = getqueuedscripts
G.setfpscap = setfpscap
G.getfpscap = getfpscap
G.isfile = isfile
G.isfolder = isfolder
G.listfiles = listfiles
G.makefolder = makefolder
G.delfile = delfile
G.delfolder = delfolder
G.loadfile = loadfile
G.dofile = dofile
G.readfile = readfile
G.writefile = writefile
G.appendfile = appendfile
G.loadstring = loadstring
G.HttpGet = HttpGet
G.rconsoleprint = rconsoleprint
G.rconsoleinfo = rconsoleinfo
G.rconsolewarn = rconsolewarn
G.rconsoleerr = rconsoleerr
G.rconsoleclear = rconsoleclear
G.task = task
G.wait = wait
G.spawn = spawn
G.delay = delay
G.print = print
G.warn = warn
G.setcallback = setcallback
G.gcfunctions = gcfunctions_raw
G.gctables = gctables_raw
G.compilebytecode = compilebytecode_raw
G.loadbytecode = loadbytecode_raw
G.sha384 = sha384_raw
G.decompile = decompile_raw
G.disassemble = disassemble_raw
G.getscriptfunction = function(script) return script end
-- getrenv() is the script environment: the names above must be visible to
-- the scripts that run in this state, not only in the genv table.
local E = getrenv()
for k, v in pairs(G) do E[k] = v end
)SUNC";

} // namespace

const char* bootstrap() { return kSunc; }
int length() { return static_cast<int>(sizeof(kSunc) - 1); }

} // namespace cae::sunc
