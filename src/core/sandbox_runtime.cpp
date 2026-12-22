#include "core/sandbox_runtime.hpp"
#include "core/sunc_bind.hpp"
#include "core/sunc_lib.hpp"

#include "common/http.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/sunc.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#include <lua.h>
#include <lualib.h>
#include <luacode.h>

namespace cae {

namespace {

SandboxRuntime* g_runtime = nullptr;

constexpr int kMaxTaskSteps = 64;
// One read or one write may not exceed 16 MiB: enough for generated artifact
// payloads, small enough that a runaway script cannot exhaust the heap.
constexpr size_t kMaxFileBytes = 16u * 1024u * 1024u;

const char kBootstrap[] = R"LUA(
-- Live instance registry for getinstances/getnilinstances, per-instance
-- readonly flags for isreadonly/setreadonly and one signal bag per instance
-- for Changed, ChildAdded, ChildRemoved, AncestryChanged and Destroying.
local registry = {}
local destroyed = {}
local readonly = {}
local signalBag = {}
local refs = setmetatable({}, { __mode = "k" })
local eventNames = {
    Changed = true, ChildAdded = true, ChildRemoved = true,
    AncestryChanged = true, Destroying = true,
}

local function newSignal()
    -- One record per live listener. The record is also the sUNC connection
    -- object getconnections(signal) returns: Function, Enabled, Disable,
    -- Enable, Disconnect and Connected. The signal keeps the list in its
    -- _connections field so the C helper reads the live list, not a copy.
    local signal = {}
    local listeners = {}
    signal._connections = listeners
    function signal:Connect(callback)
        assert(type(callback) == "function", "Connect expects a function")
        local entry = { Function = callback, Enabled = true, Connected = true, callback = callback }
        function entry:Disable()
            self.Enabled = false
        end
        function entry:Enable()
            if self.Connected then self.Enabled = true end
        end
        function entry:Disconnect()
            if not self.Connected then return end
            self.Connected = false
            self.Enabled = false
            for index, item in ipairs(listeners) do
                if item == self then table.remove(listeners, index) break end
            end
        end
        table.insert(listeners, entry)
        return entry
    end
    function signal:Once(callback)
        local connection
        connection = signal:Connect(function(...)
            connection:Disconnect()
            callback(...)
        end)
        return connection
    end
    function signal:Fire(...)
        local snapshot = {}
        for index, item in ipairs(listeners) do snapshot[index] = item end
        for _, item in ipairs(snapshot) do
            if item.Connected and item.Enabled ~= false then
                local ok, failure = pcall(item.Function or item.callback, ...)
                if not ok then warn("signal handler: " .. tostring(failure)) end
            end
        end
    end
    return signal
end

local function signalFor(object, name)
    local bag = signalBag[object]
    if not bag then bag = {}; signalBag[object] = bag end
    local existing = bag[name]
    if existing then return existing end
    local created = newSignal()
    bag[name] = created
    return created
end

local function makeInstance(className)
    local children = {}
    local data = { Parent = nil, Name = className }
    local object = { ClassName = className }
    registry[object] = true
    if className == "BindableEvent" then rawset(object, "Event", newSignal()) end

    -- Parent is routed through the metatable so assigning it moves the
    -- instance between its old and new parent's child lists. A readonly
    -- instance refuses every write except Destroy's own Parent clear.
    setmetatable(object, {
        __index = function(_, key)
            local value = data[key]
            if value ~= nil then return value end
            if eventNames[key] then return signalFor(object, key) end
            return nil
        end,
        __newindex = function(_, key, value)
            if readonly[object] and not (key == "Parent" and value == nil) then
                error("attempt to modify a readonly instance (" .. tostring(key) .. ")", 2)
            end
            if key == "Parent" then
                local previous = data.Parent
                if previous then
                    local siblings = previous._children
                    for index = #siblings, 1, -1 do
                        if siblings[index] == object then
                            table.remove(siblings, index)
                        end
                    end
                end
                data.Parent = value
                if value and value._children then
                    table.insert(value._children, object)
                end
                if previous then signalFor(previous, "ChildRemoved"):Fire(object) end
                if value then signalFor(value, "ChildAdded"):Fire(object) end
                signalFor(object, "AncestryChanged"):Fire(object, value)
                signalFor(object, "Changed"):Fire("Parent")
                signalFor(object, "Parent"):Fire()
            else
                data[key] = value
                signalFor(object, "Changed"):Fire(key)
                signalFor(object, key):Fire()
            end
        end,
    })

    function object:GetPropertyChangedSignal(name)
        return signalFor(self, tostring(name))
    end
    function object:GetAttribute(name) return data["attr:" .. tostring(name)] end
    function object:SetAttribute(name, value)
        data["attr:" .. tostring(name)] = value
        signalFor(self, "Changed"):Fire("attr:" .. tostring(name))
        signalFor(self, "attr:" .. tostring(name)):Fire()
    end
    function object:GetAttributeChangedSignal(name)
        return signalFor(self, "attr:" .. tostring(name))
    end
    function object:GetAttributes()
        local copy = {}
        for key, value in pairs(data) do
            if type(key) == "string" and key:sub(1, 5) == "attr:" then
                copy[key:sub(6)] = value
            end
        end
        return copy
    end

    object._children = children

    function object:GetChildren()
        local copy = {}
        for index, child in ipairs(children) do copy[index] = child end
        return copy
    end
    function object:GetDescendants()
        local copy = {}
        local function walk(list)
            for _, child in ipairs(list) do
                table.insert(copy, child)
                walk(child._children)
            end
        end
        walk(children)
        return copy
    end
    function object:FindFirstChild(name)
        for _, child in ipairs(children) do
            if child.Name == name then return child end
        end
        return nil
    end
    function object:FindFirstChildOfClass(className)
        for _, child in ipairs(children) do
            if child.ClassName == className then return child end
        end
        return nil
    end
    function object:FindFirstChildWhichIsA(className)
        for _, child in ipairs(children) do
            if child:IsA(className) then return child end
        end
        return nil
    end
    function object:IsDescendantOf(ancestor)
        local parent = self.Parent
        while parent do
            if parent == ancestor then return true end
            parent = parent.Parent
        end
        return false
    end
    function object:IsAncestorOf(descendant)
        if descendant == nil then return false end
        local parent = descendant.Parent
        while parent do
            if parent == self then return true end
            parent = parent.Parent
        end
        return false
    end
    function object:FindFirstAncestor(name)
        local parent = self.Parent
        while parent do
            if parent.Name == name then return parent end
            parent = parent.Parent
        end
        return nil
    end
    function object:FindFirstAncestorOfClass(className)
        local parent = self.Parent
        while parent do
            if parent.ClassName == className then return parent end
            parent = parent.Parent
        end
        return nil
    end
    function object:FindFirstAncestorWhichIsA(className)
        local parent = self.Parent
        while parent do
            if parent:IsA(className) then return parent end
            parent = parent.Parent
        end
        return nil
    end
    function object:ClearAllChildren()
        local copy = {}
        for index, child in ipairs(children) do copy[index] = child end
        for _, child in ipairs(copy) do child.Parent = nil end
        return nil
    end
    function object:WaitForChild(name) return self:FindFirstChild(name) end
    function object:IsA(name)
        if name == "Instance" or name == className then return true end
        if className == "Part" and (name == "BasePart" or name == "PVInstance") then
            return true
        end
        return false
    end
    function object:Destroy()
        if destroyed[object] then return end
        signalFor(object, "Destroying"):Fire()
        self.Parent = nil
        destroyed[object] = true
    end
    function object:Clone() return makeInstance(className) end
    function object:GetFullName()
        local parts = { self.Name }
        local parent = self.Parent
        while parent do
            table.insert(parts, 1, parent.Name)
            parent = parent.Parent
        end
        return table.concat(parts, ".")
    end
    return object
end

local services = {}

local function service(name)
    local existing = services[name]
    if existing then return existing end
    local object = makeInstance(name)
    function object:GetService(requested)
        return services[requested] or service(requested)
    end
    services[name] = object
    return object
end

game = service("DataModel")
function game:GetService(requested)
    return services[requested] or service(requested)
end
game.IsLoaded = true
game.PlaceId = 0
game.JobId = "caesium-sandbox"
game.PlaceVersion = 0

-- Executor HTTP on the DataModel (real scripts call game:HttpGet instead of the
-- bare global). The colon call passes the table first, so unwrap it here; HttpGet
-- still enforces the identity check (7 by default for scripts).
function game:HttpGet(url, headers, nocache)
    return HttpGet(url, headers, nocache)
end
function game:HttpGetAsync(url, headers, nocache)
    return HttpGet(url, headers, nocache)
end
game.HttpGet = function(_, url, headers, nocache)
    return HttpGet(url, headers, nocache)
end
function game:HttpPost(url, body, headers, nocache)
    return HttpPost(url, body, headers, nocache)
end
function game:HttpPostAsync(url, body, headers, nocache)
    return HttpPost(url, body, headers, nocache)
end
game.HttpPost = function(_, url, body, headers, nocache)
    return HttpPost(url, body, headers, nocache)
end

-- Common executor API shims. `syn.request` is the same table request() takes;
-- protect_gui/unprotect_gui only return the instance in the sandbox.
local syn = {}
syn.request = function(options) return request(options) end
syn.protect_gui = function(gui) return gui end
syn.unprotect_gui = function(_) end
syn.get_thread_identity = getidentity
syn.set_thread_identity = setidentity
syn.is_sirius = function() return false end
syn.context = "caesium"
_G.syn = syn
_G.http_request = request
_G.http_get = function(url, headers) return HttpGet(url, headers) end
_G.HttpGetAsync = game.HttpGetAsync
_G.HttpPost = HttpPost
_G.HttpPostAsync = game.HttpPostAsync

workspace = service("Workspace")
Workspace = workspace
Players = service("Players")
ReplicatedStorage = service("ReplicatedStorage")

local localPlayer = makeInstance("Player")
localPlayer.Name = "CaesiumSandbox"
localPlayer.DisplayName = "CaesiumSandbox"
localPlayer.UserId = 0
Players.LocalPlayer = localPlayer
function Players:GetPlayers() return { localPlayer } end

workspace.CurrentCamera = makeInstance("Camera")
workspace.CurrentCamera.FieldOfView = 70

Instance = setmetatable({}, {
    __call = function(_, className) return makeInstance(className) end,
})
function Instance.new(className)
    return makeInstance(className)
end

-- Executor helpers that scripts expect (UNC names). The sandbox has no
-- Roblox script context: they work on the sandbox instances, so a script can
-- use the same code path here and in the Player once the bridge is wired.
function cloneref(instance)
    if type(instance) ~= "table" then return instance end
    local proxy = setmetatable({}, {
        __index = function(_, key) return instance[key] end,
        __newindex = function(_, key, value) instance[key] = value end,
        __tostring = function() return tostring(instance) end,
    })
    refs[proxy] = refs[instance] or instance
    return proxy
end

function compareinstances(a, b)
    return (refs[a] or a) == (refs[b] or b)
end

function getinstances()
    local list = {}
    for object in pairs(registry) do
        if not destroyed[object] and object.Parent ~= nil then
            table.insert(list, object)
        end
    end
    return list
end

function getnilinstances()
    local list = {}
    for object in pairs(registry) do
        if not destroyed[object] and object.Parent == nil then
            table.insert(list, object)
        end
    end
    return list
end

local hud
function gethui()
    if not hud then
        hud = makeInstance("Folder")
        hud.Name = "CaesiumHud"
        hud.Parent = nil
    end
    return hud
end

function getcallingscript() return nil end

function isreadonly(instance) return readonly[instance] == true end

function setreadonly(instance, value)
    readonly[instance] = value ~= false and value ~= nil
    return nil
end

local queuedTeleports = {}
function queue_on_teleport(source)
    assert(type(source) == "string", "queue_on_teleport expects a string")
    table.insert(queuedTeleports, source)
    return nil
end

function getqueuedscripts()
    local copy = {}
    for index, source in ipairs(queuedTeleports) do copy[index] = source end
    return copy
end

local fpsCap = 0
function setfpscap(value)
    assert(type(value) == "number", "setfpscap expects a number")
    fpsCap = math.max(0, math.floor(value + 0.5))
    return nil
end

function getfpscap() return fpsCap end

function firetouchinterest(_part, _target, _toggle) return nil end
)LUA";

std::string stack_string(lua_State* state) {
    if (lua_gettop(state) >= 1 && lua_type(state, -1) == LUA_TSTRING) {
        return std::string(lua_tostring(state, -1));
    }
    return "unknown Luau error";
}

std::wstring utf8_to_wide(std::string_view text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string join_arguments(lua_State* state) {
    std::string text;
    const int count = lua_gettop(state);
    for (int index = 1; index <= count; ++index) {
        const char* piece = luaL_tolstring(state, index, nullptr);
        if (index > 1) text.push_back(' ');
        if (piece) text.append(piece);
        lua_pop(state, 1);
    }
    return text;
}

std::string utf8_from_wide(std::wstring_view text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

// Compiles a chunk and leaves the function on the stack. On failure the stack
// is cleared and the message is returned; callers decide whether that becomes
// a value (loadfile) or an error (dofile).
bool compile_chunk(lua_State* state, std::string_view source, const std::string& chunk,
                   std::string& error) {
    lua_CompileOptions options{};
    size_t bytecode_size = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &options, &bytecode_size);
    if (!bytecode) {
        error = "Luau compiler ran out of memory";
        return false;
    }
    const int load = luau_load(state, chunk.c_str(), bytecode, bytecode_size, 0);
    std::free(bytecode);
    if (load != 0) {
        error = stack_string(state);
        lua_settop(state, 0);
        return false;
    }
    return true;
}

int traceback(lua_State* state) {
    const char* message = lua_tostring(state, 1);
    if (message) luaL_traceback(state, state, message, 1);
    else lua_pushliteral(state, "error object is not a string");
    return 1;
}

void set_global(lua_State* state, const char* name, lua_CFunction function) {
    lua_pushcfunction(state, function, name);
    lua_setglobal(state, name);
}

} // namespace

const char* mode_name(CoreMode mode) {
    return mode == CoreMode::Sandbox ? "sandbox" : "player";
}

SandboxRuntime::~SandboxRuntime() { close(); }

void SandboxRuntime::close() {
    std::lock_guard lock(mutex_);
    if (state_) {
        lua_close(state_);
        state_ = nullptr;
    }
    if (g_runtime == this) g_runtime = nullptr;
}

void SandboxRuntime::emit(std::string_view level, std::string_view text) {
    if (sink_) sink_(level, text);
}

bool SandboxRuntime::initialize(LogSink sink, std::string& error) {
    std::lock_guard lock(mutex_);
    sink_ = std::move(sink);
    if (state_) {
        error.clear();
        return true;
    }

    state_ = luaL_newstate();
    if (!state_) {
        error = "luaL_newstate failed";
        return false;
    }
    luaL_openlibs(state_);

    workspace_root_ = paths::join(paths::app_data_directory(), L"workspace");
    {
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(workspace_root_), code);
    }

    set_global(state_, "print", &SandboxRuntime::l_print);
    set_global(state_, "warn", &SandboxRuntime::l_warn);
    set_global(state_, "HttpGet", &SandboxRuntime::l_http_get);
    set_global(state_, "HttpPost", &SandboxRuntime::l_http_post);
    set_global(state_, "request", &SandboxRuntime::l_request);
    set_global(state_, "loadstring", &SandboxRuntime::l_loadstring);
    set_global(state_, "getgenv", &SandboxRuntime::l_getgenv);
    set_global(state_, "getrenv", &SandboxRuntime::l_getrenv);
    set_global(state_, "getidentity", &SandboxRuntime::l_getidentity);
    set_global(state_, "setidentity", &SandboxRuntime::l_setidentity);
    set_global(state_, "getthreadidentity", &SandboxRuntime::l_getidentity);
    set_global(state_, "setthreadidentity", &SandboxRuntime::l_setidentity);
    set_global(state_, "identifyexecutor", &SandboxRuntime::l_identifyexecutor);
    set_global(state_, "checkcaller", &SandboxRuntime::l_checkcaller);
    set_global(state_, "islclosure", &SandboxRuntime::l_islclosure);
    set_global(state_, "iscclosure", &SandboxRuntime::l_islclosure);
    set_global(state_, "newcclosure", &SandboxRuntime::l_newcclosure);
    set_global(state_, "setclipboard", &SandboxRuntime::l_setclipboard);
    set_global(state_, "toclipboard", &SandboxRuntime::l_setclipboard);
    set_global(state_, "tick", &SandboxRuntime::l_tick);

    // File API, scoped to %APPDATA%\Caesium\workspace.
    set_global(state_, "writefile", &SandboxRuntime::l_writefile);
    set_global(state_, "appendfile", &SandboxRuntime::l_appendfile);
    set_global(state_, "readfile", &SandboxRuntime::l_readfile);
    set_global(state_, "isfile", &SandboxRuntime::l_isfile);
    set_global(state_, "isfolder", &SandboxRuntime::l_isfolder);
    set_global(state_, "listfiles", &SandboxRuntime::l_listfiles);
    set_global(state_, "makefolder", &SandboxRuntime::l_makefolder);
    set_global(state_, "delfile", &SandboxRuntime::l_delfile);
    set_global(state_, "delfolder", &SandboxRuntime::l_delfolder);
    set_global(state_, "loadfile", &SandboxRuntime::l_loadfile);
    set_global(state_, "dofile", &SandboxRuntime::l_dofile);

    // Console aliases route into the workspace console at the script's level.
    set_global(state_, "rconsoleprint", &SandboxRuntime::l_rconsoleprint);
    set_global(state_, "consoleprint", &SandboxRuntime::l_rconsoleprint);
    set_global(state_, "rconsoleinfo", &SandboxRuntime::l_rconsoleinfo);
    set_global(state_, "rconsolewarn", &SandboxRuntime::l_rconsolewarn);
    set_global(state_, "rconsoleerr", &SandboxRuntime::l_rconsoleerr);
    set_global(state_, "rconsoleclear", &SandboxRuntime::l_rconsoleclear);
    set_global(state_, "consoleclear", &SandboxRuntime::l_rconsoleclear);
    set_global(state_, "rconsolecreate", &SandboxRuntime::l_rconsolecreate);
    set_global(state_, "rconsoleshow", &SandboxRuntime::l_rconsoleshow);
    set_global(state_, "rconsolehide", &SandboxRuntime::l_rconsolehide);
    set_global(state_, "rconsoledestroy", &SandboxRuntime::l_rconsoledestroy);
    set_global(state_, "rconsolename", &SandboxRuntime::l_rconsolename);
    set_global(state_, "rconsoleinput", &SandboxRuntime::l_rconsoleinput);
    set_global(state_, "__caesium_sunc_report", &SandboxRuntime::l_sunc_report);

    lua_createtable(state_, 0, 4);
    lua_pushcfunction(state_, &SandboxRuntime::l_task_wait, "wait");
    lua_setfield(state_, -2, "wait");
    lua_pushcfunction(state_, &SandboxRuntime::l_task_spawn, "spawn");
    lua_setfield(state_, -2, "spawn");
    lua_pushcfunction(state_, &SandboxRuntime::l_task_defer, "defer");
    lua_setfield(state_, -2, "defer");
    lua_pushcfunction(state_, &SandboxRuntime::l_task_delay, "delay");
    lua_setfield(state_, -2, "delay");
    lua_setglobal(state_, "task");

    // Legacy aliases that most executor scripts still call.
    lua_getglobal(state_, "task");
    lua_getfield(state_, -1, "wait");
    lua_setglobal(state_, "wait");
    lua_getfield(state_, -1, "spawn");
    lua_setglobal(state_, "spawn");
    lua_getfield(state_, -1, "delay");
    lua_setglobal(state_, "delay");
    lua_pop(state_, 1);

    lua_newtable(state_);
    lua_setfield(state_, LUA_REGISTRYINDEX, "caesium.genv");
    lua_newtable(state_);
    lua_setfield(state_, LUA_REGISTRYINDEX, "caesium.task_queue");
    lua_pushinteger(state_, 0);
    lua_setfield(state_, LUA_REGISTRYINDEX, "caesium.task_count");
    tasks_ready_ = true;

    g_runtime = this;

    // The sUNC C helpers must exist before the sandbox bootstrap runs: the
    // bootstrap chunk copies them into the global table the scripts see.
    cae::sunc::register_helpers(state_);

    std::string bootstrap_error;
    if (!run_chunk(kBootstrap, bootstrap_error)) {
        error = "sandbox bootstrap failed: " + bootstrap_error;
        lua_close(state_);
        state_ = nullptr;
        g_runtime = nullptr;
        return false;
    }

    // The Luau sUNC layer registers hookfunction, getgc, debug.*, Drawing,
    // WebSocket and the UNC aliases on top of the sandbox functions.
    std::string sunc_error;
    if (!run_chunk(cae::sunc::bootstrap(), sunc_error)) {
        error = "sunc bootstrap failed: " + sunc_error;
        lua_close(state_);
        state_ = nullptr;
        g_runtime = nullptr;
        return false;
    }
    error.clear();
    return true;
}

ExecResult SandboxRuntime::execute(std::string_view source) {
    std::lock_guard lock(mutex_);
    ExecResult result;
    const auto started = std::chrono::steady_clock::now();
    if (!state_) {
        result.error = "sandbox is not initialized";
        return result;
    }
    result.ok = run_chunk(source, result.error);
    if (result.ok) flush_tasks();
    const auto finished = std::chrono::steady_clock::now();
    result.ms = std::chrono::duration<double, std::milli>(finished - started).count();
    return result;
}

std::string SandboxRuntime::describe() const {
    std::lock_guard lock(mutex_);
    json::Value root = json::Value::object();
    root["mode"] = "sandbox";
    root["luau"] = "0.750";
    root["identity"] = identity_;
    root["max_script_bytes"] = 1024 * 1024;

    // Environment panel data: each executor name is probed in the live global
    // table, so the answer is what a script can really call, not a copy of a
    // list. Dotted names (game:HttpGet, syn.request, task.spawn) probe the
    // field of their table; anything missing or not a table is absent.
    const auto resolved = [this](const char* name) -> bool {
        if (!state_) return false;
        const std::string_view full(name);
        const size_t colon = full.find_first_of(":.");
        if (colon == std::string_view::npos) {
            lua_getglobal(state_, name);
            const bool ok = !lua_isnil(state_, -1);
            lua_pop(state_, 1);
            return ok;
        }
        const std::string base(full.substr(0, colon));
        const std::string field(full.substr(colon + 1));
        lua_getglobal(state_, base.c_str());
        bool ok = false;
        if (lua_istable(state_, -1)) {
            lua_getfield(state_, -1, field.c_str());
            ok = !lua_isnil(state_, -1);
            lua_pop(state_, 1);
        }
        lua_pop(state_, 1);
        return ok;
    };
    static const char* const kProbe[] = {
        "game:HttpGet", "game:HttpGetAsync", "game.HttpGet", "HttpGet", "HttpGetAsync",
        "HttpPost", "request", "http_request", "http_get", "syn.request", "syn",
        "getgenv", "getrenv", "getgc", "getreg", "loadstring", "hookfunction",
        "hookmetamethod", "restorefunction", "clonefunction", "checkcaller",
        "isexecutorclosure", "newcclosure", "identifyexecutor", "getidentity",
        "setidentity", "getthreadidentity", "setthreadidentity", "getcustomasset",
        "setclipboard", "toclipboard", "writefile", "appendfile", "readfile", "isfile",
        "isfolder", "listfiles", "makefolder", "delfile", "delfolder", "loadfile",
        "dofile", "queue_on_teleport", "getqueuedscripts", "setfpscap", "getfpscap",
        "getinstances", "getnilinstances", "gethui", "cloneref", "compareinstances",
        "getcallingscript", "isreadonly", "setreadonly", "firetouchinterest",
        "fireclickdetector", "fireproximityprompt", "firesignal", "replicatesignal",
        "getconnections", "getscripts", "getloadedmodules", "getrunningscripts",
        "getrawmetatable", "setrawmetatable", "getnamecallmethod", "getscripthash",
        "getscriptbytecode", "decompile", "getsenv", "getcallbackvalue", "setcallback",
        "sethiddenproperty", "gethiddenproperty", "getrenderproperty", "setrenderproperty",
        "getmessagehandler", "setmessagehandler", "getscriptclosure", "getscriptfromthread",
        "isrenderobj", "isscriptable", "setscriptable", "filtergc", "cleardrawcache",
        "gcFunctions", "gcTables", "getfunctionhash", "base64encode", "base64decode",
        "lz4compress", "lz4decompress", "compilebytecode", "loadbytecode", "sha384",
        "Drawing", "WebSocket", "task.wait", "task.spawn", "task.defer", "task.delay",
        "print", "warn", "tick", "rconsoleprint", "rconsolecreate", "rconsoleshow",
        "rconsolehide", "rconsoleclear", "rconsoledestroy", "rconsolename",
        "rconsoleinfo", "rconsolewarn", "rconsoleerr", "rconsoleinput", "consoleprint",
        "game", "workspace", "Instance", "loadstring", "require",
    };
    root["identity"] = identity_;
    json::Value api = json::Value::array();
    json::Value missing = json::Value::array();
    for (const char* name : kProbe) {
        if (resolved(name)) api.push_back(name);
        else missing.push_back(name);
    }
    root["api"] = std::move(api);
    root["missing"] = std::move(missing);
    {
        // Honest sUNC probe: `pass` = the documented name exists and is callable
        // (function/table) in this sandbox; missing = not implemented. This is
        // NOT the official test, which must run in Roblox (r.sunc.io).
        const SuncProbe probe = probe_sunc(nullptr);
        json::Value sunc = json::Value::object();
        sunc["pass"] = probe.pass;
        sunc["total"] = probe.total;
        sunc["missing"] = static_cast<int>(probe.missing.size());
        sunc["line"] = "sUNC: " + std::to_string(probe.pass) + " of " +
                       std::to_string(probe.total) +
                       " documented names callable in the sandbox; official test must run in "
                       "Roblox (r.sunc.io)";
        root["sunc"] = std::move(sunc);
    }
    root["player_context"] = player_context_;
    return json::dump(root, true);
}

int SandboxRuntime::identity() const { return identity_; }

bool SandboxRuntime::run_chunk(std::string_view source, std::string& error) {
    if (!state_) {
        error = "sandbox is not initialized";
        return false;
    }
    lua_CompileOptions options{};
    // Level 1 keeps line info, so debug.getstack(level, 0) returns the line.
    options.debugLevel = 1;
    size_t bytecode_size = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &options, &bytecode_size);
    if (!bytecode) {
        error = "Luau compiler ran out of memory";
        return false;
    }

    lua_settop(state_, 0);
    lua_pushcfunction(state_, &traceback, "traceback");
    const int load = luau_load(state_, "=caesium", bytecode, bytecode_size, 0);
    std::free(bytecode);
    if (load != 0) {
        error = stack_string(state_);
        lua_settop(state_, 0);
        return false;
    }
    const int call = lua_pcall(state_, 0, 0, 1);
    if (call != 0) {
        error = stack_string(state_);
        lua_settop(state_, 0);
        return false;
    }
    lua_settop(state_, 0);
    error.clear();
    return true;
}

void SandboxRuntime::flush_tasks() {
    if (!state_ || !tasks_ready_) return;
    lua_settop(state_, 0);
    lua_getfield(state_, LUA_REGISTRYINDEX, "caesium.task_queue");
    if (!lua_istable(state_, -1)) {
        lua_settop(state_, 0);
        return;
    }
    const int scheduled = lua_objlen(state_, -1);
    const int limit = scheduled < kMaxTaskSteps ? scheduled : kMaxTaskSteps;

    for (int index = 1; index <= limit; ++index) {
        lua_rawgeti(state_, -1, index);
        if (!lua_istable(state_, -1)) {
            lua_pop(state_, 1);
            continue;
        }
        const int task_index = lua_gettop(state_);
        const int slots = lua_objlen(state_, task_index);
        if (slots < 1) {
            lua_pop(state_, 1);
            continue;
        }
        lua_rawgeti(state_, task_index, 1);
        if (lua_type(state_, -1) != LUA_TFUNCTION) {
            lua_pop(state_, 2);
            continue;
        }
        const int arguments = slots - 1;
        for (int argument = 0; argument < arguments; ++argument) {
            lua_rawgeti(state_, task_index, argument + 2);
        }
        if (lua_pcall(state_, arguments, 0, 0) != 0) {
            const std::string message = stack_string(state_);
            emit("error", "deferred task: " + message);
        }
        lua_settop(state_, task_index);
        lua_pop(state_, 1);
    }

    lua_newtable(state_);
    lua_setfield(state_, LUA_REGISTRYINDEX, "caesium.task_queue");
    lua_pushinteger(state_, 0);
    lua_setfield(state_, LUA_REGISTRYINDEX, "caesium.task_count");
    lua_settop(state_, 0);
}

int SandboxRuntime::l_print(lua_State* state) {
    const std::string text = join_arguments(state);
    if (g_runtime) g_runtime->emit("print", text);
    return 0;
}

int SandboxRuntime::l_warn(lua_State* state) {
    const std::string text = join_arguments(state);
    if (g_runtime) g_runtime->emit("warn", text);
    return 0;
}

int SandboxRuntime::l_http_get(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    if (g_runtime->identity_ < 7) {
        luaL_error(state,
                   "HttpGet requires identity 7 or higher (current %d); call setidentity(7)",
                   g_runtime->identity_);
    }
    size_t length = 0;
    const char* url = luaL_checklstring(state, 1, &length);
    const std::wstring wide = utf8_to_wide(std::string_view(url, length));
    if (wide.empty()) {
        lua_pushnil(state);
        lua_pushstring(state, "URL is not valid UTF-8");
        return 2;
    }
    const auto response = http::get(wide);
    if (!response.ok) {
        lua_pushnil(state);
        lua_pushlstring(state, response.error.data(), response.error.size());
        return 2;
    }
    lua_pushlstring(state, response.body.data(), response.body.size());
    return 1;
}

int SandboxRuntime::l_http_post(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    if (g_runtime->identity_ < 7) {
        luaL_error(state,
                   "HttpPost requires identity 7 or higher (current %d); call setidentity(7)",
                   g_runtime->identity_);
    }
    size_t url_length = 0;
    const char* url = luaL_checklstring(state, 1, &url_length);
    size_t body_length = 0;
    const char* body = luaL_optlstring(state, 2, "", &body_length);
    std::vector<std::wstring> headers;
    if (lua_istable(state, 3)) {
        lua_pushnil(state);
        while (lua_next(state, 3) != 0) {
            if (lua_isstring(state, -2) && lua_isstring(state, -1)) {
                size_t key_length = 0, value_length = 0;
                const char* key = lua_tolstring(state, -2, &key_length);
                const char* value = lua_tolstring(state, -1, &value_length);
                if (key && value) {
                    std::wstring line = utf8_to_wide(std::string_view(key, key_length));
                    line += L": ";
                    line += utf8_to_wide(std::string_view(value, value_length));
                    headers.push_back(std::move(line));
                }
            }
            lua_pop(state, 1);
        }
    }
    const std::wstring wide = utf8_to_wide(std::string_view(url, url_length));
    if (wide.empty()) {
        lua_pushnil(state);
        lua_pushstring(state, "URL is not valid UTF-8");
        return 2;
    }
    const auto response = http::post(wide, std::string(body ? body : "", body_length), headers);
    if (!response.ok) {
        lua_pushnil(state);
        lua_pushlstring(state, response.error.data(), response.error.size());
        return 2;
    }
    lua_pushlstring(state, response.body.data(), response.body.size());
    return 1;
}

int SandboxRuntime::l_loadstring(lua_State* state) {
    if (!g_runtime || !g_runtime->state_) luaL_error(state, "sandbox is not initialized");
    size_t length = 0;
    const char* source = luaL_checklstring(state, 1, &length);
    size_t chunk_length = 0;
    const char* chunk = luaL_optlstring(state, 2, "=loadstring", &chunk_length);
    (void)chunk_length;

    lua_CompileOptions options{};
    size_t bytecode_size = 0;
    char* bytecode = luau_compile(source, length, &options, &bytecode_size);
    if (!bytecode) {
        lua_pushnil(state);
        lua_pushstring(state, "Luau compiler ran out of memory");
        return 2;
    }
    lua_State* live = state;
    const int load = luau_load(live, chunk, bytecode, bytecode_size, 0);
    std::free(bytecode);
    if (load != 0) {
        const std::string message = stack_string(live);
        lua_settop(live, 0);
        lua_pushnil(live);
        lua_pushlstring(live, message.data(), message.size());
        return 2;
    }
    return 1;
}

int SandboxRuntime::l_getgenv(lua_State* state) {
    lua_getfield(state, LUA_REGISTRYINDEX, "caesium.genv");
    // getgenv() is the shared table scripts write to. Reads fall back to the
    // global environment so executor helpers (cloneref, writefile, getgc, ...)
    // are reachable as getgenv().name, as sUNC scripts expect. Writes still
    // land in the shared table and survive across chunks.
    if (lua_getmetatable(state, -1) == 0) {
        lua_newtable(state);
        lua_pushvalue(state, LUA_GLOBALSINDEX);
        lua_setfield(state, -2, "__index");
        lua_setmetatable(state, -2);
    } else {
        lua_pop(state, 1);
    }
    return 1;
}

int SandboxRuntime::l_getrenv(lua_State* state) {
    lua_pushvalue(state, LUA_GLOBALSINDEX);
    return 1;
}

int SandboxRuntime::l_getidentity(lua_State* state) {
    lua_pushinteger(state, g_runtime ? g_runtime->identity_ : 0);
    return 1;
}

int SandboxRuntime::l_setidentity(lua_State* state) {
    if (!g_runtime) return 0;
    const double requested = luaL_optnumber(state, 1, g_runtime->identity_);
    int level = static_cast<int>(std::llround(requested));
    if (level < 0) level = 0;
    if (level > 8) level = 8;
    g_runtime->identity_ = level;
    return 0;
}

int SandboxRuntime::l_identifyexecutor(lua_State* state) {
    lua_pushstring(state, "Caesium");
    lua_pushstring(state, CAESIUM_VERSION);
    return 2;
}

int SandboxRuntime::l_task_wait(lua_State* state) {
    double seconds = luaL_optnumber(state, 1, 0.0);
    if (!std::isfinite(seconds) || seconds < 0.0) seconds = 0.0;
    if (seconds > 5.0) seconds = 5.0;
    std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(seconds * 1000.0)));
    lua_pushnumber(state, seconds);
    return 1;
}

int SandboxRuntime::l_task_spawn(lua_State* state) {
    luaL_checktype(state, 1, LUA_TFUNCTION);
    const int arguments = lua_gettop(state) - 1;
    if (arguments < 0) return 0;
    if (lua_pcall(state, arguments, 0, 0) != 0) {
        lua_error(state);
    }
    return 0;
}

int SandboxRuntime::l_task_defer(lua_State* state) {
    luaL_checktype(state, 1, LUA_TFUNCTION);
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    const int values = lua_gettop(state);

    lua_getfield(state, LUA_REGISTRYINDEX, "caesium.task_count");
    const int count = static_cast<int>(lua_tointeger(state, -1));
    lua_pop(state, 1);
    if (count >= kMaxTaskQueue) {
        luaL_error(state, "task queue is full (max %d)", kMaxTaskQueue);
    }

    lua_getfield(state, LUA_REGISTRYINDEX, "caesium.task_queue");
    if (!lua_istable(state, -1)) {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, LUA_REGISTRYINDEX, "caesium.task_queue");
    }

    lua_newtable(state);
    const int task_index = lua_gettop(state);
    for (int value = 1; value <= values; ++value) {
        lua_pushvalue(state, value);
        lua_rawseti(state, task_index, value);
    }
    lua_rawseti(state, -2, count + 1);

    lua_pushinteger(state, count + 1);
    lua_setfield(state, LUA_REGISTRYINDEX, "caesium.task_count");
    lua_settop(state, 0);
    return 0;
}

int SandboxRuntime::l_task_delay(lua_State* state) {
    // The sandbox has no scheduler clock: a delayed task joins the deferred
    // queue and runs after the main chunk, in insertion order.
    luaL_checktype(state, 2, LUA_TFUNCTION);
    lua_remove(state, 1);
    return l_task_defer(state);
}

// ---------------------------------------------------------------------------
// File API

bool SandboxRuntime::resolve_path(std::string_view relative, std::wstring& full,
                                  std::string& error) const {
    full.clear();
    if (relative.empty()) {
        error = "the path is empty";
        return false;
    }
    if (relative.size() > 512) {
        error = "the path exceeds 512 characters";
        return false;
    }
    if (relative.front() == '/' || relative.front() == '\\') {
        error = "paths are relative to the Caesium workspace folder";
        return false;
    }
    if (relative.size() >= 2 && relative[1] == ':') {
        error = "drive letters are not allowed";
        return false;
    }
    if (workspace_root_.empty()) {
        error = "the workspace folder is not ready";
        return false;
    }

    const std::wstring text = utf8_to_wide(relative);
    std::wstring joined = workspace_root_;
    std::wstring segment;
    for (size_t index = 0; index <= text.size(); ++index) {
        const wchar_t character = index < text.size() ? text[index] : L'/';
        if (character == L'/' || character == L'\\') {
            if (segment == L"..") {
                error = "parent traversal is not allowed";
                return false;
            }
            if (!segment.empty() && segment != L".") {
                // Win32 strips trailing dots and spaces from a segment, which
                // would turn "a." into "a" and defeat the checks above.
                if (segment.back() == L' ' || segment.back() == L'.') {
                    error = "a path segment ends with a space or a dot";
                    return false;
                }
                for (const wchar_t item : segment) {
                    if (item == L'<' || item == L'>' || item == L':' || item == L'"' ||
                        item == L'|' || item == L'?' || item == L'*' || item < 32) {
                        error = "the path contains a character Windows does not allow";
                        return false;
                    }
                }
                joined.push_back(L'\\');
                joined.append(segment);
            }
            segment.clear();
            continue;
        }
        segment.push_back(character);
    }
    full = joined;
    return true;
}

std::optional<std::string> SandboxRuntime::read_workspace_file(lua_State* state, const char* api,
                                                               std::string& chunk_name) {
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    chunk_name.assign(relative, length);
    std::wstring full;
    std::string error;
    if (!resolve_path(std::string_view(relative, length), full, error)) {
        luaL_error(state, "%s: %s", api, error.c_str());
    }
    std::error_code code;
    if (!std::filesystem::is_regular_file(std::filesystem::path(full), code)) {
        luaL_error(state, "%s: %s does not exist or is not a file", api, chunk_name.c_str());
    }
    const auto size = std::filesystem::file_size(std::filesystem::path(full), code);
    if (code) luaL_error(state, "%s: could not measure %s", api, chunk_name.c_str());
    if (size > kMaxFileBytes) {
        luaL_error(state, "%s: %s exceeds the %d MiB file cap", api, chunk_name.c_str(),
                   static_cast<int>(kMaxFileBytes >> 20));
    }
    std::ifstream file(std::filesystem::path(full), std::ios::binary);
    if (!file) luaL_error(state, "%s: could not open %s", api, chunk_name.c_str());
    std::string data(static_cast<size_t>(size), '\0');
    if (size != 0) file.read(data.data(), static_cast<std::streamsize>(size));
    if (!file) luaL_error(state, "%s: could not read %s", api, chunk_name.c_str());
    return data;
}

int SandboxRuntime::write_file(lua_State* state, const char* api, bool append) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    size_t path_length = 0;
    const char* relative = luaL_checklstring(state, 1, &path_length);
    size_t data_length = 0;
    const char* data = luaL_checklstring(state, 2, &data_length);
    if (data_length > kMaxFileBytes) {
        luaL_error(state, "%s: data exceeds the %d MiB file cap", api,
                   static_cast<int>(kMaxFileBytes >> 20));
    }
    std::wstring full;
    std::string error;
    if (!g_runtime->resolve_path(std::string_view(relative, path_length), full, error)) {
        luaL_error(state, "%s: %s", api, error.c_str());
    }
    const std::filesystem::path target(full);
    std::error_code code;
    if (std::filesystem::is_directory(target, code)) {
        luaL_error(state, "%s: %.*s is a folder", api, static_cast<int>(path_length), relative);
    }
    std::filesystem::create_directories(target.parent_path(), code);
    std::ofstream file(target, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!file) {
        luaL_error(state, "%s: could not open %.*s for writing", api,
                   static_cast<int>(path_length), relative);
    }
    if (data_length != 0) file.write(data, static_cast<std::streamsize>(data_length));
    file.flush();
    if (!file) {
        luaL_error(state, "%s: writing %.*s failed", api, static_cast<int>(path_length), relative);
    }
    return 0;
}

int SandboxRuntime::l_writefile(lua_State* state) {
    return write_file(state, "writefile", false);
}

int SandboxRuntime::l_appendfile(lua_State* state) {
    return write_file(state, "appendfile", true);
}

int SandboxRuntime::l_readfile(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    std::string chunk_name;
    const auto data = g_runtime->read_workspace_file(state, "readfile", chunk_name);
    lua_pushlstring(state, data->data(), data->size());
    return 1;
}

int SandboxRuntime::l_isfile(lua_State* state) {
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    bool exists = false;
    if (g_runtime && g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        std::error_code code;
        exists = std::filesystem::is_regular_file(std::filesystem::path(full), code) && !code;
    }
    lua_pushboolean(state, exists ? 1 : 0);
    return 1;
}

int SandboxRuntime::l_isfolder(lua_State* state) {
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    bool exists = false;
    if (g_runtime && g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        std::error_code code;
        exists = std::filesystem::is_directory(std::filesystem::path(full), code) && !code;
    }
    lua_pushboolean(state, exists ? 1 : 0);
    return 1;
}

int SandboxRuntime::l_listfiles(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    if (!g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        luaL_error(state, "listfiles: %s", error.c_str());
    }
    std::error_code code;
    const std::filesystem::path folder(full);
    if (!std::filesystem::is_directory(folder, code) || code) {
        luaL_error(state, "listfiles: %.*s is not a folder", static_cast<int>(length), relative);
    }

    // UNC expects entries prefixed with the argument, so listfiles("lib")
    // yields "lib/a.lua" and listfiles(".") yields "a.lua".
    std::string prefix(relative, length);
    std::replace(prefix.begin(), prefix.end(), '\\', '/');
    while (prefix.size() > 1 && prefix.back() == '/') prefix.pop_back();
    if (prefix == ".") prefix.clear();

    std::vector<std::string> names;
    std::filesystem::directory_iterator it(folder, code);
    const std::filesystem::directory_iterator end;
    while (!code && it != end) {
        names.push_back(utf8_from_wide(it->path().filename().wstring()));
        it.increment(code);
    }
    if (code) luaL_error(state, "listfiles: could not read %s", prefix.c_str());
    std::sort(names.begin(), names.end());

    lua_createtable(state, static_cast<int>(names.size()), 0);
    int index = 0;
    for (const std::string& name : names) {
        const std::string entry = prefix.empty() ? name : prefix + "/" + name;
        lua_pushlstring(state, entry.data(), entry.size());
        lua_rawseti(state, -2, ++index);
    }
    return 1;
}

int SandboxRuntime::l_makefolder(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    if (!g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        luaL_error(state, "makefolder: %s", error.c_str());
    }
    const std::filesystem::path folder(full);
    std::error_code code;
    if (std::filesystem::exists(folder, code) && !std::filesystem::is_directory(folder, code)) {
        luaL_error(state, "makefolder: %.*s already exists as a file",
                   static_cast<int>(length), relative);
    }
    std::filesystem::create_directories(folder, code);
    if (code) {
        luaL_error(state, "makefolder: could not create %.*s (%s)", static_cast<int>(length),
                   relative, code.message().c_str());
    }
    return 0;
}

int SandboxRuntime::l_delfile(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    if (!g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        luaL_error(state, "delfile: %s", error.c_str());
    }
    const std::filesystem::path target(full);
    std::error_code code;
    if (std::filesystem::is_directory(target, code)) {
        luaL_error(state, "delfile: %.*s is a folder; use delfolder", static_cast<int>(length),
                   relative);
    }
    const bool removed = std::filesystem::remove(target, code);
    if (!removed || code) {
        luaL_error(state, "delfile: %.*s does not exist or is locked", static_cast<int>(length),
                   relative);
    }
    return 0;
}

int SandboxRuntime::l_delfolder(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    size_t length = 0;
    const char* relative = luaL_checklstring(state, 1, &length);
    std::wstring full;
    std::string error;
    if (!g_runtime->resolve_path(std::string_view(relative, length), full, error)) {
        luaL_error(state, "delfolder: %s", error.c_str());
    }
    if (full == g_runtime->workspace_root_) {
        luaL_error(state, "delfolder: the workspace root cannot be deleted");
    }
    const std::filesystem::path target(full);
    std::error_code code;
    if (!std::filesystem::is_directory(target, code) || code) {
        luaL_error(state, "delfolder: %.*s is not a folder", static_cast<int>(length), relative);
    }
    // Non-recursive on purpose: the UNC contract says delfolder only removes
    // an empty folder, and a recursive delete invites accidents.
    const bool removed = std::filesystem::remove(target, code);
    if (!removed || code) {
        luaL_error(state, "delfolder: %.*s is not empty or is locked", static_cast<int>(length),
                   relative);
    }
    return 0;
}

int SandboxRuntime::l_loadfile(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    std::string chunk_name;
    const auto data = g_runtime->read_workspace_file(state, "loadfile", chunk_name);
    std::string error;
    if (!compile_chunk(state, *data, "@" + chunk_name, error)) {
        lua_pushnil(state);
        lua_pushlstring(state, error.data(), error.size());
        return 2;
    }
    return 1;
}

int SandboxRuntime::l_dofile(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    std::string chunk_name;
    const auto data = g_runtime->read_workspace_file(state, "dofile", chunk_name);
    std::string error;
    if (!compile_chunk(state, *data, "@" + chunk_name, error)) {
        lua_pushlstring(state, error.data(), error.size());
        lua_error(state);
        return 0;
    }
    if (lua_pcall(state, 0, 0, 0) != 0) {
        std::string message = stack_string(state);
        message = "dofile(" + chunk_name + "): " + message;
        lua_pushlstring(state, message.data(), message.size());
        lua_error(state);
        return 0;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Host helpers

int SandboxRuntime::l_setclipboard(lua_State* state) {
    size_t length = 0;
    const char* text = luaL_checklstring(state, 1, &length);
    const std::wstring wide = utf8_to_wide(std::string_view(text, length));
    if (OpenClipboard(nullptr)) {
        if (EmptyClipboard()) {
            const size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
            HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (memory) {
                if (void* locked = GlobalLock(memory)) {
                    std::memcpy(locked, wide.c_str(), bytes);
                    GlobalUnlock(memory);
                    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) GlobalFree(memory);
                } else {
                    GlobalFree(memory);
                }
            }
        }
        CloseClipboard();
    }
    return 0;
}

int SandboxRuntime::l_tick(lua_State* state) {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const double seconds = std::chrono::duration<double>(now).count();
    lua_pushnumber(state, seconds);
    return 1;
}

int SandboxRuntime::l_checkcaller(lua_State* state) {
    // Every script in this sandbox is executor code; there is no game thread
    // to distinguish it from.
    lua_pushboolean(state, 1);
    return 1;
}

int SandboxRuntime::l_islclosure(lua_State* state) {
    const bool is_lua = lua_isfunction(state, 1) && !lua_iscfunction(state, 1);
    lua_pushboolean(state, is_lua ? 1 : 0);
    return 1;
}

int SandboxRuntime::l_newcclosure(lua_State* state) {
    // There is no C-call boundary to fake here: the function crosses the
    // boundary unchanged, so the wrapper returns it as-is.
    luaL_checktype(state, 1, LUA_TFUNCTION);
    lua_settop(state, 1);
    return 1;
}

int SandboxRuntime::l_request(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    if (g_runtime->identity_ < 7) {
        luaL_error(state,
                   "request requires identity 7 or higher (current %d); call setidentity(7)",
                   g_runtime->identity_);
    }
    luaL_checktype(state, 1, LUA_TTABLE);

    lua_getfield(state, 1, "Url");
    if (!lua_isstring(state, -1)) luaL_error(state, "request: Url must be a string");
    size_t url_length = 0;
    const char* url = lua_tolstring(state, -1, &url_length);
    std::string method = "GET";
    lua_getfield(state, 1, "Method");
    if (lua_isstring(state, -1)) {
        const char* value = lua_tostring(state, -1);
        if (value) method = value;
    }

    lua_createtable(state, 0, 5);
    const int response = lua_gettop(state);
    lua_pushboolean(state, 0);
    lua_setfield(state, response, "Success");
    lua_pushinteger(state, 0);
    lua_setfield(state, response, "StatusCode");
    lua_pushstring(state, "");
    lua_setfield(state, response, "StatusMessage");
    lua_newtable(state);
    lua_setfield(state, response, "Headers");
    lua_pushstring(state, "");
    lua_setfield(state, response, "Body");

    std::string upper = method;
    for (char& c : upper) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    if (upper != "GET" && upper != "POST") {
        const char* message = "request: only GET and POST are supported in this build";
        lua_pushstring(state, message);
        lua_setfield(state, response, "StatusMessage");
        return 1;
    }

    const std::wstring wide = utf8_to_wide(std::string_view(url, url_length));
    if (wide.empty()) {
        lua_pushstring(state, "request: Url is empty or not valid UTF-8");
        lua_setfield(state, response, "StatusMessage");
        return 1;
    }
    http::Response result;
    if (upper == "POST") {
        lua_getfield(state, 1, "Body");
        size_t body_length = 0;
        const char* body_text = lua_isstring(state, -1) ? lua_tolstring(state, -1, &body_length) : nullptr;
        std::string body(body_text ? body_text : "", body_text ? body_length : 0);
        lua_pop(state, 1);
        std::vector<std::wstring> headers;
        lua_getfield(state, 1, "Headers");
        if (lua_istable(state, -1)) {
            lua_pushnil(state);
            while (lua_next(state, -2) != 0) {
                if (lua_isstring(state, -2) && lua_isstring(state, -1)) {
                    size_t key_length = 0, value_length = 0;
                    const char* key = lua_tolstring(state, -2, &key_length);
                    const char* value = lua_tolstring(state, -1, &value_length);
                    if (key && value) {
                        std::wstring line = utf8_to_wide(std::string_view(key, key_length));
                        line += L": ";
                        line += utf8_to_wide(std::string_view(value, value_length));
                        headers.push_back(std::move(line));
                    }
                }
                lua_pop(state, 1);
            }
        }
        lua_pop(state, 1);
        result = http::post(wide, body, headers);
    } else {
        result = http::get(wide);
    }
    lua_pushboolean(state, result.ok ? 1 : 0);
    lua_setfield(state, response, "Success");
    lua_pushinteger(state, result.status);
    lua_setfield(state, response, "StatusCode");
    const std::string message = result.error.empty() ? "OK" : result.error;
    lua_pushlstring(state, message.data(), message.size());
    lua_setfield(state, response, "StatusMessage");
    lua_pushlstring(state, result.body.data(), result.body.size());
    lua_setfield(state, response, "Body");
    return 1;
}

int SandboxRuntime::l_rconsoleprint(lua_State* state) {
    if (g_runtime) g_runtime->emit("print", join_arguments(state));
    return 0;
}

int SandboxRuntime::l_rconsoleinfo(lua_State* state) {
    if (g_runtime) g_runtime->emit("info", join_arguments(state));
    return 0;
}

int SandboxRuntime::l_rconsolewarn(lua_State* state) {
    if (g_runtime) g_runtime->emit("warn", join_arguments(state));
    return 0;
}

int SandboxRuntime::l_rconsoleerr(lua_State* state) {
    if (g_runtime) g_runtime->emit("error", join_arguments(state));
    return 0;
}

int SandboxRuntime::l_rconsoleclear(lua_State*) {
    if (g_runtime) g_runtime->emit("clear", "");
    return 0;
}

int SandboxRuntime::l_rconsolecreate(lua_State*) {
    if (g_runtime) {
        g_runtime->console_created_ = true;
        g_runtime->console_visible_ = true;
    }
    return 0;
}

int SandboxRuntime::l_rconsoleshow(lua_State*) {
    if (g_runtime) {
        g_runtime->console_created_ = true;
        g_runtime->console_visible_ = true;
    }
    return 0;
}

int SandboxRuntime::l_rconsolehide(lua_State*) {
    if (g_runtime) g_runtime->console_visible_ = false;
    return 0;
}

int SandboxRuntime::l_rconsoledestroy(lua_State*) {
    if (g_runtime) {
        g_runtime->console_created_ = false;
        g_runtime->console_visible_ = false;
        g_runtime->console_name_ = "caesium";
    }
    return 0;
}

int SandboxRuntime::l_rconsolename(lua_State* state) {
    const char* name = luaL_optstring(state, 1, "caesium");
    if (g_runtime && name) g_runtime->console_name_ = name;
    return 0;
}

int SandboxRuntime::l_rconsoleinput(lua_State* state) {
    // The sandbox console has no interactive input: return an empty string so a
    // script that reads a line does not block; functions that need typed input
    // must run in the real executor console.
    lua_pushstring(state, "");
    return 1;
}

SandboxRuntime::SuncProbe SandboxRuntime::probe_sunc(std::string* report_path) const {
    SuncProbe probe;
    const auto& names = cae::sunc::names();
    probe.total = static_cast<int>(names.size());
    const std::string nl(1, (char)10);
    std::string report = "sUNC sandbox probe (documented names: " + std::to_string(probe.total) + ")" + nl;
    report += "pass = callable in the sandbox (function or table); missing = not implemented." + nl;
    report += "This is NOT the official sUNC test: the official script (https://script.sunc.io/) must run in Roblox and report to r.sunc.io." + nl + nl;
    for (const auto& name : names) {
        bool ok = false;
        if (state_) {
            const size_t split = name.find_first_of(":.");
            if (split == std::string::npos) {
                lua_getglobal(state_, name.c_str());
                const int type = lua_type(state_, -1);
                ok = type == LUA_TFUNCTION || type == LUA_TTABLE;
                lua_pop(state_, 1);
            } else {
                const std::string base = name.substr(0, split);
                const std::string field = name.substr(split + 1);
                lua_getglobal(state_, base.c_str());
                if (lua_istable(state_, -1)) {
                    lua_getfield(state_, -1, field.c_str());
                    const int type = lua_type(state_, -1);
                    ok = type == LUA_TFUNCTION || type == LUA_TTABLE;
                    lua_pop(state_, 1);
                }
                lua_pop(state_, 1);
            }
        }
        if (ok) {
            ++probe.pass;
            report += "[pass] " + name + nl;
        } else {
            probe.missing.push_back(name);
            report += "[missing] " + name + nl;
        }
    }
    report += nl + "summary: " + std::to_string(probe.pass) + " of " + std::to_string(probe.total) + " callable in the sandbox, " + std::to_string(probe.missing.size()) + " missing" + nl;
    if (report_path) {
        std::wstring path = paths::join(paths::app_data_directory(), L"sunc_report.txt");
        if (!report_path->empty()) path = utf8_to_wide(*report_path);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (out) out << report;
    }
    probe.report = std::move(report);
    return probe;
}

int SandboxRuntime::l_sunc_report(lua_State* state) {
    if (!g_runtime) luaL_error(state, "sandbox is not initialized");
    std::string write_flag;
    const SuncProbe probe = g_runtime->probe_sunc(&write_flag);
    const std::string summary = "sUNC: " + std::to_string(probe.pass) + " of " +
                                std::to_string(probe.total) + " documented names callable in the "
                                "sandbox; official test must run in Roblox (r.sunc.io)";
    lua_pushlstring(state, probe.report.data(), probe.report.size());
    lua_pushlstring(state, summary.data(), summary.size());
    return 2;
}

void SandboxRuntime::apply_player_context(long long place_id, long long game_id,
                                          const std::string& player_name, long long user_id) {
    std::lock_guard lock(mutex_);
    if (!state_) return;
    lua_getglobal(state_, "game");
    if (lua_istable(state_, -1)) {
        lua_pushnumber(state_, static_cast<double>(place_id));
        lua_setfield(state_, -2, "PlaceId");
        lua_pushnumber(state_, static_cast<double>(game_id));
        lua_setfield(state_, -2, "GameId");
    }
    lua_pop(state_, 1);
    lua_getglobal(state_, "Players");
    if (lua_istable(state_, -1)) {
        lua_getfield(state_, -1, "LocalPlayer");
        if (lua_istable(state_, -1)) {
            const std::string label = player_name.empty() ? "Player" : player_name;
            lua_pushlstring(state_, label.data(), label.size());
            lua_setfield(state_, -2, "Name");
            lua_pushlstring(state_, label.data(), label.size());
            lua_setfield(state_, -2, "DisplayName");
            lua_pushnumber(state_, static_cast<double>(user_id));
            lua_setfield(state_, -2, "UserId");
        }
        lua_pop(state_, 1);
    }
    lua_pop(state_, 1);
    player_context_ = true;
}

} // namespace cae
