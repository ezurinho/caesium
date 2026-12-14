#pragma once

#include "core/types.hpp"

#include <functional>
#include <mutex>
#include <string>
#include <string_view>

struct lua_State;

namespace cae {

// A Luau runtime that behaves like the executor surface a script expects:
// print/warn routing, getgenv/getrenv, loadstring, identity levels, a task
// queue, real HTTP and a small game/Instance stub. It is the offline target
// the workspace attaches to, and the integration test runs through it.
class SandboxRuntime {
public:
    using LogSink = std::function<void(std::string_view level, std::string_view text)>;

    ~SandboxRuntime();

    bool initialize(LogSink sink, std::string& error);
    ExecResult execute(std::string_view source);
    std::string describe() const;
    void close();

    int identity() const;
    void emit(std::string_view level, std::string_view text);

    static constexpr int kMaxTaskQueue = 64;

private:
    static int l_print(lua_State* state);
    static int l_warn(lua_State* state);
    static int l_http_get(lua_State* state);
    static int l_loadstring(lua_State* state);
    static int l_getgenv(lua_State* state);
    static int l_getrenv(lua_State* state);
    static int l_getidentity(lua_State* state);
    static int l_setidentity(lua_State* state);
    static int l_identifyexecutor(lua_State* state);
    static int l_task_wait(lua_State* state);
    static int l_task_spawn(lua_State* state);
    static int l_task_defer(lua_State* state);
    static int l_task_delay(lua_State* state);

    bool run_chunk(std::string_view source, std::string& error);
    void flush_tasks();

    lua_State* state_ = nullptr;
    LogSink sink_;
    std::mutex mutex_;
    int identity_ = 2;
    bool tasks_ready_ = false;
};

} // namespace cae
