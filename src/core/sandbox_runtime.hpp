#pragma once

#include "core/types.hpp"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace cae {

// A Luau runtime that behaves like the executor surface a script expects:
// print/warn routing, getgenv/getrenv, loadstring, identity levels, a task
// queue, real HTTP, a workspace-scoped file API and a small game/Instance
// stub. It is the offline target the workspace attaches to, and the
// integration tests run through it.
class SandboxRuntime {
public:
    using LogSink = std::function<void(std::string_view level, std::string_view text)>;

    ~SandboxRuntime();

    bool initialize(LogSink sink, std::string& error);
    ExecResult execute(std::string_view source);
    std::string describe() const;
    void close();

    // Runs the documented sUNC names against the live global table and returns
    // the honest report: `pass` = callable here, `missing` = not implemented.
    // Writes the report to %APPDATA%\Caesium\sunc_report.txt when `path` is set.
    struct SuncProbe {
        int pass = 0;
        int total = 0;
        std::vector<std::string> missing;
        std::string report;
    };
    SuncProbe probe_sunc(std::string* report_path) const;

    // Seeds the sandbox DataModel with values read from the live player so a
    // script's game.PlaceId / game.GameId / LocalPlayer match the real game.
    void apply_player_context(long long place_id, long long game_id, const std::string& player_name,
                              long long user_id);

    int identity() const;
    void emit(std::string_view level, std::string_view text);

    static constexpr int kMaxTaskQueue = 64;

private:
    static int l_print(lua_State* state);
    static int l_warn(lua_State* state);
    static int l_http_get(lua_State* state);
    static int l_http_post(lua_State* state);
    static int l_sunc_report(lua_State* state);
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

    // File API. Every path resolves under the sandbox workspace folder; the
    // resolver rejects absolute paths, drive letters and ".." segments.
    static int l_writefile(lua_State* state);
    static int l_appendfile(lua_State* state);
    static int l_readfile(lua_State* state);
    static int l_isfile(lua_State* state);
    static int l_isfolder(lua_State* state);
    static int l_listfiles(lua_State* state);
    static int l_makefolder(lua_State* state);
    static int l_delfile(lua_State* state);
    static int l_delfolder(lua_State* state);
    static int l_loadfile(lua_State* state);
    static int l_dofile(lua_State* state);

    // Host helpers that need no engine internals.
    static int l_setclipboard(lua_State* state);
    static int l_tick(lua_State* state);
    static int l_checkcaller(lua_State* state);
    static int l_islclosure(lua_State* state);
    static int l_newcclosure(lua_State* state);
    static int l_request(lua_State* state);
    static int l_rconsoleprint(lua_State* state);
    static int l_rconsoleinfo(lua_State* state);
    static int l_rconsolewarn(lua_State* state);
    static int l_rconsoleerr(lua_State* state);
    static int l_rconsoleclear(lua_State* state);
    static int l_rconsolecreate(lua_State* state);
    static int l_rconsoleshow(lua_State* state);
    static int l_rconsolehide(lua_State* state);
    static int l_rconsoledestroy(lua_State* state);
    static int l_rconsolename(lua_State* state);
    static int l_rconsoleinput(lua_State* state);

    bool run_chunk(std::string_view source, std::string& error);
    void flush_tasks();
    bool resolve_path(std::string_view relative, std::wstring& full, std::string& error) const;
    static int write_file(lua_State* state, const char* api, bool append);
    std::optional<std::string> read_workspace_file(lua_State* state, const char* api,
                                                   std::string& chunk_name);

    lua_State* state_ = nullptr;
    LogSink sink_;
    mutable std::mutex mutex_;
    // Scripts run at executor identity 7 like in the common executors, so
    // HttpGet/request work out of the box; setidentity(2) drops to the game
    // level, where the HTTP helpers refuse.
    int identity_ = 7;
    bool tasks_ready_ = false;
    std::wstring workspace_root_;
    // rconsole* window state: the sandbox console shares the workspace output,
    // so create/show/hide/destroy only track state and never open a window.
    std::string console_name_ = "caesium";
    bool console_created_ = false;
    bool console_visible_ = false;
    bool player_context_ = false;
};

} // namespace cae
