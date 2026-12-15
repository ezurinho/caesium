#include "harness.hpp"

#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/paths.hpp"
#include "common/pipe.hpp"
#include "common/sha256.hpp"
#include "common/signature.hpp"
#include "common/version.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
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
TEST(lint_flags_deprecated_globals_with_lines) {
    const auto clean = lint_luau("task.wait(1)\nprint(\"x\")\n");
    CHECK(clean.findings.empty());
    CHECK(clean.deprecated == 0 && clean.long_line == 0);
    const auto bad = lint_luau("print(1)\nwait(0.1)\nlocal ok = task.spawn(f)\nx:wait(2)\nlocal my_wait = 1\nspawn(f)\ndelay(1, f)\n");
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
        "local u = \"wait(5)\"\n";
    const auto result = lint_luau(source);
    CHECK(result.deprecated == 0);
    CHECK(result.findings.empty());
}

TEST(lint_flags_long_lines_and_caps_findings) {
    const std::string long_line(121, 'x');
    const auto one = lint_luau("local a = 1\n" + long_line + "\n");
    CHECK(one.long_line == 1);
    CHECK(one.findings.size() == 1);
    CHECK(one.findings[0].line == 2);
    CHECK(lint_message(one.findings[0]) == "line 2: line is longer than 120 characters");
    const std::string comment_line = "-- " + long_line;
    const auto commented = lint_luau(comment_line + "\n");
    CHECK(commented.long_line == 0);
    std::string many;
    for (int i = 0; i < 30; ++i) many += "wait(0.1)\n";
    const auto capped = lint_luau(many);
    CHECK(capped.deprecated == 30);
    CHECK(capped.findings.size() == 20);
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
