#include "harness.hpp"

#include "common/color.hpp"
#include "common/complete.hpp"
#include "common/editops.hpp"
#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/nav.hpp"
#include "common/outfmt.hpp"
#include "common/recent.hpp"
#include "common/replace.hpp"
#include "common/search.hpp"
#include "common/settings_io.hpp"
#include "common/signature.hpp"
#include "common/update_feed.hpp"
#include "common/version.hpp"

#include <string>

using namespace cae;

TEST(version_and_json) {
    const auto parsed = parse_version("v0.10.0");
    CHECK(parsed.has_value());
    CHECK(parsed && parse_version("0.9.0").has_value());
    CHECK(is_newer("0.10.0", "0.9.0"));
    CHECK(!is_newer("0.9.0", "0.10.0"));
    std::string error;
    const auto value = json::parse(R"({"version":"0.10.0","n":3,"list":[true,null]})", error);
    CHECK(error.empty() && value.has_value());
    CHECK(value && value->find("version") && value->find("version")->as_string() == "0.10.0");
    CHECK(value && json::dump(*value).find("list") != std::string::npos);
}

TEST(frames_and_lint) {
    const std::string encoded = proto::encode(proto::MessageType::Execute, "print('hi')");
    proto::Reader reader;
    std::string error;
    CHECK(reader.feed(encoded.data(), 1, error));
    CHECK(reader.feed(encoded.data() + 1, encoded.size() - 1, error));
    const auto frame = reader.next();
    CHECK(error.empty() && frame.has_value());
    CHECK(frame && frame->type == proto::MessageType::Execute && frame->body == "print('hi')");
    const LintResult lint = lint_luau("wait(1)\nprint('ok')\n");
    CHECK(lint.deprecated == 1);
    CHECK(lint.findings.size() == 1);
    CHECK(lint.findings[0].line == 1);
}

TEST(color_completion_replace_nav) {
    const uint32_t red = hsl_to_rgb(0.0f, 1.0f, 0.5f);
    CHECK(((red >> 16) & 0xff) > 240 && (red & 0xff) == 0);
    CHECK(complete::parse_query("game:Fin").receiver == "game");
    CHECK(!complete::suggest("game:Get").empty());
    CHECK(replace::count_matches("print a, print b", "print", true) == 2);
    const auto replaced = replace::replace_all("a b a", "a", "x", true);
    CHECK(replaced.ok && replaced.text == "x b x" && replaced.count == 2);
    CHECK(nav::goto_line("12", 20) == 11);
    CHECK(nav::goto_line(":4", 20) == 3);
    CHECK(nav::goto_line("nope", 20) == -1);
    CHECK(nav::cycle_index(0, 3, -1) == 2);
}

TEST(recent_outfmt_settings_and_signature) {
    std::vector<std::string> list;
    for (int i = 0; i < 10; ++i) list = recent::push(list, "C:/scripts/s" + std::to_string(i) + ".lua");
    CHECK(list.size() == recent::kMaxRecent);
    CHECK(recent::label("C:/scripts/a.lua") == "a.lua");
    const auto snapshot = outfmt::snapshot_name(2026, 12, 16, 9, 8, 7);
    CHECK(snapshot == "output-20261216-090807.txt");
    settings_io::Snapshot settings;
    settings.theme = "rgb";
    settings.font_size = 20;
    std::string error;
    settings_io::Snapshot parsed;
    CHECK(settings_io::from_json(settings_io::to_json(settings), parsed, error));
    CHECK(error.empty() && parsed.theme == "rgb" && parsed.font_size == 20);
    std::string compile_error;
    const auto pattern = signature::compile("48 8B ? 05", compile_error);
    CHECK(pattern.has_value() && compile_error.empty());
    const uint8_t data[] = {0x90, 0x48, 0x8B, 0x11, 0x05};
    CHECK(pattern && signature::find(data, sizeof(data), *pattern) == 1);
}

TEST(line_endings_and_final_newline) {
    const std::string mixed = "print(1)\r\nprint(2)\nprint(3)\rprint(4)";
    const auto lf = editops::normalize_line_endings(mixed, 8, 11, false);
    CHECK(lf.ok && lf.changed);
    CHECK(lf.text == "print(1)\nprint(2)\nprint(3)\nprint(4)");
    CHECK(lf.sel_start == 8 && lf.sel_end == 10);
    const auto crlf = editops::normalize_line_endings(lf.text, 0, 0, true);
    CHECK(crlf.ok && crlf.changed);
    CHECK(crlf.text == "print(1)\r\nprint(2)\r\nprint(3)\r\nprint(4)");
    const auto again = editops::normalize_line_endings(crlf.text, 0, 0, true);
    CHECK(again.ok && !again.changed && again.text == crlf.text);
    const auto added = editops::final_newline(lf.text, 0, 0, true);
    CHECK(added.ok && added.changed && added.text == lf.text + "\n");
    const auto duplicate = editops::final_newline(added.text, 0, 0, true);
    CHECK(duplicate.ok && !duplicate.changed);
    const auto removed = editops::final_newline(added.text + "\n", 0, 0, false);
    CHECK(removed.ok && removed.changed && removed.text == lf.text);
    const auto empty = editops::final_newline("", 0, 0, true);
    CHECK(empty.ok && !empty.changed && empty.text.empty());
}

TEST(update_feed_parses_release_and_assets) {
    const std::string fixture = R"({
        "tag_name": "v0.10.0",
        "html_url": "https://github.com/ezurinho/caesium/releases/tag/v0.10.0",
        "body": "line endings and portable core",
        "assets": [
            {"name": "caesium.exe", "browser_download_url": "https://example.test/caesium.exe"},
            {"name": "SHA256SUMS.txt", "browser_download_url": "https://example.test/SHA256SUMS.txt"}
        ]
    })";
    const auto release = update_feed::parse_release(fixture, "0.9.0");
    CHECK(release.ok && release.newer);
    CHECK(release.version == "0.10.0");
    CHECK(release.exe_url == "https://example.test/caesium.exe");
    CHECK(release.sums_url == "https://example.test/SHA256SUMS.txt");
    CHECK(release.notes == "line endings and portable core");
    const auto current = update_feed::parse_release(fixture, "0.10.0");
    CHECK(current.ok && !current.newer);
    const auto bad = update_feed::parse_release(R"({"tag_name":"nightly"})", "0.9.0");
    CHECK(!bad.ok && bad.error.find("tag") != std::string::npos);
    const auto broken = update_feed::parse_release("{not json", "0.9.0");
    CHECK(!broken.ok && !broken.error.empty());
}

TEST(update_feed_checksum_lookup) {
    const std::string digest(64, 'a');
    const std::string sums = "\xEF\xBB\xBF" + digest + "  caesium.exe\r\n" +
                             std::string(64, 'b') + "  caesium-core.dll\n";
    CHECK(update_feed::checksum_for(sums, "caesium.exe") == digest);
    CHECK(update_feed::checksum_for(sums, "caesium-core.dll") == std::string(64, 'b'));
    std::string starred = std::string(64, 'c') + " *caesium.exe";
    starred.push_back(static_cast<char>(10));
    CHECK(update_feed::checksum_for(starred, "caesium.exe") == std::string(64, 'c'));
    CHECK(update_feed::checksum_for(sums, "missing.exe").empty());
    CHECK(update_feed::checksum_for("not a checksum list", "caesium.exe").empty());
}

TEST(search_finds_every_match_across_tabs) {
    using namespace cae::search;
    const std::vector<Source> sources = {
        {"a.lua", "print(\"one\")\nlocal Print = print\n"},
        {"b.lua", "print(\"two\")\nprint(\"three\")\n"},
        {"c.lua", "local x = 1\n"},
    };
    const Result folded = find_all(sources, "print", false, 50);
    CHECK(folded.sources_scanned == 3);
    CHECK(folded.sources_matched == 2);
    CHECK(!folded.truncated);
    CHECK(folded.matches.size() == 5);
    CHECK(folded.matches[0].source == 0 && folded.matches[0].line == 0);
    CHECK(folded.matches[0].column == 0 && folded.matches[0].preview == "print(\"one\")");
    CHECK(folded.matches[1].source == 0 && folded.matches[1].line == 1);
    CHECK(folded.matches[1].column == 6);
    CHECK(folded.matches[2].source == 0 && folded.matches[2].column == 14);
    CHECK(folded.matches[3].source == 1 && folded.matches[3].line == 0);
    CHECK(folded.matches[4].source == 1 && folded.matches[4].line == 1);
    CHECK(summarize(folded) == "5 matches in 2 tabs");

    const Result exact = find_all(sources, "print", true, 50);
    CHECK(exact.matches.size() == 4 && exact.sources_matched == 2);
    CHECK(exact.matches[1].source == 0 && exact.matches[1].line == 1 && exact.matches[1].column == 14);
    CHECK(exact.matches[2].source == 1);

    const Result none = find_all(sources, "missing", false, 50);
    CHECK(none.matches.empty() && none.sources_scanned == 3 && none.sources_matched == 0);
    CHECK(summarize(none) == "no matches");

    const Result empty_query = find_all(sources, "", false, 50);
    CHECK(empty_query.matches.empty() && summarize(empty_query) == "no matches");

    const Result capped = find_all(sources, "print", false, 2);
    CHECK(capped.truncated && capped.matches.size() == 2);
    CHECK(summarize(capped).find("first 2 shown") != std::string::npos);

    const Result one = find_all({{"a.lua", "wait()\n"}}, "wait", false, 50);
    CHECK(summarize(one) == "1 match in 1 tab");

    // Long lines keep the hit inside the preview window.
    const std::string long_line = std::string(120, 'x') + "needle" + std::string(120, 'y');
    const Result long_hit = find_all({{"long.lua", long_line + "\n"}}, "needle", false, 50);
    CHECK(long_hit.matches.size() == 1);
    CHECK(long_hit.matches[0].preview.find("needle") != std::string::npos);
    CHECK(long_hit.matches[0].preview.size() < 110);
}
