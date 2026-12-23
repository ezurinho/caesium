#include "harness.hpp"

#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/pipe.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

using namespace cae;

namespace {

using StartFn = int (*)();
using ShutdownFn = void (*)();

struct Core {
    HMODULE module = nullptr;
    StartFn start = nullptr;
    ShutdownFn shutdown = nullptr;
};

Core load_core() {
    Core core;
    core.module = LoadLibraryW(L"caesium-core.dll");
    if (!core.module) return core;
    core.start = reinterpret_cast<StartFn>(
        reinterpret_cast<void*>(GetProcAddress(core.module, "CaesiumStart")));
    core.shutdown = reinterpret_cast<ShutdownFn>(
        reinterpret_cast<void*>(GetProcAddress(core.module, "CaesiumShutdown")));
    return core;
}

bool send(HANDLE pipe, proto::MessageType type, std::string_view body) {
    return pipe::write_all(pipe, proto::encode(type, body));
}

std::optional<proto::Frame> wait_frame(HANDLE pipe, proto::Reader& reader, int timeout_ms) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    std::vector<char> buffer(8192);
    std::string error;
    while (std::chrono::steady_clock::now() < deadline) {
        if (const auto frame = reader.next()) return frame;
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) return std::nullopt;
        if (available == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        DWORD read = 0;
        if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            return std::nullopt;
        }
        if (read == 0) return std::nullopt;
        if (!reader.feed(buffer.data(), read, error)) return std::nullopt;
    }
    return std::nullopt;
}

struct Exchange {
    bool got_result = false;
    json::Value result;
    std::vector<std::string> logs;
};

Exchange run_script(HANDLE pipe, proto::Reader& reader, std::string_view script, int timeout_ms) {
    Exchange exchange;
    if (!send(pipe, proto::MessageType::Execute, script)) return exchange;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (!exchange.got_result && std::chrono::steady_clock::now() < deadline) {
        const auto frame = wait_frame(pipe, reader, 5000);
        if (!frame) break;
        if (frame->type == proto::MessageType::Log) {
            std::string error;
            const auto parsed = json::parse(frame->body, error);
            if (parsed) {
                exchange.logs.push_back(parsed->find("text") ? parsed->find("text")->as_string()
                                                              : "");
            }
        } else if (frame->type == proto::MessageType::Result) {
            std::string error;
            const auto parsed = json::parse(frame->body, error);
            if (parsed) exchange.result = *parsed;
            exchange.got_result = true;
        } else if (frame->type == proto::MessageType::Error) {
            exchange.got_result = true;
            exchange.result = json::Value::object();
            exchange.result["ok"] = false;
            exchange.result["error"] = frame->body;
        }
    }
    return exchange;
}

bool contains(const std::vector<std::string>& logs, std::string_view needle) {
    for (const auto& line : logs) {
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

struct Drained {
    bool got_result = false;
    json::Value result;
    std::vector<std::string> logs;
};

// Asks the core to wait until background script threads finish (or the
// timeout passes) and collects the log lines they printed on the way.
Drained drain(HANDLE pipe, proto::Reader& reader, int timeout_ms) {
    Drained out;
    if (!send(pipe, proto::MessageType::Drain, std::to_string(timeout_ms))) return out;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms + 3000);
    while (!out.got_result && std::chrono::steady_clock::now() < deadline) {
        const auto frame = wait_frame(pipe, reader, 5000);
        if (!frame) break;
        if (frame->type == proto::MessageType::Log) {
            std::string error;
            const auto parsed = json::parse(frame->body, error);
            if (parsed) {
                out.logs.push_back(parsed->find("text") ? parsed->find("text")->as_string() : "");
            }
        } else if (frame->type == proto::MessageType::Result) {
            std::string error;
            const auto parsed = json::parse(frame->body, error);
            if (parsed) out.result = *parsed;
            out.got_result = true;
        } else if (frame->type == proto::MessageType::Error) {
            out.got_result = true;
            out.result = json::Value::object();
            out.result["ok"] = false;
            out.result["error"] = frame->body;
        }
    }
    return out;
}

} // namespace

TEST(core_sandbox_runs_luau_and_speaks_the_protocol) {
    const uint32_t self_pid = static_cast<uint32_t>(GetCurrentProcessId());
    const std::string token = pipe::make_token();
    CHECK(!token.empty());
    std::string token_error;
    CHECK(pipe::write_token_file(self_pid, token, token_error));
    struct TokenCleanup {
        uint32_t pid = 0;
        ~TokenCleanup() { pipe::remove_token_file(pid); }
    } token_cleanup{self_pid};

    const Core core = load_core();
    CHECK(core.module != nullptr);
    CHECK(core.start != nullptr);
    if (!core.start) {
        if (core.module) FreeLibrary(core.module);
        return;
    }

    const int started = core.start();
    // DllMain already booted the engine when the library loaded; the explicit
    // call is idempotent and returns 0 in that case.
    CHECK(started == 1 || started == 0);
    if (started == 0 && !core.shutdown) {
        FreeLibrary(core.module);
        return;
    }

    const std::wstring name = pipe::name_for(L"workspace", self_pid);
    DWORD error = 0;

    // A client with the wrong token, and one that skips Auth, are both
    // rejected. The pipe stays usable for the real host.
    const auto rejected = [&](proto::MessageType type, std::string_view body) {
        HANDLE bad = pipe::connect(name, 8000, &error);
        CHECK(pipe::valid(bad));
        if (!pipe::valid(bad)) return;
        CHECK(pipe::write_all(bad, proto::encode(type, body)));
        proto::Reader bad_reader;
        const auto reply = wait_frame(bad, bad_reader, 3000);
        CHECK(!reply || reply->type == proto::MessageType::Error);
        pipe::close(bad);
    };
    rejected(proto::MessageType::Auth, "wrong-token");
    rejected(proto::MessageType::Execute, "print('nope')");

    HANDLE pipe = pipe::connect(name, 8000, &error);
    CHECK(pipe::valid(pipe));
    if (!pipe::valid(pipe)) {
        if (core.shutdown) core.shutdown();
        FreeLibrary(core.module);
        return;
    }
    CHECK(send(pipe, proto::MessageType::Auth, token));

    proto::Reader reader;
    const auto hello = wait_frame(pipe, reader, 8000);
    CHECK(hello.has_value());
    CHECK(hello && hello->type == proto::MessageType::Hello);
    if (hello) {
        std::string parse_error;
        const auto body = json::parse(hello->body, parse_error);
        CHECK(body.has_value());
        if (body) {
            CHECK(body->find("mode") && body->find("mode")->as_string() == "sandbox");
            CHECK(body->find("version") && !body->find("version")->as_string().empty());
        }
    }

    const auto first = run_script(
        pipe, reader,
        R"LUA_HOOK(
local answer = 41 + 1
print("answer=" .. answer)
warn("warming")
task.spawn(function() print("spawned") end)
task.defer(function() print("deferred") end)


)LUA_HOOK",        8000);
    CHECK(first.got_result);
    CHECK(first.result.is_object());
    CHECK(first.result.find("ok") && first.result.find("ok")->as_bool());
    CHECK(contains(first.logs, "answer=42"));
    CHECK(contains(first.logs, "spawned"));
    CHECK(contains(first.logs, "deferred"));

    const auto second = run_script(pipe, reader, "print('still alive'); return 5", 5000);
    CHECK(second.got_result);
    CHECK(second.result.find("ok") && second.result.find("ok")->as_bool());
    CHECK(contains(second.logs, "still alive"));

    const auto instances = run_script(
        pipe, reader,
        R"LUA_HOOK(
local part = Instance.new("Part")
part.Name = "TestPart"
part.Parent = workspace
print("full", part:GetFullName())
print("children", #workspace:GetChildren())
print("base", part:IsA("BasePart"), "instance", part:IsA("Instance"))
part:Destroy()
print("after", #workspace:GetChildren())


)LUA_HOOK",        5000);
    CHECK(instances.got_result);
    CHECK(instances.result.find("ok") && instances.result.find("ok")->as_bool());
    CHECK(contains(instances.logs, "full Workspace.TestPart"));
    CHECK(contains(instances.logs, "children 1"));
    CHECK(contains(instances.logs, "base true instance true"));
    CHECK(contains(instances.logs, "after 0"));

    // Executor helpers on the sandbox instances: cloneref/compareinstances,
    // readonly guard, registry lists, gethui, signals (Changed, property,
    // ChildAdded, BindableEvent) and the teleport/fps/touch helpers.
    const auto unc = run_script(
        pipe, reader,
        R"LUA_HOOK(
local folder = Instance.new("Folder")
local clone = cloneref(folder)
print("cloneref", compareinstances(folder, clone), clone.Name)
local changed = 0
local connection = folder.Changed:Connect(function(property) changed += 1 end)
folder.Name = "Renamed"
connection:Disconnect()
folder.Name = "Silent"
print("changed", changed, folder.Name, clone.Name)
local added = {}
local link = workspace.ChildAdded:Connect(function(child) table.insert(added, child.Name) end)
folder.Parent = workspace
link:Disconnect()
print("childadded", #added, added[1])
setreadonly(folder, true)
local guarded = pcall(function() folder.Name = "Blocked" end)
print("readonly", isreadonly(folder), guarded, folder.Name)
setreadonly(folder, false)
local destroyed = Instance.new("Part")
destroyed.Name = "Gone"
destroyed.Parent = workspace
destroyed:Destroy()
local count = 0
for _, item in ipairs(getinstances()) do
    if item.Name == "Gone" then count += 1 end
end
local nilCount = 0
for _, item in ipairs(getnilinstances()) do
    if item.Name == "Gone" then nilCount += 1 end
end
print("lists", count, nilCount)
print("hud", gethui():GetFullName(), getcallingscript() == nil)
queue_on_teleport("print('next')")
print("queued", #getqueuedscripts())
setfpscap(60)
print("fps", getfpscap())
firetouchinterest(folder, workspace, 0)
local event = Instance.new("BindableEvent")
local got = nil
event.Event:Connect(function(value) got = value end)
event.Event:Fire("hello")
local once = 0
event.Event:Once(function() once += 1 end)
event.Event:Fire("again")
event.Event:Fire("third")
print("event", got, once)
folder.Parent = nil
print("detached", folder:GetFullName())


)LUA_HOOK",        8000);
    CHECK(unc.got_result);
    CHECK(unc.result.find("ok") && unc.result.find("ok")->as_bool());
    CHECK(contains(unc.logs, "cloneref true Folder"));
    CHECK(contains(unc.logs, "changed 1 Silent Silent"));
    CHECK(contains(unc.logs, "childadded 1 Silent"));
    CHECK(contains(unc.logs, "readonly true false Silent"));
    CHECK(contains(unc.logs, "lists 0 0"));
    CHECK(contains(unc.logs, "hud CaesiumHud true"));
    CHECK(contains(unc.logs, "queued 1"));
    CHECK(contains(unc.logs, "fps 60"));
    CHECK(contains(unc.logs, "event third 1"));
    CHECK(contains(unc.logs, "detached Silent"));

    // Instance helpers: class lookups, ancestry, attribute signals and
    // ClearAllChildren work on the sandbox instance tables.
    const auto instance_helpers = run_script(
        pipe, reader,
        R"LUA_HOOK(
local holder = Instance.new("Folder")
local nested = Instance.new("Folder")
nested.Name = "Nested"
nested.Parent = holder
local part = Instance.new("Part")
part.Name = "Child"
part.Parent = nested
print("byclass", holder:FindFirstChildOfClass("Folder") == nested,
      holder:FindFirstChildOfClass("Part") == nil)
print("whichisa", nested:FindFirstChildWhichIsA("BasePart").Name,
      nested:FindFirstChildWhichIsA("Model") == nil)
print("descendant", part:IsDescendantOf(holder), part:IsDescendantOf(nested),
      nested:IsDescendantOf(part))
print("ancestors", part:IsAncestorOf(holder), holder:IsAncestorOf(part),
      part:FindFirstAncestor("Nested") == nested,
      part:FindFirstAncestorOfClass("Folder") == nested,
      part:FindFirstAncestorWhichIsA("Folder") == nested,
      part:FindFirstAncestorWhichIsA("BasePart") == nil,
      holder:FindFirstAncestor("Folder") == nil,
      part:FindFirstAncestorOfClass("Model") == nil)
local attributeHits = 0
local attributeLink = part:GetAttributeChangedSignal("Health"):Connect(function()
    attributeHits += 1
end)
part:SetAttribute("Health", 100)
attributeLink:Disconnect()
part:SetAttribute("Health", 50)
local attributes = part:GetAttributes()
print("attrs", attributeHits, part:GetAttribute("Health"), attributes.Health)
holder:ClearAllChildren()
print("cleared", #holder:GetChildren(), nested.Parent == nil, part.Parent == nested)
print("detached", nested:IsAncestorOf(part), holder:IsAncestorOf(part))
part:Destroy()
nested:Destroy()


)LUA_HOOK",        8000);
    CHECK(instance_helpers.got_result);
    CHECK(instance_helpers.result.find("ok") && instance_helpers.result.find("ok")->as_bool());
    CHECK(contains(instance_helpers.logs, "byclass true true"));
    CHECK(contains(instance_helpers.logs, "whichisa Child true"));
    CHECK(contains(instance_helpers.logs, "descendant true true false"));
    CHECK(contains(instance_helpers.logs,
                   "ancestors false true true true true true true true"));
    CHECK(contains(instance_helpers.logs, "attrs 1 50 50"));
    CHECK(contains(instance_helpers.logs, "cleared 0 true true"));
    CHECK(contains(instance_helpers.logs, "detached true false"));


    // sUNC connections on a live sandbox signal: getconnections returns the
    // real listener list (Function/Enabled/Disable/Enable/Disconnect),
    // Disable mutes the handler, Enable brings it back, Disconnect removes the
    // connection from the list, and firesignal calls the connected handlers
    // without going through the signal:Fire fan-out twice.
    const auto connections = run_script(
        pipe, reader,
        R"LUA_HOOK(
local folder = Instance.new("Folder")
local hits = {}
local link = folder.Changed:Connect(function(property) table.insert(hits, property) end)
local list = getconnections(folder.Changed)
print("connections", #list, type(list[1].Function), list[1].Enabled)
list[1]:Disable()
folder.Name = "silent"
print("disabled", #hits)
list[1]:Enable()
folder.Name = "loud"
print("enabled", #hits, hits[1])
firesignal(folder.Changed, "fired")
print("firesignal", #hits, hits[2])
link:Disconnect()
print("after disconnect", #getconnections(folder.Changed), #hits)

)LUA_HOOK",
        8000);
    CHECK(connections.got_result);
    CHECK(connections.result.find("ok") && connections.result.find("ok")->as_bool());
    CHECK(contains(connections.logs, "connections 1 function true"));
    CHECK(contains(connections.logs, "disabled 0"));
    CHECK(contains(connections.logs, "enabled 1 Name"));
    CHECK(contains(connections.logs, "firesignal 2 fired"));
    CHECK(contains(connections.logs, "after disconnect 0 2"));

    const auto broken = run_script(pipe, reader, "local x = ", 5000);
    CHECK(broken.got_result);
    CHECK(broken.result.find("ok") && !broken.result.find("ok")->as_bool());
    CHECK(broken.result.find("error") && !broken.result.find("error")->as_string().empty());

    const auto files = run_script(
        pipe, reader,
        R"LUA_HOOK(
local dir = "e2e-files"
if isfolder(dir) then
    for _, entry in ipairs(listfiles(dir)) do
        if isfile(entry) then delfile(entry) end
    end
end
makefolder(dir)
writefile(dir .. "/a.txt", "one")
appendfile(dir .. "/a.txt", "+two")
print("content=" .. readfile(dir .. "/a.txt"))
print("isfile=", isfile(dir .. "/a.txt"), "isfolder=", isfolder(dir), "missing=", isfile("e2e-missing.txt"))
writefile(dir .. "/m.lua", "return 7")
local chunk = loadfile(dir .. "/m.lua")
print("chunk=", chunk())
local entries = listfiles(dir)
table.sort(entries)
print("entries=" .. table.concat(entries, ","))
print("traversal=", not pcall(readfile, "../escape.txt"))
print("absolute=", not pcall(readfile, "C:/Windows/win.ini"))
print("dotdot=", not pcall(writefile, "e2e-files/../escape.txt", "x"))
print("delfile=", pcall(delfile, dir .. "/a.txt"), isfile(dir .. "/a.txt"))
delfile(dir .. "/m.lua")
print("delfolder=", pcall(delfolder, dir), isfolder(dir))
rconsoleerr("rconsole-line")


)LUA_HOOK",        8000);
    CHECK(files.got_result);
    CHECK(files.result.find("ok") && files.result.find("ok")->as_bool());
    CHECK(contains(files.logs, "content=one+two"));
    CHECK(contains(files.logs, "isfile= true isfolder= true missing= false"));
    CHECK(contains(files.logs, "chunk= 7"));
    CHECK(contains(files.logs, "entries=e2e-files/a.txt,e2e-files/m.lua"));
    CHECK(contains(files.logs, "traversal= true"));
    CHECK(contains(files.logs, "absolute= true"));
    CHECK(contains(files.logs, "dotdot= true"));
    CHECK(contains(files.logs, "delfile= true false"));
    CHECK(contains(files.logs, "delfolder= true false"));
    CHECK(contains(files.logs, "rconsole-line"));

    const auto request_guard = run_script(
        pipe, reader,
        R"LUA_HOOK(
setidentity(7)
local response = request({ Url = "https://example.com/", Method = "POST", Body = "x" })
print("post=", response.Success, response.StatusCode, response.StatusMessage)
setidentity(2)
local denied = pcall(request, { Url = "https://example.com/" })
print("denied=", denied)


)LUA_HOOK",        8000);
    CHECK(request_guard.got_result);
    CHECK(request_guard.result.find("ok") && request_guard.result.find("ok")->as_bool());
    CHECK(contains(request_guard.logs, "post= false 0"));
    CHECK(contains(request_guard.logs, "denied= false"));

    // Executor globals the popular scripts call: game:HttpGet (method on the
    // DataModel, not only the bare global), game.HttpGet, syn.request,
    // http_request, identifyexecutor and a default identity of 7.
    const auto methods = run_script(
        pipe, reader,
        R"LUA_HOOK(
setidentity(7)
print("ident", identifyexecutor(), getidentity())
print("gamehttp", type(game.HttpGet), type(game.HttpGetAsync), type(game.HttpPost))
print("synhttp", type(syn), type(syn.request), type(http_request), type(http_get))
print("gametype", type(game.GetService), game.ClassName)
local bad = pcall(function() return game:HttpGet("://not a url") end)
print("gameerr", type(bad))
)LUA_HOOK",
        5000);
    CHECK(methods.got_result);
    CHECK(contains(methods.logs, "ident Caesium "));
    CHECK(contains(methods.logs, " 7"));
    CHECK(contains(methods.logs, "gamehttp function function nil") ||
          contains(methods.logs, "gamehttp function function function"));
    CHECK(contains(methods.logs, "synhttp table function function function"));
    CHECK(contains(methods.logs, "gametype function DataModel"));
    CHECK(contains(methods.logs, "gameerr boolean"));

    // Scripts start at identity 7 (executor level); dropping to 2 makes HttpGet refuse.
    const auto denied = run_script(pipe, reader, "setidentity(2); HttpGet('https://example.com')", 5000);
    CHECK(denied.got_result);
    CHECK(denied.result.find("ok") && !denied.result.find("ok")->as_bool());
    const std::string denied_text =
        denied.result.find("error") ? denied.result.find("error")->as_string() : "";
    CHECK(denied_text.find("identity") != std::string::npos);

    const auto sunc = run_script(
        pipe, reader,
        R"LUA_HOOK(
print("api", type(hookfunction), type(clonefunction), type(getgc), type(base64encode))
local function target(a, b) return a + b end
print("plain", target(1, 2))
print("hash", type(getfunctionhash(target)))
print("isc", type(iscclosure(target)), type(newcclosure(target)))
print("b64", base64encode("hi"), base64decode("aGk="))
local bc = compilebytecode("return 7")
print("bytecode", type(bc), #bc > 0)
print("loadstring", loadstring("return 5")())
local mt = { __index = function() return 42 end }
local obj = setmetatable({}, mt)
print("rawmt", type(getrawmetatable(obj)), getrawmetatable(obj) == mt)
print("install", type(getconnections), type(firesignal), type(cloneref), type(getnamecallmethod))


)LUA_HOOK",        8000);
    CHECK(sunc.got_result);
    CHECK(contains(sunc.logs, "api function function function function"));
    CHECK(contains(sunc.logs, "plain 3"));
    CHECK(contains(sunc.logs, "isc boolean function"));
    CHECK(contains(sunc.logs, "hash string"));
    CHECK(contains(sunc.logs, "b64 aGk= hi"));
    CHECK(contains(sunc.logs, "bytecode string true"));
    CHECK(contains(sunc.logs, "loadstring 5"));
    CHECK(contains(sunc.logs, "rawmt table true"));
    CHECK(contains(sunc.logs, "install function function function function"));

    // 0.51.0: debug.getstack reads arguments and running locals, debug.setstack
    // writes a local, and getscriptfromthread maps a thread back to its script.
    const auto stack_probe = run_script(
        pipe, reader,
        R"LUA_HOOK(
local function f(a, b)
  local x = "local-x"
  local y = 42
  print("line", debug.getstack(1, 0) > 0)
  print("args", debug.getstack(1, 1), debug.getstack(1, 2))
  print("locals", debug.getstack(1, 3), debug.getstack(1, 4))
  debug.setstack(1, 4, 99)
  print("set", y)
  print("oob", debug.getstack(1, 50))
end
f("A", "B")
local s = { Name = "TestScript", Source = "return 1" }
local closure = getscriptclosure(s)
local co = coroutine.create(closure)
local got = getscriptfromthread(co)
print("fromthread", type(got), got and got.Name)
print("plain", getscriptfromthread(coroutine.create(function() end)))
)LUA_HOOK",
        8000);
    CHECK(stack_probe.got_result);
    CHECK(contains(stack_probe.logs, "line true"));
    CHECK(contains(stack_probe.logs, "args A B"));
    CHECK(contains(stack_probe.logs, "locals local-x 42"));
    CHECK(contains(stack_probe.logs, "set 99"));
    CHECK(contains(stack_probe.logs, "oob nil"));
    CHECK(contains(stack_probe.logs, "fromthread table TestScript"));
    CHECK(contains(stack_probe.logs, "plain nil"));

    // HttpPost / rconsole* and the sUNC report entry: names scripts expect on
    // real executors; the report is a presence probe, never the official test.
    const auto extra = run_script(
        pipe, reader,
        R"LUA_HOOK(
print("http", type(HttpPost), type(game.HttpPost), type(game.HttpPostAsync), type(HttpPostAsync))
print("rcon", type(rconsolecreate), type(rconsoleshow), type(rconsolehide), type(rconsolename), type(rconsoledestroy), type(rconsoleinput))
rconsolecreate(); rconsoleshow(); rconsolename("caesium"); rconsolehide(); rconsoledestroy()
print("rconinput", "[" .. rconsoleinput() .. "]")
local report, summary = __caesium_sunc_report()
print("sunc", type(report), type(summary))
print("sunc_has", report:find("game:HttpGet") ~= nil, summary:find("documented names callable") ~= nil)
print("place", game.PlaceId, game.JobId)
)LUA_HOOK", 8000);
    CHECK(extra.got_result);
    CHECK(contains(extra.logs, "http function function function function"));
    CHECK(contains(extra.logs, "rcon function function function function function function"));
    CHECK(contains(extra.logs, "rconinput []"));
    CHECK(contains(extra.logs, "sunc string string"));
    CHECK(contains(extra.logs, "sunc_has true true"));
    CHECK(contains(extra.logs, "place 0 caesium-sandbox"));

    // 0.103.0: the scheduler. task.wait yields the script thread instead of
    // blocking the engine; task.spawn runs until its first yield; task.delay
    // waits real time; task.defer runs at the end of the cycle; task.cancel
    // stops a waiting thread.
    const auto scheduler = run_script(
        pipe, reader,
        R"LUA_SCHED(
local order = {}
local function add(name) table.insert(order, name); print("order", name) end
add("main-start")
local spawned = task.spawn(function()
    add("spawn-start")
    local waited = task.wait(0.05)
    add("spawn-after-wait")
    print("waited", waited >= 0.04)
end)
print("spawn-thread", type(spawned), coroutine.status(spawned))
task.defer(function() add("defer") end)
local cancelled = task.delay(0.05, function() add("cancelled") end)
task.cancel(cancelled)
task.delay(0.08, function() add("delayed") end)
add("main-end")
print("order-now", table.concat(order, ","))
)LUA_SCHED",
        5000);
    CHECK(scheduler.got_result);
    CHECK(scheduler.result.find("ok") && scheduler.result.find("ok")->as_bool());
    CHECK(scheduler.result.find("pending") && scheduler.result.find("pending")->as_number() >= 2);
    CHECK(contains(scheduler.logs, "order main-start"));
    CHECK(contains(scheduler.logs, "order spawn-start"));
    CHECK(contains(scheduler.logs, "order main-end"));
    CHECK(contains(scheduler.logs, "order defer"));
    CHECK(contains(scheduler.logs, "spawn-thread thread suspended"));
    CHECK(contains(scheduler.logs, "order-now main-start,spawn-start,main-end"));
    const auto drained = drain(pipe, reader, 5000);
    CHECK(drained.got_result);
    CHECK(drained.result.find("pending") && drained.result.find("pending")->as_number() == 0);
    CHECK(contains(drained.logs, "order spawn-after-wait"));
    CHECK(contains(drained.logs, "waited true"));
    CHECK(contains(drained.logs, "order delayed"));
    CHECK(!contains(drained.logs, "order cancelled"));

    // A script that waits at top level returns its Result right away and
    // finishes in the background.
    const auto main_wait = run_script(
        pipe, reader,
        R"LUA_MAINWAIT(
print("main-wait-start")
local elapsed = task.wait(0.06)
print("main-wait-done", elapsed >= 0.05)
)LUA_MAINWAIT",
        5000);
    CHECK(main_wait.got_result);
    CHECK(main_wait.result.find("ok") && main_wait.result.find("ok")->as_bool());
    CHECK(main_wait.result.find("pending") && main_wait.result.find("pending")->as_number() == 1);
    CHECK(contains(main_wait.logs, "main-wait-start"));
    CHECK(!contains(main_wait.logs, "main-wait-done"));
    const auto main_drained = drain(pipe, reader, 5000);
    CHECK(main_drained.got_result);
    CHECK(main_drained.result.find("pending") &&
          main_drained.result.find("pending")->as_number() == 0);
    CHECK(contains(main_drained.logs, "main-wait-done true"));

    // task.wait inside coroutine.wrap and dofile yields to the scheduler too.
    const auto wrapped = run_script(
        pipe, reader,
        R"LUA_WRAP(
local hits = {}
local worker = coroutine.wrap(function()
    table.insert(hits, "start")
    task.wait(0.03)
    table.insert(hits, "after")
    print("wrap-done", table.concat(hits, ","))
end)
worker()
print("wrap-now", table.concat(hits, ","))
writefile("e2e-dofile-wait.lua", "task.wait(0.02)\nprint('dofile-waited')\n")
dofile("e2e-dofile-wait.lua")
print("dofile-returned")
)LUA_WRAP",
        5000);
    CHECK(wrapped.got_result);
    CHECK(wrapped.result.find("ok") && wrapped.result.find("ok")->as_bool());
    CHECK(contains(wrapped.logs, "wrap-now start"));
    const auto wrap_drained = drain(pipe, reader, 5000);
    CHECK(wrap_drained.got_result);
    CHECK(contains(wrap_drained.logs, "wrap-done start,after"));
    CHECK(contains(wrap_drained.logs, "dofile-waited"));
    CHECK(contains(wrap_drained.logs, "dofile-returned"));

    // Errors in spawned threads go to the output log; the caller keeps going
    // and the engine stays alive.
    const auto bg_error = run_script(
        pipe, reader,
        R"LUA_BGERR(
task.spawn(function() error("spawn-boom") end)
task.delay(0.01, function() error("bg-boom") end)
print("after-spawn-error")
local ok = pcall(task.cancel, coroutine.running())
print("cancel-self", ok)
)LUA_BGERR",
        5000);
    CHECK(bg_error.got_result);
    CHECK(bg_error.result.find("ok") && bg_error.result.find("ok")->as_bool());
    CHECK(contains(bg_error.logs, "after-spawn-error"));
    CHECK(contains(bg_error.logs, "cancel-self false"));
    CHECK(contains(bg_error.logs, "spawn-boom"));
    const auto bg_drained = drain(pipe, reader, 5000);
    CHECK(bg_drained.got_result);
    CHECK(contains(bg_drained.logs, "bg-boom"));
    const auto alive = run_script(pipe, reader, "print('still-alive')", 5000);
    CHECK(alive.got_result);
    CHECK(contains(alive.logs, "still-alive"));

    // 0.103.0: Roblox datatypes and Instance defaults in the sandbox.
    const auto types = run_script(
        pipe, reader,
        R"LUA_TYPES(
local a = Vector3.new(1, 2, 3)
local b = Vector3.new(4, 5, 6)
print("v3-add", tostring(a + b))
print("v3-mag", a.Magnitude == math.sqrt(14), a.Unit.Magnitude > 0.999)
print("v3-dot", a:Dot(b), a:Cross(Vector3.new(0, 1, 0)) == Vector3.new(-3, 0, 1))
print("v3-type", typeof(a), a == Vector3.new(1, 2, 3))
local cf = CFrame.lookAt(Vector3.new(0, 0, 0), Vector3.new(0, 0, -1))
print("cf-look", tostring(cf.LookVector), tostring(cf.RightVector), tostring(cf.UpVector))
local moved = CFrame.new(10, 0, 0) * Vector3.new(0, 0, -1)
print("cf-mul", tostring(moved))
local inv = cf:Inverse()
print("cf-inv", tostring(inv * Vector3.new(0, 0, -5)))
local rot = CFrame.fromEulerAnglesXYZ(0, math.pi / 2, 0)
print("cf-euler", tostring(rot.LookVector))
local rx, ry, rz = CFrame.fromEulerAnglesXYZ(0.1, 0.2, 0.3):ToEulerAnglesXYZ()
print("cf-round", math.abs(rx - 0.1) < 1e-6, math.abs(ry - 0.2) < 1e-6, math.abs(rz - 0.3) < 1e-6)
local c = Color3.fromRGB(255, 128, 0)
print("color", c.R == 1, math.abs(c.G - 128 / 255) < 1e-6, tostring(Color3.fromHex("#00ff00")))
local u = UDim2.new(0.5, 10, 1, 20)
print("udim2", u.X.Scale, u.X.Offset, u.Y.Scale, u.Y.Offset, tostring(UDim2.fromScale(1, 0.5)))
print("enum", Enum.KeyCode.E.Name, tostring(Enum.KeyCode.E), Enum.KeyCode.E == Enum.KeyCode.E, Enum.Material.Plastic ~= Enum.Material.Glass)
print("enum-items", #Enum.KeyCode:GetEnumItems() > 100)
local brick = BrickColor.new("Really red")
print("brick", brick.Name, brick.Number, brick.Color.R > 0.5)
local part = Instance.new("Part")
print("part-defaults", tostring(part.Size), tostring(part.Position), part.Anchored, part.Material == Enum.Material.Plastic)
part.Name = "Base"
local child = Instance.new("Part", part)
child.Name = "Child"
local copy = part:Clone()
print("clone", copy.Name, #copy:GetChildren(), copy:GetChildren()[1].Name, copy.Parent == nil)
print("isa", part:IsA("BasePart"), part:IsA("PVInstance"), part:IsA("Model"))
local rng1 = Random.new(42)
local rng2 = Random.new(42)
print("random", rng1:NextInteger(1, 100) == rng2:NextInteger(1, 100), rng1:NextNumber() >= 0 and rng1:NextNumber() < 1)
local list = {1, 2, 3, 4, 5}
Random.new(7):Shuffle(list)
table.sort(list)
print("shuffle", table.concat(list, ","))
print("ray", tostring(Ray.new(Vector3.new(0, 0, 0), Vector3.new(0, 0, -2)).Unit))
print("tween", TweenInfo.new(2).Time, NumberRange.new(1, 3).Max)
)LUA_TYPES",
        8000);
    CHECK(types.got_result);
    CHECK(types.result.find("ok") && types.result.find("ok")->as_bool());
    CHECK(contains(types.logs, "v3-add 5, 7, 9"));
    CHECK(contains(types.logs, "v3-mag true true"));
    CHECK(contains(types.logs, "v3-dot 32 true"));
    CHECK(contains(types.logs, "v3-type Vector3 true"));
    CHECK(contains(types.logs, "cf-look 0, 0, -1 1, 0, 0 0, 1, 0"));
    CHECK(contains(types.logs, "cf-mul 10, 0, -1"));
    CHECK(contains(types.logs, "cf-inv 0, 0, -5"));
    CHECK(contains(types.logs, "cf-euler -1, 0, 0"));
    CHECK(contains(types.logs, "cf-round true true true"));
    CHECK(contains(types.logs, "color true true 0, 1, 0"));
    CHECK(contains(types.logs, "udim2 0.5 10 1 20 {1, 0}, {0.5, 0}"));
    CHECK(contains(types.logs, "enum E Enum.KeyCode.E true true"));
    CHECK(contains(types.logs, "enum-items true"));
    CHECK(contains(types.logs, "brick Really red 1004 true"));
    CHECK(contains(types.logs, "part-defaults 4, 1, 2 0, 0, 0 false true"));
    CHECK(contains(types.logs, "clone Base 1 Child true"));
    CHECK(contains(types.logs, "isa true true false"));
    CHECK(contains(types.logs, "random true true"));
    CHECK(contains(types.logs, "shuffle 1,2,3,4,5"));
    CHECK(contains(types.logs, "ray 0, 0, -1"));
    CHECK(contains(types.logs, "tween 2 3"));

    // The sUNC test hooks a function and the hook stays linked through the
    // cached original/real closures (Luau then keeps them alive with barriers
    // this static VM does not emit). A later collector would walk those edges
    // after the chunk scope is gone, so the rest of the protocol check runs
    // first and the hooking check is the last script in this process.
    // The decompiler end to end: a fresh chunk compiles a function and the
    // sUNC disassemble/disassemble read the live prototype back to Luau.
    const auto decomp = run_script(
        pipe, reader,
        R"LUA_HOOK(
local function target(a, b) return a + b end
print("values", target(1, 2))
local listing = disassemble(target)
print("disasm", type(listing), listing ~= nil and #listing > 0)
local source = decompile(target)
print("decomp", type(source), source ~= nil and source:find("return", 1, true) ~= nil)


)LUA_HOOK",        8000);
    CHECK(decomp.got_result);
    CHECK(contains(decomp.logs, "values 3"));
    CHECK(contains(decomp.logs, "disasm string true"));
    CHECK(contains(decomp.logs, "decomp string true"));

    // Decompiler: if/else and while. A then-body that falls through to an
    // `else` holds a forward JUMP past the if's own end; a comparison jump
    // whose body ends in a backward jump to the same pc is a while loop.
    // Before this, the `if` block printed no `end`, no `else` branch, and a
    // while loop came out as an `if`.
    const auto control = run_script(
        pipe, reader,
        R"LUA_CTRL(
local function f_ifelse(a) local r = 0 if a > 0 then r = 1 else r = 2 end return r end
local function f_ifonly(a) local r = 0 if a > 0 then r = 1 end return r end
local function f_while(n) local s = 0 local i = 1 while i <= n do s = s + i i = i + 1 end return s end
local src_ifelse = decompile(f_ifelse)
local src_ifonly = decompile(f_ifonly)
local src_while = decompile(f_while)
print("ctrl-ifelse", src_ifelse ~= nil and src_ifelse:find("if", 1, true) ~= nil, src_ifelse ~= nil and src_ifelse:find("else", 1, true) ~= nil, src_ifelse ~= nil and src_ifelse:find("end", 1, true) ~= nil)
print("ctrl-ifonly", src_ifonly ~= nil and src_ifonly:find("if", 1, true) ~= nil, src_ifonly ~= nil and src_ifonly:find("else", 1, true) ~= nil, src_ifonly ~= nil and src_ifonly:find("end", 1, true) ~= nil)
print("ctrl-while", src_while ~= nil and src_while:find("while", 1, true) ~= nil, src_while ~= nil and src_while:find("do", 1, true) ~= nil, src_while ~= nil and src_while:find("end", 1, true) ~= nil)
)LUA_CTRL",
        8000);
    CHECK(control.got_result);
    CHECK(contains(control.logs, "ctrl-ifelse true true true"));
    CHECK(contains(control.logs, "ctrl-ifonly true false true"));
    CHECK(contains(control.logs, "ctrl-while true true true"));

    // Decompiler: for-loop headers, and getgenv() reaching the executor
    // helpers through its __index fallback to the global environment.
    const auto loops = run_script(
        pipe, reader,
        R"LUA_LOOPS(
local function f_num(a) local s = 0 for i = 1, a do s = s + i end return s end
local function f_step(a) local s = 0 for i = 1, a, 2 do s = s + i end return s end
local function f_gen(t) local s = 0 for k, v in pairs(t) do s = s + v end return s end
local src_num = decompile(f_num)
local src_step = decompile(f_step)
local src_gen = decompile(f_gen)
print("loop-num", src_num ~= nil and src_num:find("for i = 1, a do", 1, true) ~= nil)
print("loop-step", src_step ~= nil and src_step:find("for i = 1, a, 2 do", 1, true) ~= nil)
print("loop-gen", src_gen ~= nil and src_gen:find("for k, v in pairs(t) do", 1, true) ~= nil)
local g = getgenv()
print("genv", type(g.cloneref), type(g.writefile), type(g.hookfunction), type(g.getgc), type(g.pairs))
getgenv().GENV_MARK = 7
)LUA_LOOPS",
        8000);
    CHECK(loops.got_result);
    CHECK(contains(loops.logs, "loop-num true"));
    CHECK(contains(loops.logs, "loop-step true"));
    CHECK(contains(loops.logs, "loop-gen true"));
    CHECK(contains(loops.logs, "genv function function function function function"));
    const auto decomp2 = run_script(
        pipe, reader,
        R"LUA_DECOMP2(
local function f_while(n) local s = 0 local i = 1 while i <= n do s = s + i i = i + 1 end return s end
local function f_table() local t = { a = 1, b = 2 } t.c = 3 return t end
local function f_list() local t = { 10, 20, 30 } return t end
local function f_repeat(n) local i = 0 repeat i = i + 1 until i >= n return i end
local function f_method(obj, v) obj:Fire(v) return obj.Name end
local function f_closure(n) local function inner(x) return x + n end return inner end
local function f_call(t) local x = math.floor(t.x) print("x", x) return x end
local src_while = decompile(f_while)
local src_table = decompile(f_table)
local src_list = decompile(f_list)
local src_repeat = decompile(f_repeat)
local src_method = decompile(f_method)
local src_closure = decompile(f_closure)
local src_call = decompile(f_call)
print("dec-while", src_while ~= nil and src_while:find("local s = 0", 1, true) ~= nil and src_while:find("local i = 1", 1, true) ~= nil and src_while:find("while (i <= n) do", 1, true) ~= nil and src_while:find("s = (s + i)", 1, true) ~= nil)
print("dec-table", src_table ~= nil and src_table:find("local t = { a = 1, b = 2 }", 1, true) ~= nil and src_table:find("t.c = 3", 1, true) ~= nil)
print("dec-list", src_list ~= nil and src_list:find("local t = { 10, 20, 30 }", 1, true) ~= nil)
print("dec-repeat", src_repeat ~= nil and src_repeat:find("repeat", 1, true) ~= nil and src_repeat:find("until (n <= i)", 1, true) ~= nil)
print("dec-method", src_method ~= nil and src_method:find("obj:Fire(v)", 1, true) ~= nil and src_method:find("return obj.Name", 1, true) ~= nil)
print("dec-closure", src_closure ~= nil and src_closure:find("local inner = function(x)", 1, true) ~= nil and src_closure:find("return (x + n)", 1, true) ~= nil)
print("dec-call", src_call ~= nil and src_call:find("local x = math.floor(t.x)", 1, true) ~= nil and src_call:find('print("x", x)', 1, true) ~= nil)
)LUA_DECOMP2",
        8000);
    CHECK(decomp2.got_result);
    CHECK(contains(decomp2.logs, "dec-while true"));
    CHECK(contains(decomp2.logs, "dec-table true"));
    CHECK(contains(decomp2.logs, "dec-list true"));
    CHECK(contains(decomp2.logs, "dec-repeat true"));
    CHECK(contains(decomp2.logs, "dec-method true"));
    CHECK(contains(decomp2.logs, "dec-closure true"));
    CHECK(contains(decomp2.logs, "dec-call true"));
    const auto decomp3 = run_script(
        pipe, reader,
        R"LUA_DECOMP3(
local function f_and(a, b) if a and b then return 1 end return 0 end
local function f_or(a, b) if a or b then return 1 end return 0 end
local function f_cmp(a, b) if a == 1 and b == 2 then return 1 end return 0 end
local function f_orcmp(a, b) if a == 1 or b == 2 then return 1 end return 0 end
local function f_andor(a, b, c) if a and b or c then return 1 end return 0 end
local function f_while(a, b) local n = 0 while a and b do n = n + 1 end return n end
local function f_break(n) local i = 0 while i < n do i = i + 1 if i == 3 then break end end return i end
local function f_continue(n) local s = 0 for i = 1, n do if i == 2 then continue end s = s + i end return s end
local function f_repeatbreak(n) local i = 0 repeat i = i + 1 if i == n then break end until i > 10 return i end
local function f_repeater(n) local i = 0 repeat i = i + 1 until i >= n and i < 0 end
local function f_chain(obj) return obj:FindFirstChild("A"):GetChildren() end
local function f_ternary(a, b, c) local x = if a then b else c return x end
local function f_nested(a, b, c) return if a then b else (if c then 1 else 2) end
local function f_andval(a, b, c) return a and b or c end
local function f_cmpval(a, b) local ok = a > 1 and b < 5 return ok end
local function f_orval(a, b) local ok = a > 1 or b < 5 return ok end
local function f_cmp3(a, b, c) local ok = a > 1 and b < 5 and c == 3 return ok end
local function f_ifassign(a) local r = 0 if a then r = 5 end return r end
local function f_andcall(a, f) return a and f() end
local function f_or3(a, b, c) return a or b or c end
local function f_table(a, b)
    local cfg = { name = a or "default", count = b > 0 and b or 0, enabled = true }
    return cfg
end
local function f_for(list)
    local out = {}
    for _, item in ipairs(list) do
        if item > 2 and item < 9 then
            table.insert(out, item)
        else
            if item == 0 then break end
        end
    end
    return out
end
local function f_guard(player)
    if not player or not player.Character then return end
    return player.Character
end
local function f_nested(t)
    local found = nil
    for k, v in pairs(t) do
        if v > 0 then
            for i = 1, v do
                if i == 3 then
                    found = k
                    break
                end
            end
            if found then break end
        end
    end
    return found
end
local function f_str(x) return ("value: %*"):format(x) end
local srcs = {
    and_ = decompile(f_and), or_ = decompile(f_or), cmp = decompile(f_cmp), orcmp = decompile(f_orcmp),
    andor = decompile(f_andor), wh = decompile(f_while), brk = decompile(f_break), cont = decompile(f_continue),
    rbrk = decompile(f_repeatbreak), repeater = decompile(f_repeater), chain = decompile(f_chain),
    tern = decompile(f_ternary), nest = decompile(f_nested), andval = decompile(f_andval),
    cmpval = decompile(f_cmpval), orval = decompile(f_orval), cmp3 = decompile(f_cmp3),
    ifassign = decompile(f_ifassign), andcall = decompile(f_andcall), or3 = decompile(f_or3),
    tbl = decompile(f_table), for_ = decompile(f_for),
    guard = decompile(f_guard), nested = decompile(f_nested), str = decompile(f_str),
}
local function has(src, text) return src ~= nil and src:find(text, 1, true) ~= nil end
print("dec3-and", has(srcs.and_, "if a and b then"))
print("dec3-or", has(srcs.or_, "if a or b then"))
print("dec3-cmp", has(srcs.cmp, "if (a == 1) and (b == 2) then"))
print("dec3-orcmp", has(srcs.orcmp, "if (a == 1) or (b == 2) then"))
print("dec3-andor", has(srcs.andor, "if (a and b) or c then"))
print("dec3-while", has(srcs.wh, "while a and b do"))
print("dec3-break", has(srcs.brk, "if (i == 3) then break end"))
print("dec3-continue", has(srcs.cont, "if (i == 2) then continue end"))
print("dec3-repeatbreak", has(srcs.rbrk, "repeat") and has(srcs.rbrk, "until (i == n) or (10 < i)"))
print("dec3-repeater", has(srcs.repeater, "until (n <= i) and (i < 0)"))
print("dec3-chain", has(srcs.chain, 'obj:FindFirstChild("A"):GetChildren()'))
print("dec3-ternary", has(srcs.tern, "local x = (if a then b else c)"))
print("dec3-nested", has(srcs.nest, "(if a then b else (if c then 1 else 2))"))
print("dec3-andval", has(srcs.andval, "return (a and b or c)"))
print("dec3-cmpval", has(srcs.cmpval, "local ok = (1 < a) and (b < 5)"))
print("dec3-orval", has(srcs.orval, "local ok = (1 < a) or (b < 5)"))
print("dec3-cmp3", has(srcs.cmp3, "local ok = (1 < a) and (b < 5) and (c == 3)"))
print("dec3-ifassign", has(srcs.ifassign, "if a then") and has(srcs.ifassign, "r = 5") and not has(srcs.ifassign, "a = (a and a)"))
print("dec3-andcall", has(srcs.andcall, "return (a and f())"))
print("dec3-or3", has(srcs.or3, "return (a or (b or c))"))
print("dec3-table", has(srcs.tbl, 'local cfg = { enabled = true, name = (a or "default"), count = ((0 < b) and b or 0) }'))
print("dec3-for", has(srcs.for_, "if (2 < item) and (item < 9) then") and has(srcs.for_, "if (item == 0) then break end"))
print("dec3-guard", has(srcs.guard, "if not player or not player.Character then") and has(srcs.guard, "then\n    return\n  end"))
print("dec3-nested", has(srcs.nested, "found = k\n      break") and has(srcs.nested, "if found then break end"))
print("dec3-str", has(srcs.str, 'return ("value: %*"):format(x)'))
local compiled = 0
local total = 0
for _, src in pairs(srcs) do
    total = total + 1
    if src ~= nil and loadstring(src) ~= nil then compiled = compiled + 1 end
end
print("dec3-compile", compiled, total)
)LUA_DECOMP3",
        8000);
    CHECK(decomp3.got_result);
    CHECK(contains(decomp3.logs, "dec3-and true"));
    CHECK(contains(decomp3.logs, "dec3-or true"));
    CHECK(contains(decomp3.logs, "dec3-cmp true"));
    CHECK(contains(decomp3.logs, "dec3-orcmp true"));
    CHECK(contains(decomp3.logs, "dec3-andor true"));
    CHECK(contains(decomp3.logs, "dec3-while true"));
    CHECK(contains(decomp3.logs, "dec3-break true"));
    CHECK(contains(decomp3.logs, "dec3-continue true"));
    CHECK(contains(decomp3.logs, "dec3-repeatbreak true"));
    CHECK(contains(decomp3.logs, "dec3-repeater true"));
    CHECK(contains(decomp3.logs, "dec3-chain true"));
    CHECK(contains(decomp3.logs, "dec3-ternary true"));
    CHECK(contains(decomp3.logs, "dec3-nested true"));
    CHECK(contains(decomp3.logs, "dec3-andval true"));
    CHECK(contains(decomp3.logs, "dec3-cmpval true"));
    CHECK(contains(decomp3.logs, "dec3-orval true"));
    CHECK(contains(decomp3.logs, "dec3-cmp3 true"));
    CHECK(contains(decomp3.logs, "dec3-ifassign true"));
    CHECK(contains(decomp3.logs, "dec3-andcall true"));
    CHECK(contains(decomp3.logs, "dec3-or3 true"));
    CHECK(contains(decomp3.logs, "dec3-table true"));
    CHECK(contains(decomp3.logs, "dec3-for true"));
    CHECK(contains(decomp3.logs, "dec3-guard true"));
    CHECK(contains(decomp3.logs, "dec3-nested true"));
    CHECK(contains(decomp3.logs, "dec3-str true"));
    CHECK(contains(decomp3.logs, "dec3-compile 25 25"));
    const auto genvmark = run_script(pipe, reader, "print('genvmark', getgenv().GENV_MARK)", 5000);
    CHECK(genvmark.got_result);
    CHECK(contains(genvmark.logs, "genvmark 7"));

    // A full collection keeps the sandbox globals: a chunk collects twice
    // and still sees print, type and its own functions.
    const auto plain_gc = run_script(
        pipe, reader,
        R"LUA_GC(
local function f(a) return a + 1 end
__caesium_sunc.collectgarbage_raw()
__caesium_sunc.collectgarbage_raw()
print("plain gc", f(1), type(print))
)LUA_GC",
        8000);
    CHECK(plain_gc.got_result);
    CHECK(contains(plain_gc.logs, "plain gc 2 function"));

    // hookfunction must survive collections across chunks: hook in one
    // script, collect twice, call the hooked function from a fresh chunk,
    // restore it and collect again, then hook a second function.
    const auto hook = run_script(
        pipe, reader,
        R"LUA_HOOK(
local function target(a, b) return a + b end
local function hook(a, b) return (a + b) * 10 end
local old = hookfunction(target, hook)
print("hooked", target(2, 3), old(4, 5))
getgenv().HOOKED_TARGET = target
)LUA_HOOK",
        8000);
    CHECK(hook.got_result);
    CHECK(contains(hook.logs, "hooked 50 9"));
    const auto hook_gc = run_script(
        pipe, reader,
        R"LUA_GC(
local t = getgenv().HOOKED_TARGET
__caesium_sunc.collectgarbage_raw()
__caesium_sunc.collectgarbage_raw()
print("after gc", t(1, 2))
)LUA_GC",
        8000);
    CHECK(hook_gc.got_result);
    CHECK(contains(hook_gc.logs, "after gc 30"));
    const auto hook_restore = run_script(
        pipe, reader,
        R"LUA_RESTORE(
local t = getgenv().HOOKED_TARGET
restorefunction(t)
__caesium_sunc.collectgarbage_raw()
print("restored", t(7, 8))
)LUA_RESTORE",
        8000);
    CHECK(hook_restore.got_result);
    CHECK(contains(hook_restore.logs, "restored 15"));
    const auto hook_second = run_script(
        pipe, reader,
        R"LUA_SECOND(
local function target(a, b) return a - b end
local function hook(a, b) return (a - b) + 100 end
hookfunction(target, hook)
__caesium_sunc.collectgarbage_raw()
print("second", target(9, 4))
)LUA_SECOND",
        8000);
    CHECK(hook_second.got_result);
    CHECK(contains(hook_second.logs, "second 105"));

    const auto diagnose = run_script(pipe, reader, "print('before diagnose')", 5000);
    CHECK(diagnose.got_result);
    CHECK(send(pipe, proto::MessageType::Diagnose, ""));
    const auto diagnostics = wait_frame(pipe, reader, 5000);
    CHECK(diagnostics.has_value());
    CHECK(diagnostics && diagnostics->type == proto::MessageType::Diagnostics);
    if (diagnostics && diagnostics->type == proto::MessageType::Diagnostics) {
        std::string parse_error;
        const auto body = json::parse(diagnostics->body, parse_error);
        CHECK(body.has_value());
        if (body) {
            CHECK(body->find("mode") && body->find("mode")->as_string() == "sandbox");
            CHECK(body->find("runtime") && body->find("runtime")->is_object());
            if (const auto* runtime = body->find("runtime"); runtime && runtime->is_object()) {
                // Environment panel source: the probe list is read from the live
                // global table, so executor globals scripts call must be listed.
                const auto* api = runtime->find("api");
                CHECK(api && api->is_array());
                std::vector<std::string> names;
                if (api && api->is_array()) {
                    for (const auto& item : api->items()) {
                        if (item.is_string()) names.push_back(item.as_string());
                    }
                }
                const auto has = [&names](const std::string& name) {
                    return std::find(names.begin(), names.end(), name) != names.end();
                };
                for (const char* required : {"game:HttpGet", "game:HttpGetAsync", "HttpGet", "request",
                                            "http_request", "syn.request", "syn", "getgenv", "getrenv",
                                            "loadstring", "hookfunction", "getgc", "getreg", "task.spawn",
                                            "setclipboard", "writefile", "readfile", "Drawing", "HttpPost",
                                            "rconsolecreate", "rconsolename", "rconsoleinput"}) {
                    CHECK(has(required));
                }
                const auto* sunc_report = runtime->find("sunc");
                CHECK(sunc_report && sunc_report->is_object());
                if (sunc_report && sunc_report->is_object()) {
                    const auto* total = sunc_report->find("total");
                    CHECK(total && total->as_number() == 81);
                    const auto* line = sunc_report->find("line");
                    CHECK(line && line->as_string().find("documented names callable in the sandbox") !=
                                      std::string::npos);
                    const auto* passed = sunc_report->find("pass");
                    // Most of the documented table is implemented in the sandbox; any
                    // regression below 70 means names were dropped.
                    CHECK(passed && passed->as_number() >= 70);
                }
            }
        }
    }

    // Instance explorer in the sandbox: the core answers with the same frame
    // type and says a live Roblox session is needed.
    CHECK(send(pipe, proto::MessageType::Explorer, ""));
    const auto explorer = wait_frame(pipe, reader, 5000);
    CHECK(explorer.has_value());
    CHECK(explorer && explorer->type == proto::MessageType::Explorer);
    if (explorer && explorer->type == proto::MessageType::Explorer) {
        std::string parse_error;
        const auto body = json::parse(explorer->body, parse_error);
        CHECK(body.has_value());
        if (body) {
            CHECK(body->find("ok") && !body->find("ok")->as_bool(true));
            CHECK(body->find("error") &&
                  body->find("error")->as_string().find("live Roblox session") != std::string::npos);
        }
    }

    CHECK(send(pipe, proto::MessageType::Shutdown, ""));
    const auto bye = wait_frame(pipe, reader, 3000);
    CHECK(bye.has_value());
    CHECK(bye && bye->type == proto::MessageType::Result);

    pipe::close(pipe);
    if (core.shutdown) core.shutdown();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    FreeLibrary(core.module);
}

TEST(sandbox_cli_diagnose_exits_clean) {
    wchar_t modulePath[MAX_PATH * 2] = {};
    const DWORD length = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0])));
    CHECK(length > 0);
    std::wstring exe(modulePath, length);
    const size_t slash = exe.find_last_of(L"\\/");
    CHECK(slash != std::wstring::npos);
    exe.resize(slash + 1);
    exe += L"caesium-sandbox.exe";

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    CHECK(CreatePipe(&readPipe, &writePipe, &sa, 0));
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi{};
    std::wstring command = L"\"" + exe + L"\" --diagnose";
    std::vector<wchar_t> commandLine(command.begin(), command.end());
    commandLine.push_back(L'\0');
    const BOOL started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CHECK(started);
    if (started) {
        CloseHandle(writePipe);
        writePipe = nullptr;
        std::string output;
        char buffer[4096];
        DWORD read = 0;
        while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
            output.append(buffer, read);
        }
        const DWORD waited = WaitForSingleObject(pi.hProcess, 30000);
        CHECK(waited == WAIT_OBJECT_0);
        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CHECK(exitCode == 0);
        CHECK(output.find("\"version\"") != std::string::npos);
        CHECK(output.find("\"mode\": \"sandbox\"") != std::string::npos);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (writePipe) CloseHandle(writePipe);
    CloseHandle(readPipe);
}
