#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include "harness.hpp"

#include "common/api_hover.hpp"
#include "common/autoexec.hpp"
#include "common/brackets.hpp"
#include "common/color.hpp"
#include "common/complete.hpp"
#include "common/settings_io.hpp"
#include "common/scripthub.hpp"
#include "common/editops.hpp"
#include "common/frame.hpp"
#include "common/http.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/inlay.hpp"
#include "common/workspace_symbols.hpp"
#include "common/call_hierarchy.hpp"
#include "common/streamer.hpp"
#include "common/paths.hpp"
#include "common/nav.hpp"
#include "common/offsets_feed.hpp"
#include "common/player_memory.hpp"
#include "common/outfmt.hpp"
#include "common/pipe.hpp"
#include "common/recent.hpp"
#include "common/replace.hpp"
#include "common/search.hpp"
#include "common/workspace_search.hpp"
#include "common/indent_guides.hpp"
#include "common/type_defs.hpp"
#include "common/require_links.hpp"
#include "common/regex.hpp"
#include "common/occurrences.hpp"
#include "common/todos.hpp"
#include "common/sha256.hpp"
#include "common/signature.hpp"
#include "common/symbols.hpp"
#include "common/sighelp.hpp"
#include "common/version.hpp"

#include <atomic>
#include <mutex>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sddl.h>
#include <thread>
#include <vector>

using namespace cae;

TEST(version_parses_and_compares) {
    const auto version = parse_version("v1.2.3");
    CHECK(version.has_value());
    CHECK(version->major == 1 && version->minor == 2 && version->patch == 3);

    const auto suffix = parse_version("2.0.1-beta.4");
    CHECK(suffix.has_value());
    CHECK(suffix->major == 2 && suffix->minor == 0 && suffix->patch == 1);

    CHECK(!parse_version("1.2").has_value());
    CHECK(!parse_version("one.two.three").has_value());
    CHECK(!parse_version("").has_value());
    CHECK(compare_versions(*version, {1, 2, 3}) == 0);
    CHECK(compare_versions({2, 0, 0}, {1, 99, 99}) > 0);
    CHECK(compare_versions({1, 2, 3}, {1, 2, 4}) < 0);
    CHECK(is_newer("v1.0.1", "1.0.0"));
    CHECK(!is_newer("1.0.0", "v1.0.1"));
    CHECK(version_text({4, 5, 6}) == "4.5.6");
}

TEST(min_supported_version_blocks_old_builds) {
    // 0.80.0: the minimum supported build is where the loaded-module import
    // resolver and the thread-hijack fallback landed (0.75.0). Older builds
    // are refused even offline and with no cached update answer.
    CHECK(kMinSupportedVersion == "0.75.0");
    CHECK(is_below_min_supported("0.40.0"));
    CHECK(is_below_min_supported("v0.40.0"));
    CHECK(is_below_min_supported("0.74.9"));
    CHECK(is_below_min_supported("0.7.0"));
    CHECK(!is_below_min_supported("0.75.0"));
    CHECK(!is_below_min_supported("0.75.1"));
    CHECK(!is_below_min_supported("0.79.0"));
    CHECK(!is_below_min_supported("0.80.0"));
    CHECK(!is_below_min_supported("1.0.0"));
    // Junk never raises a false alarm.
    CHECK(!is_below_min_supported(""));
    CHECK(!is_below_min_supported("nightly"));
    CHECK(!is_below_min_supported("0.4"));
}

TEST(json_parses_objects_and_arrays) {
    std::string error;
    const auto value = json::parse(R"({
        "name": "caesium",
        "schema": 1,
        "flags": [true, false, null],
        "nested": { "version": "0.1.0" },
        "escaped": "line\nquote\"slash\\"
    })",
        error);
    CHECK(error.empty());
    CHECK(value.has_value());
    if (!value) return;

    CHECK(value->is_object());
    CHECK(value->find("name") && value->find("name")->as_string() == "caesium");
    CHECK(value->find("schema") && value->find("schema")->as_number() == 1.0);
    const auto* flags = value->find("flags");
    CHECK(flags && flags->is_array() && flags->items().size() == 3);
    CHECK(flags && flags->items()[0].as_bool());
    CHECK(flags && flags->items()[1].is_bool() && !flags->items()[1].as_bool());
    CHECK(flags && flags->items()[2].is_null());
    const auto* nested = value->find("nested");
    CHECK(nested && nested->find("version") &&
          nested->find("version")->as_string() == "0.1.0");
    const auto* escaped = value->find("escaped");
    CHECK(escaped && escaped->as_string() == "line\nquote\"slash\\");
}

TEST(json_handles_unicode_escapes) {
    std::string error;
    const auto value = json::parse(R"({"accent":"\u00e9","emoji":"\ud83d\ude00"})", error);
    CHECK(error.empty());
    CHECK(value.has_value());
    if (!value) return;
    CHECK(value->find("accent")->as_string() == "\xC3\xA9");
    CHECK(value->find("emoji")->as_string() == "\xF0\x9F\x98\x80");
}

TEST(json_rejects_invalid_documents) {
    std::string error;
    CHECK(!json::parse("", error).has_value());
    CHECK(!error.empty());
    CHECK(!json::parse("{", error).has_value());
    CHECK(!json::parse("{\"a\":1,}", error).has_value());
    CHECK(!json::parse("[1 2]", error).has_value());
    CHECK(!json::parse("true false", error).has_value());
    CHECK(!json::parse("\"\\uD83D\"", error).has_value());

    std::string deep(80, '[');
    deep.append(80, ']');
    CHECK(!json::parse(deep, error).has_value());
}

TEST(json_dump_round_trips) {
    json::Value root = json::Value::object();
    root["name"] = "caesium";
    root["count"] = 2;
    root["ratio"] = 0.5;
    root["enabled"] = true;
    root["missing"] = json::Value();
    json::Value list = json::Value::array();
    list.push_back("a");
    list.push_back(2);
    root["list"] = std::move(list);

    const std::string text = json::dump(root);
    std::string error;
    const auto parsed = json::parse(text, error);
    CHECK(error.empty());
    CHECK(parsed.has_value());
    if (!parsed) return;
    CHECK(parsed->find("name")->as_string() == "caesium");
    CHECK(parsed->find("count")->as_number() == 2.0);
    CHECK(parsed->find("ratio")->as_number() == 0.5);
    CHECK(parsed->find("enabled")->as_bool());
    CHECK(parsed->find("missing")->is_null());
    CHECK(parsed->find("list")->items().size() == 2);
}

TEST(frames_round_trip_across_partial_reads) {
    const std::string bytes = proto::encode(proto::MessageType::Execute, "print('hi')");
    CHECK(bytes.size() == 5 + 11);

    proto::Reader reader;
    std::string error;
    for (size_t i = 0; i + 1 < bytes.size(); ++i) {
        CHECK(reader.feed(bytes.data() + i, 1, error));
        CHECK(!reader.next().has_value());
    }
    CHECK(reader.feed(bytes.data() + bytes.size() - 1, 1, error));
    const auto frame = reader.next();
    CHECK(frame.has_value());
    CHECK(frame && frame->type == proto::MessageType::Execute);
    CHECK(frame && frame->body == "print('hi')");
    CHECK(!reader.next().has_value());

    // The explorer frame type is accepted by the reader and named.
    const std::string explorer = proto::encode(proto::MessageType::Explorer, "{}");
    proto::Reader explorer_reader;
    CHECK(explorer_reader.feed(explorer.data(), explorer.size(), error));
    const auto explorer_frame = explorer_reader.next();
    CHECK(explorer_frame.has_value());
    CHECK(explorer_frame && explorer_frame->type == proto::MessageType::Explorer);
    CHECK(explorer_frame && explorer_frame->body == "{}");
    CHECK(std::string(proto::name(proto::MessageType::Explorer)) == "explorer");
}

TEST(frames_reject_invalid_lengths) {
    unsigned char header[5] = {0, 0, 0, 0, static_cast<unsigned char>(proto::MessageType::Log)};
    proto::Reader reader;
    std::string error;
    CHECK(reader.feed(header, sizeof(header), error));
    CHECK(!reader.next().has_value());
    CHECK(reader.failed());

    unsigned char huge[5] = {0xFF, 0xFF, 0xFF, 0x7F, static_cast<unsigned char>(proto::MessageType::Log)};
    proto::Reader other;
    CHECK(other.feed(huge, sizeof(huge), error));
    CHECK(!other.next().has_value());
    CHECK(other.failed());

    unsigned char bad_type[5] = {1, 0, 0, 0, 200};
    proto::Reader third;
    CHECK(third.feed(bad_type, sizeof(bad_type), error));
    CHECK(!third.next().has_value());
    CHECK(third.failed());
}

TEST(signature_compiles_and_finds) {
    std::string error;
    const auto pattern = signature::compile("48 8B ?? ? 90", error);
    CHECK(error.empty());
    CHECK(pattern.has_value());
    if (!pattern) return;

    const std::vector<uint8_t> data = {0x00, 0x48, 0x8B, 0x11, 0x22, 0x90, 0x48, 0x8B, 0x01,
                                       0x33, 0x90};
    const auto hit = signature::find(data.data(), data.size(), *pattern);
    CHECK(hit.has_value());
    CHECK(hit && *hit == 1);

    const auto tail = signature::find(data.data(), data.size(), *pattern, 2);
    CHECK(tail.has_value());
    CHECK(tail && *tail == 6);

    CHECK(!signature::compile("", error).has_value());
    CHECK(!signature::compile("48 8G", error).has_value());
    CHECK(!signature::compile("? ??", error).has_value());
}

TEST(sha256_matches_known_vectors) {
    const auto empty = sha256_bytes("");
    CHECK(empty && *empty == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const auto abc = sha256_bytes("abc");
    CHECK(abc && *abc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::wstring file = paths::join(paths::temp_directory(), L"caesium-sha-test.bin");
    std::string error;
    CHECK(paths::write_text(file, "abc", error));
    const auto from_file = sha256_file(file);
    CHECK(from_file && abc && *from_file == *abc);
    CHECK(!sha256_file(paths::join(paths::temp_directory(), L"caesium-sha-missing.bin")).has_value());
}

TEST(paths_round_trip_text) {
    const std::wstring dir = paths::temp_directory();
    CHECK(!dir.empty());
    const std::wstring file = paths::join(dir, L"caesium-test.txt");
    std::string error;
    CHECK(paths::write_text(file, "hello\n", error));
    CHECK(error.empty());
    const auto text = paths::read_text(file);
    CHECK(text && *text == "hello\n");
    CHECK(paths::file_exists(file));
}

TEST(named_pipe_round_trips) {
    const std::wstring name =
        pipe::name_for(L"test", static_cast<uint32_t>(GetCurrentProcessId()));
    std::atomic<HANDLE> server{INVALID_HANDLE_VALUE};
    std::atomic<uint32_t> server_error{0};

    std::thread host([&] {
        DWORD error = 0;
        HANDLE handle = pipe::create_server(name, &error);
        server_error = error;
        server = handle;
        if (!pipe::valid(handle)) return;
        std::string frame;
        char header[4];
        if (!pipe::read_exact(handle, header, 4)) return;
        const uint32_t length = static_cast<unsigned char>(header[0]) |
                                (static_cast<unsigned char>(header[1]) << 8u) |
                                (static_cast<unsigned char>(header[2]) << 16u) |
                                (static_cast<unsigned char>(header[3]) << 24u);
        if (length > 1024) return;
        frame.resize(length);
        if (!pipe::read_exact(handle, frame.data(), frame.size())) return;
        pipe::write_all(handle, proto::encode(proto::MessageType::Pong, frame.substr(1)));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    });

    DWORD error = 0;
    HANDLE client = pipe::connect(name, 4000, &error);
    CHECK(pipe::valid(client));
    if (!pipe::valid(client)) {
        host.join();
        return;
    }
    {
        // The pipe DACL gives the current user and AppContainer clients
        // access, not Everyone. Any local process could otherwise send
        // Execute frames.
        PSECURITY_DESCRIPTOR descriptor = pipe::pipe_descriptor();
        CHECK(descriptor != nullptr);
        if (descriptor) {
            BOOL present = FALSE;
            PACL dacl = nullptr;
            BOOL defaulted = FALSE;
            CHECK(GetSecurityDescriptorDacl(descriptor, &present, &dacl, &defaulted) != FALSE);
            CHECK(present && dacl != nullptr);
            HANDLE token = nullptr;
            std::vector<unsigned char> user_buffer;
            PSID user_sid = nullptr;
            if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
                DWORD size = 0;
                GetTokenInformation(token, TokenUser, nullptr, 0, &size);
                user_buffer.resize(size);
                if (size > 0 &&
                    GetTokenInformation(token, TokenUser, user_buffer.data(), size, &size)) {
                    user_sid = reinterpret_cast<TOKEN_USER*>(user_buffer.data())->User.Sid;
                }
                CloseHandle(token);
            }
            CHECK(user_sid != nullptr);
            unsigned char app_buffer[SECURITY_MAX_SID_SIZE] = {};
            DWORD app_size = sizeof(app_buffer);
            PSID app_sid = CreateWellKnownSid(WinBuiltinAnyPackageSid, nullptr, app_buffer,
                                              &app_size)
                               ? app_buffer
                               : nullptr;
            unsigned char world_buffer[SECURITY_MAX_SID_SIZE] = {};
            DWORD world_size = sizeof(world_buffer);
            PSID world_sid = CreateWellKnownSid(WinWorldSid, nullptr, world_buffer, &world_size)
                                 ? world_buffer
                                 : nullptr;
            CHECK(app_sid != nullptr && world_sid != nullptr);
            bool has_user = false;
            bool has_app = false;
            bool has_world = false;
            bool can_create_instance = false;
            bool can_read_write = false;
            if (dacl) {
                for (DWORD i = 0; i < dacl->AceCount; ++i) {
                    void* raw = nullptr;
                    if (!GetAce(dacl, i, &raw)) continue;
                    auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(raw);
                    if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
                    PSID sid = reinterpret_cast<PSID>(&ace->SidStart);
                    if (user_sid && EqualSid(sid, user_sid)) has_user = true;
                    if (app_sid && EqualSid(sid, app_sid)) has_app = true;
                    if (world_sid && EqualSid(sid, world_sid)) has_world = true;
                    if (ace->Mask & FILE_CREATE_PIPE_INSTANCE) can_create_instance = true;
                    if ((ace->Mask & (FILE_READ_DATA | FILE_WRITE_DATA)) ==
                        (FILE_READ_DATA | FILE_WRITE_DATA)) {
                        can_read_write = true;
                    }
                }
            }
            CHECK(has_user);
            CHECK(has_app);
            CHECK(!has_world);
            // Clients read and write data, but cannot create pipe instances
            // (FILE_CREATE_PIPE_INSTANCE shares the FILE_APPEND_DATA bit).
            CHECK(can_read_write);
            CHECK(!can_create_instance);
        }
    }
    CHECK(pipe::write_all(client, proto::encode(proto::MessageType::Ping, "hello")));

    proto::Reader reader;
    std::vector<char> buffer(64);
    std::string frame_error;
    bool got_pong = false;
    for (int attempt = 0; attempt < 40 && !got_pong; ++attempt) {
        DWORD read = 0;
        if (!ReadFile(client, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            break;
        }
        if (read == 0) break;
        CHECK(reader.feed(buffer.data(), read, frame_error));
        while (const auto frame = reader.next()) {
            CHECK(frame->type == proto::MessageType::Pong);
            CHECK(frame->body == "hello");
            got_pong = true;
        }
    }
    CHECK(got_pong);
    pipe::close(client);
    host.join();
    HANDLE server_handle = server.load();
    if (pipe::valid(server_handle)) pipe::close(server_handle);
}

TEST(session_token_round_trips_and_compares) {
    const std::string token = pipe::make_token();
    CHECK(token.size() == 64);
    CHECK(token != pipe::make_token());
    CHECK(pipe::token_matches(token, token));
    CHECK(!pipe::token_matches(token, token + "x"));
    CHECK(!pipe::token_matches(token, std::string(token.size(), '0')));
    CHECK(!pipe::token_matches("", ""));

    const uint32_t pid = static_cast<uint32_t>(GetCurrentProcessId());
    std::string error;
    CHECK(pipe::write_token_file(pid, token, error));
    CHECK(error.empty());
    const auto read = pipe::read_token_file(pid);
    CHECK(read.has_value());
    if (read) CHECK(*read == token);
    pipe::remove_token_file(pid);
    CHECK(!pipe::read_token_file(pid).has_value());
}

TEST(lint_flags_deprecated_globals_with_lines) {
    const auto clean = lint_luau("task.wait(1)\nprint(\"x\")\n");
    CHECK(clean.findings.empty());
    CHECK(clean.deprecated == 0 && clean.long_line == 0);
    const auto bad = lint_luau("print(1)\nwait(0.1)\nlocal _ok = task.spawn(print)\nx:wait(2)\nlocal _my_wait = 1\nspawn(print)\ndelay(1, print)\n");
    CHECK(bad.deprecated == 3);
    CHECK(bad.findings.size() == 3);
    CHECK(bad.findings[0].line == 2);
    CHECK(lint_message(bad.findings[0]) == "line 2: wait() is deprecated; use task.wait()");
    CHECK(bad.findings[1].line == 6);
    CHECK(lint_message(bad.findings[1]) == "line 6: spawn() is deprecated; use task.spawn()");
    CHECK(bad.findings[2].line == 7);
    CHECK(lint_message(bad.findings[2]) == "line 7: delay() is deprecated; use task.delay()");
}

TEST(lint_skips_comments_and_strings) {
    const auto source =
        "-- wait(1) in a comment\n"
        "--[[ long comment\n wait(2)\n]]\n"
        "local s = \"wait(3)\"\n"
        "local t = [[\nwait(4)\n]]\n"
        "local u = \"wait(5)\"\n"
        "print(s, t, u)\n";
    const auto result = lint_luau(source);
    CHECK(result.deprecated == 0);
    CHECK(result.findings.empty());
}

TEST(lint_flags_long_lines_and_caps_findings) {
    std::string long_line = "local _x = 1";
    while (long_line.size() < 125) long_line += "+1";
    const auto one = lint_luau("print(1)\n" + long_line + "\n");
    CHECK(one.long_line == 1);
    CHECK(one.findings.size() == 1);
    CHECK(one.findings[0].line == 2);
    CHECK(lint_message(one.findings[0]) == "line 2: line is longer than 120 characters");
    const std::string comment_line = "-- " + std::string(121, 'x');
    const auto commented = lint_luau(comment_line + "\n");
    CHECK(commented.long_line == 0);
    std::string many;
    for (int i = 0; i < 30; ++i) many += "wait(0.1)\n";
    const auto capped = lint_luau(many);
    CHECK(capped.deprecated == 30);
    CHECK(capped.findings.size() == 20);
}

TEST(lint_flags_deprecated_calls_inside_expressions) {
    const auto result = lint_luau(
        "local x = wait(1); print(x)\n"
        "function g() return wait(2) end\n"
        "print(wait(3))\n"
        "if wait(4) then end\n"
        "local y = spawn(print); print(y)\n"
        "delay(1, print)\n");
    CHECK(result.deprecated == 6);
    CHECK(result.findings.size() == 6);
    CHECK(result.findings[0].line == 1);
    CHECK(result.findings[1].line == 2);
    CHECK(result.findings[2].line == 3);
    CHECK(result.findings[3].line == 4);
    CHECK(result.findings[4].line == 5);
    CHECK(result.findings[5].line == 6);
    // Definitions and members stay clean.
    const auto clean = lint_luau(
        "local obj = {}\n"
        "local my_wait = print\n"
        "local function _wait(x) return x end\n"
        "function obj:wait(x) return x end\n"
        "task.wait(1)\n"
        "obj.wait(2)\n"
        "my_wait(3)\n");
    CHECK(clean.deprecated == 0);
}

TEST(lint_skips_backtick_strings) {
    const std::string source =
        "local name = \"x\"\n"
        "local text = `wait(1) in a backtick string`\n"
        "local multi = `line one\nspawn(f)\nline three`\n"
        "wait(2)\n"
        "print(name, text, multi)\n";
    const auto result = lint_luau(source);
    CHECK(result.deprecated == 1);
    CHECK(result.findings.size() == 1 && result.findings[0].line == 6);
    const auto fixed = fix_deprecated(source);
    CHECK(fixed.count == 1);
    CHECK(fixed.text.find("`wait(1) in a backtick string`") != std::string::npos);
    CHECK(fixed.text.find("spawn(f)\nline three`") != std::string::npos);
    CHECK(fixed.text.find("\ntask.wait(2)\n") != std::string::npos);
}

TEST(fix_deprecated_rewrites_only_real_calls) {
    const std::string source =
        "-- wait(1) in a comment\n"
        "local s = \"spawn(f)\"\n"
        "local function wait(x) return x end\n"
        "wait(0.5)\n"
        "local ok = task.spawn(f)\n"
        "spawn(f)\n"
        "obj:delay(1, f)\n"
        "delay(2, f)\n"
        "return wait(3)\n";
    const auto fixed = fix_deprecated(source);
    CHECK(fixed.changed);
    CHECK(fixed.count == 4);
    CHECK(fixed.count == lint_luau(source).deprecated);
    CHECK(fixed.text.find("-- wait(1) in a comment") != std::string::npos);
    CHECK(fixed.text.find("local s = \"spawn(f)\"") != std::string::npos);
    CHECK(fixed.text.find("local function wait(x)") != std::string::npos);
    CHECK(fixed.text.find("task.wait(0.5)") != std::string::npos);
    CHECK(fixed.text.find("local ok = task.spawn(f)") != std::string::npos);
    CHECK(fixed.text.find("\ntask.spawn(f)\n") != std::string::npos);
    CHECK(fixed.text.find("obj:delay(1, f)") != std::string::npos);
    CHECK(fixed.text.find("task.delay(2, f)") != std::string::npos);
    CHECK(fixed.text.find("return task.wait(3)") != std::string::npos);
    // Running it again changes nothing.
    const auto again = fix_deprecated(fixed.text);
    CHECK(!again.changed && again.count == 0 && again.text == fixed.text);
    // A clean script comes back untouched.
    const std::string clean = "task.wait(1)\nprint(\"ok\")\n";
    const auto untouched = fix_deprecated(clean);
    CHECK(!untouched.changed && untouched.count == 0 && untouched.text == clean);
}

TEST(lint_flags_unused_locals_and_functions) {
    const auto result = lint_luau(
        "local used = 1\n"
        "local spare = 2\n"
        "local _skip = 3\n"
        "local a, b = 4, 5\n"
        "print(used)\n"
        "local function helper() end\n"
        "local function _quiet() end\n"
        "local part = nil\n"
        "local count = 0\n"
        "holding.part = count\n"
        "return used\n");
    CHECK(result.unused == 5);
    CHECK(result.findings.size() == 5);
    CHECK(result.findings[0].line == 2);
    CHECK(result.findings[0].kind == LintKind::UnusedLocal);
    CHECK(lint_message(result.findings[0]) == "line 2: variable 'spare' is never used; prefix with '_' to silence");
    CHECK(result.findings[1].line == 4);
    CHECK(lint_message(result.findings[1]) == "line 4: variable 'a' is never used; prefix with '_' to silence");
    CHECK(result.findings[2].line == 4);
    CHECK(lint_message(result.findings[2]) == "line 4: variable 'b' is never used; prefix with '_' to silence");
    CHECK(result.findings[3].line == 6);
    CHECK(lint_message(result.findings[3]) == "line 6: function 'helper' is never used; prefix with '_' to silence");
    CHECK(result.findings[4].line == 8);
    CHECK(lint_message(result.findings[4]) == "line 8: variable 'part' is never used; prefix with '_' to silence");
}

TEST(lint_handles_typed_and_attributed_locals) {
    const auto typed = lint_luau(
        "local x: number = 1\n"
        "print(x)\n"
        "local y: {a: number} = {a = 1}\n");
    CHECK(typed.findings.size() == 1);
    CHECK(typed.findings[0].line == 3);
    CHECK(lint_message(typed.findings[0]) == "line 3: variable 'y' is never used; prefix with '_' to silence");
    const auto attributed = lint_luau(
        "local n <const> = 5\n"
        "local m <const> = 6\n"
        "print(n)\n");
    CHECK(attributed.findings.size() == 1);
    CHECK(attributed.findings[0].line == 2);
    CHECK(attributed.findings[0].kind == LintKind::UnusedLocal);
}

TEST(lint_flags_code_after_return_or_break) {
    const auto result = lint_luau(
        "local function f(x)\n"
        "    if x then\n"
        "        return 1\n"
        "    end\n"
        "    return 2\n"
        "    print(x)\n"
        "end\n"
        "for i = 1, 3 do\n"
        "    break\n"
        "    print(i)\n"
        "end\n"
        "return f\n");
    CHECK(result.unreachable == 2);
    CHECK(result.findings.size() == 2);
    CHECK(result.findings[0].line == 6);
    CHECK(result.findings[0].kind == LintKind::Unreachable);
    CHECK(lint_message(result.findings[0]) == "line 6: code after return never runs");
    CHECK(result.findings[1].line == 10);
    CHECK(lint_message(result.findings[1]) == "line 10: code after break never runs");
    // Closers, bare returns, wrapped expressions and function bodies stay quiet.
    const auto clean = lint_luau(
        "local function g()\n"
        "    if true then\n"
        "        return 1\n"
        "    else\n"
        "        return 2\n"
        "    end\n"
        "end\n"
        "local function h()\n"
        "    return\n"
        "end\n"
        "local function wrap()\n"
        "    return setmetatable({\n"
        "        a = 1,\n"
        "    }, {})\n"
        "end\n"
        "return g, h, wrap\n");
    CHECK(clean.unreachable == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_finding_kind_marks_the_check) {
    const auto result = lint_luau("local unused = 1\nwait(0.1)\n");
    CHECK(result.findings.size() == 2);
    CHECK(result.findings[0].line == 1);
    CHECK(result.findings[0].kind == LintKind::UnusedLocal);
    CHECK(result.findings[1].line == 2);
    CHECK(result.findings[1].kind == LintKind::Deprecated);
    CHECK(result.deprecated == 1 && result.unused == 1 && result.unreachable == 0 && result.long_line == 0);
}

TEST(lint_reports_columns_and_tokens) {
    const auto result = lint_luau("local spare = 1\nprint(1)\nlocal run = 2\n    wait(0.5)\nprint(run)\n");
    CHECK(result.findings.size() == 2);
    const LintFinding& unused = result.findings[0];
    CHECK(unused.kind == LintKind::UnusedLocal);
    CHECK(unused.line == 1 && unused.column == 6 && unused.length == 5 && unused.token == "spare");
    const LintFinding& dep = result.findings[1];
    CHECK(dep.kind == LintKind::Deprecated);
    CHECK(dep.line == 4 && dep.column == 4 && dep.length == 4 && dep.token == "wait");
}

TEST(lint_unreachable_reports_the_trimmed_span) {
    const auto result = lint_luau("local function f()\n    return 1\n    print(\"dead\")\nend\nreturn f\n");
    CHECK(result.unreachable == 1);
    CHECK(result.findings.size() == 1);
    const LintFinding& row = result.findings[0];
    CHECK(row.kind == LintKind::Unreachable);
    CHECK(row.line == 3 && row.column == 4 && row.length == 13);
    CHECK(row.token.empty());
}

TEST(lint_flags_builtin_global_writes) {
    const auto result = lint_luau(
        "math = {}\n"
        "local string = 1\n"
        "print(string)\n"
        "table.insert = {}\n"
        "local ok = math == nil\n"
        "function os() end\n"
        "return ok\n");
    CHECK(result.builtin_write == 1);
    CHECK(result.findings.size() == 1);
    const LintFinding& row = result.findings[0];
    CHECK(row.kind == LintKind::BuiltinWrite);
    CHECK(row.line == 1 && row.column == 0 && row.length == 4 && row.token == "math");
    CHECK(lint_message(row) ==
          "line 1: built-in global 'math' is overwritten here; consider using a local or changing the name");
}


TEST(lint_flags_local_shadow_and_duplicate_local) {
    const auto result = lint_luau(
        "local score = 1\n"
        "local score = 2\n"
        "local a, a = 1, 2\n"
        "local function f(score, score)\n"
        "    local score = 3\n"
        "    return score\n"
        "end\n"
        "print(score, a, f)\n");
    CHECK(result.shadow == 2);
    CHECK(result.duplicate_local == 2);
    CHECK(result.findings.size() == 4);
    CHECK(result.findings[0].kind == LintKind::LocalShadow);
    CHECK(result.findings[0].line == 2 && result.findings[0].column == 6 && result.findings[0].length == 5);
    CHECK(result.findings[0].token == "score");
    CHECK(lint_message(result.findings[0]) == "line 2: variable 'score' shadows a previous declaration at line 1");
    CHECK(result.findings[1].kind == LintKind::DuplicateLocal);
    CHECK(result.findings[1].line == 3 && result.findings[1].column == 9 && result.findings[1].length == 1);
    CHECK(result.findings[1].token == "a");
    CHECK(lint_message(result.findings[1]) == "line 3: duplicate name 'a' in the same declaration");
    CHECK(result.findings[2].kind == LintKind::DuplicateLocal);
    CHECK(result.findings[2].line == 4 && result.findings[2].column == 24 && result.findings[2].length == 5);
    CHECK(lint_message(result.findings[2]) == "line 4: duplicate name 'score' in the same declaration");
    CHECK(result.findings[3].kind == LintKind::LocalShadow);
    CHECK(result.findings[3].line == 5 && result.findings[3].column == 10 && result.findings[3].length == 5);
    CHECK(lint_message(result.findings[3]) == "line 5: variable 'score' shadows a previous declaration at line 4");
    const auto clean = lint_luau(
        "local x = 1\n"
        "local function f()\n"
        "    local x = 2\n"
        "    return x\n"
        "end\n"
        "if x then\n"
        "    local y = 1\n"
        "    print(y)\n"
        "else\n"
        "    local y = 2\n"
        "    print(y)\n"
        "end\n"
        "for i = 1, 3 do\n"
        "    print(i)\n"
        "end\n"
        "for i = 1, 3 do\n"
        "    print(i)\n"
        "end\n"
        "local _skip = 1\n"
        "local _skip = 2\n"
        "print(f, _skip)\n");
    CHECK(clean.shadow == 0);
    CHECK(clean.duplicate_local == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_flags_duplicate_condition) {
    const auto result = lint_luau(
        "local x = 1\n"
        "if x == 1 then\n"
        "    print(\"one\")\n"
        "elseif x == 2 then\n"
        "    print(\"two\")\n"
        "elseif x == 1 then\n"
        "    print(\"again\")\n"
        "end\n"
        "print(x)\n");
    CHECK(result.duplicate_condition == 1);
    CHECK(result.findings.size() == 1);
    const LintFinding& row = result.findings[0];
    CHECK(row.kind == LintKind::DuplicateCondition);
    CHECK(row.line == 6 && row.column == 7 && row.length == 6);
    CHECK(row.token.empty());
    CHECK(lint_message(row) == "line 6: condition 'x == 1' was already checked at line 2");
    const auto clean = lint_luau(
        "local x = 1\n"
        "if x == 1 then\n"
        "    print(1)\n"
        "elseif x == 2 then\n"
        "    print(2)\n"
        "else\n"
        "    print(3)\n"
        "end\n"
        "if x == 1 then\n"
        "    print(4)\n"
        "end\n"
        "print(x)\n");
    CHECK(clean.duplicate_condition == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_flags_misleading_and_or) {
    const auto result = lint_luau(
        "local flag = true\n"
        "local a = flag and false or true\n"
        "local b = flag and nil or 5\n"
        "print(a, b)\n");
    CHECK(result.misleading_and_or == 2);
    CHECK(result.findings.size() == 2);
    CHECK(result.findings[0].kind == LintKind::MisleadingAndOr);
    CHECK(result.findings[0].line == 2 && result.findings[0].column == 19 && result.findings[0].length == 5);
    CHECK(result.findings[0].token == "false");
    CHECK(lint_message(result.findings[0]) ==
          "line 2: 'and' followed by false or nil always picks the value after 'or'; use an if expression");
    CHECK(result.findings[1].line == 3 && result.findings[1].column == 19 && result.findings[1].length == 3);
    CHECK(result.findings[1].token == "nil");
    const auto clean = lint_luau(
        "local flag = true\n"
        "local a = flag and 1 or 2\n"
        "local b = flag and (false) or true\n"
        "local c = flag and false\n"
        "print(a, b, c)\n");
    CHECK(clean.misleading_and_or == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_flags_for_range_mistakes) {
    const auto result = lint_luau(
        "for i = 10, 1 do\n"
        "    print(i)\n"
        "end\n"
        "for j = 1, 5, -1 do\n"
        "    print(j)\n"
        "end\n"
        "for k = 1, 1 do\n"
        "    print(k)\n"
        "end\n"
        "for m = 1, 10, 0 do\n"
        "    print(m)\n"
        "end\n");
    CHECK(result.for_range == 4);
    CHECK(result.findings.size() == 4);
    CHECK(result.findings[0].kind == LintKind::ForRange);
    CHECK(result.findings[0].line == 1 && result.findings[0].column == 0 && result.findings[0].length == 3);
    CHECK(result.findings[0].token == "for");
    CHECK(lint_message(result.findings[0]) == "line 1: this for loop never runs: start is greater than stop with step 1");
    CHECK(result.findings[1].line == 4);
    CHECK(lint_message(result.findings[1]) == "line 4: this for loop never runs: start is less than stop with step -1");
    CHECK(result.findings[2].line == 7);
    CHECK(lint_message(result.findings[2]) == "line 7: this for loop runs only once: start equals stop");
    CHECK(result.findings[3].line == 10);
    CHECK(lint_message(result.findings[3]) == "line 10: for loop step is 0; the loop never advances");
    const auto clean = lint_luau(
        "for i = 1, 10 do\n"
        "    print(i)\n"
        "end\n"
        "for j = 10, 1, -1 do\n"
        "    print(j)\n"
        "end\n"
        "for k = 1, 10, 2 do\n"
        "    print(k)\n"
        "end\n"
        "local n = 3\n"
        "for m = n, 1, -1 do\n"
        "    print(m)\n"
        "end\n"
        "for _, v in ipairs({1, 2}) do\n"
        "    print(v)\n"
        "end\n");
    CHECK(clean.for_range == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_flags_unbalanced_assignment) {
    const auto result = lint_luau(
        "local a, b, c = 1, 2\n"
        "local d = 1, 2\n"
        "local e, f = 1\n"
        "local g, h = \"x\"\n"
        "print(a, b, c, d, e, f, g, h)\n");
    CHECK(result.unbalanced == 4);
    // The fixture also reads the nil names (c, f, h), so the new
    // UninitializedLocal check reports them too; keep the Unbalanced rows.
    std::vector<LintFinding> unbalanced;
    for (const LintFinding& f : result.findings) {
        if (f.kind == LintKind::Unbalanced) unbalanced.push_back(f);
    }
    CHECK(unbalanced.size() == 4);
    CHECK(unbalanced[0].kind == LintKind::Unbalanced);
    CHECK(unbalanced[0].line == 1 && unbalanced[0].column == 6 && unbalanced[0].length == 14);
    CHECK(unbalanced[0].token.empty());
    CHECK(lint_message(unbalanced[0]) == "line 1: 3 names but 2 values; extra names get nil");
    CHECK(unbalanced[1].line == 2 && unbalanced[1].column == 6 && unbalanced[1].length == 8);
    CHECK(lint_message(unbalanced[1]) == "line 2: 1 name but 2 values; extra values are dropped");
    CHECK(unbalanced[2].line == 3 && unbalanced[2].column == 6 && unbalanced[2].length == 8);
    CHECK(lint_message(unbalanced[2]) == "line 3: 2 names but 1 value; extra names get nil");
    CHECK(unbalanced[3].line == 4 && unbalanced[3].column == 6 && unbalanced[3].length == 8);
    CHECK(lint_message(unbalanced[3]) == "line 4: 2 names but 1 value; extra names get nil");
    const auto clean = lint_luau(
        "local function pair()\n"
        "    return 1, 2\n"
        "end\n"
        "local a, b = pair()\n"
        "local c, d = 1, 2\n"
        "local e, f = pair(), 1\n"
        "local g = {1, 2}\n"
        "local h, i = ...\n"
        "local j, k = \"x\", \"y\"\n"
        "local m, n = 1,\n"
        "    2\n"
        "print(a, b, c, d, e, f, g, h, i, j, k, m, n)\n");
    CHECK(clean.unbalanced == 0);
    CHECK(clean.findings.empty());
}

TEST(lint_flags_comparison_precedence) {
    const auto result = lint_luau(
        "local a = 1\n"
        "local b = 2\n"
        "local c = 3\n"
        "if not a == b then\n"
        "    print(\"bad\")\n"
        "end\n"
        "local diff = not a ~= b\n"
        "local same = a == b == c\n"
        "print(diff, same)\n");
    CHECK(result.comparison_precedence == 3);
    CHECK(result.findings.size() == 3);
    CHECK(result.findings[0].kind == LintKind::ComparisonPrecedence);
    CHECK(result.findings[0].line == 4 && result.findings[0].column == 3 && result.findings[0].length == 3);
    CHECK(result.findings[0].token == "not");
    CHECK(lint_message(result.findings[0]) ==
          "line 4: not X == Y parses as (not X) == Y; wrap the comparison in parentheses");
    CHECK(result.findings[1].line == 7 && result.findings[1].column == 13 && result.findings[1].length == 3);
    CHECK(lint_message(result.findings[1]) ==
          "line 7: not X ~= Y parses as (not X) ~= Y; wrap the comparison in parentheses");
    CHECK(result.findings[2].line == 8 && result.findings[2].column == 20 && result.findings[2].length == 2);
    CHECK(result.findings[2].token == "==");
    CHECK(lint_message(result.findings[2]) ==
          "line 8: comparison chained without parentheses; add parentheses to say what you mean");
    const auto clean = lint_luau(
        "local a = 1\n"
        "local b = 2\n"
        "local c = 3\n"
        "if not (a == b) then\n"
        "    print(\"ok\")\n"
        "end\n"
        "local ok = not a and b == c\n"
        "local same = (a == b) == true\n"
        "local map: Map<string, number> = {}\n"
        "print(ok, same, map)\n");
    CHECK(clean.comparison_precedence == 0);
    CHECK(clean.findings.empty());
}

TEST(fix_unused_name_prefixes_the_declaration) {
    const std::string source = "local spare = 1\nlocal function helper()\nend\nprint(2)\n";
    const auto var = fix_unused_name(source, 1, "spare");
    CHECK(var.changed && var.count == 1);
    CHECK(var.text == "local _spare = 1\nlocal function helper()\nend\nprint(2)\n");
    const auto fn = fix_unused_name(var.text, 2, "helper");
    CHECK(fn.changed && fn.count == 1);
    CHECK(fn.text == "local _spare = 1\nlocal function _helper()\nend\nprint(2)\n");
    const auto linted = lint_luau(fn.text);
    CHECK(linted.unused == 0);
    CHECK(linted.findings.empty());
    CHECK(!fix_unused_name(fn.text, 2, "helper").changed);
    CHECK(!fix_unused_name(source, 3, "spare").changed);
    CHECK(!fix_unused_name(source, 1, "other").changed);
    CHECK(!fix_unused_name("local _x = 1\n", 1, "_x").changed);
}


TEST(symbols_hover_text_and_doc_comments) {
    const std::string source =
        "--- Returns the distance between two points.\n"
        "--- Used by the scan loop.\n"
        "local function distance(a, b)\n"
        "    return math.abs(a - b)\n"
        "end\n"
        "\n"
        "--[[ The radius of the scan circle. ]]\n"
        "local radius = 8\n"
        "local hits = distance(radius, 2)\n"
        "print(hits)\n";
    const size_t call = source.find("distance(radius") + 2;
    const std::string hover = symbols::hover_text(source, call);
    CHECK(hover == "local function 'distance' \xc2\xb7 line 3\nlocal function distance(a, b)\n\n"
                   "Returns the distance between two points.\nUsed by the scan loop.");
    const size_t radius_use = source.find("radius, 2");
    const std::string r = symbols::hover_text(source, radius_use);
    CHECK(r == "local 'radius' \xc2\xb7 line 8\nlocal radius = 8\n\nThe radius of the scan circle.");
    CHECK(symbols::hover_text(source, source.find("math.abs")).empty());
    CHECK(symbols::doc_comment_above(source, 3) ==
          "Returns the distance between two points.\nUsed by the scan loop.");
    CHECK(symbols::doc_comment_above(source, 8) == "The radius of the scan circle.");
    CHECK(symbols::doc_comment_above(source, 9).empty());
    CHECK(symbols::doc_comment_above("-- plain\nlocal x = 1\n", 2).empty());
    const std::string block = "--[[\n  Line one.\n  Line two.\n]]\nlocal y = 2\n";
    CHECK(symbols::doc_comment_above(block, 5) == "Line one.\nLine two.");
    const std::string equals = "--[=[ note ]=]\nlocal z = 3\n";
    CHECK(symbols::doc_comment_above(equals, 2) == "note");
}

TEST(fix_comparison_precedence_wraps_the_comparison) {
    const std::string source = "if not a == b then\n    print(1)\nend\n";
    const auto fixed = fix_comparison_precedence(source, 1, 3);
    CHECK(fixed.changed && fixed.count == 1);
    CHECK(fixed.text == "if not (a == b) then\n    print(1)\nend\n");
    CHECK(lint_luau(fixed.text).comparison_precedence == 0);
    const auto again = fix_comparison_precedence(fixed.text, 1, 3);
    CHECK(!again.changed && again.text == fixed.text);
    const auto call = fix_comparison_precedence("print(not a ~= b and c)\n", 1, 6);
    CHECK(call.changed && call.text == "print(not (a ~= b) and c)\n");
    const auto multi = fix_comparison_precedence("local x = not a < b + 1\n", 1, 10);
    CHECK(multi.changed && multi.text == "local x = not (a < b + 1)\n");
    const auto wrapped = fix_comparison_precedence("if not a == f(x) then end\n", 1, 3);
    CHECK(wrapped.changed && wrapped.text == "if not (a == f(x)) then end\n");
    CHECK(!fix_comparison_precedence("if not (a == b) then end\n", 1, 3).changed);
    CHECK(!fix_comparison_precedence("local x = 1\n", 1, 0).changed);
}

TEST(fix_chained_comparison_wraps_the_left_comparison) {
    const std::string source = "local same = a == b == c\n";
    const auto fixed = fix_chained_comparison(source, 1, 20);
    CHECK(fixed.changed && fixed.count == 1);
    CHECK(fixed.text == "local same = (a == b) == c\n");
    CHECK(lint_luau(fixed.text).comparison_precedence == 0);
    const auto not_chain = fix_chained_comparison("if a ~= b ~= c then end\n", 1, 10);
    CHECK(not_chain.changed && not_chain.text == "if (a ~= b) ~= c then end\n");
    const auto call = fix_chained_comparison("print(a == b == c)\n", 1, 13);
    CHECK(call.changed && call.text == "print((a == b) == c)\n");
    const auto and_chain = fix_chained_comparison("local ok = x and a == b == c\n", 1, 24);
    CHECK(and_chain.changed && and_chain.text == "local ok = x and (a == b) == c\n");
    const auto wrapped = fix_chained_comparison("local ok = (a == b) == c\n", 1, 20);
    CHECK(!wrapped.changed);
    CHECK(!fix_chained_comparison("local x = 1\n", 1, 0).changed);
}

TEST(lint_flags_unused_import_and_placeholder_read) {
    const std::string source =
        "local M = require(script.Parent.M)\n"
        "local _ = 1\n"
        "print(_)\n";
    const LintResult result = lint_luau(source);
    CHECK(result.import_unused == 1);
    CHECK(result.placeholder_read == 1);
    bool import_row = false;
    bool placeholder_row = false;
    for (const LintFinding& f : result.findings) {
        if (f.kind == LintKind::ImportUnused) {
            import_row = true;
            CHECK(f.line == 1 && f.token == "M");
            CHECK(f.text == "import 'M' is never used; remove it or prefix with '_'");
        }
        if (f.kind == LintKind::PlaceholderRead) {
            placeholder_row = true;
            CHECK(f.line == 3 && f.token == "_");
            CHECK(f.text == "reading '_' uses the placeholder value; use a real name");
        }
    }
    CHECK(import_row && placeholder_row);
    const std::string clean =
        "local function f(_, x)\n"
        "    for _, v in ipairs(x) do\n"
        "        print(v)\n"
        "    end\n"
        "    local a, _ = 1, 2\n"
        "    _ = a\n"
        "    return a\n"
        "end\n"
        "f(1, {})\n";
    const LintResult ok = lint_luau(clean);
    CHECK(ok.placeholder_read == 0);
    CHECK(ok.import_unused == 0);
    CHECK(lint_luau("local M = require(script.Parent.M)\nprint(M)\n").import_unused == 0);
}

TEST(fix_all_sequence_cleans_the_fixable_lints) {
    std::string text =
        "local a, b, c = 1, 2, 3\n"
        "local spare = 1\n"
        "local M = require(script.Parent.M)\n"
        "local _ = 1\n"
        "wait(0.5)\n"
        "local ok = not a == b\n"
        "local same = a == b == c\n"
        "print(ok, same, _)\n";
    const auto dep = fix_deprecated(text);
    CHECK(dep.changed && dep.count == 1);
    text = dep.text;
    const LintResult lint = lint_luau(text);
    std::vector<LintFinding> findings = lint.findings;
    std::stable_sort(findings.begin(), findings.end(), [](const LintFinding& a, const LintFinding& b) {
        if (a.line != b.line) return a.line > b.line;
        return a.column > b.column;
    });
    int fixed = dep.count;
    for (const LintFinding& f : findings) {
        FixResult r;
        if (f.kind == LintKind::UnusedLocal || f.kind == LintKind::ImportUnused) {
            r = fix_unused_name(text, f.line, f.token);
        } else if (f.kind == LintKind::ComparisonPrecedence && f.token == "not") {
            r = fix_comparison_precedence(text, f.line, f.column);
        } else if (f.kind == LintKind::ComparisonPrecedence && (f.token == "==" || f.token == "~=")) {
            r = fix_chained_comparison(text, f.line, f.column);
        }
        if (r.changed) {
            text = r.text;
            fixed += r.count;
        }
    }
    CHECK(fixed == 5);
    CHECK(text ==
          "local a, b, c = 1, 2, 3\n"
          "local _spare = 1\n"
          "local _M = require(script.Parent.M)\n"
          "local _ = 1\n"
          "task.wait(0.5)\n"
          "local ok = not (a == b)\n"
          "local same = (a == b) == c\n"
          "print(ok, same, _)\n");
    const LintResult after = lint_luau(text);
    CHECK(after.findings.size() == 1);
    CHECK(after.findings[0].kind == LintKind::PlaceholderRead);
    CHECK(after.unused == 0 && after.import_unused == 0 && after.deprecated == 0 &&
          after.comparison_precedence == 0);
}

TEST(symbols_finds_local_declaration_and_references) {
    const std::string source =
        "local radius = 8\n"
        "local spare = 3\n"
        "local function scan(part)\n"
        "    local hits = 0\n"
        "    print(radius, part)\n"
        "    return hits\n"
        "end\n"
        "print(scan(nil), radius)\n";
    const size_t offset = source.find("print(radius") + 6;
    const symbols::Declaration decl = symbols::declaration_at(source, offset);
    CHECK(decl.valid());
    CHECK(decl.name == "radius");
    CHECK(decl.line == 1 && decl.column == 6 && decl.length == 6 && decl.kind == "local");
    const auto refs = symbols::references_of(source, decl);
    CHECK(refs.size() == 3);
    if (refs.size() == 3) {
        CHECK(refs[0].declaration && refs[0].line == 1 && refs[0].column == 6);
        CHECK(!refs[1].declaration && refs[1].line == 5 && refs[1].column == 10);
        CHECK(!refs[2].declaration && refs[2].line == 8 && refs[2].column == 17);
        CHECK(refs[1].preview == "print(radius, part)");
    }
    // Cursor right after the name still finds the symbol.
    const symbols::Declaration spare = symbols::declaration_at(source, source.find("spare") + 5);
    CHECK(spare.valid() && spare.name == "spare");
    CHECK(symbols::references_of(source, spare).size() == 1);
    // A name inside a comment or a string is not a use.
    const std::string noisy = "local x = 1\n-- x is here\nprint(\"x\")\nprint(x)\n";
    const auto noisy_decl = symbols::declaration_at(noisy, noisy.find("print(x)") + 6);
    CHECK(noisy_decl.valid() && noisy_decl.name == "x");
    CHECK(symbols::references_of(noisy, noisy_decl).size() == 2);
}

TEST(symbols_handles_parameters_and_for_vars) {
    const std::string source =
        "local function scan(part, count)\n"
        "    for i = 1, count do\n"
        "        print(i, part)\n"
        "    end\n"
        "    return part\n"
        "end\n"
        "scan(1, 2)\n";
    const auto part = symbols::declaration_at(source, source.find("print(i, part)") + 9);
    CHECK(part.valid() && part.name == "part" && part.kind == "parameter");
    CHECK(part.line == 1 && part.column == 20);
    const auto part_refs = symbols::references_of(source, part);
    CHECK(part_refs.size() == 3);
    if (part_refs.size() == 3) {
        CHECK(part_refs[0].declaration && part_refs[0].line == 1);
        CHECK(part_refs[1].line == 3 && part_refs[1].column == 17);
        CHECK(part_refs[2].line == 5 && part_refs[2].column == 11);
    }
    const auto i_decl = symbols::declaration_at(source, source.find("print(i, part)") + 6);
    CHECK(i_decl.valid() && i_decl.name == "i" && i_decl.kind == "for");
    CHECK(i_decl.line == 2 && i_decl.column == 8);
    CHECK(symbols::references_of(source, i_decl).size() == 2);
    // A local inside a block is not visible after the block closes.
    const std::string block = "if true then\n    local inner = 1\n    print(inner)\nend\nprint(inner)\n";
    const auto inner = symbols::declaration_at(block, block.find("print(inner)") + 6);
    CHECK(inner.valid() && inner.name == "inner");
    CHECK(symbols::references_of(block, inner).size() == 2);
    const auto after = symbols::declaration_at(block, block.rfind("print(inner)") + 6);
    CHECK(!after.valid());
}

TEST(symbols_rename_replaces_every_use_and_rejects_bad_names) {
    const std::string source =
        "local spare = 3\n"
        "local function scan(part)\n"
        "    print(part, spare)\n"
        "    return spare\n"
        "end\n"
        "print(scan(1))\n";
    const auto decl = symbols::declaration_at(source, source.find("spare"));
    CHECK(decl.valid() && decl.name == "spare");
    const auto renamed = symbols::rename_symbol(source, decl, "total");
    CHECK(renamed.ok() && renamed.count == 3);
    CHECK(renamed.text ==
          "local total = 3\n"
          "local function scan(part)\n"
          "    print(part, total)\n"
          "    return total\n"
          "end\n"
          "print(scan(1))\n");
    CHECK(symbols::rename_symbol(source, decl, "").error == "enter a name");
    CHECK(symbols::rename_symbol(source, decl, "local").error == "that name is a keyword");
    CHECK(symbols::rename_symbol(source, decl, "1x").error == "not a valid name");
    CHECK(symbols::rename_symbol(source, decl, "a b").error == "not a valid name");
    CHECK(symbols::rename_symbol(source, decl, "spare").count == 0);
    // A shadowing local stops the outer symbol.
    const std::string shadow =
        "local x = 1\n"
        "print(x)\n"
        "do\n"
        "    local x = 2\n"
        "    print(x)\n"
        "end\n"
        "print(x)\n";
    const auto outer = symbols::declaration_at(shadow, shadow.find("print(x)") + 6);
    CHECK(outer.valid() && outer.line == 1);
    const auto refs = symbols::references_of(shadow, outer);
    CHECK(refs.size() == 2);
    if (refs.size() == 2) {
        CHECK(refs[0].line == 1);
        CHECK(refs[1].line == 2);
    }
}

TEST(symbols_finds_member_function_declaration) {
    const std::string source =
        "local M = {}\n"
        "function M.greet(name)\n"
        "    print(\"hi \" .. name)\n"
        "end\n"
        "function M:wave()\n"
        "    return self\n"
        "end\n"
        "M.greet(\"bob\")\n"
        "M:wave()\n";
    const auto greet = symbols::declaration_at(source, source.find("M.greet(\"bob\")") + 2);
    CHECK(greet.valid() && greet.name == "greet" && greet.kind == "function");
    CHECK(greet.line == 2 && greet.column == 11);
    const auto greet_refs = symbols::references_of(source, greet);
    CHECK(greet_refs.size() == 2);
    if (greet_refs.size() == 2) {
        CHECK(greet_refs[0].declaration && greet_refs[0].line == 2);
        CHECK(!greet_refs[1].declaration && greet_refs[1].line == 8);
    }
    const auto wave = symbols::declaration_at(source, source.find("M:wave()") + 2);
    CHECK(wave.valid() && wave.name == "wave" && wave.kind == "method");
    CHECK(wave.line == 5 && wave.column == 11);
    // A global function called before its definition still resolves.
    const std::string forward = "run()\nlocal function helper()\nend\nfunction run()\nend\n";
    const auto run = symbols::declaration_at(forward, 0);
    CHECK(run.valid() && run.name == "run" && run.line == 4 && run.kind == "function");
    // Table field keys are not variable uses.
    const std::string table = "local x = 1\nlocal t = { x = 2 }\nprint(t.x, x)\n";
    const auto x_decl = symbols::declaration_at(table, table.find("local x") + 6);
    CHECK(x_decl.valid());
    const auto x_refs = symbols::references_of(table, x_decl);
    CHECK(x_refs.size() == 2);
    if (x_refs.size() == 2) {
        CHECK(x_refs[0].line == 1);
        CHECK(x_refs[1].line == 3 && x_refs[1].column == 11);
    }
}

TEST(profile_slug_normalizes_and_refuses_escape) {
    CHECK(paths::profile_slug(L"Alt-2") == L"alt-2");
    CHECK(paths::profile_slug(L"main_1") == L"main_1");
    CHECK(paths::profile_slug(L"..\\evil").empty());
    CHECK(paths::profile_slug(L"a/b").empty());
    CHECK(paths::profile_slug(L"two words").empty());
    CHECK(paths::profile_slug(L"").empty());
    CHECK(paths::profile_slug(std::wstring(40, L'a')).size() == 24);
}

TEST(arg_value_reads_a_flag_and_its_value) {
    const std::wstring line = L"\"C:\\Caesium.exe\" --profile alt-2 --sandbox";
    CHECK(paths::arg_value(line, L"--profile") == L"alt-2");
    CHECK(paths::arg_value(L"caesium.exe --profile=\"work one\"", L"--profile") == L"work one");
    CHECK(paths::arg_value(L"caesium.exe --profile", L"--profile").empty());
    CHECK(paths::arg_value(L"caesium.exe --profile-extra name", L"--profile").empty());
    CHECK(paths::arg_value(L"caesium.exe --sandbox", L"--profile").empty());
    CHECK(paths::arg_value(L"caesium.exe --profile=alt-2", L"--profile") == L"alt-2");
    CHECK(paths::arg_value(L"caesium.exe --profile-x --profile alt", L"--profile") == L"alt");
}

TEST(profile_directory_is_its_own_folder) {
    const std::wstring base = paths::app_data_directory();
    const std::wstring named = paths::app_data_directory(L"alt-2");
    CHECK(!named.empty());
    CHECK(named != base);
    CHECK(named.find(L"profiles") != std::wstring::npos);
    CHECK(paths::app_data_directory(L"") == base);
    CHECK(paths::app_data_directory(L"../..") == base);
}

TEST(hsl_to_rgb_primary_hues_and_clamps) {
    CHECK(cae::hsl_to_rgb(0.0f, 1.0f, 0.5f) == 0xFF0000u);
    CHECK(cae::hsl_to_rgb(60.0f, 1.0f, 0.5f) == 0xFFFF00u);
    CHECK(cae::hsl_to_rgb(120.0f, 1.0f, 0.5f) == 0x00FF00u);
    CHECK(cae::hsl_to_rgb(180.0f, 1.0f, 0.5f) == 0x00FFFFu);
    CHECK(cae::hsl_to_rgb(240.0f, 1.0f, 0.5f) == 0x0000FFu);
    CHECK(cae::hsl_to_rgb(300.0f, 1.0f, 0.5f) == 0xFF00FFu);
    // Hue wraps around the circle.
    CHECK(cae::hsl_to_rgb(360.0f, 1.0f, 0.5f) == 0xFF0000u);
    CHECK(cae::hsl_to_rgb(-60.0f, 1.0f, 0.5f) == 0xFF00FFu);
    CHECK(cae::hsl_to_rgb(480.0f, 1.0f, 0.5f) == 0x00FF00u);
    // Zero saturation is grey at any hue; lightness 0 and 1 are black and white.
    CHECK(cae::hsl_to_rgb(37.0f, 0.0f, 0.5f) == 0x808080u);
    CHECK(cae::hsl_to_rgb(37.0f, 1.0f, 0.0f) == 0x000000u);
    CHECK(cae::hsl_to_rgb(37.0f, 1.0f, 1.0f) == 0xFFFFFFu);
    // Out-of-range saturation and lightness are clamped, not wrapped.
    CHECK(cae::hsl_to_rgb(0.0f, 5.0f, 0.5f) == 0xFF0000u);
    CHECK(cae::hsl_to_rgb(0.0f, -2.0f, 0.25f) == 0x404040u);
    // Animated hues around the circle never repeat neighbours.
    CHECK(cae::hsl_to_rgb(0.0f, 0.82f, 0.64f) != cae::hsl_to_rgb(90.0f, 0.82f, 0.64f));
    // The RGB theme hue moves with the clock and wraps at the period.
    CHECK(cae::rgb_hue_at(0.0, 9000.0) == 0.0f);
    CHECK(cae::rgb_hue_at(2250.0, 9000.0) == 90.0f);
    CHECK(cae::rgb_hue_at(4500.0, 9000.0) == 180.0f);
    CHECK(cae::rgb_hue_at(9000.0, 9000.0) == 0.0f);
    CHECK(cae::rgb_hue_at(13500.0, 9000.0) == 180.0f);
    CHECK(cae::rgb_hue_at(-2250.0, 9000.0) == 270.0f);
    CHECK(cae::rgb_hue_at(100.0, 0.0) == 0.0f);
    CHECK(cae::rgb_hue_at(100.0, -5.0) == 0.0f);
    CHECK(cae::rgb_hue_at(1000.0, 9000.0) != cae::rgb_hue_at(5500.0, 9000.0));
}

TEST(completion_parses_prefix_and_member_trigger) {
    auto query = cae::complete::parse_query("  pri");
    CHECK(query.prefix == "pri");
    CHECK(query.trigger == 0);
    CHECK(query.receiver.empty());

    query = cae::complete::parse_query("game:");
    CHECK(query.prefix.empty());
    CHECK(query.trigger == ':');
    CHECK(query.receiver == "game");

    query = cae::complete::parse_query("task.sp");
    CHECK(query.prefix == "sp");
    CHECK(query.trigger == '.');
    CHECK(query.receiver == "task");

    query = cae::complete::parse_query("local x = game:Get");
    CHECK(query.prefix == "Get");
    CHECK(query.trigger == ':');
    CHECK(query.receiver == "game");

    query = cae::complete::parse_query("a.b.c");
    CHECK(query.receiver == "b");
    CHECK(query.prefix == "c");
}

TEST(completion_suggests_ranked_items_and_members) {
    const auto print_items = cae::complete::suggest("pri");
    CHECK(!print_items.empty());
    CHECK(print_items.front()->label == "print");

    const auto game_members = cae::complete::suggest("game:Get");
    CHECK(!game_members.empty());
    CHECK(game_members.front()->label == "GetService");
    CHECK(game_members.front()->insert == "GetService(\"Players\")");

    const auto task_members = cae::complete::suggest("task.");
    CHECK(task_members.size() == 5);
    bool has_wait = false;
    for (const auto* item : task_members) has_wait = has_wait || item->label == "wait";
    CHECK(has_wait);

    // Unknown receivers and ':' on non-services offer nothing instead of noise.
    CHECK(cae::complete::suggest("foo.bar").empty());
    CHECK(cae::complete::suggest("task:").empty());

    // Snippets are in the catalog and match by name.
    const auto snippets = cae::complete::suggest("for ");
    CHECK(!snippets.empty());
    CHECK(snippets.front()->kind == "snippet");
    CHECK(snippets.front()->insert.find("for i = 1, 10 do") != std::string::npos);

    // Limit is respected.
    CHECK(cae::complete::suggest("", 3).size() == 3);
}

TEST(completion_apply_replaces_only_the_prefix) {
    const auto items = cae::complete::suggest("pri");
    CHECK(!items.empty());
    if (items.empty()) return;
    const std::string text = "local s = 1\npri";
    const auto result = cae::complete::apply(text, text.size(), 3, *items.front());
    CHECK(result.ok);
    CHECK(result.replaced == 3);
    CHECK(result.text == "local s = 1\nprint()");
    CHECK(result.cursor == result.text.size());

    const std::string mid = "game:Get then";
    const auto member = cae::complete::suggest("game:Get");
    const auto mid_result = cae::complete::apply(mid, 8, 3, *member.front());
    CHECK(mid_result.ok);
    CHECK(mid_result.text == "game:GetService(\"Players\") then");
    CHECK(mid_result.cursor == 8 - 3 + std::string("GetService(\"Players\")").size());

    // Cursor past the end or erasing more than exists is refused/clamped safely.
    CHECK(!cae::complete::apply("abc", 99, 1, *items.front()).ok);
    const auto clamped = cae::complete::apply("ab", 1, 5, *items.front());
    CHECK(clamped.ok);
    CHECK(clamped.replaced == 1);
    CHECK(clamped.text == "print()b");
}

TEST(replace_counts_and_replaces_all) {
    CHECK(cae::replace::count_matches("a a A a", "a", true) == 3);
    CHECK(cae::replace::count_matches("a a A a", "a", false) == 4);
    CHECK(cae::replace::count_matches("aaaa", "aa", true) == 2);
    CHECK(cae::replace::count_matches("abc", "", true) == 0);

    const auto all = cae::replace::replace_all("print(1)\nprint(2)\n", "print", "warn", true);
    CHECK(all.ok);
    CHECK(all.count == 2);
    CHECK(all.text == "warn(1)\nwarn(2)\n");
    CHECK(all.offset == 0);
    CHECK(all.length == 4);

    const auto folded = cae::replace::replace_all("Aa aA", "a", "xy", false);
    CHECK(folded.ok && folded.count == 4 && folded.text == "xyxy xyxy");

    const auto removed = cae::replace::replace_all("a-b-c", "-", "", true);
    CHECK(removed.ok && removed.count == 2 && removed.text == "abc" && removed.length == 0);

    const auto none = cae::replace::replace_all("abc", "zz", "x", true);
    CHECK(!none.ok && none.count == 0 && none.text == "abc");

    const auto empty = cae::replace::replace_all("abc", "", "x", true);
    CHECK(!empty.ok && empty.text == "abc");

    // Replacement text is never scanned again.
    const auto grow = cae::replace::replace_all("a", "a", "aa", true);
    CHECK(grow.ok && grow.count == 1 && grow.text == "aa");

    // UTF-8 bytes around a match keep their layout.
    const auto utf = cae::replace::replace_all("\xC3\xA9 a \xC3\xA9", "a", "b", true);
    CHECK(utf.ok && utf.text == "\xC3\xA9 b \xC3\xA9" && utf.offset == 3);
}

TEST(replace_next_moves_forward_and_wraps) {
    const auto first = cae::replace::replace_next("a1 a2 a3", 0, "a", "b", true);
    CHECK(first.ok && first.text == "b1 a2 a3" && first.offset == 0 && first.length == 1);

    const auto middle = cae::replace::replace_next("a1 a2 a3", 1, "a", "b", true);
    CHECK(middle.ok && middle.text == "a1 b2 a3" && middle.offset == 3);

    const auto wraps = cae::replace::replace_next("a1 a2 a3", 7, "a", "b", true);
    CHECK(wraps.ok && wraps.text == "b1 a2 a3" && wraps.offset == 0);

    const auto at_end = cae::replace::replace_next("a1", 2, "a", "b", true);
    CHECK(at_end.ok && at_end.text == "b1");

    const auto past_end = cae::replace::replace_next("a1", 99, "a", "b", true);
    CHECK(past_end.ok && past_end.text == "b1");

    const auto case_fold = cae::replace::replace_next("xAy", 0, "a", "b", false);
    CHECK(case_fold.ok && case_fold.text == "xby");

    const auto missing = cae::replace::replace_next("abc", 0, "z", "b", true);
    CHECK(!missing.ok && missing.text == "abc" && missing.count == 0);
    CHECK(!cae::replace::replace_next("abc", 0, "", "b", true).ok);

    // Longer replacement shifts later offsets correctly.
    const auto longer = cae::replace::replace_next("x=a and =a", 0, "=a", "==b", true);
    CHECK(longer.ok && longer.text == "x==b and =a");
    const auto second = cae::replace::replace_next(longer.text, longer.offset + longer.length, "=a", "==b", true);
    CHECK(second.ok && second.text == "x==b and ==b" && second.offset == 9);
}

TEST(goto_line_parses_clamps_and_refuses) {
    CHECK(cae::nav::goto_line("12", 30) == 11);
    CHECK(cae::nav::goto_line(" 3 ", 30) == 2);
    CHECK(cae::nav::goto_line(":5", 30) == 4);
    CHECK(cae::nav::goto_line("1", 30) == 0);
    CHECK(cae::nav::goto_line("30", 30) == 29);
    CHECK(cae::nav::goto_line("999", 30) == 29);
    CHECK(cae::nav::goto_line("0", 30) == -1);
    CHECK(cae::nav::goto_line("-1", 30) == -1);
    CHECK(cae::nav::goto_line("12abc", 30) == -1);
    CHECK(cae::nav::goto_line("", 30) == -1);
    CHECK(cae::nav::goto_line("   ", 30) == -1);
    CHECK(cae::nav::goto_line(":", 30) == -1);
    CHECK(cae::nav::goto_line("5", 0) == -1);
}

TEST(cycle_index_wraps_and_handles_empty) {
    CHECK(cae::nav::cycle_index(0, 3, 1) == 1);
    CHECK(cae::nav::cycle_index(2, 3, 1) == 0);
    CHECK(cae::nav::cycle_index(0, 3, -1) == 2);
    CHECK(cae::nav::cycle_index(1, 3, -1) == 0);
    CHECK(cae::nav::cycle_index(-1, 3, 1) == 1);
    CHECK(cae::nav::cycle_index(9, 3, 1) == 1);
    CHECK(cae::nav::cycle_index(0, 1, 1) == 0);
    // Shift direction on a single tab and a pair: both wrap, both ways.
    CHECK(cae::nav::cycle_index(0, 1, -1) == 0);
    CHECK(cae::nav::cycle_index(1, 2, -1) == 0);
    CHECK(cae::nav::cycle_index(0, 2, -1) == 1);
    CHECK(cae::nav::cycle_index(0, 2, 1) == 1);
    CHECK(cae::nav::cycle_index(0, 0, 1) == -1);
    CHECK(cae::nav::cycle_index(0, -2, 1) == -1);
}

TEST(recent_push_dedupes_caps_and_labels) {
    using namespace cae::recent;
    std::vector<std::string> list;
    list = push(list, "");
    CHECK(list.empty());
    list = push(list, "   ");
    CHECK(list.empty());
    list = push(list, "C:\\scripts\\a.lua");
    list = push(list, "C:\\scripts\\b.lua");
    CHECK(list.size() == 2 && list[0] == "C:\\scripts\\b.lua");
    // Same file with other case and separators moves to the front once.
    list = push(list, "c:/scripts/A.LUA");
    CHECK(list.size() == 2 && list[0] == "c:/scripts/A.LUA" && list[1] == "C:\\scripts\\b.lua");
    for (int i = 0; i < 12; ++i) {
        list = push(list, "C:\\scripts\\s" + std::to_string(i) + ".lua");
    }
    CHECK(list.size() == kMaxRecent);
    CHECK(list.front() == "C:\\scripts\\s11.lua");
    CHECK(key("C:\\A\\B.lua") == "c:/a/b.lua");
    CHECK(label("C:\\scripts\\a.lua") == "a.lua");
    CHECK(label("c:/scripts/b.lua") == "b.lua");
    CHECK(label("plain.lua") == "plain.lua");
    const auto smaller = drop(list, "c:/scripts/S11.lua");
    CHECK(smaller.size() == kMaxRecent - 1);
    CHECK(smaller.front() == "C:\\scripts\\s10.lua");
    CHECK(drop(smaller, "C:\\nope.lua").size() == smaller.size());
    CHECK(drop(smaller, "").size() == smaller.size());
}

TEST(outfmt_formats_lines_and_snapshot_names) {
    const std::vector<std::pair<std::string, std::string>> lines = {
        {"app", "workspace ready"},
        {"print", "hello"},
        {"warn", "line 2: wait() is deprecated"},
    };
    CHECK(cae::outfmt::format_lines(lines) ==
          "[app] workspace ready\n[print] hello\n[warn] line 2: wait() is deprecated\n");
    CHECK(cae::outfmt::format_lines({}).empty());
    CHECK(cae::outfmt::snapshot_name(2026, 12, 15, 9, 5, 7) == "output-20261215-090507.txt");
    CHECK(cae::outfmt::snapshot_name(2026, 1, 2, 0, 0, 0) == "output-20260102-000000.txt");
}

TEST(editops_duplicate_line) {
    using namespace cae::editops;
    auto r = duplicate_line("alpha\nbeta\ngamma", 7); // inside "beta"
    CHECK(r.ok);
    CHECK(r.text == "alpha\nbeta\nbeta\ngamma");
    CHECK(r.cursor == 12);
    auto first = duplicate_line("alpha\nbeta", 2);
    CHECK(first.text == "alpha\nalpha\nbeta");
    CHECK(first.cursor == 8);
    auto last = duplicate_line("one\ntwo", 5);
    CHECK(last.text == "one\ntwo\ntwo");
    CHECK(last.cursor == 9);
    auto empty = duplicate_line("", 0);
    CHECK(empty.ok && empty.text == "\n" && empty.cursor == 1);
    auto tail = duplicate_line("a\n", 2);
    CHECK(tail.text == "a\n\n");
    CHECK(!duplicate_line("abc", 4).ok);
}

TEST(editops_toggle_comment) {
    using namespace cae::editops;
    const std::string code = "local a = 1\n  local b = 2\n\nreturn a + b";
    // Comment the first two lines via a selection ending at the start of line 3.
    size_t start = 0;
    size_t end = code.find("return");
    auto added = toggle_comment(code, start, end);
    CHECK(added.ok && added.commented);
    CHECK(added.text == "-- local a = 1\n  -- local b = 2\n\nreturn a + b");
    CHECK(added.sel_start == 0);
    CHECK(added.sel_end == end + 6);
    // Toggling the same range removes the marker and restores the text.
    auto removed = toggle_comment(added.text, added.sel_start, added.sel_end);
    CHECK(removed.ok && !removed.commented);
    CHECK(removed.text == code);
    // Empty selection comments just the cursor line, keeping indentation.
    auto one = toggle_comment(code, 15, 15);
    CHECK(one.text == "local a = 1\n  -- local b = 2\n\nreturn a + b");
    auto back = toggle_comment(one.text, one.sel_start, one.sel_end);
    CHECK(back.text == code);
    // No dash after the optional space means the space is kept on uncomment.
    auto tight = toggle_comment("--x = 1\ny = 2", 0, 0);
    CHECK(tight.text == "x = 1\ny = 2");
    // Mixed lines: only the uncommented line gets a marker.
    auto mixed = toggle_comment("-- a\nb", 0, 6);
    CHECK(mixed.commented);
    CHECK(mixed.text == "-- a\n-- b");
    // Blank text stays as is.
    auto blank = toggle_comment("  \n\n", 0, 4);
    CHECK(blank.ok && blank.text == "  \n\n");
    CHECK(!toggle_comment("abc", 0, 4).ok);
}

TEST(brackets_match_nested_and_both_directions) {
    using namespace cae::brackets;
    const std::string code = "local t = call(alpha[1], { x = (2 + 3) })\n";
    const size_t open_paren = code.find("call(") + 4;
    const size_t close_paren = code.rfind(')');
    auto forward = match(code, open_paren);
    CHECK(forward.ok);
    CHECK(forward.forward);
    CHECK(forward.open == '(' && forward.close == ')');
    CHECK(forward.from == open_paren);
    CHECK(forward.to == close_paren);
    // Cursor right after the closer jumps back to the opener.
    auto backward = match(code, close_paren + 1);
    CHECK(backward.ok);
    CHECK(!backward.forward);
    CHECK(backward.open == '(' && backward.close == ')');
    CHECK(backward.from == close_paren);
    CHECK(backward.to == open_paren);
    // Every bracket kind matches and nests independently.
    const std::string inner = "x = { [1] = (2) }";
    auto brace = match(inner, inner.find('{'));
    CHECK(brace.ok && brace.to == inner.find('}'));
    auto square = match(inner, inner.find('['));
    CHECK(square.ok && square.to == inner.find(']'));
    auto paren = match(inner, inner.find('('));
    CHECK(paren.ok && paren.to == inner.find(')'));
    CHECK(bracket_at(inner, inner.find('{')) == inner.find('{'));
    CHECK(bracket_at(inner, inner.find('{') + 1) == inner.find('{'));
    CHECK(bracket_at("()", 1) == 1);
    CHECK(bracket_at("abc", 1) == std::string::npos);
    CHECK(bracket_at("", 0) == std::string::npos);
}

TEST(brackets_skip_strings_and_comments) {
    using namespace cae::brackets;
    // A ')' inside a quoted string does not close the real call.
    const std::string quoted = "print(\"a ) b\", 'c ] d')\n";
    auto q = match(quoted, 5);
    CHECK(q.ok);
    CHECK(q.to == quoted.rfind(')'));
    // A bracket inside a string is rejected as not code.
    auto in_string = match(quoted, quoted.find(')'));
    CHECK(!in_string.ok);
    CHECK(in_string.error.find("string or comment") != std::string::npos);
    // Line comments hide brackets.
    const std::string commented = "if (x) then -- (\n  y = 1\nend\n";
    auto real = match(commented, commented.find("if (") + 3);
    CHECK(real.ok && real.to == commented.find(") then"));
    auto in_comment = match(commented, commented.find("-- (") + 3);
    CHECK(!in_comment.ok);
    CHECK(in_comment.error.find("string or comment") != std::string::npos);
    // Long strings and long comments hide brackets too.
    const std::string long_text = "local s = [[ ( ]]\nlocal t = { --[=[ ) ]=]\n}\n";
    auto long_brace = match(long_text, long_text.find('{'));
    CHECK(long_brace.ok && long_brace.to == long_text.rfind('}'));
    auto in_long_string = match(long_text, long_text.find("[[ ") + 3);
    CHECK(!in_long_string.ok);
    // Escaped quotes do not end a string early.
    const std::string escaped = "f(\"a \\\" ) b\")\n";
    auto esc = match(escaped, escaped.find('('));
    CHECK(esc.ok && esc.to == escaped.rfind(')'));
}

TEST(brackets_report_unmatched_and_mismatched) {
    using namespace cae::brackets;
    auto missing = match("call(a, b", 4);
    CHECK(!missing.ok);
    CHECK(missing.error == "unmatched '('");
    auto missing_close = match("x) + 1", 1);
    CHECK(!missing_close.ok);
    CHECK(missing_close.error == "unmatched ')'");
    auto none = match("local x = 1", 3);
    CHECK(!none.ok);
    CHECK(none.error == "no bracket at cursor");
    auto comma = match("f(a, b)", 4);
    CHECK(!comma.ok);
    CHECK(comma.error == "no bracket at cursor");
    auto mismatch = match("([)]", 0);
    CHECK(!mismatch.ok);
    CHECK(mismatch.error.find("mismatched") != std::string::npos);
    // Out-of-range cursors fail cleanly instead of reading past the text.
    auto high = match("(a)", 99);
    CHECK(!high.ok);
    CHECK(high.error == "no bracket at cursor");
    auto empty = match("", 0);
    CHECK(!empty.ok);
    // Cursor on whitespace after a closer looks back one byte.
    auto at_end = match("f(x)", 4);
    CHECK(at_end.ok && at_end.to == 1 && at_end.from == 3);
    // An opener as the last byte is unmatched, not a crash.
    auto trailing = match("f(", 2);
    CHECK(!trailing.ok);
    CHECK(trailing.error == "unmatched '('");
}

TEST(editops_typing_helpers) {
    using namespace cae::editops;
    // Enter after a block opener adds one 4-space indent after the newline.
    auto after_if = auto_indent("if ready then\n", 14);
    CHECK(after_if.ok && after_if.changed);
    CHECK(after_if.text == "if ready then\n    ");
    CHECK(after_if.cursor == 18);
    auto after_else = auto_indent("    else\n", 9);
    CHECK(after_else.changed && after_else.text == "    else\n    ");
    CHECK(after_else.cursor == 13);
    auto existing = auto_indent("if x then\n  y", 10);
    CHECK(existing.changed && existing.text == "if x then\n      y" && existing.cursor == 14);
    auto repeat = auto_indent("repeat\n", 7);
    CHECK(repeat.changed && repeat.text == "repeat\n    ");
    for (const char* opener : {"loop do", "local f = function(a)", "local t = {", "call(", "arr["}) {
        std::string line = std::string(opener) + "\n";
        auto r = auto_indent(line, line.size());
        CHECK(r.changed);
        CHECK(r.text == line + "    ");
    }
    // Plain lines, comments and partial words do not indent.
    CHECK(!auto_indent("local x = 1\n", 12).changed);
    CHECK(!auto_indent("-- do\n", 6).changed);
    CHECK(!auto_indent("local todo\n", 11).changed);
    CHECK(!auto_indent("if a then\n", 5).changed);
    CHECK(!auto_indent("abc", 3).changed);

    // Typing an opener inserts its closer and keeps the cursor inside.
    auto paren = auto_pair("print(", 6, '(');
    CHECK(paren.changed && paren.text == "print()" && paren.cursor == 6);
    auto brace = auto_pair("local t = {", 11, '{');
    CHECK(brace.changed && brace.text == "local t = {}" && brace.cursor == 11);
    auto quote = auto_pair("local s = '", 11, '\'');
    CHECK(quote.changed && quote.text == "local s = ''" && quote.cursor == 11);
    auto bracket = auto_pair("a[", 2, '[');
    CHECK(bracket.changed && bracket.text == "a[]" && bracket.cursor == 2);
    // Typing a closer that already follows the cursor skips over it.
    auto skip = auto_pair("print())", 7, ')');
    CHECK(skip.changed && skip.text == "print()" && skip.cursor == 7);
    auto skip_quote = auto_pair("'''", 2, '\'');
    CHECK(skip_quote.changed && skip_quote.text == "''" && skip_quote.cursor == 2);
    // A closer with nothing after it is left alone.
    CHECK(!auto_pair("print()", 6, ')').changed);
    CHECK(!auto_pair("a", 1, 'x').changed);
    CHECK(!auto_pair("", 0, '(').ok);

    // Backspace inside an empty pair removes the closer too.
    auto del = pair_backspace("print)", 5, '(');
    CHECK(del.changed && del.text == "print" && del.cursor == 5);
    auto del_quote = pair_backspace("'", 0, '\'');
    CHECK(del_quote.changed && del_quote.text == "" && del_quote.cursor == 0);
    auto del_not = pair_backspace("print(a)", 5, '(');
    CHECK(!del_not.changed && del_not.text == "print(a)" && del_not.cursor == 5);
    auto del_plain = pair_backspace("()", 0, '(');
    CHECK(!del_plain.changed && del_plain.text == "()");
    CHECK(!pair_backspace("()", 3, '(').ok);
}

TEST(editops_sort_lines_and_trim_trailing_whitespace) {
    using namespace cae::editops;
    const std::string code = "local c = 3\nlocal a = 1\nlocal b = 2";
    auto asc = sort_lines(code, 0, code.size(), false);
    CHECK(asc.ok && asc.changed);
    CHECK(asc.text == "local a = 1\nlocal b = 2\nlocal c = 3");
    CHECK(asc.sel_start == 0 && asc.sel_end == asc.text.size());
    // An empty selection sorts the whole document as well.
    auto whole = sort_lines(code, 5, 5, false);
    CHECK(whole.ok && whole.changed && whole.text == asc.text);
    auto desc = sort_lines(code, 0, code.size(), true);
    CHECK(desc.text == "local c = 3\nlocal b = 2\nlocal a = 1");
    // Only the touched lines move; the trailing newline stays where it was.
    const std::string partial = "z\nb\na\ntail\n";
    auto some = sort_lines(partial, 0, partial.find("\ntail"), false);
    CHECK(some.text == "a\nb\nz\ntail\n");
    CHECK(some.sel_start == 0 && some.sel_end == 5);
    // Already ordered: ok, nothing changed.
    auto ordered = sort_lines("a\nb", 0, 3, false);
    CHECK(ordered.ok && !ordered.changed && ordered.text == "a\nb");
    // Equal lines keep their original order.
    auto stable = sort_lines("b\nb\na", 0, 5, false);
    CHECK(stable.text == "a\nb\nb");
    CHECK(!sort_lines("a", 0, 5, false).ok);

    const std::string messy = "local a = 1   \t\nlocal b = 2  \r\n  \nreturn a";
    auto tidy = trim_trailing_whitespace(messy, 0, messy.size());
    CHECK(tidy.ok && tidy.changed);
    CHECK(tidy.text == "local a = 1\nlocal b = 2\n\nreturn a");
    // Empty selection trims the whole document too.
    auto tidy_all = trim_trailing_whitespace(messy, 4, 4);
    CHECK(tidy_all.ok && tidy_all.text == tidy.text);
    // Selection offsets past a trimmed line shift left by what was removed.
    const std::string inside = "abc  \ndef";
    auto shift = trim_trailing_whitespace(inside, 0, inside.find("def"));
    CHECK(shift.ok && shift.changed && shift.text == "abc\ndef");
    CHECK(shift.sel_end == 4);
    // Nothing to trim: ok, unchanged, selection untouched.
    auto clean = trim_trailing_whitespace("abc\ndef", 0, 3);
    CHECK(clean.ok && !clean.changed && clean.text == "abc\ndef");
    CHECK(clean.sel_start == 0 && clean.sel_end == 3);
    CHECK(!trim_trailing_whitespace("abc", 0, 9).ok);
}

TEST(editops_move_indent_and_outdent_lines) {
    using namespace cae::editops;
    const std::string code = "local a = 1\nlocal b = 2\nlocal c = 3";
    // Cursor on line 2 moves up: the lines swap and the cursor keeps its
    // column on the line it was on.
    const size_t on_b = code.find("b = 2");
    auto up = move_lines(code, on_b, on_b, -1);
    CHECK(up.ok && up.changed);
    CHECK(up.text == "local b = 2\nlocal a = 1\nlocal c = 3");
    CHECK(up.sel_start == 6 && up.sel_end == 6);
    auto down_again = move_lines(up.text, up.sel_start, up.sel_start, 1);
    CHECK(down_again.changed && down_again.text == code);
    CHECK(down_again.sel_start == 18 && down_again.sel_end == 18);
    // The first line cannot rise and the last line cannot fall: nothing moves.
    auto stuck_top = move_lines(code, 0, 0, -1);
    CHECK(stuck_top.ok && !stuck_top.changed && stuck_top.text == code);
    CHECK(stuck_top.sel_start == 0 && stuck_top.sel_end == 0);
    const size_t on_c = code.find("c = 3");
    auto stuck_bottom = move_lines(code, on_c, on_c, 1);
    CHECK(stuck_bottom.ok && !stuck_bottom.changed && stuck_bottom.text == code);
    CHECK(move_lines(code, 0, 0, 0).changed == false);
    CHECK(!move_lines(code, 0, 99, -1).ok);

    // A selection moves as a block and the selection follows it.
    const std::string blocks = "1\n2\n3\n4\n";
    auto block_up = move_lines(blocks, 2, 5, -1);
    CHECK(block_up.ok && block_up.changed);
    CHECK(block_up.text == "2\n3\n1\n4\n");
    CHECK(block_up.sel_start == 0 && block_up.sel_end == 3);
    CHECK(block_up.text.substr(block_up.sel_start, block_up.sel_end - block_up.sel_start) == "2\n3");
    auto block_down = move_lines(blocks, 2, 5, 1);
    CHECK(block_down.changed && block_down.text == "1\n4\n2\n3\n");
    CHECK(block_down.sel_start == 4 && block_down.sel_end == 7);
    CHECK(block_down.text.substr(block_down.sel_start, block_down.sel_end - block_down.sel_start) == "2\n3");
    // Line endings of a CRLF file and the final newline survive the move.
    auto crlf = move_lines("a\r\nb\r\n", 3, 3, -1);
    CHECK(crlf.changed && crlf.text == "b\r\na\r\n");

    // Indent adds one 4-space step to every non-blank touched line.
    const std::string body = "if x then\nlocal y = 1\nlocal z = 2\nend";
    const size_t first = body.find("local y");
    const size_t tail = body.find("\nend");
    auto indented = indent_lines(body, first, tail);
    CHECK(indented.ok && indented.changed);
    CHECK(indented.text == "if x then\n    local y = 1\n    local z = 2\nend");
    CHECK(indented.sel_start == first + 4 && indented.sel_end == tail + 8);
    auto outdented = outdent_lines(indented.text, indented.sel_start, indented.sel_end);
    CHECK(outdented.ok && outdented.changed && outdented.text == body);
    CHECK(outdented.sel_start == first && outdented.sel_end == tail);
    // Empty selection: the cursor line only, blank lines stay blank and a
    // cursor keeps its column, shifted by the indent its line gained.
    auto line_only = indent_lines(body, first + 3, first + 3);
    CHECK(line_only.changed && line_only.text == "if x then\n    local y = 1\nlocal z = 2\nend");
    CHECK(line_only.sel_start == first + 7 && line_only.sel_start == line_only.sel_end);
    auto blanks = indent_lines("a\n\n  \nb", 0, 7);
    CHECK(blanks.changed && blanks.text == "    a\n\n  \n    b");
    CHECK(indent_lines("\n", 0, 0).changed == false);
    CHECK(!indent_lines(body, 0, 999).ok);

    // Outdent removes up to 4 leading spaces, or one tab, and leaves lines
    // without indentation alone.
    auto steps = outdent_lines("    a\n\tb\n  c\nd", 0, 14);
    CHECK(steps.ok && steps.changed && steps.text == "a\nb\nc\nd");
    auto flat = outdent_lines("a\nb", 0, 3);
    CHECK(flat.ok && !flat.changed && flat.text == "a\nb");
    CHECK(flat.sel_start == 0 && flat.sel_end == 3);
    // A selection over an indented line shrinks as the indent goes away.
    auto shrink = outdent_lines("    abc\ndef", 0, 7);
    CHECK(shrink.changed && shrink.text == "abc\ndef");
    CHECK(shrink.sel_start == 0 && shrink.sel_end == 3);
    CHECK(!outdent_lines("a", 0, 4).ok);
}

TEST(settings_io_round_trips_and_validates) {
    using namespace cae::settings_io;
    CHECK(valid_theme("carbon") && valid_theme("rgb") && valid_theme("light"));
    CHECK(!valid_theme("violet") && !valid_theme(""));
    CHECK(clamp_font_size(5) == 12 && clamp_font_size(40) == 28 && clamp_font_size(18) == 18);
    CHECK(step_font_size(16, 2) == 18 && step_font_size(16, -2) == 14);
    CHECK(step_font_size(27, 2) == 28 && step_font_size(13, -2) == 12);

    Snapshot original;
    original.theme = "midnight";
    original.follow = false;
    original.console_height = 300.0;
    original.font_size = 20;
    original.autoexec = true;
    original.reduce_motion = true;
    const std::string text = to_json(original);
    Snapshot parsed;
    std::string error;
    CHECK(from_json(text, parsed, error));
    CHECK(error.empty());
    CHECK(parsed.theme == "midnight" && !parsed.follow && parsed.console_height == 300.0);
    CHECK(parsed.font_size == 20 && parsed.autoexec && parsed.reduce_motion);
    // Older exports without reduce_motion still import; a wrong type is refused.
    Snapshot legacy;
    CHECK(from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16,"autoexec":false})", legacy, error));
    CHECK(!legacy.reduce_motion);
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16,"autoexec":false,"reduce_motion":"yes"})", legacy, error));
    CHECK(error.find("reduce_motion") != std::string::npos);

    CHECK(!from_json("{not json", parsed, error));
    CHECK(!error.empty());
    CHECK(!from_json("[]", parsed, error));
    CHECK(!from_json(R"({"theme":"violet","follow":true,"console_height":210,"font_size":16,"autoexec":false})", parsed, error));
    CHECK(error.find("theme") != std::string::npos);
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":99,"autoexec":false})", parsed, error));
    CHECK(error.find("font_size") != std::string::npos);
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":10,"font_size":16,"autoexec":false})", parsed, error));
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16.5,"autoexec":false})", parsed, error));
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16})", parsed, error));
    CHECK(error.find("autoexec") != std::string::npos);
    // The parsed snapshot is untouched after failed imports.
    CHECK(parsed.theme == "midnight" && parsed.font_size == 20);
}

TEST(auto_save_setting_defaults_on_and_older_exports_import) {
    using namespace cae::settings_io;
    // Default on: an export that never mentions it keeps the feature alive.
    Snapshot modern;
    modern.auto_save = false;
    std::string error;
    CHECK(from_json(to_json(modern), modern, error));
    CHECK(!modern.auto_save);
    Snapshot legacy;
    CHECK(from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16,"autoexec":false})",
                    legacy, error));
    CHECK(legacy.auto_save);
    // A wrongly typed value is refused, never half-applied.
    CHECK(!from_json(R"({"theme":"carbon","follow":true,"console_height":210,"font_size":16,"autoexec":false,"auto_save":"yes"})",
                     legacy, error));
    CHECK(error.find("auto_save") != std::string::npos);
}

TEST(autoexec_scans_sorted_scripts_with_caps) {
    using namespace cae::autoexec;
    const std::filesystem::path root = std::filesystem::path(cae::paths::temp_directory()) / L"autoexec-test";
    std::error_code code;
    std::filesystem::remove_all(root, code);
    std::filesystem::create_directories(root, code);
    auto put = [&](const wchar_t* name, const std::string& data) {
        std::ofstream file(root / name, std::ios::binary);
        file << data;
    };
    put(L"b.lua", "print('b')\n");
    put(L"a.luau", "print('a')\n");
    put(L"readme.txt", "ignored");
    put(L"huge.lua", std::string(2048, 'x'));
    std::filesystem::create_directories(root / L"sub", code);
    {
        std::ofstream file(root / L"sub" / L"nested.lua", std::ios::binary);
        file << "print('nested')\n";
    }
    const auto flat = scan_folder(root.wstring(), 512, 8);
    CHECK(flat.size() == 2);
    CHECK(flat[0].name == "a.luau" && flat[1].name == "b.lua");
    CHECK(flat[0].relative == "a.luau");
    CHECK(scan_folder(root.wstring(), 512, 1).size() == 1);
    CHECK(scan_folder(root.wstring(), 4, 8).empty());
    CHECK(scan_folder((root / L"missing").wstring(), 512, 8).empty());
    const auto all = scan_workspace(root.wstring(), 512, 8);
    CHECK(all.size() == 3);
    CHECK(all[0].name == "a.luau");
    bool nested = false;
    for (const auto& item : all) {
        if (item.relative == "sub/nested.lua") nested = true;
    }
    CHECK(nested);
    std::filesystem::remove_all(root, code);
}

TEST(search_across_tabs) {
    using namespace cae::search;
    const std::vector<Source> sources = {
        {"demo.lua", "print('a')\nprint('b')\n"},
        {"other.lua", "local t = {}\nPRINT('c')\n"},
    };
    const Result folded = find_all(sources, "print", false, 100);
    CHECK(folded.matches.size() == 3 && folded.sources_matched == 2);
    const Result exact = find_all(sources, "print", true, 100);
    CHECK(exact.matches.size() == 2 && exact.sources_matched == 1);
    const Result limited = find_all(sources, "print", false, 1);
    CHECK(limited.truncated && limited.matches.size() == 1);
    CHECK(search::summarize(folded) == "3 matches in 2 tabs");
    CHECK(search::summarize(find_all(sources, "zzz", false, 100)) == "no matches");
}

TEST(script_hub_parses_roscripts_and_scriptblox) {
    using namespace cae::hub;
    CHECK(trending_url() == "https://api.roscripts.io/v1/scripts/trending");
    CHECK(scriptblox_search_url("blox fruits") == "https://scriptblox.com/api/script/search?page=1&q=blox%20fruits");
    CHECK(roscripts_search_url("blade ball") == "https://api.roscripts.io/v1/scripts/search?q=blade%20ball");
    CHECK(roscripts_detail_url("lst_1") == "https://api.roscripts.io/v1/scripts/lst_1");

    // RoScripts trending body (trimmed from the live API response).
    const std::string rs = R"JSON({"result":{"max":20,"scripts":[{"id":"lst_f25","shortId":"Z4cuzyI","title":"KEYLESS Perfect AUTO PARRY","description":"d","verified":false,"key":false,"patched":false,"views":264,"game":{"placeId":13772394625,"name":"Blade Ball"}},{"id":"lst_key","title":"Paid script","verified":true,"key":true,"views":10,"game":{"name":"Blox Fruits"}}]}})JSON";
    std::string error;
    const auto entries = parse_roscripts(rs, error);
    CHECK(error.empty());
    CHECK(entries.size() == 2);
    if (entries.size() == 2) {
        CHECK(entries[0].source == "roscripts");
        CHECK(entries[0].id == "lst_f25");
        CHECK(entries[0].title == "KEYLESS Perfect AUTO PARRY");
        CHECK(entries[0].game == "Blade Ball");
        CHECK(entries[0].keyless);
        CHECK(!entries[0].verified);
        CHECK(entries[0].views == 264);
        CHECK(entries[0].code.empty());
        CHECK(!entries[1].keyless);
        CHECK(entries[1].verified);
        CHECK(summary_line(entries[0]) == "Blade Ball \xc2\xb7 keyless \xc2\xb7 unverified \xc2\xb7 264 views");
        CHECK(summary_line(entries[1]) == "Blox Fruits \xc2\xb7 key \xc2\xb7 verified \xc2\xb7 10 views");
        CHECK(filtered(entries, true).size() == 1);
        CHECK(filtered(entries, false).size() == 2);
    }
    // Detail body carries the loadstring.
    const std::string detail = R"JSON({"result":{"script":{"id":"lst_f25","loadstring":"loadstring(game:HttpGet(\"https://script.roscripts.io/Z4cuzyI\"))()"}}})JSON";
    CHECK(parse_roscripts_loadstring(detail).find("game:HttpGet") != std::string::npos);
    CHECK(parse_roscripts_loadstring("{}").empty());
    CHECK(parse_roscripts("not json", error).empty());
    CHECK(!error.empty());
    CHECK(parse_roscripts(R"JSON({"result":{"nope":1}})JSON", error).empty());

    // ScriptBlox search body (trimmed from the live API response).
    const std::string sb = R"JSON({"result":{"totalPages":38,"scripts":[{"title":"[OP] Horizon Hub","slug":"Blox-Fruits-OP-Horizon-Hub-243345","verified":true,"key":true,"keyless":false,"views":5814,"isPatched":false,"game":{"gameId":2753915549,"name":"Blox Fruits"},"script":"loadstring(game:HttpGet(\"https://scriptblox.com/raw/Blox-Fruits-OP-Horizon-Hub-243345\"))()"}]}})JSON";
    const auto sbEntries = parse_scriptblox(sb, error);
    CHECK(error.empty());
    CHECK(sbEntries.size() == 1);
    if (sbEntries.size() == 1) {
        CHECK(sbEntries[0].source == "scriptblox");
        CHECK(sbEntries[0].id == "Blox-Fruits-OP-Horizon-Hub-243345");
        CHECK(sbEntries[0].game == "Blox Fruits");
        CHECK(!sbEntries[0].keyless);
        CHECK(sbEntries[0].verified);
        CHECK(sbEntries[0].code.find("loadstring(game:HttpGet") != std::string::npos);
    }
    CHECK(parse_scriptblox("{}", error).empty());
    CHECK(!error.empty());
}

TEST(script_hub_favorites_history_and_filters) {
    using namespace cae::hub;
    Entry blade;
    blade.source = "roscripts";
    blade.id = "lst_f25";
    blade.title = "KEYLESS Perfect AUTO PARRY";
    blade.game = "Blade Ball";
    blade.keyless = true;
    Entry fruits;
    fruits.source = "scriptblox";
    fruits.id = "Blox-Fruits-OP-Horizon-Hub-243345";
    fruits.title = "[OP] Horizon Hub";
    fruits.game = "Blox Fruits";
    Entry anon;
    anon.source = "manual";
    anon.title = "local snippet";
    CHECK(entry_key(blade) == "roscripts:lst_f25");
    CHECK(entry_key(anon) == "manual");

    std::vector<std::string> favorites;
    CHECK(toggle_favorite(favorites, blade));
    CHECK(toggle_favorite(favorites, fruits));
    CHECK(is_favorite(favorites, blade));
    CHECK(!is_favorite(favorites, anon));
    CHECK(matches_list(blade, "", "", false, true, false, favorites, {}));
    CHECK(!matches_list(anon, "", "", false, true, false, favorites, {}));
    // A fresh Entry with the same source:id keeps its star.
    Entry again = blade;
    CHECK(is_favorite(favorites, again));
    CHECK(!toggle_favorite(favorites, blade));
    CHECK(favorites.size() == 1);
    CHECK(!is_favorite(favorites, blade));
    // Star it again for the combined filter checks below.
    CHECK(toggle_favorite(favorites, blade));

    std::vector<std::string> recent;
    for (size_t i = 0; i < 25; ++i) {
        Entry item = blade;
        item.id = "id" + std::to_string(i);
        remember_recent(recent, item);
    }
    CHECK(recent.size() == 20);
    CHECK(recent.front() == "roscripts:id24");
    CHECK(recent.back() == "roscripts:id5");
    remember_recent(recent, blade);
    CHECK(recent.size() == 20);
    CHECK(recent.front() == "roscripts:lst_f25");
    remember_recent(recent, blade);
    CHECK(recent.size() == 20);
    CHECK(recent.front() == "roscripts:lst_f25");
    CHECK(recent[1] == "roscripts:id24");
    CHECK(matches_list(blade, "", "", false, false, true, {}, recent));
    CHECK(!matches_list(fruits, "", "", false, false, true, {}, recent));
    // Query, source and keyless still apply on top of the switches.
    CHECK(matches_list(blade, "parry", "", true, true, true, favorites, recent));
    CHECK(!matches_list(blade, "parry", "scriptblox", false, true, true, favorites, recent));
    CHECK(!matches_list(fruits, "", "", true, false, false, favorites, recent));
    CHECK(matches_list(blade, "", "", false, true, true, favorites, recent));

    // hub.json round trip; broken bodies leave all three out empty.
    favorites.clear();
    favorites.push_back("roscripts:lst_f25");
    favorites.push_back("scriptblox:abc");
    RunCounts runs;
    CHECK(run_count(runs, blade) == 0);
    CHECK(bump_run(runs, blade) == 1);
    CHECK(bump_run(runs, blade) == 2);
    CHECK(bump_run(runs, blade) == 3);
    CHECK(run_count(runs, blade) == 3);
    CHECK(bump_run(runs, fruits) == 1);
    CHECK(run_count(runs, anon) == 0);  // never run
    // A fresh Entry with the same source:id reads the same counter.
    CHECK(run_count(runs, again) == 3);
    // An entry with no id keys on the source alone.
    CHECK(bump_run(runs, anon) == 1);
    CHECK(runs.count("manual") == 1);
    const std::string body = meta_to_json(favorites, recent, runs);
    std::vector<std::string> f2;
    std::vector<std::string> r2;
    RunCounts runs2;
    meta_from_json(body, f2, r2, runs2);
    CHECK(f2 == favorites);
    CHECK(r2 == recent);
    CHECK(runs2.size() == 3);
    CHECK(run_count(runs2, blade) == 3);
    CHECK(run_count(runs2, fruits) == 1);
    CHECK(run_count(runs2, anon) == 1);
    meta_from_json("not json", f2, r2, runs2);
    CHECK(f2.empty() && r2.empty() && runs2.empty());
    meta_from_json("[1,2,3]", f2, r2, runs2);
    CHECK(f2.empty() && r2.empty() && runs2.empty());
    // Junk in the runs object is skipped, not clamped: bad keys, non-number
    // values, negatives and non-integers never reach the counter map.
    meta_from_json(R"JSON({"favorites":["a","a","",42,"b"],"history":["h1"],"runs":{"":4,"big":1e9,"neg":-2,"half":1.5,"txt":"x","ok":7}})JSON", f2, r2, runs2);
    CHECK(f2.size() == 2 && f2[0] == "a" && f2[1] == "b");
    CHECK(r2.size() == 1 && r2[0] == "h1");
    CHECK(runs2.size() == 1);
    CHECK(runs2["ok"] == 7);
    // A count of zero is not persisted at all.
    runs.erase("manual");
    runs["zero"] = 0;
    const std::string lean = meta_to_json(favorites, recent, runs);
    CHECK(lean.find("zero") == std::string::npos);
    CHECK(lean.find("\"runs\"") != std::string::npos);
}


TEST(lint_flags_deprecated_globals_and_unknown_types) {
    const std::string script =
        "local ok = ypcall(function() return 1 end)\n"
        "local t = elapsedTime()\n"
        "local part = Instance.new(\"Partt\")\n"
        "local good = Instance.new(\"Part\")\n"
        "local bad = Instance.new(\"Workspace\")\n"
        "if type(good) == \"numberr\" then print(t) end\n"
        "if typeof(good) == \"Vector3\" then print(ok) end\n"
        "if typeof(good) == \"Nope\" then print(bad) end\n"
        "local svc = game:GetService(\"Players\")\n"
        "local notsvc = game:GetService(\"Part\")\n"
        "local miss = game:GetService(\"Playres\")\n"
        "print(svc, notsvc, miss, part)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.deprecated_global == 2);
    CHECK(result.unknown_type == 6);
    auto has = [&](LintKind kind, const std::string& text) {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind && f.text.find(text) != std::string::npos) return true;
        }
        return false;
    };
    CHECK(has(LintKind::DeprecatedGlobal, "global 'ypcall' is deprecated; use 'pcall' instead"));
    CHECK(has(LintKind::DeprecatedGlobal, "global 'elapsedTime' is deprecated; use 'os.clock' instead"));
    CHECK(has(LintKind::UnknownType, "unknown class 'Partt'"));
    CHECK(has(LintKind::UnknownType, "class 'Workspace' cannot be created with Instance.new"));
    CHECK(has(LintKind::UnknownType, "unknown type 'numberr' (expected a primitive type)"));
    CHECK(has(LintKind::UnknownType, "unknown type 'Nope'"));
    CHECK(has(LintKind::UnknownType, "unknown service 'Playres'"));
    CHECK(has(LintKind::UnknownType, "'Part' is not a service"));
    // A local named like a deprecated global stays quiet.
    const LintResult quiet = lint_luau("local stats = { hits = 0 }\nprint(stats.hits)\n");
    CHECK(quiet.deprecated_global == 0);
    // wait() calls are the Deprecated check, not DeprecatedGlobal.
    const LintResult wait = lint_luau("wait(1)\nlocal f = wait\nprint(f)\n");
    CHECK(wait.deprecated == 1);
    CHECK(wait.deprecated_global == 1);
}

TEST(lint_flags_table_literals_and_uninitialized_locals) {
    const std::string script =
        "local cfg = { a = 1, a = 2, [\"a\"] = 3 }\n"
        "local list = { \"x\", \"y\", [2] = \"z\" }\n"
        "local idx = { [1] = \"a\", [1] = \"b\" }\n"
        "local ok = { a = 1, b = 2, [3] = \"c\" }\n"
        "local spare\n"
        "print(cfg, list, idx, ok, spare)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.table_literal == 4);
    CHECK(result.uninitialized == 1);
    auto has = [&](LintKind kind, const std::string& text) {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind && f.text.find(text) != std::string::npos) return true;
        }
        return false;
    };
    CHECK(has(LintKind::TableLiteral, "table field 'a' is a duplicate; previously defined at line 1"));
    CHECK(has(LintKind::TableLiteral, "table index 2 is a duplicate; previously defined as a list entry"));
    CHECK(has(LintKind::TableLiteral, "table index 1 is a duplicate; previously defined at line 3"));
    CHECK(has(LintKind::UninitializedLocal,
              "variable 'spare' defined at line 5 is never initialized or assigned"));
    // Assigned locals, calls on the right and `_` names stay quiet.
    const LintResult quiet = lint_luau(
        "local a, b = 1, 2\n"
        "local c, d = f()\n"
        "local e\n"
        "e = 2\n"
        "local _\n"
        "print(a, b, c, d, e, _)\n");
    CHECK(quiet.uninitialized == 0);
    CHECK(quiet.table_literal == 0);
    // `local a, b = 1` leaves b nil: reading it is reported.
    const LintResult partial = lint_luau("local a, b = 1\nprint(a, b)\n");
    CHECK(partial.uninitialized == 1);
}

TEST(lint_flags_global_used_as_local) {
    const std::string script =
        "local function testFunc(a)\n"
        "    if a < 5 then\n"
        "        b = 1\n"
        "    else\n"
        "        b = 2\n"
        "    end\n"
        "    print(b)\n"
        "end\n"
        "testFunc(3)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.global_local == 1);
    bool found = false;
    for (const LintFinding& f : result.findings) {
        if (f.kind == LintKind::GlobalUsedAsLocal) {
            found = f.text ==
                    "global 'b' is only used in the enclosing function 'testFunc'; consider changing it to local";
        }
    }
    CHECK(found);
    // Module scope globals stay quiet.
    const LintResult quiet = lint_luau(
        "total = 0\n"
        "local function add(n)\n"
        "    total = total + n\n"
        "end\n"
        "add(1)\n"
        "print(total)\n");
    CHECK(quiet.global_local == 0);
    // Written inside a function and read at module scope: never read before written.
    const LintResult late = lint_luau(
        "local function init()\n"
        "    cache = {}\n"
        "end\n"
        "init()\n"
        "print(cache)\n");
    CHECK(late.global_local == 1);
}

TEST(fix_misleading_and_or_removes_the_dead_part) {
    const std::string script =
        "local a = 1\n"
        "local b = 2\n"
        "local pick = a and false or b\n"
        "local other = a and nil or b\n"
        "print(pick, other)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.misleading_and_or == 2);
    int fixed_count = 0;
    std::string text = script;
    for (const LintFinding& f : result.findings) {
        if (f.kind != LintKind::MisleadingAndOr) continue;
        CHECK(misleading_and_or_fixable(text, f.line, f.column));
        const FixResult fix = fix_misleading_and_or(text, f.line, f.column);
        CHECK(fix.changed && fix.count == 1);
        text = fix.text;
        ++fixed_count;
    }
    CHECK(fixed_count == 2);
    CHECK(text == "local a = 1\nlocal b = 2\nlocal pick = b\nlocal other = b\nprint(pick, other)\n");
    CHECK(lint_luau(text).misleading_and_or == 0);
    // A call on the left side is not safe to drop: no fix is offered.
    const std::string call = "local x = getFlag() and false or 5\nprint(x)\n";
    const LintResult call_lint = lint_luau(call);
    CHECK(call_lint.misleading_and_or == 1);
    if (!call_lint.findings.empty()) {
        const LintFinding& f = call_lint.findings[0];
        CHECK(!misleading_and_or_fixable(call, f.line, f.column));
        CHECK(!fix_misleading_and_or(call, f.line, f.column).changed);
    }
    // `not` and parenthesized operands are fine to drop.
    const std::string neg = "local a = true\nlocal x = not a and false or 7\nprint(x)\n";
    const LintResult neg_lint = lint_luau(neg);
    CHECK(neg_lint.misleading_and_or == 1);
    if (!neg_lint.findings.empty()) {
        const LintFinding& f = neg_lint.findings[0];
        const FixResult fix = fix_misleading_and_or(neg, f.line, f.column);
        CHECK(fix.changed);
        CHECK(fix.text == "local a = true\nlocal x = 7\nprint(x)\n");
    }
}

TEST(fix_duplicate_condition_removes_the_branch) {
    const std::string script =
        "local score = 1\n"
        "if score == 1 then\n"
        "    print(\"one\")\n"
        "elseif score == 1 then\n"
        "    print(\"again\")\n"
        "else\n"
        "    print(\"other\")\n"
        "end\n";
    const LintResult result = lint_luau(script);
    CHECK(result.duplicate_condition == 1);
    const LintFinding* dup = nullptr;
    for (const LintFinding& f : result.findings) {
        if (f.kind == LintKind::DuplicateCondition) dup = &f;
    }
    CHECK(dup != nullptr);
    if (dup) {
        const FixResult fix = fix_duplicate_condition(script, dup->line, dup->column);
        CHECK(fix.changed && fix.count == 1);
        CHECK(fix.text ==
              "local score = 1\nif score == 1 then\n    print(\"one\")\nelse\n    print(\"other\")\nend\n");
        CHECK(lint_luau(fix.text).duplicate_condition == 0);
    }
    // One-line chain: the branch goes and the rest of the line stays.
    const std::string one_line = "local a = 1\nif a == 1 then print(1) elseif a == 1 then print(2) end\n";
    const LintResult one_lint = lint_luau(one_line);
    CHECK(one_lint.duplicate_condition == 1);
    if (!one_lint.findings.empty()) {
        const LintFinding& f = one_lint.findings[0];
        const FixResult fix = fix_duplicate_condition(one_line, f.line, f.column);
        CHECK(fix.changed);
        CHECK(fix.text == "local a = 1\nif a == 1 then print(1) end\n");
    }
}

TEST(fix_all_sequence_cleans_and_or_and_duplicate_branch) {
    std::string text =
        "local score = 1\n"
        "local pick = score and false or 5\n"
        "if score == 1 then\n"
        "    print(\"one\")\n"
        "elseif score == 1 then\n"
        "    print(\"again\")\n"
        "end\n"
        "print(pick)\n";
    for (int pass = 0; pass < 4; ++pass) {
        const LintResult lint = lint_luau(text);
        std::vector<LintFinding> findings = lint.findings;
        std::stable_sort(findings.begin(), findings.end(), [](const LintFinding& a, const LintFinding& b) {
            if (a.line != b.line) return a.line > b.line;
            return a.column > b.column;
        });
        bool changed = false;
        for (const LintFinding& f : findings) {
            FixResult r;
            if (f.kind == LintKind::MisleadingAndOr) {
                r = fix_misleading_and_or(text, f.line, f.column);
            } else if (f.kind == LintKind::DuplicateCondition) {
                r = fix_duplicate_condition(text, f.line, f.column);
            }
            if (r.changed) {
                text = r.text;
                changed = true;
            }
        }
        if (!changed) break;
    }
    CHECK(text ==
          "local score = 1\nlocal pick = 5\nif score == 1 then\n    print(\"one\")\nend\nprint(pick)\n");
    const LintResult after = lint_luau(text);
    CHECK(after.misleading_and_or == 0);
    CHECK(after.duplicate_condition == 0);
}

TEST(sighelp_finds_local_function_and_active_param) {
    const std::string script =
        "local function give_item(player, itemName, amount: number): boolean\n"
        "    return amount > 0\n"
        "end\n"
        "give_item(player, \"coins\", 10)\n";
    const size_t at = script.find("10)");
    const sighelp::Result sig = sighelp::signature_at(script, at);
    CHECK(sig.ok);
    CHECK(sig.name == "give_item");
    CHECK(sig.params.size() == 3);
    CHECK(sig.params[0] == "player");
    CHECK(sig.params[1] == "itemName");
    CHECK(sig.params[2] == "amount: number");
    CHECK(sig.returns == "boolean");
    CHECK(sig.active == 2);
    CHECK(sig.label() == "give_item(player, itemName, amount: number): boolean");
    // After the first comma the second parameter is active.
    const size_t first = script.find("\"coins\"");
    const sighelp::Result one = sighelp::signature_at(script, first);
    CHECK(one.ok && one.active == 1);
    // Outside a call there is no signature.
    CHECK(!sighelp::signature_at(script, 0).ok);
    CHECK(!sighelp::signature_at(script, script.size()).ok);
    // A method declared with a colon keeps its receiver.
    const std::string method =
        "local M = {}\n"
        "function M:wave(times)\n"
        "    print(times)\n"
        "end\n"
        "M:wave(2)\n";
    const sighelp::Result m = sighelp::signature_at(method, method.find("2)"));
    CHECK(m.ok);
    CHECK(m.name == "M:wave");
    CHECK(m.params.size() == 1 && m.params[0] == "times");
    CHECK(m.active == 0);
}

TEST(sighelp_reads_roblox_api_and_builtins) {
    const std::string script =
        "local Players = game:GetService(\"Players\")\n"
        "local list = Players:GetPlayers()\n"
        "local first = Players:GetPlayerByUserId(1)\n"
        "print(list, first)\n";
    const sighelp::Result svc = sighelp::signature_at(script, script.find("\"Players\""));
    CHECK(svc.ok);
    CHECK(svc.name == "game:GetService");
    CHECK(svc.params.size() == 1 && svc.params[0] == "className");
    CHECK(svc.returns == "Instance");
    CHECK(svc.active == 0);
    const sighelp::Result uid = sighelp::signature_at(script, script.find("1)"));
    CHECK(uid.ok);
    CHECK(uid.name == "Players:GetPlayerByUserId");
    CHECK(uid.params.size() == 1 && uid.params[0] == "userId");
    CHECK(uid.returns == "Player");
    const sighelp::Result players = sighelp::signature_at(script, script.find("()") + 1);
    CHECK(players.ok);
    CHECK(players.name == "Players:GetPlayers");
    CHECK(players.params.empty());
    CHECK(players.returns == "Instances");
    // Builtins and constructors.
    const std::string builtin =
        "local s = string.format(\"%d\", 1)\n"
        "local p = Instance.new(\"Part\")\n"
        "print(s, p)\n";
    const sighelp::Result fmt = sighelp::signature_at(builtin, builtin.find("\"%d\""));
    CHECK(fmt.ok);
    CHECK(fmt.name == "string.format");
    CHECK(fmt.params.size() == 2 && fmt.params[0] == "format");
    CHECK(fmt.returns == "string");
    const sighelp::Result inst = sighelp::signature_at(builtin, builtin.find("\"Part\""));
    CHECK(inst.ok);
    CHECK(inst.name == "Instance.new");
    CHECK(inst.params.size() == 2 && inst.params[0] == "className: string");
    CHECK(inst.returns == "Instance");
    CHECK(inst.active == 0);
    // Unknown callees have no signature.
    CHECK(!sighelp::signature_at("mystery(1)\n", 9).ok);
}

TEST(lint_flags_unknown_globals) {
    const auto result = lint_luau(
        "local known = 1\n"
        "print(known, game, workspace, task, math)\n"
        "print(mystery)\n"
        "mystery = 5\n"
        "print(mystery)\n"
        "function helper() return 1 end\n"
        "print(helper())\n"
        "print(typo)\n"
        "local x: Part = nil\n"
        "local y = x :: Part\n"
        "type Foo = { a: number }\n"
        "print(x, y)\n");
    CHECK(result.unknown_global == 1);
    CHECK(result.findings.size() == 1);
    const LintFinding* typo = nullptr;
    for (const auto& f : result.findings) {
        if (f.kind == LintKind::UnknownGlobal) typo = &f;
    }
    CHECK(typo != nullptr);
    if (typo) {
        CHECK(typo->line == 8);
        CHECK(typo->token == "typo");
        CHECK(lint_message(*typo) == "line 8: unknown global 'typo'; consider assigning to it first");
    }
    // setfenv scripts stay quiet; table keys and members are not globals.
    const auto quiet = lint_luau(
        "setfenv(1, {})\n"
        "print(injected)\n"
        "local t = { key = 1, [\"x\"] = 2 }\n"
        "print(t.key, t:method())\n");
    CHECK(quiet.unknown_global == 0);
}

TEST(lint_flags_same_line_and_multiline_statements) {
    const auto same = lint_luau(
        "print(1) print(2)\n"
        "local a = 1 local b = 2\n"
        "print(1); print(2)\n"
        "if true then print(1) print(2) end\n"
        "local function f() return 1 end\n"
        "print(a, b, f())\n");
    CHECK(same.same_line_statement == 3);
    CHECK(same.findings.size() == 3);
    CHECK(same.findings[0].line == 1 && same.findings[0].kind == LintKind::SameLineStatement);
    CHECK(lint_message(same.findings[0]) ==
          "line 1: a new statement is on the same line; add a semi-colon on the previous statement to silence");
    CHECK(same.findings[1].line == 2);
    CHECK(same.findings[2].line == 4);
    const auto multi = lint_luau(
        "local x = math.max(1,\n"
        "2)\n"
        "print(x)\n"
        "local y = math.max(1,\n"
        "    2)\n"
        "print(y)\n"
        "local t = {\n"
        "1,\n"
        "2,\n"
        "}\n"
        "print(t)\n");
    CHECK(multi.multiline_statement == 1);
    CHECK(multi.findings.size() == 1);
    CHECK(multi.findings[0].kind == LintKind::MultiLineStatement);
    CHECK(multi.findings[0].line == 2);
    CHECK(lint_message(multi.findings[0]) == "line 2: statement spans multiple lines; use indentation to silence");
}

TEST(lint_flags_duplicate_functions_and_implicit_returns) {
    const auto dup = lint_luau(
        "local M = {}\n"
        "function f() return 1 end\n"
        "function f() return 2 end\n"
        "function M.go() return 1 end\n"
        "function M.go() return 2 end\n"
        "if true then\n"
        "    local function g() return 1 end\n"
        "    print(g())\n"
        "else\n"
        "    local function g() return 2 end\n"
        "    print(g())\n"
        "end\n"
        "print(f(), M.go())\n");
    CHECK(dup.duplicate_function == 2);
    CHECK(dup.findings.size() == 2);
    CHECK(dup.findings[0].line == 3 && dup.findings[0].kind == LintKind::DuplicateFunction);
    CHECK(lint_message(dup.findings[0]) ==
          "line 3: duplicate function definition: 'f' also defined on line 2");
    CHECK(dup.findings[1].line == 5);
    CHECK(lint_message(dup.findings[1]) ==
          "line 5: duplicate function definition: 'M.go' also defined on line 4");
    const auto ret = lint_luau(
        "local function f1(a)\n"
        "    if not a then\n"
        "        return 5\n"
        "    end\n"
        "end\n"
        "local function f2(a)\n"
        "    if not a then\n"
        "        return\n"
        "    end\n"
        "end\n"
        "local function f3(a)\n"
        "    if not a then\n"
        "        return 5\n"
        "    else\n"
        "        return\n"
        "    end\n"
        "end\n"
        "local function f4(a)\n"
        "    for i in pairs(a) do\n"
        "        if i > 5 then\n"
        "            return i\n"
        "        end\n"
        "    end\n"
        "    print(\"not found\")\n"
        "end\n"
        "local function f5(a)\n"
        "    for i in pairs(a) do\n"
        "        if i > 5 then\n"
        "            return i\n"
        "        end\n"
        "    end\n"
        "    error(\"not found\")\n"
        "end\n"
        "local function f6(a)\n"
        "    while true do\n"
        "        if a then return 1 end\n"
        "    end\n"
        "end\n"
        "return f1, f2, f3, f4, f5, f6\n");
    CHECK(ret.implicit_return == 2);
    CHECK(ret.findings.size() == 2);
    CHECK(ret.findings[0].line == 4);
    CHECK(lint_message(ret.findings[0]) ==
          "line 4: function 'f1' can implicitly return no values even though there's an explicit return at line 3; add explicit return to silence");
    CHECK(ret.findings[1].line == 24);
    CHECK(lint_message(ret.findings[1]) ==
          "line 24: function 'f4' can implicitly return no values even though there's an explicit return at line 21; add explicit return to silence");
}

TEST(lint_flags_comment_directives_and_integer_parsing) {
    const auto dir = lint_luau(
        "--!strict\n"
        "--!strict\n"
        "--!nolint UnknownGlobl\n"
        "--!optimize 9\n"
        "--!native extra\n"
        "--!strictt\n"
        "print(1)\n"
        "--!nolint UnknownGlobal\n");
    CHECK(dir.comment_directive == 6);
    CHECK(dir.findings.size() == 6);
    CHECK(lint_message(dir.findings[0]) ==
          "line 2: comment directive with the type checking mode has already been used");
    CHECK(lint_message(dir.findings[1]) ==
          "line 3: nolint directive refers to unknown lint rule 'UnknownGlobl'; did you mean 'UnknownGlobal'?");
    CHECK(lint_message(dir.findings[2]) ==
          "line 4: optimize directive uses unknown optimization level '9', 0..2 expected");
    CHECK(lint_message(dir.findings[3]) == "line 5: native directive has extra symbols at the end of the line");
    CHECK(lint_message(dir.findings[4]) == "line 6: unknown comment directive 'strictt'; did you mean 'strict'?");
    CHECK(lint_message(dir.findings[5]) ==
          "line 8: comment directive is ignored because it is placed after the first non-comment token");
    const auto nums = lint_luau(
        "local _a = 0b10000000000000000000000000000000000000000000000000000000000000000\n"
        "local _b = 0x10000000000000000\n"
        "local _c = 10000000000000001\n"
        "local _d = 10000000000000000\n"
        "local _e = 9007199254740993\n"
        "local _f = 9007199254740992\n"
        "local _g = 0x20000000000001\n"
        "local _h = 0x20000000000000\n"
        "local _i = 1.5\n"
        "print(_a, _b, _c, _d, _e, _f, _g, _h, _i)\n");
    CHECK(nums.integer_parsing == 5);
    CHECK(nums.findings.size() == 5);
    CHECK(lint_message(nums.findings[0]) ==
          "line 1: binary number literal exceeded available precision and was truncated to 2^64");
    CHECK(lint_message(nums.findings[1]) ==
          "line 2: hexadecimal number literal exceeded available precision and was truncated to 2^64");
    CHECK(lint_message(nums.findings[2]) ==
          "line 3: number literal exceeded available precision and was truncated to closest representable number");
    CHECK(nums.findings[3].line == 5);
    CHECK(nums.findings[4].line == 7);
}

TEST(lint_flags_table_operations_and_format_strings) {
    const auto tab = lint_luau(
        "local t = { 1, 2 }\n"
        "table.insert(t, 0, 3)\n"
        "table.insert(t, #t, 4)\n"
        "table.insert(t, #t + 1, 5)\n"
        "table.remove(t, 0)\n"
        "table.remove(t, #t - 1)\n"
        "table.move(t, 0, 1, 2)\n"
        "table.move(t, 1, 2, 0)\n"
        "table.create(3, {})\n"
        "table.create(3, t)\n"
        "print(t)\n");
    CHECK(tab.table_operations == 8);
    CHECK(tab.findings.size() == 8);
    CHECK(lint_message(tab.findings[0]) ==
          "line 2: table.insert uses index 0 but arrays are 1-based; did you mean 1 instead?");
    CHECK(tab.findings[0].token == "insert-zero");
    CHECK(tab.findings[1].token == "insert");
    CHECK(tab.findings[2].token == "insert-append");
    CHECK(tab.findings[3].token == "remove-zero");
    CHECK(tab.findings[4].token == "remove");
    CHECK(tab.findings[5].token == "move-zero");
    CHECK(tab.findings[6].token == "move-zero-to");
    CHECK(tab.findings[7].token == "create");
    CHECK(lint_message(tab.findings[7]) ==
          "line 9: table.create with a table literal will reuse the same object for all elements; consider using a for loop instead");
    const auto fmt = lint_luau(
        "local a = string.format(\"%d %s\", 1, \"x\")\n"
        "local b = string.format(\"%z\", 1)\n"
        "local c = string.pack(\"i4\", 1)\n"
        "local d = string.pack(\"i99\", 1)\n"
        "local e = string.match(\"abc\", \"(a\")\n"
        "local f = string.gsub(\"abc\", \"(a)\", \"%2\")\n"
        "local g = os.date(\"%Y-%m-%d\")\n"
        "local h = os.date(\"%Q\")\n"
        "local i = (\"%d\"):format(1)\n"
        "local j = (\"%z\"):format(1)\n"
        "print(a, b, c, d, e, f, g, h, i, j)\n");
    CHECK(fmt.format_string == 6);
    CHECK(fmt.findings.size() == 6);
    CHECK(lint_message(fmt.findings[0]) ==
          "line 2: invalid format string: invalid format specifier: must be a string format specifier or %");
    CHECK(lint_message(fmt.findings[1]) == "line 4: invalid pack format: integer size must be in range [1,16]");
    CHECK(lint_message(fmt.findings[2]) ==
          "line 5: invalid match pattern: expected ) at the end of the string to close a capture");
    CHECK(lint_message(fmt.findings[3]) ==
          "line 6: invalid match replacement: invalid capture index, must refer to pattern capture");
    CHECK(lint_message(fmt.findings[4]) ==
          "line 8: invalid date format: unexpected replacement character; must be a date format specifier or %");
    CHECK(lint_message(fmt.findings[5]) ==
          "line 10: invalid format string: invalid format specifier: must be a string format specifier or %");
}

TEST(lint_flags_unknown_members_and_dot_method_calls) {
    const std::string script =
        "local part = Instance.new(\"Part\")\n"
        "part.Anchored = true\n"
        "part.Anchord = true\n"
        "part.Anchord\n"
        "part.Foo = 1\n"
        "part.Foo\n"
        "part:Destroy()\n"
        "part.Destroy()\n"
        "part:Destory()\n"
        "part.anchored = true\n"
        "local ok = part.anchored\n"
        "local model = Instance.new(\"Model\")\n"
        "model.PrimaryPart = part\n"
        "local base: BasePart = part\n"
        "base.Anchored = true\n"
        "base.Shape = Enum.PartType.Ball\n"
        "local cam = workspace.CurrentCamera\n"
        "cam.FieldOfView = 70\n"
        "cam.FeildOfView = 70\n"
        "workspace.Gravity = 196\n"
        "workspace.Gravty = 196\n"
        "local player = game:GetService(\"Players\").LocalPlayer\n"
        "player.Character = nil\n"
        "player.Charcter = nil\n"
        "local function touch(p: Part)\n"
        "    p.Anchord = true\n"
        "end\n"
        "local function loose(inst: Instance)\n"
        "    inst.PrimaryPart = nil\n"
        "end\n"
        "local changed = Instance.new(\"Part\")\n"
        "changed = 5\n"
        "changed.Anchord = true\n"
        "print(ok, model, base, cam, player, touch, loose, changed)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.unknown_member == 9);
    CHECK(result.dot_method_call == 1);
    CHECK(result.deprecated_api == 0);
    CHECK(result.unknown_enum == 0);
    auto find = [&](LintKind kind, int line) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind && f.line == line) return &f;
        }
        return nullptr;
    };
    const LintFinding* write = find(LintKind::UnknownMember, 3);
    CHECK(write != nullptr);
    if (write) {
        CHECK(write->text == "unknown member 'Anchord' on Part; did you mean 'Anchored'?");
        CHECK(write->column == 5 && write->length == 7);
        CHECK(write->token == "Anchord" && write->suggestion == "Anchored");
    }
    const LintFinding* read = find(LintKind::UnknownMember, 4);
    CHECK(read != nullptr);
    if (read) CHECK(read->text == "unknown member 'Anchord' on Part; did you mean 'Anchored'?");
    const LintFinding* plain = find(LintKind::UnknownMember, 5);
    CHECK(plain != nullptr);
    if (plain) {
        CHECK(plain->text == "unknown member 'Foo' on Part");
        CHECK(plain->suggestion.empty());
    }
    CHECK(find(LintKind::UnknownMember, 6) == nullptr);
    CHECK(find(LintKind::UnknownMember, 7) == nullptr);
    const LintFinding* dot = find(LintKind::DotMethodCall, 8);
    CHECK(dot != nullptr);
    if (dot) {
        CHECK(dot->text == "method 'Destroy' is called with '.'; use ':' instead");
        CHECK(dot->column == 4 && dot->length == 1);
        CHECK(dot->token == "Destroy" && dot->suggestion == ":");
    }
    const LintFinding* typo_call = find(LintKind::UnknownMember, 9);
    CHECK(typo_call != nullptr);
    if (typo_call) {
        CHECK(typo_call->text == "unknown member 'Destory' on Part; did you mean 'Destroy'?");
    }
    const LintFinding* lower_write = find(LintKind::UnknownMember, 10);
    CHECK(lower_write != nullptr);
    if (lower_write) {
        CHECK(lower_write->text == "unknown member 'anchored' on Part; did you mean 'Anchored'?");
    }
    CHECK(find(LintKind::UnknownMember, 11) == nullptr);
    CHECK(find(LintKind::UnknownMember, 13) == nullptr);
    CHECK(find(LintKind::UnknownMember, 15) == nullptr);
    CHECK(find(LintKind::UnknownMember, 16) == nullptr);
    CHECK(find(LintKind::UnknownMember, 18) == nullptr);
    const LintFinding* cam_typo = find(LintKind::UnknownMember, 19);
    CHECK(cam_typo != nullptr);
    if (cam_typo) {
        CHECK(cam_typo->text == "unknown member 'FeildOfView' on Camera; did you mean 'FieldOfView'?");
    }
    CHECK(find(LintKind::UnknownMember, 20) == nullptr);
    const LintFinding* gravity = find(LintKind::UnknownMember, 21);
    CHECK(gravity != nullptr);
    if (gravity) {
        CHECK(gravity->text == "unknown member 'Gravty' on Workspace; did you mean 'Gravity'?");
    }
    CHECK(find(LintKind::UnknownMember, 23) == nullptr);
    const LintFinding* player_typo = find(LintKind::UnknownMember, 24);
    CHECK(player_typo != nullptr);
    if (player_typo) {
        CHECK(player_typo->text == "unknown member 'Charcter' on Player; did you mean 'Character'?");
    }
    const LintFinding* param = find(LintKind::UnknownMember, 26);
    CHECK(param != nullptr);
    if (param) CHECK(param->text == "unknown member 'Anchord' on Part; did you mean 'Anchored'?");
    CHECK(find(LintKind::UnknownMember, 29) == nullptr);
    CHECK(find(LintKind::UnknownMember, 33) == nullptr);
}

TEST(lint_flags_unknown_enums_and_deprecated_api) {
    const std::string script =
        "local a = Enum.Material.Plastic\n"
        "local b = Enum.Material.plstic\n"
        "local c = Enum.Materail.Plastic\n"
        "local d = Enum.Material:GetEnumItems()\n"
        "local e = Enum.Material:FromName(\"Plastic\")\n"
        "local f = Enum.Material:FromName(\"plstic\")\n"
        "local part = Instance.new(\"Part\")\n"
        "part:Remove()\n"
        "part:Destroy()\n"
        "part.destroy()\n"
        "local humanoid = Instance.new(\"Humanoid\")\n"
        "humanoid:LoadAnimation(nil)\n"
        "local model = Instance.new(\"Model\")\n"
        "model:SetPrimaryPartCFrame(CFrame.new())\n"
        "print(a, b, c, d, e, f, part, humanoid, model)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.unknown_enum == 3);
    CHECK(result.deprecated_api == 4);
    CHECK(result.unknown_member == 0);
    CHECK(result.dot_method_call == 0);
    auto find = [&](LintKind kind, int line) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind && f.line == line) return &f;
        }
        return nullptr;
    };
    CHECK(find(LintKind::UnknownEnum, 1) == nullptr);
    const LintFinding* item = find(LintKind::UnknownEnum, 2);
    CHECK(item != nullptr);
    if (item) {
        CHECK(item->text == "unknown item 'plstic' on Enum.Material; did you mean 'Plastic'?");
        CHECK(item->column == 24 && item->length == 6);
        CHECK(item->token == "plstic" && item->suggestion == "Plastic");
    }
    const LintFinding* en = find(LintKind::UnknownEnum, 3);
    CHECK(en != nullptr);
    if (en) {
        CHECK(en->text == "unknown enum 'Materail'; did you mean 'Material'?");
        CHECK(en->column == 15 && en->length == 8);
        CHECK(en->token == "Materail" && en->suggestion == "Material");
    }
    CHECK(find(LintKind::UnknownEnum, 4) == nullptr);
    CHECK(find(LintKind::UnknownEnum, 5) == nullptr);
    const LintFinding* from_name = find(LintKind::UnknownEnum, 6);
    CHECK(from_name != nullptr);
    if (from_name) {
        CHECK(from_name->text == "unknown item 'plstic' on Enum.Material; did you mean 'Plastic'?");
        CHECK(from_name->column == 33 && from_name->length == 8);
        CHECK(from_name->token == "plstic" && from_name->suggestion == "Plastic");
    }
    const LintFinding* remove = find(LintKind::DeprecatedApi, 8);
    CHECK(remove != nullptr);
    if (remove) {
        CHECK(remove->text == "member 'Remove' on Part is deprecated");
        CHECK(remove->column == 5 && remove->length == 6 && remove->token == "Remove");
    }
    CHECK(find(LintKind::DeprecatedApi, 9) == nullptr);
    const LintFinding* lower = find(LintKind::DeprecatedApi, 10);
    CHECK(lower != nullptr);
    if (lower) CHECK(lower->text == "member 'destroy' on Part is deprecated");
    const LintFinding* load = find(LintKind::DeprecatedApi, 12);
    CHECK(load != nullptr);
    if (load) CHECK(load->text == "member 'LoadAnimation' on Humanoid is deprecated");
    const LintFinding* primary = find(LintKind::DeprecatedApi, 14);
    CHECK(primary != nullptr);
    if (primary) CHECK(primary->text == "member 'SetPrimaryPartCFrame' on Model is deprecated");
}

TEST(lint_flags_not_method_and_bad_property_signal) {
    const std::string script =
        "local part = Instance.new(\"Part\")\n"
        "part:Touched()\n"
        "part:Anchored()\n"
        "part:GetPropertyChangedSignal(\"Colr\")\n"
        "part:GetPropertyChangedSignal(\"Anchored\")\n"
        "part.FindFirstChild(part, \"x\")\n"
        "part:FindFirstChild(\"x\")\n"
        "print(part)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.unknown_member == 3);
    CHECK(result.dot_method_call == 0);
    auto find = [&](int line) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.line == line) return &f;
        }
        return nullptr;
    };
    const LintFinding* event_call = find(2);
    CHECK(event_call != nullptr);
    if (event_call) {
        CHECK(event_call->kind == LintKind::UnknownMember);
        CHECK(event_call->text == "'Touched' on Part is an event, not a method");
        CHECK(event_call->column == 5 && event_call->length == 7 && event_call->token == "Touched");
    }
    const LintFinding* prop_call = find(3);
    CHECK(prop_call != nullptr);
    if (prop_call) {
        CHECK(prop_call->kind == LintKind::UnknownMember);
        CHECK(prop_call->text == "'Anchored' on Part is a property, not a method");
    }
    const LintFinding* signal = find(4);
    CHECK(signal != nullptr);
    if (signal) {
        CHECK(signal->kind == LintKind::UnknownMember);
        CHECK(signal->text == "unknown property 'Colr' on Part; did you mean 'Color'?");
        CHECK(signal->column == 30 && signal->length == 6);
        CHECK(signal->token == "Colr" && signal->suggestion == "Color");
    }
    CHECK(find(5) == nullptr);
    CHECK(find(6) == nullptr);
    CHECK(find(7) == nullptr);
    // A case-only property name in the string gets a quoted quick fix.
    const LintResult lower = lint_luau(
        "local part = Instance.new(\"Part\")\n"
        "part:GetPropertyChangedSignal(\"anchored\")\n"
        "print(part)\n");
    CHECK(lower.unknown_member == 1);
    if (!lower.findings.empty()) {
        const LintFinding& f = lower.findings[0];
        CHECK(f.suggestion == "Anchored");
        CHECK(api_fix_text("local part = Instance.new(\"Part\")\n"
                           "part:GetPropertyChangedSignal(\"anchored\")\n"
                           "print(part)\n",
                           f) == "\"Anchored\"");
    }
}

TEST(lint_flags_read_only_writes_and_deprecated_enum_items) {
    const std::string script =
        "local part = Instance.new(\"Part\")\n"
        "part.Anchored = true\n"
        "part.Size = Vector3.new(4, 1, 2)\n"
        "part.Size.X = 5\n"
        "part.Parent = workspace\n"
        "part.ClassName = \"Part\"\n"
        "part.Mass = 10\n"
        "part.Mass += 1\n"
        "part.Mass == 10\n"
        "local base: BasePart = part\n"
        "base.Mass = 2\n"
        "workspace.Terrain = nil\n"
        "local p = game:GetService(\"Players\").LocalPlayer\n"
        "p.AccountAge = 1\n"
        "Instance.new(\"Part\").ClassName = \"Part\"\n"
        "local ok = Enum.Technology.Voxel\n"
        "local old = Enum.Technology.Legacy\n"
        "local old2 = Enum.Technology:FromName(\"Unified\")\n"
        "local bad = Enum.Technology.Legcy\n"
        "local sort = Enum.SortOrder.Custom\n"
        "print(part, base, p, ok, old, old2, bad, sort)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.read_only_write == 7);
    CHECK(result.deprecated_api == 3);
    CHECK(result.unknown_enum == 1);
    CHECK(result.unknown_member == 0);
    auto find = [&](LintKind kind, int line) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind && f.line == line) return &f;
        }
        return nullptr;
    };
    CHECK(find(LintKind::ReadOnlyWrite, 2) == nullptr);
    CHECK(find(LintKind::ReadOnlyWrite, 3) == nullptr);
    CHECK(find(LintKind::ReadOnlyWrite, 4) == nullptr);
    CHECK(find(LintKind::ReadOnlyWrite, 5) == nullptr);
    const LintFinding* cls = find(LintKind::ReadOnlyWrite, 6);
    CHECK(cls != nullptr);
    if (cls) {
        CHECK(cls->text == "property 'ClassName' on Part is read-only");
        CHECK(cls->column == 5 && cls->length == 9 && cls->token == "ClassName");
        CHECK(cls->suggestion.empty());
    }
    const LintFinding* mass = find(LintKind::ReadOnlyWrite, 7);
    CHECK(mass != nullptr);
    if (mass) {
        CHECK(mass->text == "property 'Mass' on Part is read-only");
        CHECK(mass->column == 5 && mass->length == 4 && mass->token == "Mass");
    }
    const LintFinding* compound = find(LintKind::ReadOnlyWrite, 8);
    CHECK(compound != nullptr);
    if (compound) CHECK(compound->text == "property 'Mass' on Part is read-only");
    CHECK(find(LintKind::ReadOnlyWrite, 9) == nullptr);
    const LintFinding* base = find(LintKind::ReadOnlyWrite, 11);
    CHECK(base != nullptr);
    if (base) CHECK(base->text == "property 'Mass' on BasePart is read-only");
    const LintFinding* terrain = find(LintKind::ReadOnlyWrite, 12);
    CHECK(terrain != nullptr);
    if (terrain) {
        CHECK(terrain->text == "property 'Terrain' on Workspace is read-only");
        CHECK(terrain->column == 10 && terrain->length == 7 && terrain->token == "Terrain");
    }
    const LintFinding* age = find(LintKind::ReadOnlyWrite, 14);
    CHECK(age != nullptr);
    if (age) CHECK(age->text == "property 'AccountAge' on Player is read-only");
    const LintFinding* chain = find(LintKind::ReadOnlyWrite, 15);
    CHECK(chain != nullptr);
    if (chain) {
        CHECK(chain->text == "property 'ClassName' on Part is read-only");
        CHECK(chain->column == 21 && chain->length == 9);
    }
    CHECK(find(LintKind::DeprecatedApi, 16) == nullptr);
    const LintFinding* legacy = find(LintKind::DeprecatedApi, 17);
    CHECK(legacy != nullptr);
    if (legacy) {
        CHECK(legacy->text == "item 'Legacy' on Enum.Technology is deprecated");
        CHECK(legacy->column == 28 && legacy->length == 6 && legacy->token == "Legacy");
    }
    const LintFinding* unified = find(LintKind::DeprecatedApi, 18);
    CHECK(unified != nullptr);
    if (unified) {
        CHECK(unified->text == "item 'Unified' on Enum.Technology is deprecated");
        CHECK(unified->column == 38 && unified->length == 9 && unified->token == "Unified");
    }
    const LintFinding* unknown = find(LintKind::UnknownEnum, 19);
    CHECK(unknown != nullptr);
    if (unknown) {
        CHECK(unknown->text == "unknown item 'Legcy' on Enum.Technology; did you mean 'Legacy'?");
        CHECK(unknown->suggestion == "Legacy");
    }
    const LintFinding* custom = find(LintKind::DeprecatedApi, 20);
    CHECK(custom != nullptr);
    if (custom) CHECK(custom->text == "item 'Custom' on Enum.SortOrder is deprecated");
    // The new lint name is a valid --!nolint rule.
    const LintResult silenced = lint_luau(
        "--!nolint ReadOnlyWrite\n"
        "local part = Instance.new(\"Part\")\n"
        "part.Mass = 1\n"
        "print(part)\n");
    CHECK(silenced.comment_directive == 0);
    CHECK(silenced.read_only_write == 1);
}

TEST(api_hover_shows_members_enums_and_classes) {
    const std::string script =
        "local part = Instance.new(\"Part\")\n"
        "local a = part.Anchored\n"
        "local m = part.Mass\n"
        "part:Destroy()\n"
        "part:Remove()\n"
        "local f = part:FindFirstChild(\"Humanoid\")\n"
        "local d = part.Destroy()\n"
        "local t = Enum.Technology.Legacy\n"
        "local v = Enum.Technology.Voxel\n"
        "local n = Enum.Technology:FromName(\"Unified\")\n"
        "local c = Instance.new(\"DataModel\")\n"
        "local s = game:GetService(\"Players\")\n"
        "local x = part.Nope\n"
        "local y = foo.Bar\n"
        "print(a, m, f, d, t, v, n, c, s, x, y)\n";
    auto at = [&](const std::string& needle, size_t plus = 1) -> size_t {
        const size_t pos = script.find(needle);
        CHECK(pos != std::string::npos);
        return pos + plus;
    };
    CHECK(api_hover_text(script, at("Anchored")) ==
          "property 'Anchored' on Part \xc2\xb7 bool");
    CHECK(api_hover_text(script, at("Mass")) ==
          "property 'Mass' on Part \xc2\xb7 float\nread-only");
    CHECK(api_hover_text(script, at("FindFirstChild")) ==
          "function 'FindFirstChild' on Part \xc2\xb7 (name, recursive?) -> Instance");
    CHECK(api_hover_text(script, at("part:Destroy()", 6)) ==
          "function 'Destroy' on Part \xc2\xb7 ()");
    CHECK(api_hover_text(script, at("part.Destroy()", 6)) ==
          "function 'Destroy' on Part \xc2\xb7 ()\ncall with ':'");
    CHECK(api_hover_text(script, at("Remove")) ==
          "function 'Remove' on Part \xc2\xb7 ()\ndeprecated");
    CHECK(api_hover_text(script, at("Technology")) ==
          "enum 'Technology' \xc2\xb7 6 items");
    CHECK(api_hover_text(script, at("Legacy")) ==
          "enum item 'Legacy' on Enum.Technology\ndeprecated");
    CHECK(api_hover_text(script, at("Voxel")) ==
          "enum item 'Voxel' on Enum.Technology");
    CHECK(api_hover_text(script, at("Unified")) ==
          "enum item 'Unified' on Enum.Technology\ndeprecated");
    CHECK(api_hover_text(script, at("\"Part\"", 1)) ==
          "class 'Part' \xc2\xb7 inherits FormFactorPart\ncreatable with Instance.new");
    CHECK(api_hover_text(script, at("\"DataModel\"", 1)) ==
          "class 'DataModel' \xc2\xb7 inherits ServiceProvider\nnot creatable with Instance.new");
    CHECK(api_hover_text(script, at("\"Players\"", 1)) ==
          "service 'Players' \xc2\xb7 inherits Instance");
    CHECK(api_hover_text(script, at("Nope")).empty());
    CHECK(api_hover_text(script, at("Bar")).empty());
    CHECK(api_hover_text(script, at("part =")).empty());
    CHECK(api_hover_text(script, script.size() + 10).empty());
}

TEST(fix_replace_span_and_api_suggestions) {
    const std::string script =
        "local part = Instance.new(\"Part\")\n"
        "part.anchored = true\n"
        "part.Destroy()\n"
        "local m = Enum.Material.plastic\n"
        "local bad = Instance.new(\"part\")\n"
        "print(part, m, bad)\n";
    const LintResult result = lint_luau(script);
    CHECK(result.unknown_member == 1);
    CHECK(result.dot_method_call == 1);
    CHECK(result.unknown_enum == 1);
    CHECK(result.unknown_type == 1);
    CHECK(result.findings.size() == 4);
    auto find = [&](LintKind kind) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind) return &f;
        }
        return nullptr;
    };
    const LintFinding* member = find(LintKind::UnknownMember);
    CHECK(member != nullptr && member->line == 2 && member->column == 5 && member->length == 8);
    CHECK(member != nullptr && member->suggestion == "Anchored");
    const LintFinding* dot = find(LintKind::DotMethodCall);
    CHECK(dot != nullptr && dot->line == 3 && dot->column == 4 && dot->length == 1);
    CHECK(dot != nullptr && dot->suggestion == ":");
    const LintFinding* item = find(LintKind::UnknownEnum);
    CHECK(item != nullptr && item->line == 4 && item->column == 24 && item->length == 7);
    CHECK(item != nullptr && item->suggestion == "Plastic");
    const LintFinding* cls = find(LintKind::UnknownType);
    CHECK(cls != nullptr && cls->line == 5 && cls->column == 25 && cls->length == 6);
    CHECK(cls != nullptr && cls->suggestion == "Part");
    CHECK(cls != nullptr && cls->text == "unknown class 'part'; did you mean 'Part'?");

    std::string fixed = script;
    const FixResult r1 = fix_replace_span(fixed, 2, 5, 8, "Anchored");
    CHECK(r1.changed && r1.count == 1);
    fixed = r1.text;
    const FixResult r2 = fix_replace_span(fixed, 3, 4, 1, ":");
    CHECK(r2.changed && r2.count == 1);
    fixed = r2.text;
    const FixResult r3 = fix_replace_span(fixed, 4, 24, 7, "Plastic");
    CHECK(r3.changed && r3.count == 1);
    fixed = r3.text;
    const FixResult r4 = fix_replace_span(fixed, 5, 25, 6, "\"Part\"");
    CHECK(r4.changed && r4.count == 1);
    fixed = r4.text;
    CHECK(fixed ==
          "local part = Instance.new(\"Part\")\n"
          "part.Anchored = true\n"
          "part:Destroy()\n"
          "local m = Enum.Material.Plastic\n"
          "local bad = Instance.new(\"Part\")\n"
          "print(part, m, bad)\n");
    const LintResult after = lint_luau(fixed);
    CHECK(after.unknown_member == 0 && after.dot_method_call == 0 && after.unknown_enum == 0 &&
          after.unknown_type == 0);
    // No-op cases: same text, wrong line, out of range.
    CHECK(!fix_replace_span(fixed, 2, 5, 8, "Anchored").changed);
    CHECK(!fix_replace_span(fixed, 99, 0, 1, "x").changed);
    CHECK(!fix_replace_span(fixed, 1, 0, 999, "x").changed);
    CHECK(!fix_replace_span(fixed, 1, 0, 0, "x").changed);
}

TEST(fix_same_line_statement_and_table_operations) {
    const std::string same = "print(1) print(2)\n";
    const FixResult moved = fix_same_line_statement(same, 1, 9);
    CHECK(moved.changed && moved.count == 1);
    CHECK(moved.text == "print(1)\nprint(2)\n");
    const std::string nested = "if true then print(1) print(2) end\n";
    const FixResult indented = fix_same_line_statement(nested, 1, 22);
    CHECK(indented.changed);
    CHECK(indented.text == "if true then print(1)\n    print(2) end\n");
    const FixResult missing = fix_same_line_statement(same, 1, 0);
    CHECK(!missing.changed);
    const std::string insert = "table.insert(t, #t + 1, v)\n";
    const FixResult append = fix_table_operation(insert, 1, 16, "insert-append");
    CHECK(append.changed && append.count == 1);
    CHECK(append.text == "table.insert(t, v)\n");
    const std::string zero = "table.insert(t, 0, v)\n";
    const FixResult one = fix_table_operation(zero, 1, 16, "insert-zero");
    CHECK(one.changed);
    CHECK(one.text == "table.insert(t, 1, v)\n");
    const std::string remove = "table.remove(t, 0)\n";
    const FixResult r1 = fix_table_operation(remove, 1, 16, "remove-zero");
    CHECK(r1.changed && r1.text == "table.remove(t, 1)\n");
}

TEST(inlay_hints_show_inferred_types) {
    const std::string script =
        "local Players = game:GetService(\"Players\")\n"
        "local player = Players.LocalPlayer\n"
        "local part = Instance.new(\"Part\")\n"
        "local camera = workspace.CurrentCamera\n"
        "local count: number = 3\n"
        "local plain = 5\n"
        "local tagged = Instance.new(\"Part\") -- a part\n"
        "print(Players, player, part, camera, count, plain, tagged)\n";
    const std::vector<inlay::Hint> hints = inlay::hints_for(script);
    CHECK(hints.size() == 5);
    if (hints.size() == 5) {
        CHECK(hints[0].line == 1 && hints[0].text == ": Players");
        CHECK(hints[0].column == 42);
        CHECK(hints[1].line == 2 && hints[1].text == ": Player");
        CHECK(hints[2].line == 3 && hints[2].text == ": Part");
        CHECK(hints[3].line == 4 && hints[3].text == ": Camera");
        CHECK(hints[4].line == 7 && hints[4].text == ": Part");
        CHECK(hints[4].column == 35);
    }
    CHECK(inlay::hints_for("print(1)\n").empty());
    CHECK(inlay::hints_for("local x = 1\nprint(x)\n").empty());
}

TEST(workspace_symbols_collect_and_filter) {
    const std::vector<wsym::TabText> tabs = {
        {"shop.lua",
         "local items = {}\n"
         "local function getCoins(player)\n"
         "    return player.coins\n"
         "end\n"
         "local function buyItem(player, id)\n"
         "    local price = 10\n"
         "    if getCoins(player) < price then\n"
         "        return false\n"
         "    end\n"
         "    table.insert(items, id)\n"
         "    return true\n"
         "end\n"
         "function M.giveItem(player, id)\n"
         "    return buyItem(player, id)\n"
         "end\n"
         "function M:reset()\n"
         "    for i = 1, 3 do\n"
         "        print(i)\n"
         "    end\n"
         "end\n"},
        {"util.lua",
         "local function formatCoins(n)\n"
         "    return tostring(n)\n"
         "end\n"
         "local total = 0\n"
         "print(formatCoins(total))\n"},
    };
    const std::vector<wsym::Symbol> all = wsym::collect(tabs);
    auto find = [&](const std::string& name) -> const wsym::Symbol* {
        for (const wsym::Symbol& s : all) {
            if (s.name == name) return &s;
        }
        return nullptr;
    };
    const wsym::Symbol* coins = find("getCoins");
    CHECK(coins != nullptr);
    if (coins) {
        CHECK(coins->tab == 0 && coins->line == 2 && coins->column == 15);
        CHECK(coins->kind == "local function");
        CHECK(coins->preview == "local function getCoins(player)");
    }
    const wsym::Symbol* items = find("items");
    CHECK(items != nullptr && items->kind == "local" && items->line == 1 && items->column == 6);
    const wsym::Symbol* price = find("price");
    CHECK(price != nullptr && price->kind == "local" && price->line == 6);
    const wsym::Symbol* give = find("M.giveItem");
    CHECK(give != nullptr && give->kind == "function" && give->line == 13);
    const wsym::Symbol* reset = find("M:reset");
    CHECK(reset != nullptr && reset->kind == "method" && reset->line == 16);
    const wsym::Symbol* loop = find("i");
    CHECK(loop != nullptr && loop->kind == "for" && loop->line == 17);
    const wsym::Symbol* fmt = find("formatCoins");
    CHECK(fmt != nullptr && fmt->tab == 1 && fmt->line == 1 && fmt->kind == "local function");
    const wsym::Symbol* total = find("total");
    CHECK(total != nullptr && total->tab == 1 && total->kind == "local" && total->line == 4);
    // Prefix matches come first, then word start, then substring.
    const std::vector<wsym::Symbol> item_rows = wsym::filter(all, "item");
    CHECK(!item_rows.empty());
    if (!item_rows.empty()) CHECK(item_rows[0].name == "items");
    const std::vector<wsym::Symbol> get_rows = wsym::filter(all, "GET");
    CHECK(get_rows.size() == 1 && get_rows[0].name == "getCoins");
    CHECK(wsym::filter(all, "zzz").empty());
    CHECK(wsym::filter(all, "").size() == all.size());
    CHECK(wsym::status_line(3, 8, 2) == "3 of 8 symbols in 2 tabs");
    CHECK(wsym::status_line(1, 1, 1) == "1 symbol in 1 tab");
}

TEST(call_hierarchy_finds_callers_and_callees) {
    const std::vector<callhier::TabText> tabs = {
        {"shop.lua",
         "local function getCoins(player)\n"
         "    local stats = player:FindFirstChild(\"Stats\")\n"
         "    return stats and stats.Coins or 0\n"
         "end\n"
         "local function buyItem(player, id)\n"
         "    local price = 10\n"
         "    if getCoins(player) < price then\n"
         "        return false\n"
         "    end\n"
         "    print(\"bought\", id)\n"
         "    return true\n"
         "end\n"
         "function M.giveItem(player, id)\n"
         "    return buyItem(player, id)\n"
         "end\n"
         "print(getCoins, buyItem)\n"},
        {"util.lua",
         "local function showBalance(player)\n"
         "    print(\"coins\", getCoins(player))\n"
         "end\n"
         "print(showBalance)\n"},
    };
    const std::string& active = tabs[0].text;
    const size_t at = active.find("getCoins(player)");
    const callhier::Result result = callhier::for_symbol(tabs, 0, at);
    CHECK(result.found);
    CHECK(result.name == "getCoins");
    CHECK(result.callers.size() == 2);
    if (result.callers.size() == 2) {
        CHECK(result.callers[0].tab == 0 && result.callers[0].line == 7);
        CHECK(result.callers[0].caller == "buyItem");
        CHECK(result.callers[1].tab == 1 && result.callers[1].line == 2);
        CHECK(result.callers[1].caller == "showBalance");
    }
    CHECK(result.callees.size() == 1);
    if (!result.callees.empty()) {
        CHECK(result.callees[0].line == 2);
        CHECK(result.callees[0].preview.find("FindFirstChild") != std::string::npos);
    }
    const callhier::Result none = callhier::for_symbol(tabs, 0, 0);
    CHECK(!none.found);
}

TEST(streamer_masks_user_and_profile_paths) {
    CHECK(streamer::mask_text("C:\\Users\\Administrator\\scripts\\a.lua", "Administrator") ==
          "~\\scripts\\a.lua");
    CHECK(streamer::mask_text("C:/Users/Administrator/scripts/a.lua", "Administrator") ==
          "~/scripts/a.lua");
    CHECK(streamer::mask_text("saved C:\\Users\\Administrator\\a.lua ok", "Administrator") ==
          "saved ~\\a.lua ok");
    CHECK(streamer::mask_text("hello Administrator!", "Administrator") == "hello user!");
    CHECK(streamer::mask_text("administrator and ADMINISTRATOR", "Administrator") ==
          "user and user");
    CHECK(streamer::mask_text("C:\\Users\\Bob\\x.lua", "Administrator") == "~\\x.lua");
    CHECK(streamer::mask_text("no paths here", "Administrator") == "no paths here");
    CHECK(streamer::mask_text("C:\\Users\\Administrator", "Administrator") == "~");
    CHECK(streamer::mask_text("hello", "") == "hello");
    CHECK(streamer::mask_path("C:\\Users\\Administrator\\Documents\\script.lua", "Administrator") ==
          "~\\Documents\\script.lua");
}

TEST(brackets_highlight_marks_pair_and_lone_bracket) {
    using namespace cae::brackets;
    const std::string code = "if (a and b) then\n    call(x)\nend\n";
    const size_t open = code.find('(');
    const size_t close = code.find(')');
    const Highlight fwd = highlight(code, open);
    CHECK(fwd.found && fwd.matched && fwd.forward);
    CHECK(fwd.from == open && fwd.to == close);
    const Highlight back = highlight(code, close + 1);
    CHECK(back.found && back.matched && !back.forward);
    CHECK(back.from == close && back.to == open);
    // Not on a bracket.
    const Highlight none = highlight(code, 0);
    CHECK(!none.found);
    // A bracket inside a string is not highlighted.
    const std::string quoted = "print(\")\")\n";
    const Highlight in_string = highlight(quoted, quoted.find('"') + 1);
    CHECK(!in_string.found);
    // A lone bracket is found but not matched.
    const Highlight lone = highlight("call(a, b", 4);
    CHECK(lone.found && !lone.matched);
    CHECK(lone.from == 4 && lone.to == 4);
    const Highlight lone_close = highlight("x) + 1", 1);
    CHECK(lone_close.found && !lone_close.matched);
    CHECK(lone_close.from == 1 && lone_close.to == 1);
}

TEST(workspace_search_summarize_and_replace) {
    using namespace cae::wsearch;
    std::vector<FileText> files = {
        {"shop.lua", "local coins = 10\nprint(coins)\n"},
        {"util.lua", "local function formatCoins(n)\n    return n\nend\n"},
        {"ui.lua", "print(\"hello\")\n"},
    };
    std::vector<search::Source> sources;
    for (const auto& f : files) sources.push_back({f.name, f.text});
    const search::Result found = search::find_all(sources, "coins", false);
    CHECK(found.matches.size() == 3);
    CHECK(found.sources_matched == 2);
    CHECK(wsearch::summarize(found) == "3 matches in 2 files");
    search::Result one;
    one.matches.push_back(search::Match{});
    one.sources_matched = 1;
    CHECK(wsearch::summarize(one) == "1 match in 1 file");
    CHECK(wsearch::summarize(search::Result{}) == "no matches");
    search::Result cut;
    cut.matches.push_back(search::Match{});
    cut.sources_matched = 1;
    cut.truncated = true;
    CHECK(wsearch::summarize(cut) == "1 match in 1 file (first 1 shown)");

    const ApplyResult applied = replace_all(files, "coins", "points", false);
    CHECK(applied.total == 3);
    CHECK(applied.changes.size() == 2);
    if (applied.changes.size() == 2) {
        CHECK(applied.changes[0].file == 0 && applied.changes[0].count == 2);
        CHECK(applied.changes[0].text == "local points = 10\nprint(points)\n");
        CHECK(applied.changes[1].file == 1 && applied.changes[1].count == 1);
        CHECK(applied.changes[1].text == "local function formatpoints(n)\n    return n\nend\n");
    }
    // Case-sensitive search only hits the exact case.
    const ApplyResult exact = replace_all(files, "Coins", "Points", true);
    CHECK(exact.total == 1);
    CHECK(exact.changes.size() == 1 && exact.changes[0].file == 1);
    // Empty query changes nothing.
    const ApplyResult empty = replace_all(files, "", "x", false);
    CHECK(empty.total == 0 && empty.changes.empty());
}

TEST(indent_guides_count_levels) {
    using namespace cae::guides;
    const std::string text =
        "local function f()\n"
        "    local a = 1\n"
        "        if a then\n"
        "\t\tprint(a)\n"
        "        end\n"
        "    end\n"
        "\n"
        "   \n"
        "end\n";
    const std::vector<LineGuide> rows = for_text(text, 4, 4);
    CHECK(rows.size() == 5);
    if (rows.size() == 5) {
        CHECK(rows[0].line == 1 && rows[0].columns == 1);
        CHECK(rows[1].line == 2 && rows[1].columns == 2);
        CHECK(rows[2].line == 3 && rows[2].columns == 2);
        CHECK(rows[3].line == 4 && rows[3].columns == 2);
        CHECK(rows[4].line == 5 && rows[4].columns == 1);
    }
    // Cap and bad widths.
    const std::vector<LineGuide> capped = for_text("                    x\n", 4, 4, 3);
    CHECK(capped.size() == 1 && capped[0].columns == 3);
    CHECK(for_text("    x\n", 4, 0).empty());
    CHECK(for_text("    x\n", 4, 4, 0).empty());
    // Tabs advance to the next tab stop.
    const std::vector<LineGuide> tabs = for_text("\t\tx\n", 4, 4);
    CHECK(tabs.size() == 1 && tabs[0].columns == 2);
    // No indented lines.
    CHECK(for_text("local x = 1\nprint(x)\n", 4, 4).empty());
}

TEST(type_defs_resolve_alias_class_and_builtin) {
    using namespace cae::typedefs;
    CHECK(is_builtin("number") && is_builtin("string") && is_builtin("table"));
    CHECK(is_builtin("boolean") && is_builtin("any") && is_builtin("unknown"));
    CHECK(!is_builtin("Part") && !is_builtin("Player") && !is_builtin(""));

    const std::string text =
        "type Coins = number\n"
        "export type PlayerData = { coins: Coins, name: string }\n"
        "local function add(a: number, b: number): number\n"
        "    return a + b\n"
        "end\n"
        "local data: PlayerData = { coins = 1, name = \"ana\" }\n"
        "local part = Instance.new(\"Part\")\n"
        "local label = \"hi\"\n"
        "local count = 10\n"
        "local ok = true\n"
        "local bag = { 1, 2 }\n"
        "print(data, part, label, count, ok, bag, add)\n";
    const std::vector<Alias> list = aliases(text);
    CHECK(list.size() == 2);
    if (list.size() == 2) {
        CHECK(list[0].name == "Coins" && list[0].line == 1 && list[0].column == 5);
        CHECK(list[0].preview == "type Coins = number");
        CHECK(list[1].name == "PlayerData" && list[1].line == 2 && list[1].column == 12);
        CHECK(list[1].preview == "export type PlayerData = { coins: Coins, name: string }");
    }

    // Explicit annotation resolves to the alias.
    const size_t data_at = text.find("data: PlayerData");
    const TypeInfo data = resolve(text, data_at);
    CHECK(data.found && data.symbol == "data");
    CHECK(data.type_name == "PlayerData");
    CHECK(data.alias && data.alias_line == 2 && data.alias_column == 12);
    CHECK(!data.builtin);
    CHECK(data.alias_preview.find("export type PlayerData") == 0);

    // Builtin annotation.
    const size_t a_at = text.find("a: number");
    const TypeInfo a = resolve(text, a_at);
    CHECK(a.found && a.type_name == "number" && a.builtin && !a.alias);

    // Roblox class from Instance.new.
    const size_t part_at = text.find("part =");
    const TypeInfo part = resolve(text, part_at);
    CHECK(part.found && part.symbol == "part");
    CHECK(part.type_name == "Part");
    CHECK(!part.builtin && !part.alias);

    // Literal inference.
    CHECK(resolve(text, text.find("label =")).type_name == "string");
    CHECK(resolve(text, text.find("count =")).type_name == "number");
    CHECK(resolve(text, text.find("ok =")).type_name == "boolean");
    CHECK(resolve(text, text.find("bag =")).type_name == "table");

    // Function return annotation.
    const TypeInfo add = resolve(text, text.find("add(a"));
    CHECK(add.found && add.type_name == "number" && add.builtin);

    // Cursor on a type alias name resolves to itself.
    const TypeInfo alias = resolve(text, text.find("Coins = number"));
    CHECK(alias.found && alias.type_name == "Coins" && alias.alias && alias.alias_line == 1);

    // Unknown type stays unresolved, and blank text has no symbol.
    const std::string unknown = "local thing: Mystery = nil\n";
    const TypeInfo mystery = resolve(unknown, 6);
    CHECK(mystery.found && mystery.type_name == "Mystery" && !mystery.alias && !mystery.builtin);
    CHECK(!type_at("   \n", 1).found);
}

TEST(require_links_resolve_and_scan) {
    using namespace cae::reqlinks;
    CHECK(normalize_path("./util") == "util");
    CHECK(normalize_path("a/./b/../c") == "a/c");
    CHECK(normalize_path("a\\b\\c") == "a/b/c");
    CHECK(normalize_path("../x").empty());
    CHECK(normalize_path("").empty());

    const std::vector<std::string> files = {
        "util.lua",        "ui.lua",         "shared/config.lua", "shared/init.luau",
        "lib/init.lua",    "lib/extra.luau", "Shop.lua",
    };
    // Relative to the file folder.
    Resolved r = resolve("./util", "shop.lua", files);
    CHECK(r.exists && r.path == "util.lua");
    r = resolve("./ui", "shop.lua", files);
    CHECK(r.exists && r.path == "ui.lua");
    // Extension is added when missing.
    r = resolve("./lib/extra", "shop.lua", files);
    CHECK(r.exists && r.path == "lib/extra.luau");
    // Folder init file.
    r = resolve("./lib", "shop.lua", files);
    CHECK(r.exists && r.path == "lib/init.lua");
    // @game from the root.
    r = resolve("@game/shared/config", "shop.lua", files);
    CHECK(r.exists && r.path == "shared/config.lua");
    // @self from the file folder.
    r = resolve("@self/extra", "lib/shop.lua", files);
    CHECK(r.exists && r.path == "lib/extra.luau");
    // Parent folder.
    r = resolve("../shared/config", "lib/shop.lua", files);
    CHECK(r.exists && r.path == "shared/config.lua");
    // Leading slash from the root.
    r = resolve("/shared/config", "lib/shop.lua", files);
    CHECK(r.exists && r.path == "shared/config.lua");
    // Case-insensitive fallback returns the real file name.
    r = resolve("./shop", "main.lua", files);
    CHECK(r.exists && r.path == "Shop.lua");
    // Missing file keeps the normalized candidate.
    r = resolve("./missing", "shop.lua", files);
    CHECK(!r.exists && r.path == "missing");
    // Unknown alias and escape above the root give no path.
    CHECK(resolve("@packages/x", "shop.lua", files).path.empty());
    CHECK(resolve("../../x", "shop.lua", files).path.empty());
    CHECK(resolve("", "shop.lua", files).path.empty());

    const std::string text =
        "local util = require(\"./util\")\n"
        "local ui = require \"./ui\"\n"
        "-- local old = require(\"./commented\")\n"
        "local msg = \"require('./in_string')\"\n"
        "local missing = require(\"./missing\")\n"
        "local config = require(\"@game/shared/config\")\n"
        "local other = obj.require(\"./not_a_call\")\n"
        "local long = [[ require(\"./long\") ]]\n";
    const std::vector<Link> links = scan(text, "shop.lua", files);
    CHECK(links.size() == 4);
    if (links.size() == 4) {
        CHECK(links[0].raw == "./util" && links[0].target == "util.lua" && links[0].exists);
        CHECK(links[0].line == 1);
        CHECK(links[0].column == static_cast<int>(text.find("\"./util\"")));
        CHECK(links[0].start == text.find("\"./util\""));
        CHECK(links[0].end == links[0].start + 8);
        CHECK(links[1].raw == "./ui" && links[1].target == "ui.lua" && links[1].exists);
        CHECK(links[1].line == 2);
        CHECK(links[2].raw == "./missing" && links[2].target == "missing" && !links[2].exists);
        CHECK(links[2].line == 5);
        CHECK(links[3].raw == "@game/shared/config" && links[3].target == "shared/config.lua" &&
              links[3].exists);
        CHECK(links[3].line == 6);
    }
}

TEST(whole_word_search_and_replace) {
    using namespace cae::replace;
    const std::string text = "local coins = 10\nlocal coins2 = coins + 1\nprint(coins)\n";
    CHECK(count_matches(text, "coins", true) == 4);
    CHECK(count_matches(text, "coins", true, true) == 3);
    CHECK(count_matches(text, "coins", false, true) == 3);
    CHECK(count_matches(text, "coin", true, true) == 0);

    const Result all = replace_all(text, "coins", "points", true, true);
    CHECK(all.ok && all.count == 3);
    CHECK(all.text == "local points = 10\nlocal coins2 = points + 1\nprint(points)\n");

    const Result next = replace_next(text, 0, "coins", "points", true, true);
    CHECK(next.ok && next.count == 1);
    CHECK(next.text == "local points = 10\nlocal coins2 = coins + 1\nprint(coins)\n");
    // The cursor inside coins2 skips it and lands on the next whole word.
    const Result after = replace_next(text, 15, "coins", "points", true, true);
    CHECK(after.ok);
    CHECK(after.text == "local coins = 10\nlocal coins2 = points + 1\nprint(coins)\n");
    // Wrap from the end back to the first whole word.
    const Result wrap = replace_next(text, text.size(), "coins", "points", true, true);
    CHECK(wrap.ok);
    CHECK(wrap.text == "local points = 10\nlocal coins2 = coins + 1\nprint(coins)\n");
    // No whole word match leaves the text alone.
    const Result none = replace_next(text, 0, "coin", "x", true, true);
    CHECK(!none.ok && none.text == text);

    const Preview preview_all = preview(text, "coins", "points", true, 4, true);
    CHECK(preview_all.count == 3 && preview_all.lines == 3);
    CHECK(preview_all.rows.size() == 3);

    using namespace cae::search;
    const std::vector<Source> sources = {
        {"shop.lua", "local coins = 10\nprint(coins)\n"},
        {"util.lua", "local coins2 = 1\nlocal coins = coins2\n"},
    };
    const search::Result found = find_all(sources, "coins", true, 300, true);
    CHECK(found.matches.size() == 3);
    CHECK(found.sources_matched == 2);
    const search::Result partial = find_all(sources, "coins", true, 300, false);
    CHECK(partial.matches.size() == 5);
    const ReplacePreview rp = preview_replace(sources, "coins", "points", true, 6, true);
    CHECK(rp.count == 3 && rp.sources == 2);

    using namespace cae::wsearch;
    const std::vector<FileText> files = {
        {"shop.lua", "local coins = 10\nprint(coins)\n"},
        {"util.lua", "local coins2 = 1\nlocal coins = coins2\n"},
    };
    const ApplyResult applied = replace_all(files, "coins", "points", true, true);
    CHECK(applied.total == 3);
    CHECK(applied.changes.size() == 2);
    if (applied.changes.size() == 2) {
        CHECK(applied.changes[0].text == "local points = 10\nprint(points)\n");
        CHECK(applied.changes[1].text == "local coins2 = 1\nlocal points = coins2\n");
    }
}

TEST(regex_search_and_replace) {
    using namespace cae::replace;
    std::string error;
    CHECK(rx::valid("coins\\s*[<>=]", error) && error.empty());
    CHECK(!rx::valid("coins(", error) && !error.empty());
    CHECK(rx::valid("", error));

    const std::string text =
        "local coins = 10\n"
        "if coins < price then\n"
        "    player.coins = coins - price\n"
        "end\n";
    CHECK(count_matches(text, "coins\\s*[<>=]", true, false, true) == 3);
    CHECK(count_matches(text, "coins\\s*[<>=]", true, true, true) == 3);
    CHECK(count_matches(text, "coins\\s*[<>=]", false, false, true) == 3);
    // Case folding with icase.
    CHECK(count_matches(text, "COINS\\s*[<>=]", false, false, true) == 3);
    CHECK(count_matches(text, "COINS\\s*[<>=]", true, false, true) == 0);
    // Bad pattern gives no matches and no change.
    CHECK(count_matches(text, "coins(", true, false, true) == 0);
    const Result bad = replace_all(text, "coins(", "x", true, false, true);
    CHECK(!bad.ok && bad.text == text);

    // Capture groups in the replacement.
    const Result grouped = replace_all(text, "(\\w+)\\.coins", "$1.points", true, false, true);
    CHECK(grouped.ok && grouped.count == 1);
    CHECK(grouped.text.find("player.points = coins - price") != std::string::npos);

    // Whole word with regex: coins2 is not matched.
    const std::string words = "coins coins2 coins\n";
    CHECK(count_matches(words, "coins", true, false, true) == 3);
    CHECK(count_matches(words, "coins", true, true, true) == 2);
    const Result replaced = replace_all(words, "coins", "points", true, true, true);
    CHECK(replaced.ok && replaced.count == 2);
    CHECK(replaced.text == "points coins2 points\n");

    // replace_next with regex moves forward and wraps.
    const Result next = replace_next(text, 0, "coins\\s*=", "points =", true, false, true);
    CHECK(next.ok && next.count == 1);
    CHECK(next.text.find("local points = 10") == 0);
    const Result wrap = replace_next(text, text.size(), "coins\\s*=", "points =", true, false, true);
    CHECK(wrap.ok && wrap.text.find("local points = 10") == 0);

    // Preview rows show the matched text and the expanded replacement.
    const Preview preview_all = preview(text, "(\\w+)\\.coins", "$1.points", true, 4, false, true);
    CHECK(preview_all.count == 1 && preview_all.lines == 1);
    CHECK(preview_all.rows.size() == 1);
    if (preview_all.rows.size() == 1) {
        CHECK(preview_all.rows[0].line == 3);
        CHECK(preview_all.rows[0].before == "player.coins");
        CHECK(preview_all.rows[0].after == "player.points");
    }

    // find_next forward, backward and wrap.
    const Hit first = find_next(text, 0, "coins\\s*[<>=]", true, false, true, false);
    CHECK(first.found && first.start == 6 && first.length == 7);
    const Hit second =
        find_next(text, first.start + first.length, "coins\\s*[<>=]", true, false, true, false);
    CHECK(second.found && second.start == text.find("coins <"));
    const Hit back = find_next(text, second.start, "coins\\s*[<>=]", true, false, true, true);
    CHECK(back.found && back.start == 6);
    const Hit wrapped = find_next(text, text.size(), "coins\\s*[<>=]", true, false, true, false);
    CHECK(wrapped.found && wrapped.start == 6);
    const Hit none = find_next(text, 0, "coins(", true, false, true, false);
    CHECK(!none.found);

    // search::find_all with regex reports line, column and length per match.
    const std::vector<search::Source> sources = {
        {"shop.lua", "local coins = 10\nif coins < price then\nend\n"},
        {"util.lua", "player.coins = coins - price\n"},
    };
    const search::Result found = search::find_all(sources, "coins\\s*[<>=]", true, 300, false, true);
    CHECK(found.matches.size() == 3);
    CHECK(found.sources_matched == 2);
    if (found.matches.size() == 3) {
        CHECK(found.matches[0].source == 0 && found.matches[0].line == 0 &&
              found.matches[0].column == 6);
        CHECK(found.matches[0].length == 7);
        CHECK(found.matches[1].source == 0 && found.matches[1].line == 1 &&
              found.matches[1].column == 3);
        CHECK(found.matches[2].source == 1 && found.matches[2].line == 0 &&
              found.matches[2].column == 7);
    }
    const search::ReplacePreview rp =
        search::preview_replace(sources, "(\\w+)\\.coins", "$1.points", true, 6, false, true);
    CHECK(rp.count == 1 && rp.sources == 1);
    const wsearch::ApplyResult applied =
        wsearch::replace_all({{"shop.lua", "local coins = 10\n"}, {"util.lua", "player.coins = 1\n"}},
                             "(\\w+)\\.coins", "$1.points", true, false, true);
    CHECK(applied.total == 1 && applied.changes.size() == 1);
    if (applied.changes.size() == 1) CHECK(applied.changes[0].text == "player.points = 1\n");
}

TEST(occurrence_spans_for_symbol) {
    using namespace cae::occurrences;
    const std::string text =
        "local function giveCoins(player, amount)\n"
        "    local coins = player.coins\n"
        "    if coins <= 0 then\n"
        "        return 0\n"
        "    end\n"
        "    player.coins = coins + amount\n"
        "    return coins\n"
        "end\n"
        "print(giveCoins)\n";
    const size_t cursor = text.find("coins =");
    const std::vector<Span> spans = at(text, cursor);
    CHECK(spans.size() == 4);
    if (spans.size() == 4) {
        CHECK(spans[0].line == 2 && spans[0].column == 10 && spans[0].length == 5);
        CHECK(spans[1].line == 3 && spans[1].column == 7 && spans[1].length == 5);
        CHECK(spans[2].line == 6 && spans[2].column == 19 && spans[2].length == 5);
        CHECK(spans[3].line == 7 && spans[3].column == 11 && spans[3].length == 5);
    }
    // Cursor on a keyword finds nothing, and the cap holds.
    CHECK(at(text, 0).empty());
    CHECK(at(text, cursor, 2).size() == 2);
    // Member call: the method declaration and its calls.
    const std::string member =
        "local M = {}\n"
        "function M:Fire(v)\n"
        "    return v\n"
        "end\n"
        "M:Fire(1)\n";
    const std::vector<Span> calls = at(member, member.find("Fire("));
    CHECK(calls.size() == 2);
}

TEST(todos_scan_filter_and_summarize) {
    using namespace cae::todos;
    const std::string text =
        "-- TODO: add a cooldown\n"
        "local function buyItem(player)\n"
        "    -- FIXME: price from config\n"
        "    local msg = \"TODO: not a comment\"\n"
        "    --[[ NOTE: long comment TODO later ]]\n"
        "    -- HACK remove this\n"
        "    -- nothing here\n"
        "    -- todo lowercase works\n"
        "    return player\n"
        "end\n";
    const std::vector<Item> items = scan(text, "shop.lua");
    CHECK(items.size() == 5);
    if (items.size() == 5) {
        CHECK(items[0].tag == "TODO" && items[0].line == 1 && items[0].column == 3);
        CHECK(items[0].text == "add a cooldown");
        CHECK(items[0].file == "shop.lua");
        CHECK(items[1].tag == "FIXME" && items[1].line == 3 && items[1].text == "price from config");
        CHECK(items[2].tag == "NOTE" && items[2].line == 5 &&
              items[2].text == "long comment TODO later");
        CHECK(items[3].tag == "HACK" && items[3].line == 6 && items[3].text == "remove this");
        CHECK(items[4].tag == "TODO" && items[4].line == 8 && items[4].text == "lowercase works");
    }
    // Strings are skipped and a tag inside a word does not count.
    CHECK(scan("local s = \"-- TODO: no\"\n-- TODOS: no\n-- todo: yes\n", "a.lua").size() == 1);
    // Filter by tag, file and text.
    CHECK(filter(items, "").size() == 5);
    CHECK(filter(items, "fixme").size() == 1);
    CHECK(filter(items, "SHOP").size() == 5);
    CHECK(filter(items, "cooldown").size() == 1);
    CHECK(filter(items, "zzz").empty());
    // Summarize counts items and distinct files.
    CHECK(summarize(items, 1) == "5 todos in 1 file");
    CHECK(summarize({items[0]}, 1) == "1 todo in 1 file");
    CHECK(summarize({}, 0) == "no todos");
    std::vector<Item> two = {items[0], items[1]};
    two[1].file = "util.lua";
    CHECK(summarize(two, 2) == "2 todos in 2 files");
    // Cap.
    CHECK(scan(text, "shop.lua", 2).size() == 2);
}

#ifdef _WIN32
namespace {

struct LocalServer {
    SOCKET listener = INVALID_SOCKET;
    std::thread worker;
    std::string body;
    std::atomic<int> failures_left{0};
    std::atomic<bool> ignore_range{false};
    std::atomic<int> requests{0};
    std::atomic<int> range_requests{0};
    std::atomic<bool> stop{false};
    std::mutex last_mutex;
    std::string last_request;
    int port = 0;

    bool start() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) return false;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) return false;
        if (listen(listener, 8) != 0) return false;
        int length = sizeof(address);
        getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length);
        port = ntohs(address.sin_port);
        worker = std::thread([this] { serve(); });
        return true;
    }

    void shutdown() {
        stop.store(true);
        closesocket(listener);
        if (worker.joinable()) worker.join();
    }

    static void send_all(SOCKET client, const std::string& text) {
        size_t sent = 0;
        while (sent < text.size()) {
            const int n = send(client, text.data() + sent, static_cast<int>(text.size() - sent), 0);
            if (n <= 0) break;
            sent += static_cast<size_t>(n);
        }
    }

    void serve() {
        while (!stop.load()) {
            SOCKET client = accept(listener, nullptr, nullptr);
            if (client == INVALID_SOCKET) break;
            // Read headers plus the Content-Length body: WinHTTP may send the
            // body in a second packet, and the POST test inspects it.
            DWORD timeout_ms = 2000;
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms),
                       sizeof(timeout_ms));
            std::string request;
            char buffer[4096] = {};
            for (;;) {
                const int got = recv(client, buffer, sizeof(buffer), 0);
                if (got <= 0) break;
                request.append(buffer, static_cast<size_t>(got));
                if (request.size() > 65536) break;
                const std::string sep = std::string(1, (char)13) + std::string(1, (char)10) + std::string(1, (char)13) + std::string(1, (char)10);
                const size_t header_end = request.find(sep);
                if (header_end == std::string::npos) continue;
                std::string head = request.substr(0, header_end);
                for (char& c : head) {
                    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                }
                size_t content_length = 0;
                const size_t at = head.find("content-length:");
                if (at != std::string::npos) {
                    try {
                        content_length = static_cast<size_t>(std::stoul(head.substr(at + 15)));
                    } catch (...) {
                        content_length = 0;
                    }
                }
                if (request.size() >= header_end + 4 + content_length) break;
            }
            {
                std::lock_guard lock(last_mutex);
                last_request = request;
            }
            handle(client, request);
            closesocket(client);
        }
    }

    void handle(SOCKET client, const std::string& raw) {
        ++requests;
        std::string request = raw;
        for (char& c : request) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        if (failures_left.load() > 0) {
            failures_left.fetch_sub(1);
            send_all(client, "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return;
        }
        const bool missing = request.find(" /missing") != std::string::npos;
        if (missing) {
            send_all(client, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            return;
        }
        size_t offset = 0;
        bool has_range = false;
        const size_t at = request.find("range: bytes=");
        if (at != std::string::npos) {
            const size_t begin = at + std::string("range: bytes=").size();
            const size_t end = request.find('-', begin);
            if (end != std::string::npos && end > begin) {
                try {
                    offset = static_cast<size_t>(std::stoul(request.substr(begin, end - begin)));
                    has_range = true;
                    ++range_requests;
                } catch (...) {
                    has_range = false;
                }
            }
        }
        const std::string size_text = std::to_string(body.size());
        if (has_range && !ignore_range.load()) {
            if (offset >= body.size()) {
                send_all(client, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + size_text +
                                     "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                return;
            }
            const std::string part = body.substr(offset);
            send_all(client, "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " +
                                 std::to_string(offset) + "-" + std::to_string(body.size() - 1) + "/" +
                                 size_text + "\r\nContent-Length: " + std::to_string(part.size()) +
                                 "\r\nConnection: close\r\n\r\n" + part);
            return;
        }
        send_all(client, "HTTP/1.1 200 OK\r\nContent-Length: " + size_text +
                             "\r\nConnection: close\r\n\r\n" + body);
    }
};

std::string read_all(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void write_all(const std::wstring& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

} // namespace

TEST(http_download_retries_resumes_and_verifies) {
    namespace fs = std::filesystem;
    LocalServer server;
    server.body = "-- caesium update payload --\n";
    for (int i = 0; i < 4000; ++i) server.body += "line " + std::to_string(i) + "\n";
    CHECK(server.start());
    CHECK(server.port != 0);
    const std::wstring url = L"http://127.0.0.1:" + std::to_wstring(server.port) + L"/caesium.exe";
    const fs::path dir = fs::temp_directory_path() /
                         (std::wstring(L"caesium-http-test-") + std::to_wstring(GetCurrentProcessId()));
    std::error_code code;
    fs::remove_all(dir, code);
    fs::create_directories(dir, code);
    const std::wstring target = (dir / L"caesium.exe").wstring();
    const std::wstring part = target + L".part";
    std::string error;

    // 503 twice, then 200: the retry loop still delivers the whole file.
    server.failures_left.store(2);
    CHECK(http::download(url, target, {}, error));
    CHECK(error.empty());
    CHECK(server.requests.load() == 3);
    CHECK(read_all(target) == server.body);
    CHECK(!fs::exists(part));

    // Half already on disk: the request carries Range and a 206 appends the rest.
    fs::remove(target, code);
    write_all(part, server.body.substr(0, server.body.size() / 2));
    server.requests.store(0);
    server.range_requests.store(0);
    CHECK(http::download(url, target, {}, error));
    CHECK(server.range_requests.load() == 1);
    CHECK(read_all(target) == server.body);
    CHECK(!fs::exists(part));

    // A server that ignores Range (200 with the whole body) restarts from zero.
    fs::remove(target, code);
    write_all(part, server.body.substr(0, 100));
    server.ignore_range.store(true);
    CHECK(http::download(url, target, {}, error));
    CHECK(read_all(target) == server.body);
    server.ignore_range.store(false);

    // A part that already holds the whole file: 416 means nothing left to fetch.
    fs::remove(target, code);
    write_all(part, server.body);
    server.range_requests.store(0);
    CHECK(http::download(url, target, {}, error));
    CHECK(server.range_requests.load() == 1);
    CHECK(read_all(target) == server.body);

    // 404 is an answer, not a glitch: one request, no retry, clear error.
    server.requests.store(0);
    const std::wstring missing_url = L"http://127.0.0.1:" + std::to_wstring(server.port) + L"/missing";
    CHECK(!http::download(missing_url, target, {}, error));
    CHECK(error.find("404") != std::string::npos);
    CHECK(server.requests.load() == 1);

    server.shutdown();
    fs::remove_all(dir, code);
}

TEST(http_post_sends_body_and_content_type) {
    LocalServer server;
    server.body = "posted-ok";
    CHECK(server.start());
    CHECK(server.port != 0);
    const std::wstring url = L"http://127.0.0.1:" + std::to_wstring(server.port) + L"/echo";
    const http::Response first = http::post(url, "hello=world");
    CHECK(first.ok);
    CHECK(first.body == "posted-ok");
    {
        std::lock_guard lock(server.last_mutex);
        CHECK(server.last_request.rfind("POST /echo HTTP/", 0) == 0);
        CHECK(server.last_request.find("hello=world") != std::string::npos);
        std::string lower = server.last_request;
        for (char& c : lower) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        CHECK(lower.find("content-type: text/plain") != std::string::npos);
    }
    server.requests.store(0);
    const http::Response second = http::post(url, "a=1", {L"Content-Type: application/json"});
    CHECK(second.ok);
    {
        std::lock_guard lock(server.last_mutex);
        CHECK(server.last_request.find("application/json") != std::string::npos);
    }
    // 503 twice then 200: the POST retry rule matches GET.
    server.failures_left.store(2);
    server.requests.store(0);
    const http::Response third = http::post(url, "retry=1");
    CHECK(third.ok);
    CHECK(server.requests.load() == 3);
    // 404 is an answer: one request, no retry.
    server.requests.store(0);
    const std::wstring missing = L"http://127.0.0.1:" + std::to_wstring(server.port) + L"/missing";
    const http::Response fourth = http::post(missing, "x");
    CHECK(!fourth.ok);
    CHECK(server.requests.load() == 1);
    server.shutdown();
}

TEST(offsets_hash_normalization_and_client_paths) {
    namespace fs = std::filesystem;
    CHECK(offsets::normalize_hash("version-c1f9d027352b4852") == "c1f9d027352b4852");
    CHECK(offsets::normalize_hash("C1F9D027352B4852") == "c1f9d027352b4852");
    CHECK(offsets::normalize_hash("version-43c2aca1168645f1") == "43c2aca1168645f1");
    CHECK(offsets::normalize_hash("version-..\\evil").empty());
    CHECK(offsets::normalize_hash("c1f9d027352b485").empty());
    CHECK(offsets::normalize_hash("zzzzzzzzzzzzzzzz").empty());
    CHECK(offsets::version_from_path(
              L"C:\\Users\\x\\AppData\\Local\\Roblox\\Versions\\version-c1f9d027352b4852\\RobloxPlayerBeta.exe") ==
          "c1f9d027352b4852");
    CHECK(offsets::version_from_path(L"C:\\Program Files\\Roblox\\RobloxPlayerBeta.exe").empty());

    // Newest version-* folder wins; other folders are ignored.
    std::error_code code;
    const auto root = fs::temp_directory_path() / "caesium-offsets-versions";
    fs::remove_all(root, code);
    fs::create_directories(root / "version-43c2aca1168645f1", code);
    fs::create_directories(root / "version-c1f9d027352b4852", code);
    fs::create_directories(root / "not-a-version", code);
    fs::last_write_time(root / "version-43c2aca1168645f1",
                        fs::file_time_type::clock::now() - std::chrono::hours(48), code);
    CHECK(offsets::newest_installed_hash(root.wstring()) == "c1f9d027352b4852");
    fs::remove_all(root, code);
    CHECK(offsets::newest_installed_hash(root.wstring()).empty());
}

TEST(offsets_parse_real_captured_documents) {
    namespace fs = std::filesystem;
    const auto base = fs::path(CAESIUM_SOURCE_DIR) / "tests" / "fixtures";
    const auto version_text = paths::read_text((base / "offsets_version_live.json").wstring());
    const auto sample_text = paths::read_text((base / "offsets_live_sample.json").wstring());
    CHECK(version_text.has_value());
    CHECK(sample_text.has_value());
    if (!version_text || !sample_text) return;

    const auto version = offsets::parse_version_response(*version_text, "version-c1f9d027352b4852");
    CHECK(version.ok);
    CHECK(version.hash == "c1f9d027352b4852");
    CHECK(version.display_version == "0.751.0.7511602");
    CHECK(version.previous == "43c2aca1168645f1");
    CHECK(version.supported && version.stored);
    CHECK(version.sha256.size() == 64);
    // A response about a different build is refused, never treated as ours.
    const auto other = offsets::parse_version_response(*version_text, "version-43c2aca1168645f1");
    CHECK(!other.ok);
    CHECK(other.error.find("installed build is") != std::string::npos);

    const auto doc = offsets::parse_offsets_document(*sample_text, "c1f9d027352b4852");
    CHECK(doc.ok);
    CHECK(doc.hash == "c1f9d027352b4852");
    CHECK(doc.display_version == "0.751.0.7511602");
    CHECK(doc.source == "rbxoffsets");
    CHECK(doc.count == 12);
    CHECK(doc.offsets_json.find("\"AccessoryDescription\":{\"AssetId\":168") != std::string::npos);
    CHECK(offsets::sha256_hex(doc.offsets_json).size() == 64);

    // Wrong build, an error body and a document with no table all fail closed.
    CHECK(!offsets::parse_offsets_document(*sample_text, "43c2aca1168645f1").ok);
    const auto refused = offsets::parse_offsets_document(
        R"({"error":"This version is not publicly accessible, please provide auth token"})", "c1f9d027352b4852");
    CHECK(!refused.ok);
    CHECK(refused.error.find("refused") != std::string::npos);
    CHECK(!offsets::parse_offsets_document(R"({"Roblox Version":"version-c1f9d027352b4852"})",
                                           "c1f9d027352b4852").ok);
    CHECK(!offsets::parse_offsets_document("<html>nope</html>", "c1f9d027352b4852").ok);
}

TEST(offsets_player_fields_are_used_and_missing_ones_refuse) {
    namespace fs = std::filesystem;
    const auto base = fs::path(CAESIUM_SOURCE_DIR) / "tests" / "fixtures";
    const auto fields_text = paths::read_text((base / "offsets_live_fields.json").wstring());
    CHECK(fields_text.has_value());
    if (!fields_text) return;
    const auto doc = offsets::parse_offsets_document(*fields_text, "c1f9d027352b4852");
    CHECK(doc.ok);
    CHECK(doc.count > 50);

    std::string error = "stale";
    const std::string picked = offsets::select_player_fields(doc.offsets_json, error);
    CHECK(error.empty());
    std::string parse_error;
    const auto fields = json::parse(picked, parse_error);
    CHECK(fields.has_value());
    if (!fields || !fields->is_object()) return;
    // Real values from rbxoffsets for version-c1f9d027352b4852.
    CHECK(fields->fields().size() == 12);
    CHECK(fields->find("DataModel.PlaceId")->as_number() == 424.0);
    CHECK(fields->find("DataModel.GameId")->as_number() == 416.0);
    CHECK(fields->find("Player.LocalPlayer")->as_number() == 280.0);
    CHECK(fields->find("Instance.ChildrenStart")->as_number() == 112.0);
    CHECK(fields->find("Instance.ChildrenEnd")->as_number() == 8.0);
    CHECK(fields->find("Instance.Parent")->as_number() == 96.0);
    CHECK(fields->find("Instance.Name")->as_number() == 0.0);
    // Modern instance layout fields: name container and class descriptor.
    CHECK(fields->find("Instance.NameContainer")->as_number() == 104.0);
    CHECK(fields->find("Instance.ClassDescriptor")->as_number() == 24.0);
    CHECK(fields->find("Instance.ClassName")->as_number() == 8.0);
    CHECK(fields->find("Workspace.CurrentCamera")->as_number() == 1232.0);
    CHECK(fields->find("FakeDataModel.RealDataModel")->as_number() == 504.0);

    // A table without the modern layout fields still works: the optional
    // fields are skipped and the bridge keeps the old layout.
    const std::string old_table =
        "{\"DataModel\":{\"PlaceId\":424,\"GameId\":416},\"Player\":{\"LocalPlayer\":280},"
        "\"Instance\":{\"ChildrenStart\":112,\"ChildrenEnd\":8,\"Parent\":96,\"Name\":0},"
        "\"Workspace\":{\"CurrentCamera\":1232},\"FakeDataModel\":{\"RealDataModel\":504}}";
    std::string old_error = "stale";
    const std::string old_picked = offsets::select_player_fields(old_table, old_error);
    CHECK(old_error.empty());
    const auto old_fields = json::parse(old_picked, parse_error);
    CHECK(old_fields.has_value());
    if (old_fields && old_fields->is_object()) {
        CHECK(old_fields->fields().size() == 9);
        CHECK(old_fields->find("Instance.NameContainer") == nullptr);
    }

    // A table without DataModel (or with a non-numeric value) fails closed and
    // names every missing field instead of reusing older numbers.
    const std::string empty_table = "{\"Player\":{\"LocalPlayer\":280},\"DataModel\":{\"PlaceId\":\"x\"}}";
    std::string missing_error;
    const std::string none = offsets::select_player_fields(empty_table, missing_error);
    CHECK(none.empty());
    CHECK(missing_error.find("DataModel.PlaceId") != std::string::npos);
    CHECK(missing_error.find("DataModel.GameId") != std::string::npos);
    CHECK(missing_error.find("Workspace.CurrentCamera") != std::string::npos);
    CHECK(missing_error.find("Player.LocalPlayer") == std::string::npos);

    std::string bad_error;
    CHECK(offsets::select_player_fields("<html>", bad_error).empty());
    CHECK(!bad_error.empty());
}

TEST(offsets_ensure_returns_the_table_for_the_bridge) {
    namespace fs = std::filesystem;
    const auto base = fs::path(CAESIUM_SOURCE_DIR) / "tests" / "fixtures";
    const auto version_text = *paths::read_text((base / "offsets_version_live.json").wstring());
    const auto sample_text = *paths::read_text((base / "offsets_live_sample.json").wstring());
    const std::string hash = "c1f9d027352b4852";
    const auto cache = fs::temp_directory_path() / "caesium-offsets-ensure-table";
    std::error_code code;
    fs::remove_all(cache, code);
    const offsets::Fetcher fetch = [&](const std::string& url) {
        if (url.find("/api/v1/windows/version") != std::string::npos) return offsets::Fetched{200, version_text};
        if (url.find("rbxoffsets.com/api/v1/windows/offsets") != std::string::npos) return offsets::Fetched{200, sample_text};
        return offsets::Fetched{404, ""};
    };
    const auto path = offsets::default_cache_path(hash);
    const std::wstring local_cache = (cache / (L"version-" + std::wstring(hash.begin(), hash.end()) + L".json")).wstring();
    (void)path;
    const auto live = offsets::ensure(local_cache, hash, fetch, 1000000);
    CHECK(live.ok);
    CHECK(live.count == 12);
    CHECK(live.offsets_json.find("AccessoryDescription") != std::string::npos);
    // Second call comes from the cache and still carries the table.
    const auto cached = offsets::ensure(local_cache, hash, fetch, 1000100);
    CHECK(cached.ok && cached.from_cache);
    CHECK(cached.offsets_json == live.offsets_json);
    fs::remove_all(cache, code);
}

TEST(offsets_fetch_falls_back_and_caches_per_version) {
    namespace fs = std::filesystem;
    const auto base = fs::path(CAESIUM_SOURCE_DIR) / "tests" / "fixtures";
    const auto version_text = *paths::read_text((base / "offsets_version_live.json").wstring());
    const auto sample_text = *paths::read_text((base / "offsets_live_sample.json").wstring());
    const std::string hash = "c1f9d027352b4852";

    // rbxoffsets times out, exopanda answers: the mirror wins and the source is recorded.
    std::vector<std::string> calls;
    const offsets::Fetcher fetch = [&](const std::string& url) {
        calls.push_back(url);
        if (url.find("/api/v1/windows/version") != std::string::npos) return offsets::Fetched{200, version_text};
        if (url.find("rbxoffsets.com/api/v1/windows/offsets") != std::string::npos) return offsets::Fetched{502, ""};
        if (url.find("exopanda.com/api/version/c1f9d027352b4852") != std::string::npos) {
            return offsets::Fetched{200, sample_text};
        }
        return offsets::Fetched{404, "{\"error\":\"not found\"}"};
    };
    const auto outcome = offsets::fetch_offsets("version-" + hash, fetch);
    CHECK(outcome.ok);
    CHECK(outcome.source == "exopanda (rbxoffsets)");
    CHECK(outcome.display_version == "0.751.0.7511602");
    CHECK(outcome.count == 12);
    CHECK(outcome.sha256 == offsets::sha256_hex(outcome.offsets_json));
    CHECK(calls.size() == 3);
    CHECK(calls[1].find("rbxoffsets.com/api/v1/windows/offsets/version-c1f9d027352b4852/json") != std::string::npos);

    // No endpoint has this build: clear error naming every failure, nothing cached.
    const offsets::Fetcher empty = [&](const std::string& url) {
        if (url.find("/api/v1/windows/version") != std::string::npos) return offsets::Fetched{200, version_text};
        if (url.find("imtheo") != std::string::npos) return offsets::Fetched{403, R"({"error":"auth token"})"};
        return offsets::Fetched{404, R"({"error":"not yet"})"};
    };
    const auto missing = offsets::fetch_offsets("43c2aca1168645f1", empty);
    CHECK(!missing.ok);
    CHECK(missing.error.find("no offsets published yet for version-43c2aca1168645f1") != std::string::npos);
    CHECK(missing.error.find("rbxoffsets HTTP 404") != std::string::npos);
    CHECK(missing.error.find("imtheo HTTP 403") != std::string::npos);

    // ensure(): first call fetches and writes the cache; second call is served
    // from disk without any network; a different build never reuses it.
    std::error_code code;
    const auto dir = fs::temp_directory_path() / "caesium-offsets-ensure";
    fs::remove_all(dir, code);
    const auto cache = (dir / "version-c1f9d027352b4852.json").wstring();
    const long long now = 1797667200;
    int network_calls = 0;
    const offsets::Fetcher counting = [&](const std::string& url) {
        ++network_calls;
        if (url.find("/api/v1/windows/version") != std::string::npos) return offsets::Fetched{200, version_text};
        if (url.find("rbxoffsets.com/api/v1/windows/offsets") != std::string::npos) {
            return offsets::Fetched{200, sample_text};
        }
        return offsets::Fetched{404, ""};
    };
    const auto first = offsets::ensure(cache, hash, counting, now);
    CHECK(first.ok && !first.from_cache);
    CHECK(first.count == 12);
    CHECK(paths::file_exists(cache));
    const int after_first = network_calls;
    const auto second = offsets::ensure(cache, hash, counting, now + 3600);
    CHECK(second.ok && second.from_cache);
    CHECK(second.count == 12);
    CHECK(network_calls == after_first);

    // A tampered cache fails its checksum and forces a fresh fetch.
    const auto cached_text = *paths::read_text(cache);
    auto tampered = cached_text;
    const size_t at = tampered.find("168");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) tampered.replace(at, 3, "999");
    std::string write_error;
    CHECK(paths::write_text(cache, tampered, write_error));
    std::string load_error;
    CHECK(!offsets::load_cache(cache, hash, load_error).has_value());
    CHECK(load_error == "cache checksum mismatch");
    const auto third = offsets::ensure(cache, hash, counting, now + 7200);
    CHECK(third.ok && !third.from_cache);
    CHECK(network_calls > after_first);

    // Stale cache (older than max age) is refreshed, not trusted forever.
    const int before_stale = network_calls;
    const auto stale = offsets::ensure(cache, hash, counting, now + 10 * 24 * 3600, 24 * 3600);
    CHECK(stale.ok && !stale.from_cache);
    CHECK(network_calls > before_stale);

    // Unknown build: refusal text the UI can show, and nothing written for it.
    const auto unknown_cache = (dir / "version-43c2aca1168645f1.json").wstring();
    const auto refused = offsets::ensure(unknown_cache, "43c2aca1168645f1", counting, now);
    CHECK(!refused.ok);
    CHECK(refused.error.find("version-43c2aca1168645f1") != std::string::npos);
    CHECK(refused.status.find("not available yet - not attaching") != std::string::npos);
    CHECK(!paths::file_exists(unknown_cache));
    CHECK(!offsets::ensure(unknown_cache, "../evil", counting, now).ok);
    fs::remove_all(dir, code);
}

// Opt-in live check: CAESIUM_LIVE_OFFSETS=1 test-common.exe runs the real
// WinHTTP path against the public endpoints for the build named in the env (or
// the current live hash). Kept out of the default run so CI stays offline.
TEST(offsets_live_fetch_opt_in) {
    namespace fs = std::filesystem;
    const char* live = std::getenv("CAESIUM_LIVE_OFFSETS");
    if (!live || std::string(live) != "1") return;
    const char* wanted = std::getenv("CAESIUM_LIVE_HASH");
    const std::string hash = offsets::normalize_hash(wanted ? wanted : "c1f9d027352b4852");
    CHECK(!hash.empty());
    const auto dir = fs::temp_directory_path() /
                     (L"caesium-offsets-live-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code code;
    fs::remove_all(dir, code);
    const auto cache = (dir / ("version-" + hash + ".json")).wstring();
    const long long now = static_cast<long long>(std::time(nullptr));
    const auto first = offsets::ensure(cache, hash, offsets::win_http_fetch(), now);
    std::cout << "live offsets: " << (first.ok ? first.status : first.error) << "\n";
    CHECK(first.ok);
    CHECK(!first.from_cache);
    CHECK(first.count > 100);
    CHECK(paths::file_exists(cache));
    std::string load_error;
    const auto loaded = offsets::load_cache(cache, hash, load_error);
    CHECK(loaded.has_value());
    if (loaded) CHECK(loaded->count == first.count);
    const auto second = offsets::ensure(cache, hash, offsets::Fetcher{}, now + 60);
    CHECK(second.ok && second.from_cache);
    CHECK(second.count == first.count);
    fs::remove_all(dir, code);
}
TEST(offsets_fake_datamodel_pointer_and_player_memory_chain) {
    namespace fs = std::filesystem;
    const auto base = fs::path(CAESIUM_SOURCE_DIR) / "tests" / "fixtures";
    const auto fields_text = paths::read_text((base / "offsets_live_fields.json").wstring());
    CHECK(fields_text.has_value());
    if (!fields_text) return;
    const auto doc = offsets::parse_offsets_document(*fields_text, "c1f9d027352b4852");
    CHECK(doc.ok);
    std::string pointer_error = "stale";
    const uint32_t pointer = offsets::parse_fake_datamodel_pointer(doc.offsets_json, pointer_error);
    CHECK(pointer_error.empty());
    CHECK(pointer == 155243344u);
    std::string missing;
    CHECK(offsets::parse_fake_datamodel_pointer("{\"FakeDataModel\":{\"RealDataModel\":504}}", missing) == 0);
    CHECK(missing.find("FakeDataModel.Pointer") != std::string::npos);

    // Fake process image with the live offsets: module base + RVA -> FakeDataModel
    // -> +RealDataModel -> DataModel -> PlaceId/GameId; children -> "Players".
    const uint64_t module_base = 0x140000000ULL;
    const uint64_t module_size = 200000000ULL;
    const uint64_t fake_dm = 0x10000000ULL;
    const uint64_t data_model = 0x20000000ULL;
    const uint64_t children_vec = 0x30000000ULL;
    const uint64_t players = 0x40001000ULL;
    const uint64_t local_player = 0x50000000ULL;
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> image;
    auto put = [&](uint64_t address, const void* data, size_t size) {
        std::vector<uint8_t> bytes(size);
        std::memcpy(bytes.data(), data, size);
        image.emplace_back(address, std::move(bytes));
    };
    auto put_u64 = [&](uint64_t address, uint64_t value) { put(address, &value, sizeof(value)); };
    auto put_i32 = [&](uint64_t address, int32_t value) { put(address, &value, sizeof(value)); };
    auto put_name = [&](uint64_t address, const char* name) {
        char buffer[64] = {};
        std::strncpy(buffer, name, sizeof(buffer) - 1);
        put(address, buffer, sizeof(buffer));
    };
    put_u64(module_base + pointer, fake_dm);
    put_u64(fake_dm + 504, data_model);
    put_i32(data_model + 424, 4242);
    put_i32(data_model + 416, 777);
    put_u64(data_model + 112, children_vec);
    put_u64(data_model + 120, children_vec + 24);
    put_u64(children_vec, 0x40000000ULL);
    put_u64(children_vec + 8, players);
    put_u64(children_vec + 16, 0x40002000ULL);
    put_name(0x40000000ULL, "Workspace");
    put_name(players, "Players");
    put_name(0x40002000ULL, "Lighting");
    put_u64(players + 280, local_player);
    put_name(local_player, "Ezur");
    const playermem::Reader reader = [&](uint64_t address, void* out, size_t size) {
        for (const auto& [at, bytes] : image) {
            if (address >= at && address + size <= at + bytes.size()) {
                std::memcpy(out, bytes.data() + (address - at), size);
                return true;
            }
        }
        return false;
    };
    playermem::BridgeOffsets offsets;
    offsets.fake_data_model_pointer = pointer;
    offsets.real_data_model = 504;
    offsets.place_id = 424;
    offsets.game_id = 416;
    offsets.local_player = 280;
    offsets.children_start = 112;
    offsets.children_end = 8;
    offsets.parent = 96;
    offsets.name = 0;
    offsets.current_camera = 1232;
    const playermem::PlayerInfo info = playermem::resolve(module_base, module_size, offsets, reader);
    CHECK(info.ok);
    CHECK(info.in_game);
    CHECK(info.place_id == 4242);
    CHECK(info.game_id == 777);
    CHECK(info.data_model == data_model);
    CHECK(info.players == players);
    CHECK(info.local_player == local_player);
    CHECK(info.player_name == "Ezur");
    CHECK(info.children_scanned == 2);

    // Not in a game: FakeDataModel pointer slot is null.
    auto empty = image;
    empty.erase(empty.begin());
    const playermem::Reader empty_reader = [&](uint64_t address, void* out, size_t size) {
        for (const auto& [at, bytes] : empty) {
            if (address >= at && address + size <= at + bytes.size()) {
                std::memcpy(out, bytes.data() + (address - at), size);
                return true;
            }
        }
        return false;
    };
    const playermem::PlayerInfo none = playermem::resolve(module_base, module_size, offsets, empty_reader);
    CHECK(!none.ok);
    CHECK(!none.in_game);
    CHECK(none.error.find("not in a game") != std::string::npos);

    // PlaceId/GameId 0 mean the DataModel exists but no place has loaded yet.
    image[2].second.assign(4, 0);
    image[3].second.assign(4, 0);
    const playermem::PlayerInfo loading = playermem::resolve(module_base, module_size, offsets, reader);
    CHECK(!loading.ok);
    CHECK(loading.stage == "loading");
}

TEST(player_memory_reads_the_modern_instance_layout_and_walks_the_tree) {
    // Modern layout: Instance.NameContainer -> std::string, Instance.ClassDescriptor
    // -> ClassName pointer -> std::string, Instance.ChildrenStart -> CHILDREN_STRUCT
    // { start at +0, end at +ChildrenEnd } with 16-byte shared_ptr entries.
    const uint64_t module_base = 0x140000000ULL;
    const uint64_t module_size = 200000000ULL;
    const uint32_t pointer = 155243344u;
    const uint64_t fake_dm = 0x10000000ULL;
    const uint64_t data_model = 0x20000000ULL;
    const uint64_t workspace = 0x30000000ULL;
    const uint64_t map = 0x35000000ULL;
    const uint64_t baseplate = 0x35500000ULL;
    const uint64_t long_part = 0x36000000ULL;
    const uint64_t players = 0x40001000ULL;
    const uint64_t player = 0x41000000ULL;
    const uint64_t replicated = 0x50000000ULL;
    std::vector<std::pair<uint64_t, std::vector<uint8_t>>> image;
    auto put = [&](uint64_t address, const void* data, size_t size) {
        std::vector<uint8_t> bytes(size);
        std::memcpy(bytes.data(), data, size);
        image.emplace_back(address, std::move(bytes));
    };
    auto put_u64 = [&](uint64_t address, uint64_t value) { put(address, &value, sizeof(value)); };
    auto put_i32 = [&](uint64_t address, int32_t value) { put(address, &value, sizeof(value)); };
    auto put_string = [&](uint64_t address, const std::string& text) {
        // MSVC std::string: length at +0x10, inline bytes at +0 when short,
        // pointer at +0 when 16 or more chars.
        std::vector<uint8_t> block(0x20, 0);
        const uint64_t length = text.size();
        std::memcpy(block.data() + 0x10, &length, sizeof(length));
        if (length >= 16) {
            const uint64_t heap = address + 0x1000;
            put(heap, text.data(), text.size());
            std::memcpy(block.data(), &heap, sizeof(heap));
        } else {
            std::memcpy(block.data(), text.data(), text.size());
        }
        put(address, block.data(), block.size());
    };
    auto put_instance = [&](uint64_t instance, uint64_t name_container, uint64_t class_descriptor,
                            const std::string& name, const std::string& cls) {
        put_u64(instance + 104, name_container);
        put_u64(instance + 24, class_descriptor);
        put_string(name_container, name);
        put_u64(class_descriptor + 8, class_descriptor + 0x100);
        put_string(class_descriptor + 0x100, cls);
    };
    auto put_children = [&](uint64_t instance, uint64_t container, uint64_t array,
                            const std::vector<uint64_t>& kids) {
        put_u64(instance + 112, container);
        put_u64(container + 0, array);
        put_u64(container + 8, array + kids.size() * 16);
        for (size_t i = 0; i < kids.size(); ++i) {
            put_u64(array + i * 16, kids[i]);
            put_u64(array + i * 16 + 8, 0x7FF000000000ULL + i * 0x10);
        }
    };
    put_u64(module_base + pointer, fake_dm);
    put_u64(fake_dm + 504, data_model);
    put_i32(data_model + 424, 4242);
    put_i32(data_model + 416, 777);
    put_instance(data_model, 0x21000000ULL, 0x22000000ULL, "game", "DataModel");
    put_children(data_model, 0x23000000ULL, 0x24000000ULL, {workspace, players, replicated});
    put_instance(workspace, 0x31000000ULL, 0x32000000ULL, "Workspace", "Workspace");
    put_children(workspace, 0x33000000ULL, 0x34000000ULL, {map, long_part});
    put_instance(map, 0x35100000ULL, 0x35200000ULL, "Map", "Model");
    put_children(map, 0x35300000ULL, 0x35400000ULL, {baseplate});
    put_instance(baseplate, 0x35600000ULL, 0x35700000ULL, "Baseplate", "Part");
    put_instance(long_part, 0x36100000ULL, 0x36300000ULL, "My Very Long Part 123", "Part");
    put_instance(players, 0x40100000ULL, 0x40200000ULL, "Players", "Players");
    put_children(players, 0x40300000ULL, 0x40400000ULL, {player});
    put_instance(player, 0x41100000ULL, 0x41200000ULL, "Ezur", "Player");
    put_u64(players + 280, player);
    put_instance(replicated, 0x50100000ULL, 0x50300000ULL, "ReplicatedStorage", "ReplicatedStorage");
    const playermem::Reader reader = [&](uint64_t address, void* out, size_t size) {
        for (const auto& [at, bytes] : image) {
            if (address >= at && address + size <= at + bytes.size()) {
                std::memcpy(out, bytes.data() + (address - at), size);
                return true;
            }
        }
        return false;
    };
    playermem::BridgeOffsets offsets;
    offsets.fake_data_model_pointer = pointer;
    offsets.real_data_model = 504;
    offsets.place_id = 424;
    offsets.game_id = 416;
    offsets.local_player = 280;
    offsets.children_start = 112;
    offsets.children_end = 8;
    offsets.parent = 96;
    offsets.name = 0;
    offsets.current_camera = 1232;
    offsets.name_container = 104;
    offsets.class_descriptor = 24;
    offsets.class_name = 8;

    const playermem::PlayerInfo info = playermem::resolve(module_base, module_size, offsets, reader);
    CHECK(info.ok);
    CHECK(info.in_game);
    CHECK(info.place_id == 4242);
    CHECK(info.game_id == 777);
    CHECK(info.data_model == data_model);
    CHECK(info.players == players);
    CHECK(info.local_player == player);
    CHECK(info.player_name == "Ezur");
    CHECK(info.children_scanned == 2);

    const playermem::TreeResult tree = playermem::walk_tree(data_model, offsets, reader, 3, 400);
    CHECK(tree.ok);
    CHECK(tree.services == 3);
    CHECK(tree.scanned == 7);
    CHECK(tree.nodes.size() == 8);
    if (tree.nodes.size() == 8) {
        CHECK(tree.nodes[0].depth == 0);
        CHECK(tree.nodes[0].cls == "DataModel");
        CHECK(tree.nodes[0].name == "game");
        CHECK(tree.nodes[0].path == "game");
        CHECK(tree.nodes[0].service);
        CHECK(tree.nodes[1].depth == 1);
        CHECK(tree.nodes[1].cls == "Workspace");
        CHECK(tree.nodes[1].path == "game:GetService(\"Workspace\")");
        CHECK(tree.nodes[1].service);
        CHECK(tree.nodes[2].depth == 2);
        CHECK(tree.nodes[2].cls == "Model");
        CHECK(tree.nodes[2].name == "Map");
        CHECK(tree.nodes[2].path == "game:GetService(\"Workspace\").Map");
        CHECK(!tree.nodes[2].service);
        CHECK(tree.nodes[3].depth == 3);
        CHECK(tree.nodes[3].cls == "Part");
        CHECK(tree.nodes[3].name == "Baseplate");
        CHECK(tree.nodes[3].path == "game:GetService(\"Workspace\").Map.Baseplate");
        // Heap string name with spaces: read through the pointer and quoted in the path.
        CHECK(tree.nodes[4].depth == 2);
        CHECK(tree.nodes[4].name == "My Very Long Part 123");
        CHECK(tree.nodes[4].path == "game:GetService(\"Workspace\")[\"My Very Long Part 123\"]");
        CHECK(tree.nodes[5].depth == 1);
        CHECK(tree.nodes[5].cls == "Players");
        CHECK(tree.nodes[6].depth == 2);
        CHECK(tree.nodes[6].cls == "Player");
        CHECK(tree.nodes[6].name == "Ezur");
        CHECK(tree.nodes[6].path == "game:GetService(\"Players\").Ezur");
        // Heap string class name.
        CHECK(tree.nodes[7].depth == 1);
        CHECK(tree.nodes[7].cls == "ReplicatedStorage");
        CHECK(tree.nodes[7].service);
    }

    // Depth cap: only the DataModel and its services.
    const playermem::TreeResult shallow = playermem::walk_tree(data_model, offsets, reader, 1, 400);
    CHECK(shallow.ok);
    CHECK(shallow.nodes.size() == 4);
    CHECK(shallow.services == 3);
    // Node cap: the top of the tree is collected first, then emitted depth-first.
    const playermem::TreeResult capped = playermem::walk_tree(data_model, offsets, reader, 3, 6);
    CHECK(capped.ok);
    CHECK(capped.nodes.size() == 6);
    if (capped.nodes.size() == 6) {
        CHECK(capped.nodes[0].name == "game");
        CHECK(capped.nodes[1].name == "Workspace");
        CHECK(capped.nodes[2].name == "Map");
        CHECK(capped.nodes[3].name == "My Very Long Part 123");
        CHECK(capped.nodes[4].name == "Players");
        CHECK(capped.nodes[5].name == "ReplicatedStorage");
    }
    // A missing DataModel fails with a clear error instead of reading garbage.
    const playermem::TreeResult none = playermem::walk_tree(0, offsets, reader, 3, 400);
    CHECK(!none.ok);
    CHECK(none.error.find("DataModel") != std::string::npos);

    // Paths: plain identifiers use a dot, anything else is quoted and escaped.
    CHECK(playermem::child_path("game", "Part_1", false) == "game.Part_1");
    CHECK(playermem::child_path("game", "1Part", false) == "game[\"1Part\"]");
    CHECK(playermem::child_path("game", "a\"b", false) == "game[\"a\\\"b\"]");
    CHECK(playermem::child_path("game", "Workspace", true) == "game:GetService(\"Workspace\")");
}
#endif
