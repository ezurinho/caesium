#include "core/sandbox_runtime.hpp"

#include "common/http.hpp"
#include "common/json.hpp"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <lua.h>
#include <lualib.h>
#include <luacode.h>

namespace cae {

namespace {

SandboxRuntime* g_runtime = nullptr;

constexpr int kMaxTaskSteps = 64;

const char kBootstrap[] = R"LUA(
local function makeInstance(className)
    local children = {}
    local data = { Parent = nil }
    local object = { ClassName = className, Name = className }

    -- Parent is routed through the metatable so assigning it moves the
    -- instance between its old and new parent's child lists.
    setmetatable(object, {
        __index = function(_, key) return data[key] end,
        __newindex = function(_, key, value)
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
            else
                rawset(object, key, value)
            end
        end,
    })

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
    function object:WaitForChild(name) return self:FindFirstChild(name) end
    function object:IsA(name)
        if name == "Instance" or name == className then return true end
        if className == "Part" and (name == "BasePart" or name == "PVInstance") then
            return true
        end
        return false
    end
    function object:Destroy() self.Parent = nil end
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

    set_global(state_, "print", &SandboxRuntime::l_print);
    set_global(state_, "warn", &SandboxRuntime::l_warn);
    set_global(state_, "HttpGet", &SandboxRuntime::l_http_get);
    set_global(state_, "loadstring", &SandboxRuntime::l_loadstring);
    set_global(state_, "getgenv", &SandboxRuntime::l_getgenv);
    set_global(state_, "getrenv", &SandboxRuntime::l_getrenv);
    set_global(state_, "getidentity", &SandboxRuntime::l_getidentity);
    set_global(state_, "setidentity", &SandboxRuntime::l_setidentity);
    set_global(state_, "getthreadidentity", &SandboxRuntime::l_getidentity);
    set_global(state_, "setthreadidentity", &SandboxRuntime::l_setidentity);
    set_global(state_, "identifyexecutor", &SandboxRuntime::l_identifyexecutor);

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

    std::string bootstrap_error;
    if (!run_chunk(kBootstrap, bootstrap_error)) {
        error = "sandbox bootstrap failed: " + bootstrap_error;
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
    json::Value root = json::Value::object();
    root["mode"] = "sandbox";
    root["luau"] = "0.750";
    root["identity"] = identity_;
    root["max_script_bytes"] = 1024 * 1024;
    json::Value api = json::Value::array();
    for (const char* name : {"print", "warn", "HttpGet", "loadstring", "getgenv", "getrenv",
                             "getidentity", "setidentity", "identifyexecutor", "task.wait",
                             "task.spawn", "task.defer", "task.delay", "game", "workspace",
                             "Instance"}) {
        api.push_back(name);
    }
    root["api"] = std::move(api);
    return json::dump(root, true);
}

int SandboxRuntime::identity() const { return identity_; }

bool SandboxRuntime::run_chunk(std::string_view source, std::string& error) {
    if (!state_) {
        error = "sandbox is not initialized";
        return false;
    }
    lua_CompileOptions options{};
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

} // namespace cae
