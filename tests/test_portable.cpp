#include "harness.hpp"

#include "agent.hpp"
#include "common/api_hover.hpp"
#include "common/bookmarks.hpp"
#include "common/breadcrumb.hpp"
#include "common/caseops.hpp"
#include "common/color.hpp"
#include "common/colors.hpp"
#include "common/complete.hpp"
#include "common/roblox_api.hpp"
#include "common/docstats.hpp"
#include "common/encoding.hpp"
#include "common/editops.hpp"
#include "common/frame.hpp"
#include "common/linediff.hpp"
#include "common/sticky.hpp"
#include "ui/updates.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/luau_format.hpp"
#include "common/luau_tokens.hpp"
#include "common/minimap.hpp"
#include "common/nav.hpp"
#include "common/outline.hpp"
#include "common/outfmt.hpp"
#include "common/recent.hpp"
#include "common/replace.hpp"
#include "common/queue_history.hpp"
#include "common/scripthub.hpp"
#include "common/search.hpp"
#include "common/workspace_search.hpp"
#include "common/indent_guides.hpp"
#include "common/type_defs.hpp"
#include "common/require_links.hpp"
#include "common/regex.hpp"
#include "common/occurrences.hpp"
#include "common/todos.hpp"
#include "common/sunc.hpp"
#include "common/settings_io.hpp"
#include "common/signature.hpp"
#include "common/update_feed.hpp"
#include "common/update_apply.hpp"
#include "ui/script_menu.hpp"
#include "common/update_schedule.hpp"

#include "common/workspace_presets.hpp"

#include "common/runqueue.hpp"
#include "common/transform_history.hpp"
#include "common/version.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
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

TEST(update_feed_notes_to_plain_text_and_headline) {
    // GitHub release bodies are markdown; the chip tooltip and the updates panel
    // draw plain text, so heading hashes, bold stars, backticks and link
    // targets never reach the screen.
    const std::string body =
        "\r\n## 0.82.1 - attach preflight\r\n\r\n- **Attach preflight.** One line names the loader.\r\n- Fix: [notes](https://example.test/x) and `code`.\r\n---\r\n";
    const std::string plain = update_feed::notes_plain(body);
    CHECK(plain ==
          "0.82.1 - attach preflight\n- Attach preflight. One line names the loader.\n- Fix: notes and code.");
    CHECK(update_feed::notes_headline(body) == "0.82.1 - attach preflight");
    // A body with no heading: the first real line wins; rules and blanks are skipped.
    CHECK(update_feed::notes_headline("\n\n---\n\n0.84.0 - faster attach\nmore text") ==
          "0.84.0 - faster attach");
    // A bullet body keeps the dash and loses the bold markers.
    CHECK(update_feed::notes_headline("- **Faster attach.** Now 20 ms\n- second") ==
          "- Faster attach. Now 20 ms");
    // Empty, whitespace and marker-only bodies have no headline.
    CHECK(update_feed::notes_plain("").empty());
    CHECK(update_feed::notes_headline("").empty());
    CHECK(update_feed::notes_headline("## \n---\n").empty());
    // Long lines are capped at 96 characters on a word boundary, with "...".
    std::string long_line = "## ";
    for (int i = 0; i < 30; ++i) long_line += "word ";
    const std::string head = update_feed::notes_headline(long_line);
    CHECK(head.size() <= 96);
    CHECK(head.size() >= 80);
    CHECK(head.compare(head.size() - 3, 3, "...") == 0);
    CHECK(head.find("  ") == std::string::npos);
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

TEST(staged_digest_apply_time_check) {
    using namespace cae::update_schedule;
    CHECK(staged_digest_ok(std::string(64, 'a'), std::string(64, 'A')));  // case-insensitive
    CHECK(!staged_digest_ok(std::string(64, 'a'), std::string(64, 'b'))); // drift
    CHECK(!staged_digest_ok("abc", std::string(64, 'a')));                // short
    CHECK(!staged_digest_ok(std::string(64, 'a'), "abc"));                // short
}

TEST(sticky_header_above) {
    using namespace cae::sticky;
    const std::string src = "local a = 1\n"
                            "local function farm()\n"
                            "  local b = 2\n"
                            "  if b then\n"
                            "    print(b)\n"
                            "  end\n"
                            "end\n";
    const size_t cursor = src.find("print(b)");
    const Header h = header_above(src, cursor);
    CHECK(h.line == 4 && h.text == "if b then");  // the innermost opener wins
    const Header top = header_above(src, 0);
    CHECK(top.line == 0 && top.text.empty());     // nothing above line 1
    const Header from_two = header_above(src, src.find("local b = 2"));
    CHECK(from_two.line == 2 && from_two.text == "local function farm()");
    CHECK(header_above("", 0).text.empty());
}
TEST(lint_skips_long_comments_with_equals) {
    // --[=[ ... ]=] is a long comment too. The code after it must still be
    // linted, and a deprecated call inside it must not be flagged.
    const std::string source =
        "--[=[ wait(1) ]=]\n"
        "wait(2)\n"
        "--[==[ long comment\n"
        "spawn(print)\n"
        "]==]\n"
        "delay(1, print)\n";
    const LintResult result = lint_luau(source);
    CHECK(result.deprecated == 2);
    CHECK(result.findings.size() == 2);
    CHECK(result.findings[0].line == 2);
    CHECK(result.findings[1].line == 6);
    std::string long_line = "local _s = 1";
    for (int i = 0; i < 60; ++i) long_line += "+1";
    const LintResult after = lint_luau("--[=[ note ]=]\n" + long_line + "\n");
    CHECK(after.long_line == 1 && after.findings.size() == 1 && after.findings[0].line == 2);
}
TEST(json_dump_escapes_object_keys) {
    json::Value root = json::Value::object();
    root.set("a\"b\\c\n", json::Value("v\"1"));
    const std::string dumped = json::dump(root);
    std::string error;
    const auto parsed = json::parse(dumped, error);
    CHECK(parsed.has_value() && error.empty());
    CHECK(parsed && parsed->find("a\"b\\c\n") != nullptr);
    CHECK(parsed && parsed->find("a\"b\\c\n")->as_string() == "v\"1");
    const std::string pretty = json::dump(root, true);
    const auto reparsed = json::parse(pretty, error);
    CHECK(reparsed && reparsed->find("a\"b\\c\n") != nullptr);
}
TEST(signature_find_handles_leading_wildcards) {
    std::string error;
    const auto trailing = signature::compile("? 05", error);
    CHECK(trailing.has_value() && error.empty());
    const uint8_t data[] = {0x90, 0x00, 0x05};
    CHECK(trailing && signature::find(data, sizeof(data), *trailing) == 1);
    const auto two_wild = signature::compile("? ? 7F", error);
    CHECK(two_wild.has_value());
    const uint8_t data2[] = {0x7F, 0x00, 0x00, 0x7F};
    CHECK(two_wild && signature::find(data2, sizeof(data2), *two_wild) == 1);
    CHECK(!signature::find(data, sizeof(data), *trailing, 2).has_value());
}
TEST(outline_skips_long_comments_with_equals) {
    const std::string source =
        "--[=[ local function hidden() ]=]\n"
        "local function shown()\n"
        "end\n"
        "--[==[\n"
        "function hidden2()\n"
        "end\n"
        "]==]\n"
        "function after()\n"
        "end\n";
    const auto symbols = outline::scan(source, 32);
    CHECK(symbols.size() == 2);
    CHECK(symbols.size() >= 2 && symbols[0].name == "shown" && symbols[0].line == 1);
    CHECK(symbols.size() >= 2 && symbols[1].name == "after" && symbols[1].line == 7);
}
TEST(presets_sanitize_name_never_ends_with_space) {
    const std::string long_name = std::string(presets::kMaxNameLength - 1, 'a') + " b";
    const std::string clean = presets::sanitize_name(long_name);
    CHECK(clean.size() == presets::kMaxNameLength);
    CHECK(!clean.empty() && clean.back() != ' ');
    CHECK(presets::valid_name(clean));
}
TEST(linediff_compare_bounded_and_correct) {
    using namespace cae::linediff;
    Summary s;
    CHECK(compare("", "", &s).empty() && s.same == 0 && s.added == 0 && s.removed == 0);
    const std::vector<Row> one = compare("print(1)\nprint(2)", "print(1)\nprint(3)", &s);
    CHECK(s.same == 1 && s.added == 1 && s.removed == 1);
    CHECK(one.size() == 3 && one[1].kind == Row::Kind::Removed && one[2].kind == Row::Kind::Added);
    CHECK(one[1].a == 2 && one[2].b == 2);
    // over the cap: a single "too big" refusal, no rows
    std::string big;
    for (int i = 0; i <= kMaxLinesPerSide; ++i) big += "x\n";
    CHECK(compare(big, big, &s).empty() && s.too_big);
}
TEST(update_schedule_periodic_and_focus_checks) {
    using namespace cae::update_schedule;
    // First frame runs a check; a repeated frame inside the window does not.
    CHECK(check_due(1000, 0));
    CHECK(!check_due(1000 + kAutoCheckSeconds - 1, 1000));
    CHECK(check_due(1000 + kAutoCheckSeconds, 1000));
    // Focus re-check only on the transition out of focus, and no more than once
    // a minute: returning to the window after a release is published shows the
    // update pill without waiting for the 10-minute tick.
    CHECK(!focus_due(true, true, 5000, 1000));
    CHECK(!focus_due(false, false, 5000, 1000));
    CHECK(!focus_due(false, true, 1030, 1000));
    CHECK(focus_due(false, true, 1060, 1000));
    CHECK(focus_due(false, true, 5000, 0));
    CHECK(kAutoCheckSeconds == 10 * 60);
    CHECK(kFocusGapSeconds == 60);
    // A staged update survives a later check for the same release, but not a
    // check that sees a different release or a build that is already current.
    CHECK(keep_staged_ready(true, true, "0.102.0", "0.102.0", true));
    CHECK(!keep_staged_ready(true, true, "0.102.0", "0.103.0", true));
    CHECK(!keep_staged_ready(true, true, "0.102.0", "0.102.0", false));
    CHECK(!keep_staged_ready(true, false, "0.102.0", "0.102.0", true));
    CHECK(!keep_staged_ready(false, true, "0.102.0", "0.102.0", true));
    CHECK(!keep_staged_ready(true, true, "", "0.102.0", true));
}

TEST(search_preview_replace_counts_tabs_and_rows) {
    const std::vector<search::Source> sources = {
        {"a.lua", "print(1)\nprint(2)\n"},
        {"b.lua", "local x = 1\n"},
        {"c.lua", "Print(3)\n"},
    };
    const auto preview = search::preview_replace(sources, "print", "warn", false, 4);
    CHECK(preview.count == 3);
    CHECK(preview.sources == 2);
    CHECK(preview.rows.size() == 3);
    if (preview.rows.size() == 3) {
        CHECK(preview.rows[0].source == 0 && preview.rows[0].line == 1);
        CHECK(preview.rows[0].before == "print" && preview.rows[0].after == "warn");
        CHECK(preview.rows[1].source == 0 && preview.rows[1].line == 2);
        CHECK(preview.rows[2].source == 2 && preview.rows[2].line == 1);
    }
    const auto capped = search::preview_replace(sources, "print", "warn", false, 2);
    CHECK(capped.count == 3 && capped.sources == 2 && capped.rows.size() == 2);
    const auto none = search::preview_replace(sources, "zzz", "x", true, 4);
    CHECK(none.count == 0 && none.sources == 0 && none.rows.empty());
    const auto empty = search::preview_replace(sources, "", "x", true, 4);
    CHECK(empty.count == 0 && empty.sources == 0);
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
    CHECK(search::summarize(folded) == "5 matches in 2 tabs");

    const Result exact = find_all(sources, "print", true, 50);
    CHECK(exact.matches.size() == 4 && exact.sources_matched == 2);
    CHECK(exact.matches[1].source == 0 && exact.matches[1].line == 1 && exact.matches[1].column == 14);
    CHECK(exact.matches[2].source == 1);

    const Result none = find_all(sources, "missing", false, 50);
    CHECK(none.matches.empty() && none.sources_scanned == 3 && none.sources_matched == 0);
    CHECK(search::summarize(none) == "no matches");

    const Result empty_query = find_all(sources, "", false, 50);
    CHECK(empty_query.matches.empty() && summarize(empty_query) == "no matches");

    const Result capped = find_all(sources, "print", false, 2);
    CHECK(capped.truncated && capped.matches.size() == 2);
    CHECK(search::summarize(capped).find("first 2 shown") != std::string::npos);

    const Result one = find_all({{"a.lua", "wait()\n"}}, "wait", false, 50);
    CHECK(search::summarize(one) == "1 match in 1 tab");

    // Long lines keep the hit inside the preview window.
    const std::string long_line = std::string(120, 'x') + "needle" + std::string(120, 'y');
    const Result long_hit = find_all({{"long.lua", long_line + "\n"}}, "needle", false, 50);
    CHECK(long_hit.matches.size() == 1);
    CHECK(long_hit.matches[0].preview.find("needle") != std::string::npos);
    CHECK(long_hit.matches[0].preview.size() < 110);
}

TEST(workspace_presets_roundtrip_and_validation) {
    using namespace cae::presets;
    CHECK(sanitize_name("  Night   Editing!! ") == "night editing");
    CHECK(sanitize_name("RGB_Review-2") == "rgb_review-2");
    CHECK(valid_name("night editing") && !valid_name("") && !valid_name("bad/name"));
    std::vector<Preset> list;
    std::string error;
    Preset p;
    p.name = "Night Editing";
    p.theme = "midnight";
    p.font_size = 18;
    p.console_height = 240.0;
    p.tabs = {"C:/ws/a.lua", "C:/ws/b.lua"};
    p.active = 1;
    CHECK(upsert(list, p, error) && error.empty());
    CHECK(list.size() == 1 && list[0].name == "night editing");
    p.theme = "rgb";
    p.active = 99;
    CHECK(upsert(list, p, error) && list.size() == 1 && list[0].theme == "rgb" && list[0].active == 1);
    const std::string text = to_json(list);
    std::vector<Preset> loaded;
    CHECK(from_json(text, loaded, error) && error.empty());
    CHECK(loaded.size() == 1 && loaded[0].name == "night editing" && loaded[0].theme == "rgb");
    CHECK(loaded[0].tabs.size() == 2 && loaded[0].tabs[1] == "C:/ws/b.lua" && loaded[0].active == 1);
    CHECK(find(loaded, "NIGHT editing") != nullptr);
    CHECK(remove(loaded, "night editing") && loaded.empty());
    Preset bad;
    bad.name = "bad";
    bad.theme = "neon";
    CHECK(!upsert(loaded, bad, error) && !error.empty());
    std::vector<Preset> parsed;
    CHECK(!from_json("{\"presets\":\"nope\"}", parsed, error));
    CHECK(!from_json("not json", parsed, error));
}

TEST(runqueue_sequence_progress_and_cancel) {
    using namespace cae::runqueue;
    Queue q;
    CHECK(empty(q) && progress_text(q).empty());
    CHECK(enqueue(q, "hello.lua", "C:/ws/hello.lua"));
    CHECK(!enqueue(q, "hello.lua again", "C:/ws/hello.lua"));
    CHECK(!enqueue(q, "empty", ""));
    CHECK(enqueue(q, "tasks.lua", "C:/ws/tasks.lua"));
    CHECK(enqueue(q, "instance.lua", "C:/ws/instance.lua"));
    CHECK(q.jobs.size() == 3 && pending_count(q) == 3 && done_count(q) == 0);
    CHECK(start_next(q) && q.active && current_job(q) && current_job(q)->name == "hello.lua");
    CHECK(!start_next(q));
    CHECK(progress_text(q) == "queue 1/3 · hello.lua");
    finish_current(q, true);
    CHECK(!q.active && done_count(q) == 1 && failed_count(q) == 0);
    CHECK(has_path(q, "C:/ws/hello.lua"));
    CHECK(start_next(q) && current_job(q)->name == "tasks.lua");
    CHECK(progress_text(q) == "queue 2/3 · tasks.lua");
    finish_current(q, false);
    CHECK(failed_count(q) == 1);
    CHECK(start_next(q) && current_job(q)->name == "instance.lua");
    finish_current(q, true);
    CHECK(!start_next(q) && !q.active);
    CHECK(progress_text(q) == "queue 3/3");
    CHECK(done_count(q) == 2 && failed_count(q) == 1);
    clear_finished(q);
    CHECK(empty(q) && progress_text(q).empty());
    CHECK(enqueue(q, "a.lua", "a.lua"));
    CHECK(start_next(q));
    cancel(q);
    CHECK(empty(q) && !q.active && current_job(q) == nullptr);
    CHECK(!start_next(q));
}

TEST(bookmarks_toggle_order_and_wrap) {
    using namespace cae::bookmarks;
    std::vector<int> lines;
    CHECK(summary(lines) == "no bookmarks");
    CHECK(next(lines, 0) == -1 && previous(lines, 0) == -1);
    CHECK(toggle(lines, 12));
    CHECK(toggle(lines, 3));
    CHECK(toggle(lines, 7));
    CHECK(lines.size() == 3 && lines[0] == 3 && lines[1] == 7 && lines[2] == 12);
    CHECK(summary(lines) == "3 bookmarks");
    CHECK(!toggle(lines, 7));
    CHECK(lines.size() == 2 && lines[0] == 3 && lines[1] == 12);
    CHECK(!toggle(lines, -1));
    CHECK(!remove(lines, 99));
    CHECK(next(lines, 0) == 3);
    CHECK(next(lines, 3) == 12);
    CHECK(next(lines, 12) == 3); // wraps to the first entry
    CHECK(previous(lines, 12) == 3);
    CHECK(previous(lines, 3) == 12); // wraps to the last entry
    const auto visible = inside(lines, 10);
    CHECK(visible.size() == 1 && visible[0] == 3);
    CHECK(inside(lines, 0).empty());
    for (int i = 0; i < 80; ++i) add(lines, 100 + i);
    CHECK(lines.size() == kMaxBookmarks);
    CHECK(!add(lines, 500)); // at the cap, nothing more is added
    clear(lines);
    CHECK(lines.empty() && summary(lines) == "no bookmarks");
}

TEST(outline_finds_function_definitions) {
    using namespace cae::outline;
    const std::string script =
        "-- local function commented()\n"
        "local function clampHealth(value, limit)\n"
        "    return math.min(value, limit)\n"
        "end\n"
        "function aimbot:enable(range)\n"
        "    self.range = range\n"
        "end\n"
        "function M.helpers.spawn(x)\n"
        "end\n"
        "local f = function() return 1 end\n"
        "M.other = function(a, b)\n"
        "end\n"
        "task.spawn(function() print(\"tick\") end)\n"
        "local function notAFunction = 12\n"
        "foo = function_call(1)\n"
        "--[[\n"
        "function hidden()\n"
        "]]\n"
        "function afterComment()\n"
        "end\n";
    const auto symbols = scan(script);
    CHECK(symbols.size() == 6);
    if (symbols.size() == 6) {
        CHECK(symbols[0].name == "clampHealth" && symbols[0].kind == "local function");
        CHECK(symbols[0].line == 1 && symbols[0].column == 15);
        CHECK(symbols[1].name == "aimbot:enable" && symbols[1].kind == "method" && symbols[1].line == 4);
        CHECK(symbols[2].name == "M.helpers.spawn" && symbols[2].kind == "function" && symbols[2].line == 7);
        CHECK(symbols[3].name == "f" && symbols[3].kind == "local function" && symbols[3].line == 9);
        CHECK(symbols[4].name == "M.other" && symbols[4].kind == "function" && symbols[4].line == 10);
        CHECK(symbols[5].name == "afterComment" && symbols[5].line == 18);
    }
    const auto capped = scan(script, 2);
    CHECK(capped.size() == 2 && capped[1].name == "aimbot:enable");
    CHECK(scan("").empty());
    CHECK(scan("print('no functions here')\n").empty());
    CHECK(line_preview("   print(\"hello\")   \r\nnext()", 0) == "print(\"hello\")");
    CHECK(line_preview("first\nsecond line\n", 1) == "second line");
    CHECK(line_preview("only", 4).empty());
    const std::string long_line = "x = " + std::string(90, 'a');
    const std::string preview = line_preview(long_line, 0, 20);
    CHECK(preview.size() == 23 && preview.substr(preview.size() - 3) == "...");
}

TEST(transform_history_add_roundtrip_and_format) {
    using namespace cae::txn;
    std::vector<Entry> list;
    CHECK(repeatable("sort_az") && repeatable("replace_all") && repeatable("dedupe"));
    CHECK(!repeatable("") && !repeatable("bogus"));
    Entry first;
    first.op = "dedupe";
    first.label = "remove duplicate lines";
    first.bytes_before = 2048;
    first.bytes_after = 1024;
    first.ms = 0.4;
    first.at = "12:04:10";
    CHECK(add(list, first));
    Entry second;
    second.op = "sort_az";
    second.label = "sort lines a-z";
    second.bytes_before = 120;
    second.bytes_after = 125;
    second.ms = 1250.0;
    second.at = "12:05:00";
    CHECK(add(list, second));
    CHECK(list.size() == 2 && list[0].op == "sort_az" && list[1].op == "dedupe");
    CHECK(size_text(820) == "820 B" && size_text(2048) == "2.0 KB");
    CHECK(delta_text(first) == "-1.0 KB");
    CHECK(delta_text(second) == "+5 B");
    Entry same = first;
    same.bytes_after = same.bytes_before;
    CHECK(delta_text(same) == "same size");
    CHECK(duration_text(0.4) == "0.4 ms" && duration_text(12.4) == "12 ms" &&
          duration_text(1250.0) == "1.25 s");
    CHECK(describe(first) == "remove duplicate lines · 2.0 KB -> 1.0 KB (-1.0 KB) · 0.4 ms · 12:04:10");
    Entry bad;
    bad.op = "nope";
    bad.label = "x";
    CHECK(!add(list, bad));
    const std::string text = to_json(list);
    std::vector<Entry> loaded;
    std::string error;
    CHECK(from_json(text, loaded, error) && error.empty());
    CHECK(loaded.size() == 2 && loaded[0].op == "sort_az" && loaded[1].op == "dedupe");
    CHECK(loaded[1].bytes_before == 2048 && loaded[1].bytes_after == 1024 && loaded[1].ms == 0.4);
    Entry replace;
    replace.op = "replace_all";
    replace.label = "replace all";
    replace.param = std::string("print") + '\x1f' + "warn" + '\x1f' + "0";
    replace.bytes_before = 10;
    replace.bytes_after = 9;
    replace.ms = 2.0;
    CHECK(add(loaded, replace));
    std::vector<Entry> again;
    CHECK(from_json(to_json(loaded), again, error));
    CHECK(again.size() == 3 && again[0].op == "replace_all" && again[0].param == replace.param);
    CHECK(!from_json("not json", again, error) && !error.empty());
    CHECK(!from_json("{\"entries\":[{\"op\":\"bogus\"}]}", again, error) && !error.empty());
    for (int i = 0; i < 60; ++i) {
        Entry e = second;
        e.at = std::to_string(i);
        CHECK(add(loaded, e));
    }
    CHECK(loaded.size() == kMaxEntries);
    clear(loaded);
    CHECK(loaded.empty() && from_json(to_json(loaded), again, error) && again.empty());
}

TEST(line_tools_dedupe_and_length_sort) {
    const std::string dup = "a\nb\na\nc\nb\n";
    const auto clean = editops::dedupe_lines(dup, 0, 0);
    CHECK(clean.ok && clean.changed && clean.removed == 2);
    CHECK(clean.text == "a\nb\nc\n");
    CHECK(clean.sel_start == 0 && clean.sel_end == 6);
    const auto clean_again = editops::dedupe_lines(clean.text, 0, 0);
    CHECK(clean_again.ok && !clean_again.changed && clean_again.removed == 0);
    CHECK(clean_again.text == clean.text);
    const std::string block = "keep\nx\ny\nx\nkeep\n";
    const auto part = editops::dedupe_lines(block, 5, 11);
    CHECK(part.ok && part.changed && part.removed == 1);
    CHECK(part.text == "keep\nx\ny\nkeep\n");
    const auto blank = editops::dedupe_lines("x\n\n\nx\n", 0, 0);
    CHECK(blank.removed == 2 && blank.text == "x\n\n");

    const std::string mixed = "longer\nx\nmid\nab\n";
    const auto asc = editops::sort_lines_by_length(mixed, 0, 0, false);
    CHECK(asc.ok && asc.changed && asc.text == "x\nab\nmid\nlonger\n");
    const auto desc = editops::sort_lines_by_length(mixed, 0, 0, true);
    CHECK(desc.ok && desc.changed && desc.text == "longer\nmid\nab\nx\n");
    const auto stable = editops::sort_lines_by_length("bbb\naaa\ncc\n", 0, 0, false);
    CHECK(stable.text == "cc\nbbb\naaa\n");
    const std::string crlf = "ccc\r\nzzzz\r\nb\r\naa\r\n";
    const auto selected = editops::sort_lines_by_length(crlf, 5, 13, false);
    CHECK(selected.ok && selected.changed && selected.text == "ccc\r\nb\r\nzzzz\r\naa\r\n");
    CHECK(selected.sel_start == 5 && selected.sel_end == 13);
    const auto same = editops::sort_lines_by_length("a\nbb\nccc\n", 0, 0, false);
    CHECK(same.ok && !same.changed && same.text == "a\nbb\nccc\n");
}


TEST(caseops_convert_selection_and_document) {
    const std::string doc = "hello World\nbye now";
    const auto up = caseops::convert(doc, 0, 0, caseops::Mode::Upper);
    CHECK(up.ok && up.changed && up.text == "HELLO WORLD\nBYE NOW");
    CHECK(up.sel_start == 0 && up.sel_end == doc.size());
    const auto up_again = caseops::convert(up.text, 0, 0, caseops::Mode::Upper);
    CHECK(up_again.ok && !up_again.changed && up_again.text == up.text);

    const std::string block = "one two\nthree four";
    const auto sel = caseops::convert(block, 0, 7, caseops::Mode::Upper);
    CHECK(sel.ok && sel.changed && sel.text == "ONE TWO\nthree four");
    CHECK(sel.sel_start == 0 && sel.sel_end == 7);
    const auto sel_lower = caseops::convert(sel.text, 0, 7, caseops::Mode::Lower);
    CHECK(sel_lower.text == "one two\nthree four");

    const auto title = caseops::convert("hello world\nfoo-bar_baz", 0, 0, caseops::Mode::Title);
    CHECK(title.ok && title.text == "Hello World\nFoo-Bar_Baz");
    const auto sentence = caseops::convert("tHis Is A Sentence. iS tHis Second?", 0, 0,
                                          caseops::Mode::Sentence);
    CHECK(sentence.ok && sentence.text == "This is a sentence. Is this second?");
    const auto invert = caseops::convert("StArT mIxEd", 0, 0, caseops::Mode::Invert);
    CHECK(invert.ok && invert.text == "sTaRt MiXeD");
    const auto back = caseops::convert(invert.text, 0, 0, caseops::Mode::Invert);
    CHECK(back.text == "StArT mIxEd");

    // UTF-8 bytes and line endings are preserved, only ASCII letters change.
    const auto utf8 = caseops::convert("h\xC3\xA9llo\r\nw\xC3\xB6rld", 0, 0, caseops::Mode::Upper);
    CHECK(utf8.ok && utf8.changed && utf8.text == "H\xC3\xA9LLO\r\nW\xC3\xB6RLD");
    CHECK(utf8.text.size() == std::string("h\xC3\xA9llo\r\nw\xC3\xB6rld").size());
    const auto empty = caseops::convert("", 0, 0, caseops::Mode::Upper);
    CHECK(empty.ok && !empty.changed && empty.text.empty());
    // Out-of-range selections clamp to the document instead of overrunning it.
    const auto clamped = caseops::convert("abc", 1, 99, caseops::Mode::Upper);
    CHECK(clamped.ok && clamped.text == "aBC" && clamped.sel_start == 1 && clamped.sel_end == 3);
    const auto past = caseops::convert("abc", 99, 150, caseops::Mode::Upper);
    CHECK(past.ok && past.text == "ABC" && past.sel_start == 0 && past.sel_end == 3);
    CHECK(std::string(caseops::op_name(caseops::Mode::Title)) == "case_title");
    CHECK(std::string(caseops::label(caseops::Mode::Invert)) == "invert case");
}

TEST(docstats_counts_and_rows) {
    const std::string text = "hello world\nsecond line here\n";
    const auto stats = docstats::analyze(text);
    CHECK(stats.lines == 2);
    CHECK(stats.words == 5);
    CHECK(stats.chars == 29);
    CHECK(stats.bytes == 29);
    CHECK(stats.chars_no_spaces == 24);
    CHECK(stats.blank_lines == 0);
    CHECK(stats.longest_line == 16 && stats.longest_line_number == 2);
    CHECK(stats.average_line > 14.4 && stats.average_line < 14.6);
    CHECK(stats.non_ascii == 0);
    CHECK(docstats::summary(stats) == "2 lines · 5 words · 29 chars");

    const auto blanks = docstats::analyze("a\n\nb");
    CHECK(blanks.lines == 3 && blanks.blank_lines == 1 && blanks.words == 2);
    CHECK(blanks.longest_line == 1 && blanks.longest_line_number == 1);

    const auto crlf = docstats::analyze("ab\r\ncdef\r\n");
    CHECK(crlf.lines == 2 && crlf.longest_line == 4 && crlf.longest_line_number == 2);
    CHECK(crlf.bytes == 10 && crlf.chars == 10 && crlf.chars_no_spaces == 6);

    const auto utf8 = docstats::analyze("h\xC3\xA9");
    CHECK(utf8.bytes == 3 && utf8.chars == 2 && utf8.non_ascii == 1 && utf8.words == 1);

    const auto empty = docstats::analyze("");
    CHECK(empty.lines == 0 && empty.words == 0 && empty.chars == 0);
    CHECK(docstats::summary(empty) == "0 lines · 0 words · 0 chars");
    const auto rows = docstats::rows(empty);
    CHECK(rows.size() == 9);
    CHECK(rows[0].first == "lines" && rows[0].second == "0");
    CHECK(rows[6].first == "longest line" && rows[6].second == "0 chars");
    const auto full_rows = docstats::rows(stats);
    CHECK(full_rows[6].second == "16 chars · line 2");
}

TEST(encoding_detect_apply_and_rows) {
    const std::string plain = "hello\r\nworld\n";
    const auto info = encoding::detect(plain);
    CHECK(info.bom == encoding::Bom::None && info.bom_bytes == 0);
    CHECK(info.valid_utf8 && !info.has_nul);
    CHECK(info.chars == plain.size() && info.non_ascii == 0);
    CHECK(info.crlf == 1 && info.lf_only == 1 && info.mixed_endings);
    CHECK(std::string(encoding::label(info)) == "utf-8");
    CHECK(encoding::status_badge(plain).empty());

    const std::string with_bom = std::string("\xEF\xBB\xBF", 3) + "hi";
    const auto bom_info = encoding::detect(with_bom);
    CHECK(bom_info.bom == encoding::Bom::Utf8 && bom_info.bom_bytes == 3);
    CHECK(bom_info.chars == 2 && bom_info.non_ascii == 0);
    CHECK(std::string(encoding::label(bom_info)) == "utf-8 bom");
    CHECK(encoding::status_badge(with_bom) == "utf-8 bom");

    const std::string bad = "a\xFF\xFE\xFD";
    const auto bad_info = encoding::detect(bad);
    CHECK(!bad_info.valid_utf8);
    CHECK(std::string(encoding::label(bad_info)) == "invalid utf-8");

    const std::string utf8_apply = "h\xC3\xA9llo\n";
    const auto non_ascii = encoding::detect(utf8_apply);
    CHECK(non_ascii.valid_utf8 && non_ascii.non_ascii == 2 && non_ascii.chars == 6);

    const auto stripped = encoding::apply(with_bom, encoding::Action::StripBom);
    CHECK(stripped.ok && stripped.changed && stripped.text == "hi");
    CHECK(stripped.message == "utf-8 bom removed");
    const auto strip_again = encoding::apply("hi", encoding::Action::StripBom);
    CHECK(strip_again.ok && !strip_again.changed && strip_again.message == "no utf-8 bom");
    const auto added = encoding::apply("hi", encoding::Action::AddBom);
    CHECK(added.ok && added.changed && added.text == with_bom);
    CHECK(added.message == "utf-8 bom added");
    const auto add_again = encoding::apply(with_bom, encoding::Action::AddBom);
    CHECK(add_again.ok && !add_again.changed && add_again.message == "utf-8 bom already set");
    const auto add_bad = encoding::apply(bad, encoding::Action::AddBom);
    CHECK(!add_bad.ok && add_bad.message == "document is not utf-8");

    // UTF-16 LE with a BOM and a surrogate pair decodes to UTF-8.
    std::string utf16("\xFF\xFE", 2);
    for (const unsigned int unit : {0x0068u, 0x00E9u, 0xD83Du, 0xDE00u}) {
        utf16.push_back(static_cast<char>(unit & 0xFF));
        utf16.push_back(static_cast<char>((unit >> 8) & 0xFF));
    }
    const auto le_info = encoding::detect(utf16);
    CHECK(le_info.bom == encoding::Bom::Utf16LE && le_info.bom_bytes == 2);
    CHECK(std::string(encoding::label(le_info)) == "utf-16 le");
    const auto decoded = encoding::apply(utf16, encoding::Action::DecodeUtf16);
    CHECK(decoded.ok && decoded.changed);
    CHECK(decoded.text == "h\xC3\xA9\xF0\x9F\x98\x80");
    CHECK(decoded.message == "decoded utf-16 le to utf-8");
    const auto no_bom = encoding::apply("hi", encoding::Action::DecodeUtf16);
    CHECK(no_bom.ok && !no_bom.changed && no_bom.message == "no utf-16 bom found");

    // Odd UTF-16 body and an unpaired surrogate are refused without changes.
    const std::string odd = std::string("\xFF\xFE", 2) + "a";
    const auto odd_result = encoding::apply(odd, encoding::Action::DecodeUtf16);
    CHECK(!odd_result.ok && odd_result.message == "truncated utf-16 data");
    const std::string lone = std::string("\xFF\xFE", 2) + std::string("\x00\xD8", 2);
    const auto lone_result = encoding::apply(lone, encoding::Action::DecodeUtf16);
    CHECK(!lone_result.ok && lone_result.message == "unpaired utf-16 high surrogate");
    const auto strip_utf16 = encoding::apply(utf16, encoding::Action::StripBom);
    CHECK(!strip_utf16.ok && strip_utf16.message == "document is utf-16; decode it to utf-8 first");

    const auto rows = encoding::rows(with_bom + "\r\n");
    CHECK(rows.size() == 7);
    CHECK(rows[0].first == "encoding" && rows[0].second == "utf-8 bom");
    CHECK(rows[2].second == "yes");
    CHECK(rows[6].first == "line endings");
    CHECK(std::string(encoding::op_name(encoding::Action::StripBom)) == "enc_strip_bom");
    CHECK(std::string(encoding::action_label(encoding::Action::DecodeUtf16)) ==
          "decode utf-16 to utf-8");
    CHECK(txn::repeatable("enc_strip_bom"));
    CHECK(txn::repeatable("enc_add_bom"));
    CHECK(txn::repeatable("enc_utf16_utf8"));
    CHECK(txn::repeatable("format"));
    CHECK(!txn::repeatable("enc_nope"));
}

TEST(replace_preview_counts_lines_and_rows) {
    const std::string text = "print a\nprint b\nprint\nother\n";
    const auto preview = replace::preview(text, "print", "warn", true, 2);
    CHECK(preview.count == 3 && preview.lines == 3);
    CHECK(preview.rows.size() == 2);
    CHECK(preview.rows[0].line == 1 && preview.rows[0].before == "print" && preview.rows[0].after == "warn");
    CHECK(preview.rows[1].line == 2);
    const auto same_line = replace::preview("a a\nb a\n", "a", "x", true, 5);
    CHECK(same_line.count == 3 && same_line.lines == 2);
    CHECK(same_line.rows.size() == 3 && same_line.rows[1].line == 1);
    const auto loose = replace::preview("Print print\n", "print", "warn", false, 4);
    CHECK(loose.count == 2 && loose.rows[0].before == "Print");
    const auto empty = replace::preview(text, "", "x", true, 4);
    CHECK(empty.count == 0 && empty.lines == 0 && empty.rows.empty());
    const auto none = replace::preview(text, "zzz", "x", true, 4);
    CHECK(none.count == 0 && none.lines == 0 && none.rows.empty());
}

TEST(queue_history_add_roundtrip_and_format) {
    std::vector<qh::Entry> list;
    qh::Entry a;
    a.name = "hello.lua";
    a.path = "workspace/hello.lua";
    a.ok = true;
    a.ms = 42.0;
    a.at = "12:04:10";
    CHECK(qh::add(list, a));
    qh::Entry b;
    b.name = "";
    b.path = "workspace/x.lua";
    CHECK(!qh::add(list, b));
    b.name = "tasks.lua";
    b.path = "";
    CHECK(!qh::add(list, b));
    b.name = "tasks.lua";
    b.path = "workspace/tasks.lua";
    b.ok = false;
    b.ms = 1200.0;
    b.at = "12:04:11";
    CHECK(qh::add(list, b));
    CHECK(list.size() == 2 && list[0].name == "tasks.lua");
    CHECK(qh::describe(list[1]) == "hello.lua · ok · 42 ms · 12:04:10");
    CHECK(qh::describe(list[0]) == "tasks.lua · failed · 1.20 s · 12:04:11");
    CHECK(qh::duration_text(0.0) == "0.0 ms");
    CHECK(qh::duration_text(310.0) == "310 ms");
    const std::string json = qh::to_json(list);
    std::vector<qh::Entry> loaded;
    std::string error;
    CHECK(qh::from_json(json, loaded, error));
    CHECK(loaded.size() == 2 && loaded[0].name == "tasks.lua" && !loaded[0].ok);
    CHECK(loaded[1].path == "workspace/hello.lua" && loaded[1].ok);
    CHECK(!qh::from_json("not json", loaded, error));
    CHECK(!qh::from_json("{\"entries\": [{\"name\":\"a\"}]}", loaded, error));
    for (size_t i = 0; i < 35; ++i) {
        qh::Entry item;
        item.name = "s" + std::to_string(i) + ".lua";
        item.path = "workspace/s" + std::to_string(i) + ".lua";
        item.ok = true;
        qh::add(list, item);
    }
    CHECK(list.size() == qh::kMaxEntries && list.front().name == "s34.lua");
    qh::clear(list);
    CHECK(list.empty());
}

TEST(luau_format_blocks_strings_and_comments) {
    const std::string text =
        "local function add(a, b)\n"
        "if a > b then\n"
        "  return a   \n"
        "else\n"
        "return b\n"
        "end\n"
        "end\n";
    const auto result = luau_format::format(text, 0, 0);
    CHECK(result.ok && result.changed);
    CHECK(result.changed_lines == 5 && result.formatted_lines == 7);
    CHECK(result.text ==
          "local function add(a, b)\n"
          "    if a > b then\n"
          "        return a\n"
          "    else\n"
          "        return b\n"
          "    end\n"
          "end\n");

    const std::string loops =
        "for i = 1, 3 do\n"
        "print(i)\n"
        "end\n"
        "local function f()\n"
        "do\n"
        "x = 1\n"
        "end\n"
        "end\n"
        "repeat\n"
        "x = x + 1\n"
        "until x > 3\n";
    const auto loop_result = luau_format::format(loops, 0, 0);
    CHECK(loop_result.ok && loop_result.changed);
    CHECK(loop_result.text ==
          "for i = 1, 3 do\n"
          "    print(i)\n"
          "end\n"
          "local function f()\n"
          "    do\n"
          "        x = 1\n"
          "    end\n"
          "end\n"
          "repeat\n"
          "    x = x + 1\n"
          "until x > 3\n");
}

TEST(luau_format_expressions_literals_and_crlf) {
    const std::string expression =
        "local x = if flag then 1 else 2\n"
        "print(x)\n";
    const auto expression_result = luau_format::format(expression, 0, 0);
    CHECK(expression_result.ok && !expression_result.changed);
    CHECK(expression_result.text == expression);

    const std::string literals =
        "local s = \"function if end\"\n"
        "--[[ function\n"
        "still a comment\n"
        "]]\n"
        "local t = [[\n"
        "if not a block then\n"
        "]]\n"
        "local function f()\n"
        "print(s, t)\n"
        "end\n";
    const auto literal_result = luau_format::format(literals, 0, 0);
    CHECK(literal_result.ok && literal_result.changed);
    CHECK(literal_result.text.find("still a comment") != std::string::npos);
    CHECK(literal_result.text.find("if not a block then") != std::string::npos);
    CHECK(literal_result.text.find("    print(s, t)") != std::string::npos);
    CHECK(literal_result.text.find("    still a comment") == std::string::npos);

    const std::string crlf = "local function f()\r\nprint(1)\r\nend\r\n";
    const auto crlf_result = luau_format::format(crlf, 0, 0);
    CHECK(crlf_result.ok && crlf_result.changed);
    CHECK(crlf_result.text == "local function f()\r\n    print(1)\r\nend\r\n");
    CHECK(crlf_result.text.find("\r\n") != std::string::npos);
}

TEST(luau_format_selection_preview_options_and_empty) {
    const std::string text =
        "local function f()\n"
        "print(1)\n"
        "end\n"
        "print(\"outside\")\n";
    const size_t start = text.find("print(1)");
    const size_t end = start + std::string("print(1)").size();
    const auto selected = luau_format::format(text, start, end);
    CHECK(selected.ok && selected.changed);
    CHECK(selected.formatted_lines == 1 && selected.changed_lines == 1);
    CHECK(selected.text ==
          "local function f()\n"
          "    print(1)\n"
          "end\n"
          "print(\"outside\")\n");
    CHECK(selected.sel_start == std::string("local function f()\n").size());
    CHECK(selected.sel_end == selected.sel_start + std::string("    print(1)").size());

    const std::string demo = "function f()\nreturn 1\nend\n";
    const auto two = luau_format::format(demo, 0, 0, {2, true});
    CHECK(two.ok && two.changed && two.text == "function f()\n  return 1\nend\n");
    const auto view = luau_format::preview(demo, 0, 0);
    CHECK(view.ok && view.changed && view.lines_changed == 1);
    CHECK(view.rows.size() == 1 && view.rows[0].line == 2);
    CHECK(view.rows[0].before == "return 1" && view.rows[0].after == "    return 1");
    const auto settled = luau_format::preview(two.text, 0, 0, {2, true});
    CHECK(settled.ok && !settled.changed && settled.rows.empty());

    const auto empty = luau_format::format("", 0, 0);
    CHECK(empty.ok && !empty.changed && empty.text.empty());
    const auto clamped = luau_format::format(demo, 999, 999);
    CHECK(clamped.ok && clamped.changed && clamped.formatted_lines == 3);
}

TEST(update_feed_falls_back_to_the_releases_page) {
    const std::string page =
        "<html><head><link rel=\"canonical\" href=\"https://github.com/ezurinho/caesium/releases/tag/v0.33.0\">"
        "<title>Release Caesium 0.33.0 · ezurinho/caesium · GitHub</title>"
        "<meta name=\"description\" content=\"Roblox script workspace - Release Caesium 0.33.0 &amp; notes · ezurinho/caesium\">"
        "</head><body></body></html>";
    const auto release = update_feed::parse_latest_page(page, "0.32.0");
    CHECK(release.ok && release.newer);
    CHECK(release.version == "0.33.0");
    CHECK(release.release_url == "https://github.com/ezurinho/caesium/releases/tag/v0.33.0");
    CHECK(release.exe_url == "https://github.com/ezurinho/caesium/releases/download/v0.33.0/caesium.exe");
    CHECK(release.core_url == "https://github.com/ezurinho/caesium/releases/download/v0.33.0/caesium-core.dll");
    CHECK(release.sandbox_url == "https://github.com/ezurinho/caesium/releases/download/v0.33.0/caesium-sandbox.exe");
    CHECK(release.signatures_url == "https://github.com/ezurinho/caesium/releases/download/v0.33.0/caesium-signatures.json");
    CHECK(release.sums_url == "https://github.com/ezurinho/caesium/releases/download/v0.33.0/SHA256SUMS.txt");
    CHECK(release.notes.find("0.33.0 & notes") != std::string::npos);
    const auto current = update_feed::parse_latest_page(page, "0.33.0");
    CHECK(current.ok && !current.newer);
    const auto none = update_feed::parse_latest_page("<html>not a release page</html>", "0.32.0");
    CHECK(!none.ok && !none.error.empty());
}

TEST(update_feed_parses_every_update_asset) {
    const std::string fixture = R"({
        "tag_name": "v0.102.0",
        "html_url": "https://github.com/ezurinho/caesium/releases/tag/v0.102.0",
        "body": "notes",
        "assets": [
            {"name": "caesium.exe", "browser_download_url": "https://example.test/caesium.exe", "digest": "sha256:aaaa"},
            {"name": "caesium-core.dll", "browser_download_url": "https://example.test/caesium-core.dll", "digest": "sha256:bbbb"},
            {"name": "caesium-sandbox.exe", "browser_download_url": "https://example.test/caesium-sandbox.exe"},
            {"name": "caesium-signatures.json", "browser_download_url": "https://example.test/caesium-signatures.json"},
            {"name": "SHA256SUMS.txt", "browser_download_url": "https://example.test/SHA256SUMS.txt"}
        ]
    })";
    const auto release = update_feed::parse_release(fixture, "0.101.0");
    CHECK(release.ok && release.newer);
    CHECK(release.exe_url == "https://example.test/caesium.exe");
    CHECK(release.core_url == "https://example.test/caesium-core.dll");
    CHECK(release.sandbox_url == "https://example.test/caesium-sandbox.exe");
    CHECK(release.signatures_url == "https://example.test/caesium-signatures.json");
    CHECK(release.sums_url == "https://example.test/SHA256SUMS.txt");
    CHECK(release.exe_digest == "sha256:aaaa");
    CHECK(release.core_digest == "sha256:bbbb");
    CHECK(release.sandbox_digest.empty());
    CHECK(release.signatures_digest.empty());
}

TEST(update_feed_plan_update_fails_closed) {
    const std::string exe_sha(64, 'a');
    const std::string core_sha(64, 'b');
    const std::string sandbox_sha(64, 'c');
    const std::string signatures_sha(64, 'd');
    const std::string sums = exe_sha + "  caesium.exe\n" + core_sha + "  caesium-core.dll\n" +
                             sandbox_sha + "  caesium-sandbox.exe\n" +
                             signatures_sha + "  caesium-signatures.json\n" +
                             std::string(64, 'e') + "  caesium-0.102.0-setup.exe\n";
    update_feed::Release release;
    release.ok = true;
    release.version = "0.102.0";
    release.exe_url = "https://example.test/caesium.exe";
    release.core_url = "https://example.test/caesium-core.dll";
    release.sandbox_url = "https://example.test/caesium-sandbox.exe";
    release.signatures_url = "https://example.test/caesium-signatures.json";
    release.exe_digest = "sha256:" + exe_sha;
    release.core_digest = "SHA256:" + core_sha;

    const auto full = update_feed::plan_update(release, sums);
    CHECK(full.ok);
    CHECK(full.files.size() == 4);
    CHECK(full.files[0].name == "caesium.exe" && full.files[0].sha256 == exe_sha);
    CHECK(full.files[0].url == "https://example.test/caesium.exe");
    CHECK(full.files[1].name == "caesium-core.dll" && full.files[1].sha256 == core_sha);
    CHECK(full.files[2].name == "caesium-sandbox.exe" && full.files[2].sha256 == sandbox_sha);
    CHECK(full.files[3].name == "caesium-signatures.json" && full.files[3].sha256 == signatures_sha);

    // Older releases ship only the exe and the core DLL: the optional files
    // are skipped when neither the assets nor the checksum lines exist.
    update_feed::Release minimal = release;
    minimal.sandbox_url.clear();
    minimal.signatures_url.clear();
    const std::string minimal_sums = exe_sha + "  caesium.exe\n" + core_sha + "  caesium-core.dll\n";
    const auto two = update_feed::plan_update(minimal, minimal_sums);
    CHECK(two.ok && two.files.size() == 2);

    // Fail closed: missing required asset, missing checksum line, an optional
    // asset without a checksum, a checksum line without an asset, and a
    // GitHub digest that disagrees with SHA256SUMS.txt.
    update_feed::Release no_core = release;
    no_core.core_url.clear();
    CHECK(!update_feed::plan_update(no_core, sums).ok);
    const auto no_core_line = update_feed::plan_update(release, exe_sha + "  caesium.exe\n");
    CHECK(!no_core_line.ok && no_core_line.error.find("caesium-core.dll") != std::string::npos);
    CHECK(!update_feed::plan_update(release, minimal_sums).ok);
    update_feed::Release no_sandbox = release;
    no_sandbox.sandbox_url.clear();
    CHECK(!update_feed::plan_update(no_sandbox, sums).ok);
    update_feed::Release bad_digest = release;
    bad_digest.exe_digest = "sha256:" + std::string(64, 'f');
    const auto mismatch = update_feed::plan_update(bad_digest, sums);
    CHECK(!mismatch.ok && mismatch.error.find("digest") != std::string::npos);
    update_feed::Release not_ok;
    CHECK(!update_feed::plan_update(not_ok, sums).ok);
}

TEST(update_apply_installer_script_checks_and_rolls_back) {
    using namespace cae::update_apply;
    InstallSpec spec;
    spec.pid = "4321";
    spec.staged_dir = "C:\\Temp\\caesium-update-0.102.0";
    spec.install_dir = "C:\\Users\\Test User\\AppData\\Local\\Caesium";
    spec.backup_dir = "C:\\Users\\Test User\\AppData\\Local\\Caesium\\update-backup";
    spec.ok_path = "C:\\Users\\Test User\\AppData\\Roaming\\Caesium\\update-ok.txt";
    spec.files = {
        {"caesium.exe", "", std::string(64, 'a')},
        {"caesium-core.dll", "", std::string(64, 'b')},
        {"caesium-sandbox.exe", "", std::string(64, 'c')},
        {"caesium-signatures.json", "", std::string(64, 'd')},
    };
    const std::string script = installer_script(spec);
    CHECK(!script.empty());
    CHECK(script.find("set \"PID=4321\"") != std::string::npos);
    CHECK(script.find("tasklist.exe\" /FI \"PID eq %PID%\" /NH 2>nul | \"%SYS%\\find.exe\" /I \" %PID% \" >nul") !=
          std::string::npos);
    CHECK(script.find("call :backup caesium.exe") != std::string::npos);
    CHECK(script.find("copy /Y \"%DEST%\\%~1\" \"%BAK%\\%~1\"") != std::string::npos);
    CHECK(script.find("copy /Y \"%STAGE%\\caesium-core.dll\" \"%DEST%\\caesium-core.dll\"") !=
          std::string::npos);
    CHECK(script.find("call :check caesium.exe " + std::string(64, 'a')) != std::string::npos);
    CHECK(script.find("call :check caesium-signatures.json " + std::string(64, 'd')) !=
          std::string::npos);
    CHECK(script.find("certutil.exe\" -hashfile \"%DEST%\\%~1\" SHA256 2>nul | \"%SYS%\\find.exe\" /I \"%~2\" >nul") !=
          std::string::npos);
    CHECK(script.find(":rollback") != std::string::npos);
    CHECK(script.find("call :restore caesium-core.dll") != std::string::npos);
    CHECK(script.find("if exist \"%OKFILE%\" goto success") != std::string::npos);
    CHECK(script.find("if %WAIT% GEQ 20 goto rollback") != std::string::npos);
    CHECK(script.find("start \"\" \"%DEST%\\caesium.exe\"") != std::string::npos);
    CHECK(script.find("del \"%~f0\"") != std::string::npos);
    CHECK(script.find("set \"DEST=C:\\Users\\Test User\\AppData\\Local\\Caesium\"") !=
          std::string::npos);

    // Invalid specs fail closed: no script at all.
    InstallSpec bad = spec;
    bad.files[0].sha256 = "abc";
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.files.clear();
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.files[0].name = "..\\caesium.exe";
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.files = {{"caesium-core.dll", "", std::string(64, 'b')}};
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.pid = "12a";
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.install_dir = "C:\\bad\"path";
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.files.push_back({"caesium.exe", "", std::string(64, 'e')});
    CHECK(installer_script(bad).empty());
    bad = spec;
    bad.start_wait_seconds = 0;
    CHECK(installer_script(bad).empty());

    // A percent sign in a path is doubled so cmd does not expand it.
    InstallSpec percent = spec;
    percent.install_dir = "C:\\100%\\Caesium";
    const std::string escaped = installer_script(percent);
    CHECK(escaped.find("set \"DEST=C:\\100%%\\Caesium\"") != std::string::npos);
}

TEST(script_hub_filter_and_saved_list_exchange) {
    using namespace cae::hub;
    std::vector<Entry> entries;
    Entry a;
    a.source = "roscripts";
    a.id = "lst_1";
    a.title = "Blade Ball Auto Parry";
    a.game = "Blade Ball";
    a.keyless = true;
    a.verified = true;
    a.views = 264;
    a.code = "loadstring(game:HttpGet(\"https://example.test/a.lua\"))()";
    Entry b;
    b.source = "scriptblox";
    b.id = "slug-2";
    b.title = "Blox Fruits Auto Farm";
    b.game = "Blox Fruits";
    b.keyless = false;
    b.key = "yes";
    b.views = 5814;
    entries.push_back(a);
    entries.push_back(b);

    CHECK(filter_entries(entries, "", "", false).size() == 2);
    CHECK(filter_entries(entries, "BLADE", "", false).size() == 1);
    CHECK(filter_entries(entries, "blade", "scriptblox", false).empty());
    CHECK(filter_entries(entries, "blox", "", false).size() == 1);
    CHECK(filter_entries(entries, "", "roscripts", false).size() == 1);
    CHECK(filter_entries(entries, "", "", true).size() == 1);
    CHECK(filter_entries(entries, "fruits", "", true).empty());
    CHECK(filter_entries(entries, "blade ball", "", false).size() == 1);
    CHECK(filter_entries(entries, "universal", "", false).empty());

    // Export then import gives the same entries; a new list merges without loss.
    const std::string saved = to_json(entries);
    std::string error;
    const auto back = import_json(saved, error);
    CHECK(error.empty());
    CHECK(back.size() == 2);
    if (back.size() == 2) {
        CHECK(back[0].source == "roscripts" && back[0].id == "lst_1");
        CHECK(back[0].title == "Blade Ball Auto Parry" && back[0].game == "Blade Ball");
        CHECK(back[0].keyless && back[0].verified && back[0].views == 264);
        CHECK(back[0].code == a.code);
        CHECK(!back[1].keyless && back[1].key == "yes" && back[1].views == 5814);
    }
    // Missing title rows are skipped; a broken body reports an error.
    const auto partial = import_json(R"([{"title":"Only title"},{"game":"no title"}])", error);
    CHECK(error.empty() && partial.size() == 1 && partial[0].source == "saved");
    CHECK(import_json("{not json", error).empty());
    CHECK(!error.empty());
    CHECK(import_json(R"({"not":"array"})", error).empty());
    CHECK(!error.empty());
}

TEST(sunc_coverage_counts_documented_names) {
    const auto& names = cae::sunc::names();
    CHECK(names.size() == 81);
    std::vector<std::string> available = {"getgenv", "request", "game:HttpGet", "not_sunc"};
    const auto coverage = cae::sunc::coverage(available);
    CHECK(coverage.total == 81);
    CHECK(coverage.present == 3);
    CHECK(coverage.missing.size() == 78);
    CHECK(cae::sunc::line(coverage).find("3 of 81") != std::string::npos);
    CHECK(cae::sunc::line(coverage).find("not run") != std::string::npos);
    // Every documented name is counted once.
    std::vector<std::string> all = names;
    const auto full = cae::sunc::coverage(all);
    CHECK(full.present == 81 && full.missing.empty());
}

TEST(script_copy_path_trims_and_falls_back_to_the_relative_name) {
    // 0.85.0: "copy path" in the script rail context menu. The clipboard gets
    // the full path with no stray whitespace; a missing full path falls back
    // to the relative name; nothing to copy produces no toast line.
    using namespace cae::ui::fx;
    const std::string win = "C:\\scripts\\auto farm.lua";
    CHECK(script_copy_path("auto farm.lua", win) == win);
    CHECK(script_copy_path("auto farm.lua", "  " + win + " \r\n") == win);
    CHECK(script_copy_path(" auto farm.lua ", "") == "auto farm.lua");
    CHECK(script_copy_path("auto farm.lua", "   ") == "auto farm.lua");
    CHECK(script_copy_path("", "").empty());
    CHECK(script_copy_toast("auto farm.lua", win) == "path copied \xc2\xb7 auto farm.lua");
    CHECK(script_copy_toast("", win) == "path copied");
    CHECK(script_copy_toast("", "").empty());
    CHECK(script_copy_toast("  ", "  ").empty());
}

TEST(script_filter_matches_word_starts_and_counts_visible_scripts) {
    // 0.86.0: the workspace rail search ranks like the hub and the palette
    // (prefix, word start, substring), and the WORKSPACE label shows
    // shown/total while a filter hides scripts.
    using namespace cae::ui::fx;
    struct Row { std::string relative; };
    CHECK(script_filter_match("auto farm.lua", ""));
    CHECK(script_filter_match("auto farm.lua", "auto"));
    CHECK(script_filter_match("auto farm.lua", "farm"));
    CHECK(script_filter_match("auto farm.lua", "arm"));
    CHECK(script_filter_match("hubs/esp.lua", "esp"));
    CHECK(script_filter_match("hubs/esp.lua", "hubs"));
    CHECK(!script_filter_match("auto farm.lua", "zzz"));
    CHECK(!script_filter_match("auto farm.lua", "af"));
    CHECK(script_filter_match("Auto Farm.lua", palette_lower("FARM")));
    const std::vector<Row> rows = {{"auto farm.lua"}, {"hubs/esp.lua"}, {"walkspeed.lua"}};
    CHECK(script_filter_count(rows, "") == 3);
    CHECK(script_filter_count(rows, "lua") == 3);
    CHECK(script_filter_count(rows, "farm") == 1);
    CHECK(script_filter_count(rows, "zzz") == 0);
    CHECK(script_filter_label(3, 3, "") == "3");
    CHECK(script_filter_label(1, 3, "farm") == "1/3");
    CHECK(script_filter_label(0, 3, "zzz") == "0/3");
    CHECK(script_filter_label(-2, 3, "zzz") == "0/3");
    CHECK(script_filter_label(5, 3, "farm") == "5/5");
    CHECK(script_filter_empty(2, "farm").empty());
    CHECK(script_filter_empty(0, "zzz") == "no scripts match · zzz");
    CHECK(script_filter_empty(0, "") == "no scripts match");
}

TEST(script_first_match_picks_the_top_row_and_handles_empty_lists) {
    // 0.87.0: Enter in the rail search opens the first visible workspace
    // script; nothing matches or an empty workspace is -1.
    using namespace cae::ui::fx;
    struct Row { std::string relative; };
    const std::vector<Row> rows = {{"auto farm.lua"}, {"hubs/esp.lua"}, {"walkspeed.lua"}};
    CHECK(script_first_match(rows, "") == 0);
    CHECK(script_first_match(rows, "esp") == 1);
    CHECK(script_first_match(rows, "lua") == 0);
    CHECK(script_first_match(rows, "zzz") == -1);
    CHECK(script_first_match(rows, palette_lower("FARM")) == 0);
    const std::vector<Row> none;
    CHECK(script_first_match(none, "farm") == -1);
    const std::vector<Row> first_hidden = {{"walkspeed.lua"}, {"hubs/esp.lua"}};
    CHECK(script_first_match(first_hidden, "lua") == 0);
    CHECK(script_first_match(first_hidden, "esp") == 1);
}

TEST(roblox_api_data_covers_services_classes_enums_and_members) {
    // 0.103.0: the API table comes from the official Roblox API dump.
    using namespace cae::roblox_api;
    CHECK(is_service("Players"));
    CHECK(is_service("TweenService"));
    CHECK(!is_service("Part"));
    CHECK(is_creatable("Part"));
    CHECK(is_creatable("Folder"));
    CHECK(!is_creatable("Workspace"));
    CHECK(is_class("DataModel"));
    CHECK(is_class("BasePart"));
    CHECK(!is_class("NotAClass"));
    CHECK(is_enum("KeyCode"));
    CHECK(!is_enum("NotAnEnum"));
    const auto& key_items = enum_items("KeyCode");
    CHECK(std::find(key_items.begin(), key_items.end(), "E") != key_items.end());
    CHECK(enum_items("NotAnEnum").empty());
    const auto& data_model = members_of("DataModel");
    bool has_get_service = false;
    for (const auto& member : data_model) {
        if (member.name == "GetService" && member.kind == 'F') has_get_service = true;
    }
    CHECK(has_get_service);
    const auto& players = members_of("Players");
    bool has_get_players = false;
    for (const auto& member : players) {
        if (member.name == "GetPlayers" && member.kind == 'F') has_get_players = true;
    }
    CHECK(has_get_players);
    const auto& part = members_of("Part");
    bool has_anchored = false;
    bool has_destroy = false;
    bool has_touched = false;
    for (const auto& member : part) {
        if (member.name == "Anchored" && member.kind == 'P') has_anchored = true;
        if (member.name == "Destroy" && member.kind == 'F') has_destroy = true;
        if (member.name == "Touched" && member.kind == 'E') has_touched = true;
    }
    CHECK(has_anchored);
    CHECK(has_destroy);
    CHECK(has_touched);
    CHECK(members_of("NotAClass").empty());
    CHECK(!services().empty());
    CHECK(!creatable_classes().empty());
    CHECK(!enums().empty());
    CHECK(std::is_sorted(services().begin(), services().end()));
    CHECK(std::is_sorted(creatable_classes().begin(), creatable_classes().end()));
    CHECK(std::is_sorted(enums().begin(), enums().end()));
}

TEST(completion_uses_roblox_api_and_type_hints) {
    // 0.103.0: completion reads the API dump and local variable types.
    using namespace cae::complete;
    const auto game_get = suggest("game:Get");
    CHECK(!game_get.empty() && game_get.front()->label == "GetService");
    const auto game_dot = suggest("game.Pla");
    CHECK(!game_dot.empty() && game_dot.front()->label == "PlaceId");
    const auto game_service = suggest("game.Twe");
    CHECK(!game_service.empty() && game_service.front()->label == "TweenService");
    const auto workspace_methods = suggest("workspace:FindFirstChild");
    CHECK(!workspace_methods.empty() && workspace_methods.front()->label == "FindFirstChild");
    const auto enum_names = suggest("Enum.Key");
    CHECK(!enum_names.empty() && enum_names.front()->label == "KeyCode");
    const auto enum_items = suggest("Enum.KeyCode.E");
    CHECK(!enum_items.empty() && enum_items.front()->label == "Escape");
    bool has_e = false;
    for (const auto* item : enum_items) has_e = has_e || item->label == "E";
    CHECK(has_e);
    const auto services = suggest("local p = game:GetService(\"Players");
    CHECK(!services.empty() && services.front()->label == "Players");
    const auto classes = suggest("local p = Instance.new(\"Part");
    CHECK(!classes.empty() && classes.front()->label == "Part");
    const auto string_members = suggest("string.", 100);
    bool has_upper = false;
    for (const auto* item : string_members) has_upper = has_upper || item->label == "upper";
    CHECK(has_upper);
    const auto vector_members = suggest("Vector3.");
    CHECK(!vector_members.empty() && vector_members.front()->label == "new");

    const std::string part_doc =
        "local Players = game:GetService(\"Players\")\n"
        "local part = Instance.new(\"Part\")\n"
        "part:";
    const auto part_members = suggest_in_text(part_doc, part_doc.size(), 100);
    bool has_destroy = false;
    for (const auto* item : part_members) has_destroy = has_destroy || item->label == "Destroy";
    CHECK(has_destroy);
    const std::string players_doc =
        "local Players = game:GetService(\"Players\")\n"
        "Players:GetPlayers";
    const auto players_members = suggest_in_text(players_doc, players_doc.size());
    CHECK(!players_members.empty() && players_members.front()->label == "GetPlayers");
    const std::string hum_doc = "local hum: Humanoid = nil\nhum.";
    const auto hum_members = suggest_in_text(hum_doc, hum_doc.size(), 100);
    bool has_health = false;
    for (const auto* item : hum_members) has_health = has_health || item->label == "Health";
    CHECK(has_health);
    const auto hints = type_hints(part_doc);
    CHECK(hints.find("part") != hints.end() && hints.at("part") == "Part");
    CHECK(hints.find("Players") != hints.end() && hints.at("Players") == "Players");

    const auto method = suggest("workspace:FindFirstChild");
    CHECK(!method.empty());
    if (!method.empty()) {
        const std::string text = "workspace:FindFirstChild";
        const auto applied = apply(text, text.size(), std::string("FindFirstChild").size(),
                                   *method.front());
        CHECK(applied.ok);
        CHECK(applied.text == "workspace:FindFirstChild()");
        CHECK(applied.cursor == applied.text.size() - 1);
    }
    const std::string call = "local p = game:GetService(\"Players";
    const auto closed = close_call_string(call, call.size(), '"');
    CHECK(closed.ok);
    CHECK(closed.text == "local p = game:GetService(\"Players\")");
    CHECK(closed.cursor == closed.text.size());
}

TEST(breadcrumb_path_follows_nested_blocks) {
    using namespace cae::breadcrumb;
    const std::string src =
        "local function farm()\n"          // 1
        "  if ready then\n"                // 2
        "    for i = 1, 10 do\n"           // 3
        "      print(i)\n"                 // 4
        "    end\n"                        // 5
        "  end\n"                          // 6
        "end\n";                           // 7
    const auto inner = path(src, src.find("print(i)"));
    CHECK(inner.size() == 3);
    CHECK(inner[0].line == 1 && inner[0].text == "local function farm()");
    CHECK(inner[1].line == 2 && inner[1].text == "if ready then");
    CHECK(inner[2].line == 3 && inner[2].text == "for i = 1, 10 do");
    // On the opener line the block is already part of the path.
    const auto opener = path(src, src.find("if ready"));
    CHECK(opener.size() == 2 && opener[1].line == 2);
    // On the closing `end` line the block has closed.
    const auto closer = path(src, src.find("  end\n  end"));
    CHECK(closer.size() == 2 && closer[1].line == 2);
    // Outside every block the path is empty.
    CHECK(path("local a = 1\nprint(a)\n", 5).empty());
    CHECK(path("", 0).empty());
    CHECK(join(inner) == "local function farm() > if ready then > for i = 1, 10 do");
}

TEST(breadcrumb_skips_strings_comments_and_expressions) {
    using namespace cae::breadcrumb;
    const std::string src =
        "-- if fake then\n"                // 1 comment
        "local s = \"function fake()\"\n"  // 2 string
        "local long = [[\n"                // 3 long string opens
        "  while fake do\n"                // 4 inside long string
        "]]\n"                             // 5 long string closes
        "local pick = if a then b else c\n"// 6 if expression, not a block
        "repeat\n"                         // 7
        "  do\n"                           // 8 standalone do
        "    print(pick)\n"                // 9
        "  until done\n"                   // 10 closes do? until closes repeat
        "until ready\n";                   // 11
    const auto at_print = path(src, src.find("print(pick)"));
    CHECK(at_print.size() == 2);
    CHECK(at_print[0].line == 7 && at_print[0].text == "repeat");
    CHECK(at_print[1].line == 8 && at_print[1].text == "do");
    const auto at_expr = path(src, src.find("local pick"));
    CHECK(at_expr.empty());
    // One-line blocks open and close on the same line.
    const std::string one_line = "if a then print(1) end\nprint(2)\n";
    CHECK(path(one_line, one_line.find("print(2)")).empty());
    // else and elseif keep the same if block.
    const std::string branches = "if a then\n  x()\nelseif b then\n  y()\nelse\n  z()\nend\n";
    const auto in_else = path(branches, branches.find("z()"));
    CHECK(in_else.size() == 1 && in_else[0].line == 1);
    // A multi-line for still owns its `do` on the next line.
    const std::string split = "for i = 1, 3\n do\n  print(i)\n end\n";
    const auto in_split = path(split, split.find("print(i)"));
    CHECK(in_split.size() == 1 && in_split[0].line == 1);
}

TEST(breadcrumb_join_caps_long_chains) {
    using namespace cae::breadcrumb;
    std::vector<Crumb> crumbs;
    crumbs.push_back({1, "function very_long_function_name()"});
    crumbs.push_back({2, "if first_condition then"});
    crumbs.push_back({3, "for index = 1, 10 do"});
    const std::string joined = join(crumbs, 40);
    CHECK(joined.size() <= 40);
    CHECK(joined.rfind("...", 0) == 0);
    CHECK(joined.find("for index = 1, 10 do") != std::string::npos);
    CHECK(join({}).empty());
}

TEST(colors_scan_finds_color3_literals) {
    using namespace cae::colors;
    const std::string src =
        "local red = Color3.fromRGB(255, 64, 64)\n"
        "local teal = Color3.fromHex(\"#3BE8C8\")\n"
        "local short = Color3.fromHex('fa0')\n"
        "local sky = Color3.fromHSV(0.55, 0.6, 1)\n"
        "local dark = Color3.new(0.1, 0.1, 0.14)\n"
        "local clamped = Color3.fromRGB(300, -5, 127.6)\n";
    const auto hits = scan(src);
    CHECK(hits.size() == 6);
    if (hits.size() == 6) {
        CHECK(hits[0].line == 1 && hits[0].column == 12 && hits[0].hex == "#FF4040");
        CHECK(hits[0].r == 255 && hits[0].g == 64 && hits[0].b == 64);
        CHECK(hits[0].text == "Color3.fromRGB(255, 64, 64)");
        CHECK(hits[0].length == static_cast<int>(hits[0].text.size()));
        CHECK(hits[1].line == 2 && hits[1].hex == "#3BE8C8");
        CHECK(hits[2].line == 3 && hits[2].hex == "#FFAA00");
        CHECK(hits[3].line == 4 && hits[3].hex == "#66D1FF");
        CHECK(hits[4].line == 5 && hits[4].hex == "#1A1A24");
        CHECK(hits[5].line == 6 && hits[5].hex == "#FF0080");
    }
    // Pure hues and the hue wrap.
    const auto hsv = scan("Color3.fromHSV(0, 1, 1) Color3.fromHSV(1/3, 1, 1) Color3.fromHSV(2/3, 1, 1)");
    CHECK(hsv.size() == 1);  // the 1/3 expressions are not literals
    CHECK(hsv[0].hex == "#FF0000");
    const auto green = scan("Color3.fromHSV(0.333333, 1, 1)");
    CHECK(green.size() == 1 && green[0].hex == "#00FF00");
    const auto blue = scan("Color3.fromHSV(0.666667, 1, 1)");
    CHECK(blue.size() == 1 && blue[0].hex == "#0000FF");
    const auto wrap = scan("Color3.fromHSV(1, 1, 1)");
    CHECK(wrap.size() == 1 && wrap[0].hex == "#FF0000");
    const auto white = scan("Color3.new(1, 1, 1)");
    CHECK(white.size() == 1 && white[0].hex == "#FFFFFF");
    CHECK(hex_of(0, 0, 0) == "#000000");
}

TEST(colors_scan_skips_comments_strings_and_code_args) {
    using namespace cae::colors;
    const std::string src =
        "-- Color3.fromRGB(1, 2, 3)\n"
        "--[[ Color3.new(1, 0, 0) ]]\n"
        "local s = \"Color3.fromRGB(4, 5, 6)\"\n"
        "local t = [[\nColor3.fromRGB(7, 8, 9)\n]]\n"
        "local r, g, b = 1, 2, 3\n"
        "local dynamic = Color3.fromRGB(r, g, b)\n"
        "local bad = Color3.fromHex(\"zzzzzz\")\n"
        "local ok = Color3.fromRGB(10, 20, 30)\n";
    const auto hits = scan(src);
    CHECK(hits.size() == 1);
    if (!hits.empty()) {
        CHECK(hits[0].line == 10 && hits[0].hex == "#0A141E");
    }
    CHECK(scan("", 10).empty());
    CHECK(scan("Color3.fromRGB(1, 2, 3) Color3.fromRGB(4, 5, 6)", 1).size() == 1);
}

TEST(replace_preview_stays_linear_on_big_files) {
    std::string text;
    text.reserve(20000 * 12);
    for (int i = 0; i < 20000; ++i) text += "print a\n";
    const auto preview = replace::preview(text, "print", "warn", true, 3);
    CHECK(preview.count == 20000);
    CHECK(preview.lines == 20000);
    CHECK(preview.rows.size() == 3);
    CHECK(preview.rows[0].line == 1 && preview.rows[2].line == 3);
    // Line numbers still follow the matches across uneven lines.
    const std::string uneven = "a\n\nb a\nc\na a\n";
    const auto mixed = replace::preview(uneven, "a", "x", true, 10);
    CHECK(mixed.count == 4 && mixed.lines == 3);
    CHECK(mixed.rows.size() == 4);
    CHECK(mixed.rows[0].line == 1 && mixed.rows[1].line == 3 && mixed.rows[2].line == 5 &&
          mixed.rows[3].line == 5);
}


TEST(sticky_headers_chain_and_closed_blocks) {
    using namespace cae::sticky;
    const std::string src =
        "local function farm()\n"
        "  if a then\n"
        "    print(1)\n"
        "  end\n"
        "  for i = 1, 3 do\n"
        "    if b then\n"
        "      print(2)\n"
        "    end\n"
        "  end\n"
        "end\n";
    const auto chain = headers_above(src, src.find("print(2)"));
    CHECK(chain.size() == 3);
    if (chain.size() == 3) {
        CHECK(chain[0].line == 1 && chain[0].text == "local function farm()");
        CHECK(chain[1].line == 5 && chain[1].text == "for i = 1, 3 do");
        CHECK(chain[2].line == 6 && chain[2].text == "if b then");
    }
    const auto after = headers_above(src, src.find("for i = 1, 3 do"));
    CHECK(after.size() == 1 && after[0].line == 1);
    const std::string closed = "if a then\n  print(1)\nend\nprint(2)\n";
    CHECK(header_above(closed, closed.find("print(2)")).text.empty());
}

TEST(sticky_header_detects_repeat_and_do) {
    using namespace cae::sticky;
    const std::string src = "repeat\n  local x = 1\n  print(x)\nuntil done\n";
    const Header h = header_above(src, src.find("print(x)"));
    CHECK(h.line == 1 && h.text == "repeat");
    const std::string block = "do\n  local y = 2\n  print(y)\nend\n";
    const Header d = header_above(block, block.find("print(y)"));
    CHECK(d.line == 1 && d.text == "do");
    // A word that only starts with "do" is not a block opener.
    const std::string not_do = "double = 1\nprint(double)\n";
    CHECK(header_above(not_do, not_do.find("print")).text.empty());
}


TEST(minimap_layout_fits_short_and_long_files) {
    using namespace cae::minimap;
    const Layout empty = layout(0, 200.0f);
    CHECK(empty.rows == 0);
    const Layout short_file = layout(10, 200.0f);
    CHECK(short_file.step == 1 && short_file.rows == 10);
    CHECK(short_file.row_height > 2.999f && short_file.row_height < 3.001f);
    const Layout mid = layout(100, 200.0f);
    CHECK(mid.step == 1 && mid.rows == 100);
    CHECK(mid.row_height > 1.99f && mid.row_height < 2.01f);
    const Layout long_file = layout(1000, 200.0f);
    CHECK(long_file.row_height == 1.0f);
    CHECK(long_file.step == 5 && long_file.rows == 200);
    CHECK(line_at(0.0f, long_file, 1000) == 0);
    CHECK(line_at(199.0f, long_file, 1000) == 995);
    CHECK(line_at(9999.0f, long_file, 1000) == 995);
    CHECK(line_at(-5.0f, long_file, 1000) == 0);
    CHECK(line_at(10.0f, short_file, 10) == 3);
    CHECK(line_at(5.0f, layout(0, 200.0f), 0) == 0);
}

TEST(minimap_viewport_and_bars) {
    using namespace cae::minimap;
    const Viewport vp = viewport(200.0f, 400.0f, 20.0f, 100);
    CHECK(vp.first == 10 && vp.count == 20);
    const Viewport tail = viewport(1900.0f, 400.0f, 20.0f, 100);
    CHECK(tail.first == 95 && tail.count == 5);
    const Viewport none = viewport(0.0f, 400.0f, 20.0f, 0);
    CHECK(none.count == 0);
    const Bar blank = bar("    ", 60.0f, 1.0f);
    CHECK(blank.width == 0.0f);
    const Bar indented = bar("    print(1)", 60.0f, 1.0f);
    CHECK(indented.offset == 4.0f && indented.width == 8.0f);
    const Bar deep = bar("                    x = 1", 60.0f, 1.0f);
    CHECK(deep.offset <= 27.001f);
    CHECK(deep.offset + deep.width <= 60.001f);
    const Bar long_line = bar(std::string(200, 'x'), 60.0f, 1.0f);
    CHECK(long_line.width == 60.0f);
    CHECK(line_class("-- note") == 1);
    CHECK(line_class("local x = 1") == 3);
    CHECK(line_class("print(\"hi\")") == 2);
    CHECK(line_class("x = x + 1") == 0);
    CHECK(line_class("") == 0);
}

TEST(luau_tokens_reads_names_strings_numbers_and_brackets) {
    using namespace cae::luau_tokens;
    struct Tok {
        std::string text;
        Kind kind;
        int depth;
    };
    auto scan = [](const std::string& line) {
        std::vector<Tok> out;
        int depth = 0;
        const char* p = line.data();
        const char* end = p + line.size();
        while (p < end) {
            const Token t = next(p, end, depth);
            CHECK(t.end > p);
            out.push_back({std::string(t.begin, t.end), t.kind, t.depth});
            p = t.end;
        }
        return out;
    };
    const auto toks = scan("local x = foo(1, \"a b\") -- note");
    CHECK(toks.size() == 15);
    CHECK(toks[0].text == "local" && toks[0].kind == Kind::Identifier);
    CHECK(toks[6].text == "foo" && toks[6].kind == Kind::Identifier);
    CHECK(toks[7].text == "(" && toks[7].kind == Kind::Bracket && toks[7].depth == 0);
    CHECK(toks[8].text == "1" && toks[8].kind == Kind::Number);
    CHECK(toks[11].text == "\"a b\"" && toks[11].kind == Kind::String);
    CHECK(toks[12].text == ")" && toks[12].kind == Kind::Bracket && toks[12].depth == 0);
    CHECK(toks[14].text == "-- note" && toks[14].kind == Kind::Comment);

    const auto nested = scan("f(g(h(1)))");
    std::vector<int> depths;
    for (const Tok& t : nested) {
        if (t.kind == Kind::Bracket) depths.push_back(t.depth);
    }
    CHECK(depths.size() == 6);
    CHECK(depths[0] == 0 && depths[1] == 1 && depths[2] == 2);
    CHECK(depths[3] == 2 && depths[4] == 1 && depths[5] == 0);

    const auto long_str = scan("x = [[a (b) c]] y");
    CHECK(long_str.size() == 7);
    CHECK(long_str[4].text == "[[a (b) c]]" && long_str[4].kind == Kind::String);
    const auto quoted = scan("s = 'it\\'s' .. \"ok\"");
    CHECK(quoted[4].text == "'it\\'s'" && quoted[4].kind == Kind::String);
    CHECK(quoted[9].text == "\"ok\"" && quoted[9].kind == Kind::String);
    const auto nums = scan("0x1F 3.5e-2 .5");
    CHECK(nums[0].text == "0x1F" && nums[0].kind == Kind::Number);
    CHECK(nums[2].text == "3.5e-2" && nums[2].kind == Kind::Number);
    CHECK(nums[4].text == ".5" && nums[4].kind == Kind::Number);
    const auto comment_brackets = scan("-- (not a bracket)");
    CHECK(comment_brackets.size() == 1 && comment_brackets[0].kind == Kind::Comment);
}

TEST(workspace_search_replaces_across_files) {
    using namespace cae::wsearch;
    const std::vector<FileText> files = {
        {"a.lua", "local warn = 1\nwarn(\"x\")\n"},
        {"b.lua", "print(\"ok\")\n"},
        {"c.lua", "warn(\"two\")\n"},
    };
    std::vector<search::Source> sources;
    for (const auto& f : files) sources.push_back({f.name, f.text});
    const search::Result found = search::find_all(sources, "warn", false);
    CHECK(found.matches.size() == 3);
    CHECK(found.sources_matched == 2);
    CHECK(wsearch::summarize(found) == "3 matches in 2 files");
    const ApplyResult applied = replace_all(files, "warn", "log", false);
    CHECK(applied.total == 3);
    CHECK(applied.changes.size() == 2);
    if (applied.changes.size() == 2) {
        CHECK(applied.changes[0].file == 0 && applied.changes[0].count == 2);
        CHECK(applied.changes[0].text == "local log = 1\nlog(\"x\")\n");
        CHECK(applied.changes[1].file == 2 && applied.changes[1].count == 1);
    }
    CHECK(replace_all(files, "", "x", false).total == 0);
}

TEST(indent_guides_skip_blank_and_flat_lines) {
    using namespace cae::guides;
    const std::string text = "local x = 1\n    if x then\n        print(x)\n    end\n\n";
    const std::vector<LineGuide> rows = for_text(text, 4, 4);
    CHECK(rows.size() == 3);
    if (rows.size() == 3) {
        CHECK(rows[0].line == 1 && rows[0].columns == 1);
        CHECK(rows[1].line == 2 && rows[1].columns == 2);
        CHECK(rows[2].line == 3 && rows[2].columns == 1);
    }
    CHECK(for_text("    x\n", 4, 4, 0).empty());
}

TEST(type_defs_and_require_links_portable) {
    using namespace cae::typedefs;
    const std::string text =
        "type Coins = number\n"
        "local data: Coins = 5\n"
        "local part = Instance.new(\"Part\")\n"
        "print(data, part)\n";
    const TypeInfo data = resolve(text, text.find("data:"));
    CHECK(data.found && data.type_name == "Coins" && data.alias && data.alias_line == 1);
    const TypeInfo part = resolve(text, text.find("part ="));
    CHECK(part.found && part.type_name == "Part" && !part.alias && !part.builtin);
    CHECK(is_builtin("number") && !is_builtin("Part"));

    using namespace cae::reqlinks;
    const std::vector<std::string> files = {"util.lua", "shared/config.lua"};
    const std::vector<Link> links = scan(
        "local util = require(\"./util\")\n"
        "local config = require(\"@game/shared/config\")\n"
        "local missing = require(\"./missing\")\n",
        "shop.lua", files);
    CHECK(links.size() == 3);
    if (links.size() == 3) {
        CHECK(links[0].exists && links[0].target == "util.lua");
        CHECK(links[1].exists && links[1].target == "shared/config.lua");
        CHECK(!links[2].exists && links[2].target == "missing");
    }
    CHECK(normalize_path("a/../b") == "b");
}

TEST(regex_occurrences_and_todos_portable) {
    using namespace cae::rx;
    std::string error;
    CHECK(valid("a+b", error));
    CHECK(!valid("a(", error));
    const Result found = find("aa bb aa", "a+", "", true);
    CHECK(found.ok && found.matches.size() == 2);
    if (found.matches.size() == 2) {
        CHECK(found.matches[0].start == 0 && found.matches[0].length == 2);
        CHECK(found.matches[1].start == 6 && found.matches[1].length == 2);
    }
    const Result swapped = find("coins = 10", "(\\w+) = (\\d+)", "$2 $1", true);
    CHECK(swapped.ok && swapped.matches.size() == 1);
    if (swapped.matches.size() == 1) CHECK(swapped.matches[0].expanded == "10 coins");

    using namespace cae::occurrences;
    const std::string text = "local coins = 1\nprint(coins)\n";
    const std::vector<Span> spans = at(text, text.find("coins"));
    CHECK(spans.size() == 2);

    using namespace cae::todos;
    const std::vector<Item> items = scan("-- TODO: one\n-- FIXME: two\n", "a.lua");
    CHECK(items.size() == 2);
    if (items.size() == 2) {
        CHECK(items[0].tag == "TODO" && items[1].tag == "FIXME");
        CHECK(items[0].text == "one" && items[1].text == "two");
    }
    CHECK(filter(items, "fix").size() == 1);
    CHECK(summarize(items, 1) == "2 todos in 1 file");
}

TEST(api_lints_check_members_enums_and_deprecated) {
    using namespace cae::roblox_api;
    CHECK(is_a("Part", "BasePart"));
    CHECK(is_a("Part", "Instance"));
    CHECK(!is_a("Part", "Model"));
    CHECK(is_class("Part") && !is_class("Partt"));
    bool position_public = false;
    bool position_all = false;
    bool remove_public = false;
    bool remove_all = false;
    bool remove_deprecated = false;
    for (const Member& m : members_of("Part")) {
        if (m.name == "Position") position_public = true;
        if (m.name == "Remove") remove_public = true;
    }
    for (const Member& m : all_members_of("Part")) {
        if (m.name == "Position") position_all = true;
        if (m.name == "Remove") {
            remove_all = true;
            remove_deprecated = m.deprecated;
        }
    }
    CHECK(!position_public && position_all);
    CHECK(!remove_public && remove_all && remove_deprecated);
    bool shape_sub = false;
    for (const Member& m : all_members_with_subclasses("BasePart")) {
        if (m.name == "Shape") shape_sub = true;
    }
    CHECK(shape_sub);

    const std::string source =
        "local part = Instance.new(\"Part\")\n"
        "part.Anchord = true\n"
        "part.Destroy()\n"
        "local m = Enum.Material.plstic\n"
        "local bad = Instance.new(\"part\")\n"
        "part:Remove()\n"
        "print(part, m, bad)\n";
    const LintResult result = lint_luau(source);
    CHECK(result.unknown_member == 1);
    CHECK(result.dot_method_call == 1);
    CHECK(result.unknown_enum == 1);
    CHECK(result.unknown_type == 1);
    CHECK(result.deprecated_api == 1);
    auto find = [&](LintKind kind) -> const LintFinding* {
        for (const LintFinding& f : result.findings) {
            if (f.kind == kind) return &f;
        }
        return nullptr;
    };
    const LintFinding* member = find(LintKind::UnknownMember);
    CHECK(member != nullptr && member->suggestion == "Anchored");
    const LintFinding* dot = find(LintKind::DotMethodCall);
    CHECK(dot != nullptr && dot->suggestion == ":");
    const LintFinding* item = find(LintKind::UnknownEnum);
    CHECK(item != nullptr && item->suggestion == "Plastic");
    const LintFinding* cls = find(LintKind::UnknownType);
    CHECK(cls != nullptr && cls->suggestion == "Part");
    const FixResult fixed = fix_replace_span(source, 2, 5, 7, "Anchored");
    CHECK(fixed.changed && fixed.text.find("part.Anchored = true") != std::string::npos);
}

TEST(api_hover_readonly_and_deprecated_enum_items) {
    using namespace cae::roblox_api;
    CHECK(superclass_of("Part") == "FormFactorPart");
    CHECK(superclass_of("Object").empty());
    CHECK(superclass_of("Nope").empty());
    CHECK(is_deprecated_enum_item("Technology", "Legacy"));
    CHECK(!is_deprecated_enum_item("Technology", "Voxel"));
    CHECK(!is_deprecated_enum_item("Technology", "Nope"));
    CHECK(!is_deprecated_enum_item("Nope", "Legacy"));
    bool mass_readonly = false;
    bool anchored_readonly = true;
    bool classname_readonly = false;
    for (const Member& m : all_members_of("Part")) {
        if (m.name == "Mass") mass_readonly = m.read_only;
        if (m.name == "Anchored") anchored_readonly = m.read_only;
        if (m.name == "ClassName") classname_readonly = m.read_only;
    }
    CHECK(mass_readonly && !anchored_readonly && classname_readonly);
    const std::string source =
        "local part = Instance.new(\"Part\")\n"
        "part.Mass = 10\n"
        "part.Anchored = true\n"
        "local old = Enum.Technology.Legacy\n"
        "print(part, old)\n";
    const LintResult result = lint_luau(source);
    CHECK(result.read_only_write == 1);
    CHECK(result.deprecated_api == 1);
    CHECK(result.unknown_member == 0 && result.unknown_enum == 0);
    const size_t mass = source.find("Mass");
    CHECK(api_hover_text(source, mass + 1) ==
          "property 'Mass' on Part \xc2\xb7 float\nread-only");
    const size_t legacy = source.find("Legacy");
    CHECK(api_hover_text(source, legacy + 1) ==
          "enum item 'Legacy' on Enum.Technology\ndeprecated");
    const size_t part_str = source.find("\"Part\"");
    CHECK(api_hover_text(source, part_str + 1) ==
          "class 'Part' \xc2\xb7 inherits FormFactorPart\ncreatable with Instance.new");
}

namespace {

namespace agent_fs = std::filesystem;

struct AgentTempRepo {
    agent_fs::path root;

    AgentTempRepo() {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = agent_fs::temp_directory_path() /
               ("caesium-agent-test-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        agent_fs::create_directories(root);
        const agent_fs::path source = agent_fs::path(CAESIUM_SOURCE_DIR);
        for (const char* name : {"CMakeLists.txt", "README.md", "CHANGELOG.md",
                                 "caesium-signatures.json", "SECURITY.md", "LICENSE"}) {
            std::error_code ec;
            if (agent_fs::is_regular_file(source / name, ec)) {
                agent_fs::copy_file(source / name, root / name,
                                    agent_fs::copy_options::overwrite_existing, ec);
            }
        }
        copy_tree(source / "docs", root / "docs", true);
        copy_tree(source / "src", root / "src", false);
        copy_tree(source / "scripts", root / "scripts", false);
        copy_tree(source / "tests" / "fixtures", root / "tests" / "fixtures", false);
        copy_tree(source / ".github", root / ".github", false);
        std::error_code tests_ec;
        for (agent_fs::directory_iterator it(source / "tests", tests_ec), end;
             !tests_ec && it != end; it.increment(tests_ec)) {
            if (!it->is_regular_file()) continue;
            agent_fs::copy_file(it->path(), root / "tests" / it->path().filename(),
                                agent_fs::copy_options::overwrite_existing, tests_ec);
        }
    }

    ~AgentTempRepo() {
        std::error_code ec;
        agent_fs::remove_all(root, ec);
    }

    std::string root_text() const { return root.string(); }
    std::string memory_text() const { return (root / "agent-memory.json").string(); }

    static void copy_tree(const agent_fs::path& from, const agent_fs::path& to, bool skip_renders) {
        std::error_code ec;
        if (!agent_fs::is_directory(from, ec)) return;
        for (agent_fs::recursive_directory_iterator it(from, ec), end; !ec && it != end;
             it.increment(ec)) {
            const agent_fs::path rel = agent_fs::relative(it->path(), from, ec);
            if (ec || rel.empty()) break;
            const std::string first = rel.begin()->string();
            if (skip_renders && first == "renders") {
                if (it->is_directory()) it.disable_recursion_pending();
                continue;
            }
            const agent_fs::path target = to / rel;
            if (it->is_directory()) {
                agent_fs::create_directories(target, ec);
            } else if (it->is_regular_file()) {
                agent_fs::create_directories(target.parent_path(), ec);
                agent_fs::copy_file(it->path(), target,
                                    agent_fs::copy_options::overwrite_existing, ec);
            }
        }
        if (skip_renders) {
            const agent_fs::path source_renders = from / "renders";
            const agent_fs::path target_renders = to / "renders";
            agent_fs::create_directories(target_renders, ec);
            for (agent_fs::directory_iterator it(source_renders, ec), end; !ec && it != end;
                 it.increment(ec)) {
                if (!it->is_regular_file()) continue;
                std::ofstream placeholder(target_renders / it->path().filename(), std::ios::binary);
            }
        }
    }
};

std::string agent_read(const agent_fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void agent_write(const agent_fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string agent_replace(std::string text, const std::string& from, const std::string& to) {
    const size_t pos = text.find(from);
    if (pos != std::string::npos) text.replace(pos, from.size(), to);
    return text;
}

const cae::agent::Check* agent_check(const cae::agent::Observation& obs, const std::string& name) {
    for (const auto& check : obs.checks) {
        if (check.name == name) return &check;
    }
    return nullptr;
}

} // namespace

TEST(agent_observe_reports_real_repo_checks) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));
    const Observation obs = observe(options);
    CHECK(obs.version == version());
    CHECK(obs.checks.size() == 18);
    CHECK(obs.tests.total == 18 && obs.tests.passed == 18 && obs.tests.failed == 0);
    CHECK(obs.tests.skipped == 0 && obs.tests.command == "repo checks");
    CHECK(obs.duration_ms >= 0);
    CHECK(obs.git == "unknown");
    CHECK(!obs.slowest_check.empty());
    CHECK(obs.slowest_check_ms >= 0);
    CHECK(obs.check_times.size() == 18);
    long long max_check_ms = -1;
    std::string max_check_name;
    for (const auto& [name, ms] : obs.check_times) {
        CHECK(ms >= 0);
        CHECK(agent_check(obs, name) != nullptr);
        if (ms > max_check_ms) {
            max_check_ms = ms;
            max_check_name = name;
        }
    }
    CHECK(obs.slowest_check_ms == max_check_ms);
    CHECK(obs.slowest_check == max_check_name);
    for (const auto& check : obs.checks) {
        if (!check.ok) std::cerr << "  check " << check.name << ": " << check.detail << "\n";
        CHECK(check.ok);
    }
    CHECK(obs.deps.pinned == 3 && obs.deps.missing == 0 && obs.deps.outdated == 0);
    CHECK(obs.ci.find("workflows present") != std::string::npos);
    CHECK(obs.timestamp.size() == 20 && obs.timestamp.back() == 'Z');
    CHECK(obs.errors.empty());
    CHECK(agent_check(obs, "version_consistency") != nullptr);
    CHECK(agent_check(obs, "readme_truth") != nullptr);
    CHECK(agent_check(obs, "render_count") != nullptr);
    CHECK(agent_check(obs, "docs_index") != nullptr);
    CHECK(agent_check(obs, "docs_links") != nullptr);
    CHECK(agent_check(obs, "docs_anchors") != nullptr);
    CHECK(agent_check(obs, "doc_paths") != nullptr);
    CHECK(agent_check(obs, "readme_flags") != nullptr);
    CHECK(agent_check(obs, "english") != nullptr);
    CHECK(agent_check(obs, "signatures") != nullptr);
    CHECK(agent_check(obs, "fixtures") != nullptr);
    CHECK(agent_check(obs, "settings") != nullptr);
    CHECK(agent_check(obs, "memory") != nullptr);
    CHECK(agent_check(obs, "ci_workflows") != nullptr);
    CHECK(agent_check(obs, "workflows_pinned") != nullptr);
    CHECK(agent_check(obs, "deps_pinned") != nullptr);
    CHECK(agent_check(obs, "release_inputs") != nullptr);
    CHECK(agent_check(obs, "render_refs") != nullptr);
}

TEST(agent_learning_rate_and_ranking) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    Memory empty;
    CHECK(kind_rate(empty, "fix_docs_index") == 0.5);
    empty.stats["fix_docs_index"] = Stat{2, 0, 2, 0, "2026-12-29T20:00:00Z"};
    CHECK(std::fabs(kind_rate(empty, "fix_docs_index") - 0.75) < 1e-9);
    std::string error;
    CHECK(save_memory(options.memory_path, empty, error));

    Observation obs;
    obs.version = version();
    obs.checks = {{"render_count", false, "README says 570"},
                  {"docs_index", false, "missing from README: 0.128.0"}};
    const auto learned = decide(obs, options);
    CHECK(learned.size() == 2);
    if (learned.size() == 2) {
        CHECK(learned[0].kind == "fix_docs_index");
        CHECK(std::fabs(learned[0].score - 0.80 * (0.25 + 0.75 * 0.75)) < 1e-9);
        CHECK(learned[1].kind == "fix_readme_render_count");
        CHECK(std::fabs(learned[1].score - 0.85 * 0.625) < 1e-9);
    }
    CHECK(save_memory(options.memory_path, Memory{}, error));
    const auto fresh = decide(obs, options);
    CHECK(fresh.size() == 2);
    if (fresh.size() == 2) {
        CHECK(fresh[0].kind == "fix_readme_render_count");
        CHECK(std::fabs(fresh[0].score - 0.53125) < 1e-9);
        CHECK(fresh[1].kind == "fix_docs_index");
        CHECK(std::fabs(fresh[1].score - 0.5) < 1e-9);
    }
}

TEST(agent_blocks_after_two_failures_and_success_clears) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    Candidate candidate;
    candidate.id = "fix_docs_index:README docs";
    candidate.kind = "fix_docs_index";
    candidate.context = "README docs";
    candidate.title = "add missing round docs to the README index";
    candidate.base = 0.80;
    candidate.score = 0.50;

    const MemorySummary first = learn(candidate, {false, false, "could not write"}, options);
    CHECK(first.blocked.empty());
    CHECK(first.wins == 0 && first.tries == 1);
    const MemorySummary second = learn(candidate, {false, false, "could not write"}, options);
    CHECK(second.blocked.size() == 1);
    if (second.blocked.size() == 1) {
        CHECK(second.blocked[0].kind == "fix_docs_index");
        CHECK(second.blocked[0].context == "README docs");
        CHECK(second.blocked[0].failures == 2);
        CHECK(!second.blocked[0].retry_after.empty());
    }
    const Memory blocked_memory = load_memory(options.memory_path);
    CHECK(is_blocked(blocked_memory, "fix_docs_index", "README docs"));
    CHECK(block_active(blocked_memory, "fix_docs_index", "README docs"));
    CHECK(blocked_memory.stats.at("fix_docs_index").streak == 2);
    CHECK(blocked_memory.contexts.at("fix_docs_index").at("README docs").streak == 2);
    Observation obs;
    obs.checks = {{"docs_index", false, "missing from README: 0.128.0"}};
    CHECK(decide(obs, options).empty());

    const MemorySummary third = learn(candidate, {true, true, "added 0.128.0"}, options);
    CHECK(third.blocked.empty());
    CHECK(third.wins == 1 && third.tries == 3);
    CHECK(std::fabs(kind_rate(load_memory(options.memory_path), "fix_docs_index") - 0.4) < 1e-9);
    const Memory after_success = load_memory(options.memory_path);
    CHECK(after_success.stats.at("fix_docs_index").streak == 0);
    CHECK(after_success.contexts.at("fix_docs_index").at("README docs").streak == 0);
    CHECK(decide(obs, options).size() == 1);

    Candidate other = candidate;
    other.context = "other context";
    learn(other, {false, false, "nope"}, options);
    learn(other, {false, false, "nope"}, options);
    CHECK(is_blocked(load_memory(options.memory_path), "fix_docs_index", "other context"));
    CHECK(!is_blocked(load_memory(options.memory_path), "fix_docs_index", "README docs"));
    const auto after = decide(obs, options);
    CHECK(after.size() == 1);
    if (after.size() == 1) CHECK(after[0].context == "README docs");
}

TEST(agent_memory_persists_and_caps_history) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    Memory memory;
    for (int i = 0; i < 200; ++i) {
        HistoryEntry entry;
        entry.ts = "2026-12-29T00:00:00Z";
        entry.kind = "verify_repo";
        entry.context = "repo";
        entry.score = 0.3;
        entry.ok = true;
        entry.detail = "old " + std::to_string(i);
        memory.history.push_back(entry);
    }
    memory.stats["verify_repo"] = Stat{200, 0, 200, 0, "2026-12-29T00:00:00Z"};
    std::string error;
    CHECK(save_memory(options.memory_path, memory, error));
    CHECK(error.empty());

    Candidate candidate;
    candidate.kind = "verify_repo";
    candidate.context = "repo";
    candidate.title = "verify repo checks";
    candidate.score = 0.3;
    const MemorySummary summary = learn(candidate, {true, false, "11 checks passed"}, options);
    CHECK(summary.tries == 201 && summary.wins == 201);
    const Memory loaded = load_memory(options.memory_path);
    CHECK(loaded.history.size() == 200);
    if (loaded.history.size() == 200) {
        CHECK(loaded.history.back().detail == "11 checks passed");
        CHECK(loaded.history.front().detail == "old 1");
    }
    CHECK(loaded.stats.at("verify_repo").wins == 201 && loaded.stats.at("verify_repo").tries == 201);
    const StatusSummary st = status(options);
    CHECK(st.wins == 201 && st.tries == 201);
    CHECK(std::fabs(st.hit_rate - 1.0) < 1e-9);
    CHECK(st.last.has_value());
    if (st.last) CHECK(st.last->detail == "11 checks passed");
    CHECK(st.report_line ==
          "agent: verify repo checks \xC2\xB7 hit rate 100% (201/201) \xC2\xB7 0 blocked");
}

TEST(agent_dry_run_does_not_write) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    int removed = 0;
    for (const auto& entry : agent_fs::directory_iterator(repo.root / "docs" / "renders")) {
        if (entry.is_regular_file() && entry.path().extension() == ".png" && removed < 2) {
            std::error_code ec;
            agent_fs::remove(entry.path(), ec);
            ++removed;
        }
    }
    CHECK(removed == 2);
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));
    const std::string readme_before = agent_read(repo.root / "README.md");
    const std::string build_before = agent_read(repo.root / "docs" / "BUILD.md");
    const std::string memory_before = agent_read(repo.root / "agent-memory.json");

    ActionOptions dry = options;
    dry.dry_run = true;
    const CycleReport report = run_cycle(dry);
    CHECK(report.dry_run);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "fix_readme_render_count");
    CHECK(report.result.ok && report.result.changed);
    CHECK(report.result.detail.find("dry run") == 0);
    CHECK(agent_read(repo.root / "README.md") == readme_before);
    CHECK(agent_read(repo.root / "docs" / "BUILD.md") == build_before);
    CHECK(agent_read(repo.root / "agent-memory.json") == memory_before);
    CHECK(report.memory.wins == 0 && report.memory.tries == 0);
    CHECK(report.memory.cycles == 0);
    CHECK(report.report_line.find("agent: update the render count in README and BUILD") == 0);
    CHECK(report.report_line.find("hit rate 0% (0/0)") != std::string::npos);

    const CycleReport real = run_cycle(options);
    CHECK(real.chosen.has_value());
    if (real.chosen) CHECK(real.chosen->kind == "fix_readme_render_count");
    CHECK(real.result.ok && real.result.changed);
    const Observation after = observe(options);
    const Check* render_check = agent_check(after, "render_count");
    CHECK(render_check && render_check->ok);
    CHECK(agent_read(repo.root / "README.md") != readme_before);
    const StatusSummary st = status(options);
    CHECK(st.tries == 1 && st.wins == 1);
    CHECK(st.cycles == 1);
    CHECK(st.last_observation.top == "fix_readme_render_count:docs/renders");
    CHECK(st.last_observation.checks == 18 && st.last_observation.passed == 17);
}

TEST(agent_actions_fix_version_docs_and_memory) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    const std::string cur = version();
    const std::string old = "0.127.0";
    {
        std::string readme = agent_read(repo.root / "README.md");
        readme = agent_replace(readme, "Download Caesium " + cur, "Download Caesium " + old);
        readme = agent_replace(readme, "caesium-" + cur + "-setup.exe", "caesium-" + old + "-setup.exe");
        readme = agent_replace(readme, "caesium-" + cur + ".zip", "caesium-" + old + ".zip");
        agent_write(repo.root / "README.md", readme);
        std::string notes = agent_read(repo.root / "docs" / "RELEASE_NOTES.md");
        notes = agent_replace(notes, cur, old);
        agent_write(repo.root / "docs" / "RELEASE_NOTES.md", notes);
        std::string changelog = agent_read(repo.root / "CHANGELOG.md");
        changelog = agent_replace(changelog, "## " + cur, "## " + old);
        agent_write(repo.root / "CHANGELOG.md", changelog);
        std::string limits = agent_read(repo.root / "docs" / "limitations.md");
        limits = agent_replace(limits, "Caesium " + cur, "Caesium " + old);
        agent_write(repo.root / "docs" / "limitations.md", limits);
        std::string features = agent_read(repo.root / "docs" / "FEATURES.md");
        features = agent_replace(features, "## " + cur, "## " + old);
        agent_write(repo.root / "docs" / "FEATURES.md", features);
    }
    Observation obs = observe(options);
    const Check* version_check = agent_check(obs, "version_consistency");
    CHECK(version_check && !version_check->ok);
    const Check* memory_check = agent_check(obs, "memory");
    CHECK(memory_check && !memory_check->ok);
    auto candidates = decide(obs, options);
    CHECK(candidates.size() >= 2);
    if (candidates.size() >= 2) {
        CHECK(candidates[0].kind == "bump_version_consistency");
        CHECK(candidates[1].kind == "init_memory");
    }
    ActionResult result = act(candidates[0], options);
    CHECK(result.ok && result.changed);
    obs = observe(options);
    version_check = agent_check(obs, "version_consistency");
    CHECK(version_check && version_check->ok);
    result = act(candidates[0], options);
    CHECK(result.ok && !result.changed);
    CHECK(result.detail.find("already name " + cur) != std::string::npos);

    result = act(candidates[1], options);
    CHECK(result.ok && result.changed);
    CHECK(agent_fs::exists(repo.root / "agent-memory.json"));
    obs = observe(options);
    memory_check = agent_check(obs, "memory");
    CHECK(memory_check && memory_check->ok);
    result = act(candidates[1], options);
    CHECK(result.ok && !result.changed);

    agent_write(repo.root / "docs" / "research" / "round-0.133.0.md",
                "# Round 0.133.0 - Test round\n\nTest notes.\n");
    obs = observe(options);
    const Check* docs_check = agent_check(obs, "docs_index");
    CHECK(docs_check && !docs_check->ok);
    candidates = decide(obs, options);
    bool has_docs = false;
    Candidate docs_candidate;
    for (const auto& item : candidates) {
        if (item.kind == "fix_docs_index") {
            has_docs = true;
            docs_candidate = item;
        }
    }
    CHECK(has_docs);
    result = act(docs_candidate, options);
    CHECK(result.ok && result.changed);
    const std::string readme = agent_read(repo.root / "README.md");
    CHECK(readme.find("[docs/research/round-0.133.0.md](docs/research/round-0.133.0.md)") !=
          std::string::npos);
    CHECK(readme.find("Test round") != std::string::npos);
    CHECK(readme.find("round-0.133.0.md") < readme.find("## License"));
    obs = observe(options);
    docs_check = agent_check(obs, "docs_index");
    CHECK(docs_check && docs_check->ok);
    result = act(docs_candidate, options);
    CHECK(result.ok && !result.changed);
}

TEST(agent_real_repo_cycle_writes_memory) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));
    const CycleReport report = run_cycle(options);
    for (const auto& check : report.observation.checks) {
        if (!check.ok) std::cerr << "  check " << check.name << ": " << check.detail << "\n";
        CHECK(check.ok);
    }
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "verify_repo");
    CHECK(report.result.ok && !report.result.changed);
    CHECK(report.report_line ==
          "agent: verify repo checks \xC2\xB7 hit rate 100% (1/1) \xC2\xB7 0 blocked");
    CHECK(agent_fs::exists(repo.root / "agent-memory.json"));
    const StatusSummary st = status(options);
    CHECK(st.tries == 1 && st.wins == 1);
    CHECK(st.per_kind.count("verify_repo") == 1);
    CHECK(st.cycles == 1);
    CHECK(st.last_observation.top == "verify_repo:repo");
    CHECK(st.last_observation.version == version());
    CHECK(st.last_observation.checks == 18 && st.last_observation.passed == 18 &&
          st.last_observation.failed == 0);
    CHECK(!st.last_observation.slowest_check.empty());
    CHECK(st.last_observation.slowest_check_ms >= 0);
    CHECK(st.learned.count("verify_repo") == 1);
    const auto parsed = json::parse(cycle_json(report), error);
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->find("report_line") &&
              parsed->find("report_line")->as_string() == report.report_line);
        CHECK(parsed->find("chosen") && parsed->find("chosen")->find("kind") &&
              parsed->find("chosen")->find("kind")->as_string() == "verify_repo");
        CHECK(parsed->find("observation") && parsed->find("observation")->find("checks") &&
              parsed->find("observation")->find("checks")->items().size() == 18);
        CHECK(parsed->find("observation")->find("duration_ms"));
        CHECK(parsed->find("observation")->find("git"));
        CHECK(parsed->find("observation")->find("slowest_check") &&
              parsed->find("observation")->find("slowest_check_ms"));
        CHECK(parsed->find("observation")->find("check_times") &&
              parsed->find("observation")->find("check_times")->is_object() &&
              parsed->find("observation")->find("check_times")->fields().size() == 18);
        CHECK(parsed->find("memory") && parsed->find("memory")->find("hit_rate"));
        CHECK(parsed->find("memory")->find("contexts"));
        CHECK(parsed->find("memory")->find("cycles") &&
              parsed->find("memory")->find("cycles")->as_number() == 1);
        CHECK(parsed->find("memory")->find("last_observation") &&
              parsed->find("memory")->find("last_observation")->find("top")->as_string() ==
                  "verify_repo:repo");
        CHECK(parsed->find("memory")->find("last_observation")->find("slowest_check") &&
              parsed->find("memory")->find("last_observation")->find("slowest_check_ms"));
        CHECK(parsed->find("memory")->find("last_observation")->find("slowest_check")->as_string() ==
              report.observation.slowest_check);
        const auto* kind_item = parsed->find("memory")->find("per_kind")->find("verify_repo");
        CHECK(kind_item && kind_item->find("learned") && kind_item->find("recent"));
    }
}

TEST(agent_json_status_and_reset) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    Candidate candidate;
    candidate.kind = "verify_repo";
    candidate.context = "repo";
    candidate.title = "verify repo checks";
    candidate.score = 0.3;
    learn(candidate, {true, false, "11 checks passed"}, options);
    const StatusSummary st = status(options);
    std::string error;
    const auto sj = json::parse(status_json(st), error);
    CHECK(sj.has_value());
    if (sj) {
        CHECK(sj->find("hit_rate") && sj->find("wins") && sj->find("tries"));
        CHECK(sj->find("per_kind") && sj->find("contexts") && sj->find("blocked") &&
              sj->find("last"));
        CHECK(sj->find("cycles") && sj->find("cycles")->as_number() == 0);
        CHECK(sj->find("last_observation") && sj->find("last_observation")->is_null());
        CHECK(sj->find("report_line") &&
              sj->find("report_line")->as_string() == st.report_line);
        CHECK(sj->find("last")->find("kind") &&
              sj->find("last")->find("kind")->as_string() == "verify_repo");
        const auto* kind_item = sj->find("per_kind")->find("verify_repo");
        CHECK(kind_item && kind_item->find("confidence") && kind_item->find("streak"));
        CHECK(kind_item->find("learned") && kind_item->find("recent"));
    }
    const auto oj = json::parse(observation_json(observe(options)), error);
    CHECK(oj.has_value());
    if (oj) {
        CHECK(oj->find("version") && oj->find("tests") && oj->find("checks") && oj->find("ci") &&
              oj->find("errors") && oj->find("deps") && oj->find("timestamp") &&
              oj->find("duration_ms") && oj->find("git"));
    }
    std::string detail;
    CHECK(reset_memory(options, detail));
    CHECK(detail.find("archived memory to agent-memory.archive-") != std::string::npos);
    bool archive_found = false;
    for (const auto& entry : agent_fs::directory_iterator(repo.root)) {
        if (entry.path().filename().string().rfind("agent-memory.archive-", 0) == 0) {
            archive_found = true;
        }
    }
    CHECK(archive_found);
    const Memory fresh = load_memory(options.memory_path);
    CHECK(fresh.history.empty() && fresh.stats.empty() && fresh.blocked.empty());
}

TEST(agent_checks_catch_spanish_bad_signatures_and_fixtures) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    const std::string original_readme = agent_read(repo.root / "README.md");
    agent_write(repo.root / "README.md",
                original_readme + "\nhola, gracias por la ayuda\n");
    Observation obs = observe(options);
    const Check* english = agent_check(obs, "english");
    CHECK(english && !english->ok);
    if (english) CHECK(english->detail.find("README.md") != std::string::npos);
    agent_write(repo.root / "README.md", original_readme);

    agent_write(repo.root / "caesium-signatures.json",
                R"({"schema":1,"module":"RobloxPlayerBeta.dll","symbols":[{"name":"bad","pattern":"zz"}]})");
    obs = observe(options);
    const Check* signatures = agent_check(obs, "signatures");
    CHECK(signatures && !signatures->ok);
    if (signatures) CHECK(signatures->detail.find("bad token 'zz'") != std::string::npos);
    agent_write(repo.root / "caesium-signatures.json",
                R"({"schema":1,"module":"RobloxPlayerBeta.dll","symbols":[{"name":"good","pattern":"48 8B 05 ?? ??"}]})");
    obs = observe(options);
    signatures = agent_check(obs, "signatures");
    CHECK(signatures && signatures->ok);

    agent_write(repo.root / "tests" / "fixtures" / "offsets_live_sample.json", "{oops");
    obs = observe(options);
    const Check* fixtures = agent_check(obs, "fixtures");
    CHECK(fixtures && !fixtures->ok);
    if (fixtures) CHECK(fixtures->detail.find("offsets_live_sample.json") != std::string::npos);
}

TEST(agent_docs_links_check_and_fix) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* links = agent_check(obs, "docs_links");
    CHECK(links && links->ok);
    if (links) CHECK(links->detail.find("relative links resolve") != std::string::npos);

    std::string readme = agent_read(repo.root / "README.md");
    readme = agent_replace(readme, "[docs/limitations.md](docs/limitations.md)",
                           "[docs/limitations.md](docs/missing/limitations.md)");
    agent_write(repo.root / "README.md", readme);
    std::string build = agent_read(repo.root / "docs" / "BUILD.md");
    build += "\nSee [the licence](..\\docs\\limitations.md).\n";
    agent_write(repo.root / "docs" / "BUILD.md", build);

    obs = observe(options);
    links = agent_check(obs, "docs_links");
    CHECK(links && !links->ok);
    if (links) {
        CHECK(links->detail.find("README.md -> docs/missing/limitations.md") != std::string::npos);
        CHECK(links->detail.find("docs/BUILD.md -> ..\\docs\\limitations.md") != std::string::npos);
    }
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    if (candidates.size() == 2) {
        CHECK(candidates[0].kind == "fix_docs_links");
        CHECK(candidates[0].context == "README.md");
        CHECK(candidates[1].kind == "fix_docs_links");
        CHECK(candidates[1].context == "docs/BUILD.md");
    }

    const std::string readme_before = agent_read(repo.root / "README.md");
    ActionOptions dry = options;
    dry.dry_run = true;
    ActionResult dry_result = act(candidates[0], dry);
    CHECK(dry_result.ok && dry_result.changed);
    CHECK(dry_result.detail.find("dry run") == 0);
    CHECK(agent_read(repo.root / "README.md") == readme_before);

    ActionResult result = act(candidates[0], options);
    CHECK(result.ok && result.changed);
    CHECK(agent_read(repo.root / "README.md").find("[docs/limitations.md](docs/limitations.md)") !=
          std::string::npos);
    result = act(candidates[0], options);
    CHECK(result.ok && !result.changed);

    result = act(candidates[1], options);
    CHECK(result.ok && result.changed);
    CHECK(agent_read(repo.root / "docs" / "BUILD.md").find("[the licence](../docs/limitations.md)") !=
          std::string::npos);
    obs = observe(options);
    links = agent_check(obs, "docs_links");
    CHECK(links && links->ok);

    // An unresolvable link fails honestly, blocks that file after two failures,
    // and the real cycle falls back to the lower-ranked file candidate.
    readme = agent_read(repo.root / "README.md");
    readme += "\n[missing](missing/nope-unique.md)\n";
    agent_write(repo.root / "README.md", readme);
    build = agent_read(repo.root / "docs" / "BUILD.md");
    build += "\n[guide](..\\docs\\limitations.md)\n";
    agent_write(repo.root / "docs" / "BUILD.md", build);
    obs = observe(options);
    candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    Candidate readme_cand;
    Candidate build_cand;
    for (const Candidate& item : candidates) {
        if (item.context == "README.md") readme_cand = item;
        if (item.context == "docs/BUILD.md") build_cand = item;
    }
    CHECK(readme_cand.kind == "fix_docs_links" && build_cand.kind == "fix_docs_links");
    result = act(readme_cand, options);
    CHECK(!result.ok);
    CHECK(result.detail.find("cannot resolve README.md -> missing/nope-unique.md") !=
          std::string::npos);
    learn(readme_cand, result, options);
    result = act(readme_cand, options);
    CHECK(!result.ok);
    const MemorySummary summary = learn(readme_cand, result, options);
    CHECK(summary.blocked.size() == 1);
    CHECK(is_blocked(load_memory(options.memory_path), "fix_docs_links", "README.md"));
    obs = observe(options);
    candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].context == "docs/BUILD.md");
        CHECK(!candidates[0].explore);
    }
    const CycleReport report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->context == "docs/BUILD.md");
    CHECK(report.result.ok && report.result.changed);
}

TEST(agent_docs_index_order_duplicates_and_descriptions) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    const std::string original = agent_read(repo.root / "README.md");
    const std::string block127 =
        "- [docs/research/round-0.127.0.md](docs/research/round-0.127.0.md) - sources and\n"
        "  changes for the API hover, read-only writes and deprecated enum items round.\n";
    const std::string block128 =
        "- [docs/research/round-0.128.0.md](docs/research/round-0.128.0.md) - sources\n"
        "  and changes for the Repo agent round.\n";
    CHECK(original.find(block127) != std::string::npos);
    CHECK(original.find(block128) != std::string::npos);
    std::string readme = original;
    readme = agent_replace(readme, block127,
                           "- [docs/research/round-0.127.0.md](docs/research/round-0.127.0.md)\n");
    readme = agent_replace(readme, block128, block128 + block128);
    agent_write(repo.root / "README.md", readme);

    Observation obs = observe(options);
    const Check* index = agent_check(obs, "docs_index");
    CHECK(index && !index->ok);
    if (index) {
        CHECK(index->detail.find("duplicate: 0.128.0") != std::string::npos);
        CHECK(index->detail.find("no description: 0.127.0") != std::string::npos);
    }
    auto candidates = decide(obs, options);
    Candidate docs_candidate;
    bool found = false;
    for (const Candidate& item : candidates) {
        if (item.kind == "fix_docs_index") {
            docs_candidate = item;
            found = true;
        }
    }
    CHECK(found);
    ActionResult result = act(docs_candidate, options);
    CHECK(result.ok && result.changed);
    CHECK(agent_read(repo.root / "README.md") == original);
    obs = observe(options);
    index = agent_check(obs, "docs_index");
    CHECK(index && index->ok);
    result = act(docs_candidate, options);
    CHECK(result.ok && !result.changed);

    readme = agent_replace(original, block127 + block128, block128 + block127);
    CHECK(readme != original);
    agent_write(repo.root / "README.md", readme);
    obs = observe(options);
    index = agent_check(obs, "docs_index");
    CHECK(index && !index->ok);
    if (index) CHECK(index->detail.find("out of order") != std::string::npos);
    candidates = decide(obs, options);
    for (const Candidate& item : candidates) {
        if (item.kind == "fix_docs_index") docs_candidate = item;
    }
    result = act(docs_candidate, options);
    CHECK(result.ok && result.changed);
    CHECK(agent_read(repo.root / "README.md") == original);
    obs = observe(options);
    index = agent_check(obs, "docs_index");
    CHECK(index && index->ok);
}

TEST(agent_context_recency_and_confidence) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;

    Memory memory;
    CHECK(std::fabs(kind_rate(memory, "fix_docs_links") - 0.5) < 1e-9);
    memory.stats["fix_docs_links"] = Stat{3, 3, 6, 0, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_docs_links"]["README.md"] = Stat{0, 3, 3, 3, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_docs_links"]["docs/BUILD.md"] = Stat{3, 0, 3, 0, "2026-12-29T20:00:00Z"};
    CHECK(std::fabs(kind_rate(memory, "fix_docs_links") - 0.5) < 1e-9);
    CHECK(std::fabs(context_rate(memory, "fix_docs_links", "README.md") - 0.2) < 1e-9);
    CHECK(std::fabs(context_rate(memory, "fix_docs_links", "docs/BUILD.md") - 0.8) < 1e-9);
    CHECK(context_rate(memory, "fix_docs_links", "other.md") ==
          kind_rate(memory, "fix_docs_links"));
    CHECK(learned_rate(memory, "fix_docs_links", "docs/BUILD.md") >
          learned_rate(memory, "fix_docs_links", "README.md"));
    CHECK(context_recent_rate(memory, "fix_docs_links", "README.md") ==
          context_rate(memory, "fix_docs_links", "README.md"));
    CHECK(std::fabs(streak_factor(memory, "fix_docs_links", "README.md") - 0.84) < 1e-9);
    CHECK(std::fabs(streak_factor(memory, "fix_docs_links", "docs/BUILD.md") - 1.0) < 1e-9);
    CHECK(std::fabs(streak_factor(memory, "fix_docs_links", "other.md") - 1.0) < 1e-9);

    Memory old_wins;
    old_wins.stats["verify_repo"] = Stat{10, 1, 11, 1, "2026-12-29T20:00:00Z"};
    for (int i = 0; i < 10; ++i) {
        old_wins.history.push_back(
            {"2026-12-29T10:00:00Z", "verify_repo", "repo", 0.2, true, "ok"});
    }
    old_wins.history.push_back(
        {"2026-12-29T20:00:00Z", "verify_repo", "repo", 0.2, false, "failed"});
    Memory recent_win;
    recent_win.stats["verify_repo"] = Stat{1, 10, 11, 0, "2026-12-29T20:00:00Z"};
    for (int i = 0; i < 10; ++i) {
        recent_win.history.push_back(
            {"2026-12-29T10:00:00Z", "verify_repo", "repo", 0.2, false, "failed"});
    }
    recent_win.history.push_back(
        {"2026-12-29T20:00:00Z", "verify_repo", "repo", 0.2, true, "ok"});
    CHECK(recent_rate(old_wins, "verify_repo") < kind_rate(old_wins, "verify_repo"));
    CHECK(recent_rate(recent_win, "verify_repo") > kind_rate(recent_win, "verify_repo"));
    Memory no_history;
    no_history.stats["verify_repo"] = Stat{2, 0, 2, 0, "2026-12-29T20:00:00Z"};
    CHECK(recent_rate(no_history, "verify_repo") == kind_rate(no_history, "verify_repo"));

    CHECK(stat_confidence(Stat{0, 0, 0, 0, ""}) == 0.0);
    CHECK(std::fabs(stat_confidence(Stat{2, 0, 2, 0, ""}) - 0.5) < 1e-9);
    CHECK(std::fabs(stat_confidence(Stat{8, 0, 8, 0, ""}) - 0.8) < 1e-9);

    std::string readme = agent_read(repo.root / "README.md");
    readme = agent_replace(readme, "[docs/limitations.md](docs/limitations.md)",
                           "[docs/limitations.md](docs/missing/limitations.md)");
    agent_write(repo.root / "README.md", readme);
    std::string build = agent_read(repo.root / "docs" / "BUILD.md");
    build += "\nSee [the licence](..\\docs\\limitations.md).\n";
    agent_write(repo.root / "docs" / "BUILD.md", build);
    CHECK(save_memory(options.memory_path, memory, error));
    const Observation obs = observe(options);
    const auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    if (candidates.size() == 2) {
        CHECK(candidates[0].kind == "fix_docs_links");
        CHECK(candidates[0].context == "docs/BUILD.md");
        CHECK(candidates[1].context == "README.md");
        const double k = kind_rate(memory, "fix_docs_links");
        const double r = recent_rate(memory, "fix_docs_links");
        const double expected_build =
            0.78 * (0.25 + 0.75 * (0.35 * k + 0.20 * r +
                                   0.30 * context_rate(memory, "fix_docs_links", "docs/BUILD.md") +
                                   0.15 * context_recent_rate(memory, "fix_docs_links", "docs/BUILD.md")) *
                                       streak_factor(memory, "fix_docs_links", "docs/BUILD.md"));
        const double expected_readme =
            0.78 * (0.25 + 0.75 * (0.35 * k + 0.20 * r +
                                   0.30 * context_rate(memory, "fix_docs_links", "README.md") +
                                   0.15 * context_recent_rate(memory, "fix_docs_links", "README.md")) *
                                       streak_factor(memory, "fix_docs_links", "README.md"));
        CHECK(std::fabs(candidates[0].score - expected_build) < 1e-6);
        CHECK(std::fabs(candidates[1].score - expected_readme) < 1e-6);
    }
    const StatusSummary st = status(options);
    const auto sj = json::parse(status_json(st), error);
    CHECK(sj.has_value());
    if (sj) {
        CHECK(sj->find("per_kind") && sj->find("per_kind")->find("fix_docs_links"));
        const auto* item = sj->find("per_kind")->find("fix_docs_links");
        CHECK(item && item->find("confidence") && item->find("streak") && item->find("rate"));
        CHECK(item->find("learned") && item->find("recent"));
        CHECK(sj->find("contexts") && sj->find("contexts")->find("fix_docs_links"));
    }
    CHECK(st.contexts.count("fix_docs_links") == 1);
    CHECK(st.learned.count("fix_docs_links") == 1);
    CHECK(st.recent.count("fix_docs_links") == 1);
}

TEST(agent_cooldown_explore_and_blocked_fallback) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;

    std::error_code remove_ec;
    agent_fs::remove(repo.root / "docs" / "renders" / "caesium-1024x768.png", remove_ec);
    CHECK(!remove_ec);
    agent_write(repo.root / "docs" / "research" / "round-0.133.0.md",
                "# Round 0.133.0 - Test round\n");

    Memory memory;
    memory.stats["fix_readme_render_count"] = Stat{0, 2, 2, 2, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_readme_render_count"]["docs/renders"] =
        Stat{0, 2, 2, 2, "2026-12-29T20:00:00Z"};
    const std::string now_text = iso_utc_now();
    const long long now = epoch_from_iso(now_text);
    CHECK(now > 0);
    Blocked blocked;
    blocked.kind = "fix_readme_render_count";
    blocked.context = "docs/renders";
    blocked.failures = 2;
    blocked.since = now_text;
    blocked.retry_after = iso_utc_from_epoch(now + 6 * 3600);
    memory.blocked.push_back(blocked);
    CHECK(save_memory(options.memory_path, memory, error));

    Observation obs = observe(options);
    CHECK(agent_check(obs, "render_count") && !agent_check(obs, "render_count")->ok);
    CHECK(agent_check(obs, "docs_index") && !agent_check(obs, "docs_index")->ok);
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].kind == "fix_docs_index");
        CHECK(!candidates[0].explore);
    }
    const Memory before = load_memory(options.memory_path);
    CHECK(block_active(before, "fix_readme_render_count", "docs/renders"));
    CHECK(!block_expired(before, "fix_readme_render_count", "docs/renders"));

    CycleReport report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "fix_docs_index");
    CHECK(report.result.ok && report.result.changed);
    CHECK(report.report_line.find("agent: update the README round docs index") == 0);
    Memory after = load_memory(options.memory_path);
    CHECK(is_blocked(after, "fix_readme_render_count", "docs/renders"));
    CHECK(after.contexts["fix_docs_index"]["README docs"].wins == 1);

    after.blocked[0].retry_after = iso_utc_from_epoch(now - 10);
    CHECK(save_memory(options.memory_path, after, error));
    obs = observe(options);
    candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].kind == "fix_readme_render_count");
        CHECK(candidates[0].explore);
        CHECK(candidates[0].reason.find("cooldown passed") != std::string::npos);
        const double rate = learned_rate(after, "fix_readme_render_count", "docs/renders");
        CHECK(std::fabs(candidates[0].score -
                        0.85 * kExploreFactor * (0.25 + 0.75 * rate)) < 1e-6);
    }
    CHECK(block_expired(load_memory(options.memory_path), "fix_readme_render_count",
                        "docs/renders"));
    report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) {
        CHECK(report.chosen->kind == "fix_readme_render_count" && report.chosen->explore);
    }
    CHECK(report.result.ok && report.result.changed);
    after = load_memory(options.memory_path);
    CHECK(!is_blocked(after, "fix_readme_render_count", "docs/renders"));
    CHECK(after.blocked.empty());
    CHECK(after.stats["fix_readme_render_count"].streak == 0);
    CHECK(after.contexts["fix_readme_render_count"]["docs/renders"].streak == 0);
    CHECK(after.stats["fix_readme_render_count"].wins == 1 &&
          after.stats["fix_readme_render_count"].losses == 2);

    std::string readme = agent_read(repo.root / "README.md");
    readme += "\n[missing](missing/nope-unique.md)\n";
    agent_write(repo.root / "README.md", readme);
    Memory mem2 = load_memory(options.memory_path);
    Blocked links_block;
    links_block.kind = "fix_docs_links";
    links_block.context = "README.md";
    links_block.failures = 2;
    links_block.since = "2026-12-29T00:00:00Z";
    links_block.retry_after = "2026-12-29T06:00:00Z";
    mem2.blocked.push_back(links_block);
    mem2.stats["fix_docs_links"] = Stat{0, 2, 2, 2, "2026-12-29T00:00:00Z"};
    mem2.contexts["fix_docs_links"]["README.md"] = Stat{0, 2, 2, 2, "2026-12-29T00:00:00Z"};
    CHECK(save_memory(options.memory_path, mem2, error));
    report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "fix_docs_links" && report.chosen->explore);
    CHECK(!report.result.ok);
    Memory mem3 = load_memory(options.memory_path);
    CHECK(is_blocked(mem3, "fix_docs_links", "README.md"));
    CHECK(mem3.blocked.size() == 1);
    if (mem3.blocked.size() == 1) {
        CHECK(mem3.blocked[0].failures == 3);
        CHECK(mem3.blocked[0].since != "2026-12-29T00:00:00Z");
        const long long retry = epoch_from_iso(mem3.blocked[0].retry_after);
        const long long now3 = epoch_from_iso(iso_utc_now());
        CHECK(retry - now3 > 12 * 3600 - 120 && retry - now3 <= 12 * 3600);
    }
    CHECK(block_active(mem3, "fix_docs_links", "README.md"));
    CHECK(mem3.cycles == 3);
    obs = observe(options);
    CHECK(decide(obs, options).empty());
    const CycleReport idle = run_cycle(options);
    CHECK(!idle.chosen.has_value());
    CHECK(idle.report_line.find("agent: nothing to do") == 0);
    CHECK(idle.result.detail == "nothing to do");
    const Memory idle_memory = load_memory(options.memory_path);
    CHECK(idle_memory.cycles == 4);
    CHECK(idle_memory.last_observation.top == "nothing to do");
    CHECK(idle_memory.last_observation.checks == 18);
    CHECK(idle_memory.last_observation.failed == 2);
}

TEST(agent_readme_flags_check_and_fix) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* flags = agent_check(obs, "readme_flags");
    CHECK(flags && flags->ok);
    if (flags) CHECK(flags->detail.find("CLI flags in the README command block") != std::string::npos);

    const std::string original = agent_read(repo.root / "README.md");
    std::string readme = original;
    const size_t line_start = readme.find("caesium.exe --agent-cooldown");
    CHECK(line_start != std::string::npos);
    if (line_start != std::string::npos) {
        const size_t line_end = readme.find('\n', line_start);
        CHECK(line_end != std::string::npos);
        readme.erase(line_start, line_end - line_start + 1);
    }
    agent_write(repo.root / "README.md", readme);

    obs = observe(options);
    flags = agent_check(obs, "readme_flags");
    CHECK(flags && !flags->ok);
    if (flags) {
        CHECK(flags->detail.find("missing from README command block: --agent-cooldown") !=
              std::string::npos);
    }
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].kind == "fix_readme_flags");
        CHECK(candidates[0].context == "README CLI");
        CHECK(std::fabs(candidates[0].score - 0.72 * 0.625) < 1e-9);
    }
    ActionOptions dry = options;
    dry.dry_run = true;
    ActionResult dry_result = act(candidates[0], dry);
    CHECK(dry_result.ok && dry_result.changed);
    CHECK(dry_result.detail.find("dry run") == 0);
    CHECK(agent_read(repo.root / "README.md") == readme);

    ActionResult result = act(candidates[0], options);
    CHECK(result.ok && result.changed);
    CHECK(result.detail.find("added --agent-cooldown") != std::string::npos);
    CHECK(agent_read(repo.root / "README.md") == original);
    result = act(candidates[0], options);
    CHECK(result.ok && !result.changed);
    obs = observe(options);
    flags = agent_check(obs, "readme_flags");
    CHECK(flags && flags->ok);
}

TEST(agent_workflows_pinned_and_sharper_memory_check) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* pinned = agent_check(obs, "workflows_pinned");
    CHECK(pinned && pinned->ok);
    if (pinned) CHECK(pinned->detail.find("pinned actions") != std::string::npos);

    const agent_fs::path ci_path = repo.root / ".github" / "workflows" / "ci.yml";
    const std::string ci_original = agent_read(ci_path);
    std::string ci = ci_original;
    const size_t at = ci.find("@3d3c42e5aac5ba805825da76410c181273ba90b1");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) ci.replace(at + 1, 40, "v7");
    agent_write(ci_path, ci);
    obs = observe(options);
    pinned = agent_check(obs, "workflows_pinned");
    CHECK(pinned && !pinned->ok);
    if (pinned) CHECK(pinned->detail.find("ci.yml uses actions/checkout@v7") != std::string::npos);
    agent_write(ci_path, ci_original);
    obs = observe(options);
    pinned = agent_check(obs, "workflows_pinned");
    CHECK(pinned && pinned->ok);

    Memory memory;
    memory.stats["verify_repo"] = Stat{2, 0, 2, 0, "2026-12-29T20:00:00Z"};
    memory.contexts["verify_repo"]["repo"] = Stat{2, 0, 2, 0, "2026-12-29T20:00:00Z"};
    Blocked bad_retry;
    bad_retry.kind = "verify_repo";
    bad_retry.context = "repo";
    bad_retry.failures = 2;
    bad_retry.since = "2026-12-29T20:00:00Z";
    bad_retry.retry_after = "tomorrow";
    memory.blocked.push_back(bad_retry);
    CHECK(save_memory(options.memory_path, memory, error));
    obs = observe(options);
    const Check* mem_check = agent_check(obs, "memory");
    CHECK(mem_check && !mem_check->ok);
    if (mem_check) CHECK(mem_check->detail.find("invalid retry_after") != std::string::npos);

    memory.blocked.clear();
    memory.contexts["verify_repo"]["repo"] = Stat{5, 0, 5, 0, "2026-12-29T20:00:00Z"};
    CHECK(save_memory(options.memory_path, memory, error));
    obs = observe(options);
    mem_check = agent_check(obs, "memory");
    CHECK(mem_check && !mem_check->ok);
    if (mem_check) CHECK(mem_check->detail.find("exceed kind tries") != std::string::npos);

    memory.contexts.clear();
    memory.contexts["fix_docs_index"]["README docs"] = Stat{0, 0, 0, 0, ""};
    CHECK(save_memory(options.memory_path, memory, error));
    obs = observe(options);
    mem_check = agent_check(obs, "memory");
    CHECK(mem_check && !mem_check->ok);
    if (mem_check) CHECK(mem_check->detail.find("no kind stats") != std::string::npos);

    memory.contexts.clear();
    memory.history.push_back({"", "verify_repo", "repo", 0.2, true, "ok"});
    CHECK(save_memory(options.memory_path, memory, error));
    obs = observe(options);
    mem_check = agent_check(obs, "memory");
    CHECK(mem_check && !mem_check->ok);
    if (mem_check) CHECK(mem_check->detail.find("history entry is missing") != std::string::npos);
}

TEST(agent_stale_blocks_and_idle_cycle) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    Memory memory;
    memory.stats["fix_docs_index"] = Stat{0, 2, 2, 2, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_docs_index"]["README docs"] = Stat{0, 2, 2, 2, "2026-12-29T20:00:00Z"};
    Blocked stale;
    stale.kind = "fix_docs_index";
    stale.context = "README docs";
    stale.failures = 2;
    stale.since = iso_utc_now();
    stale.retry_after = iso_utc_from_epoch(epoch_from_iso(stale.since) + 6 * 3600);
    memory.blocked.push_back(stale);
    CHECK(save_memory(options.memory_path, memory, error));

    Observation obs = observe(options);
    for (const auto& check : obs.checks) {
        if (!check.ok) std::cerr << "  check " << check.name << ": " << check.detail << "\n";
        CHECK(check.ok);
    }
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    if (candidates.size() == 2) {
        CHECK(candidates[0].kind == "clear_stale_blocks");
        CHECK(candidates[0].context == "blocked");
        CHECK(std::fabs(candidates[0].score - 0.45 * 0.625) < 1e-9);
        CHECK(candidates[1].kind == "verify_repo");
    }
    ActionOptions dry = options;
    dry.dry_run = true;
    const CycleReport dry_report = run_cycle(dry);
    CHECK(dry_report.chosen.has_value());
    if (dry_report.chosen) CHECK(dry_report.chosen->kind == "clear_stale_blocks");
    CHECK(dry_report.result.ok && dry_report.result.changed);
    CHECK(dry_report.result.detail.find("dry run") == 0);
    CHECK(load_memory(options.memory_path).blocked.size() == 1);
    CHECK(load_memory(options.memory_path).cycles == 0);

    const CycleReport report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "clear_stale_blocks");
    CHECK(report.result.ok && report.result.changed);
    CHECK(report.result.detail.find("cleared 1 stale blocked action(s): fix_docs_index (README docs)") !=
          std::string::npos);
    Memory after = load_memory(options.memory_path);
    CHECK(after.blocked.empty());
    CHECK(after.cycles == 1);
    CHECK(after.last_observation.top == "clear_stale_blocks:blocked");
    CHECK(after.last_observation.checks == 18 && after.last_observation.passed == 18);
    CHECK(after.stats["clear_stale_blocks"].wins == 1);

    const CycleReport next = run_cycle(options);
    CHECK(next.chosen.has_value());
    if (next.chosen) CHECK(next.chosen->kind == "verify_repo");
    after = load_memory(options.memory_path);
    CHECK(after.cycles == 2);
    CHECK(after.last_observation.top == "verify_repo:repo");
    const StatusSummary st = status(options);
    CHECK(st.cycles == 2);
    CHECK(st.last_observation.top == "verify_repo:repo");
    CHECK(st.last_observation.checks == 18 && st.last_observation.passed == 18);
    CHECK(st.learned.count("verify_repo") == 1);
    CHECK(st.recent.count("verify_repo") == 1);
}

TEST(agent_backoff_context_recency_and_git_head) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;

    CHECK(cooldown_for_failures(2) == 6 * 3600);
    CHECK(cooldown_for_failures(3) == 12 * 3600);
    CHECK(cooldown_for_failures(4) == 24 * 3600);
    CHECK(cooldown_for_failures(5) == 48 * 3600);
    CHECK(cooldown_for_failures(9) == 48 * 3600);
    CHECK(cooldown_for_failures(2, 60) == 60);
    CHECK(cooldown_for_failures(4, 60) == 240);
    CHECK(std::fabs(explore_factor(2) - kExploreFactor) < 1e-9);
    CHECK(std::fabs(explore_factor(3) - 0.48) < 1e-9);
    CHECK(std::fabs(explore_factor(4) - 0.384) < 1e-9);
    CHECK(std::fabs(explore_factor(9) - 0.384) < 1e-9);

    Memory memory;
    memory.stats["fix_docs_links"] = Stat{6, 4, 10, 4, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_docs_links"]["README.md"] = Stat{6, 4, 10, 4, "2026-12-29T20:00:00Z"};
    for (int i = 0; i < 6; ++i) {
        memory.history.push_back(
            {"2026-12-29T10:00:00Z", "fix_docs_links", "README.md", 0.4, true, "fixed"});
    }
    for (int i = 0; i < 4; ++i) {
        memory.history.push_back(
            {"2026-12-29T20:00:00Z", "fix_docs_links", "README.md", 0.4, false, "cannot resolve"});
    }
    const double c_rate = context_rate(memory, "fix_docs_links", "README.md");
    const double c_recent = context_recent_rate(memory, "fix_docs_links", "README.md");
    CHECK(std::fabs(c_rate - 7.0 / 12.0) < 1e-9);
    CHECK(c_recent < c_rate);
    CHECK(std::fabs(streak_factor(memory, "fix_docs_links", "README.md") - 0.84) < 1e-9);
    const double expected = (0.35 * kind_rate(memory, "fix_docs_links") +
                             0.20 * recent_rate(memory, "fix_docs_links") +
                             0.30 * c_rate + 0.15 * c_recent) *
                            streak_factor(memory, "fix_docs_links", "README.md");
    CHECK(std::fabs(learned_rate(memory, "fix_docs_links", "README.md") - expected) < 1e-6);
    CHECK(context_recent_rate(memory, "fix_docs_links", "other.md") ==
          context_rate(memory, "fix_docs_links", "other.md"));

    Memory one_loss;
    one_loss.stats["fix_docs_links"] = Stat{3, 1, 4, 1, "2026-12-29T20:00:00Z"};
    one_loss.contexts["fix_docs_links"]["README.md"] = Stat{3, 1, 4, 1, "2026-12-29T20:00:00Z"};
    CHECK(std::fabs(streak_factor(one_loss, "fix_docs_links", "README.md") - 0.92) < 1e-9);
    CHECK(streak_factor(Memory{}, "fix_docs_links", "README.md") == 1.0);

    ActionOptions fast = options;
    fast.cooldown_seconds = 3600;
    Candidate candidate;
    candidate.kind = "fix_docs_links";
    candidate.context = "README.md";
    candidate.title = "fix broken docs links in README.md";
    candidate.score = 0.4;
    learn(candidate, {false, false, "nope"}, fast);
    learn(candidate, {false, false, "nope"}, fast);
    const Memory blocked = load_memory(options.memory_path);
    CHECK(blocked.blocked.size() == 1);
    if (blocked.blocked.size() == 1) {
        const long long retry = epoch_from_iso(blocked.blocked[0].retry_after);
        const long long now = epoch_from_iso(iso_utc_now());
        CHECK(retry - now > 3500 && retry - now <= 3600);
    }
    learn(candidate, {false, false, "nope"}, fast);
    const Memory blocked3 = load_memory(options.memory_path);
    CHECK(blocked3.blocked.size() == 1);
    if (blocked3.blocked.size() == 1) {
        CHECK(blocked3.blocked[0].failures == 3);
        const long long retry = epoch_from_iso(blocked3.blocked[0].retry_after);
        const long long now = epoch_from_iso(iso_utc_now());
        CHECK(retry - now > 7100 && retry - now <= 7200);
    }
    CHECK(blocked_failures(blocked3, "fix_docs_links", "README.md") == 3);
    CHECK(blocked_failures(blocked3, "fix_docs_links", "other.md") == 0);

    Memory expired = blocked3;
    expired.blocked[0].retry_after = iso_utc_from_epoch(epoch_from_iso(iso_utc_now()) - 10);
    CHECK(save_memory(options.memory_path, expired, error));
    Observation link_obs;
    link_obs.version = version();
    link_obs.checks = {{"docs_links", false, "broken: README.md -> missing.md"}};
    const auto retry_candidates = decide(link_obs, options);
    CHECK(retry_candidates.size() == 1);
    if (retry_candidates.size() == 1) {
        CHECK(retry_candidates[0].kind == "fix_docs_links");
        CHECK(retry_candidates[0].explore);
        const double rate = learned_rate(expired, "fix_docs_links", "README.md");
        CHECK(std::fabs(retry_candidates[0].score -
                        0.78 * explore_factor(3) * (0.25 + 0.75 * rate)) < 1e-6);
    }

    agent_fs::create_directories(repo.root / ".git" / "refs" / "heads");
    agent_write(repo.root / ".git" / "HEAD", "ref: refs/heads/main\n");
    agent_write(repo.root / ".git" / "refs" / "heads" / "main",
                "447e7fb18927c75cd09e81d26d5a2ce39755bac9\n");
    Observation obs = observe(options);
    CHECK(obs.git == "main @ 447e7fb1");
    const auto oj = json::parse(observation_json(obs), error);
    CHECK(oj.has_value());
    if (oj) CHECK(oj->find("git") && oj->find("git")->as_string() == "main @ 447e7fb1");
    agent_write(repo.root / ".git" / "HEAD",
                "abcdef1234567890abcdef1234567890abcdef12\n");
    obs = observe(options);
    CHECK(obs.git == "detached @ abcdef12");
    agent_fs::remove_all(repo.root / ".git");
}

TEST(agent_docs_anchors_check_and_fix) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* anchors = agent_check(obs, "docs_anchors");
    CHECK(anchors && anchors->ok);
    if (anchors) CHECK(anchors->detail.find("anchors resolve in") != std::string::npos);

    std::string readme = agent_read(repo.root / "README.md");
    readme = agent_replace(readme, "[Repo agent](#repo-agent)", "[Repo agent](#Repo-Agent)");
    CHECK(readme.find("[Repo agent](#Repo-Agent)") != std::string::npos);
    agent_write(repo.root / "README.md", readme);
    std::string build = agent_read(repo.root / "docs" / "BUILD.md");
    build += "\nSee the [agent section](../README.md#Repo-Agent).\n";
    agent_write(repo.root / "docs" / "BUILD.md", build);

    obs = observe(options);
    anchors = agent_check(obs, "docs_anchors");
    CHECK(anchors && !anchors->ok);
    if (anchors) {
        CHECK(anchors->detail.find("broken: README.md -> #Repo-Agent") != std::string::npos);
        CHECK(anchors->detail.find("docs/BUILD.md -> ../README.md#Repo-Agent") != std::string::npos);
    }
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    Candidate readme_cand;
    Candidate build_cand;
    for (const Candidate& item : candidates) {
        if (item.context == "README.md") readme_cand = item;
        if (item.context == "docs/BUILD.md") build_cand = item;
    }
    CHECK(readme_cand.kind == "fix_docs_anchors" && build_cand.kind == "fix_docs_anchors");
    CHECK(readme_cand.reason.find("#Repo-Agent") != std::string::npos);
    CHECK(std::fabs(readme_cand.score - 0.76 * 0.625) < 1e-9);

    const std::string readme_before = agent_read(repo.root / "README.md");
    ActionOptions dry = options;
    dry.dry_run = true;
    ActionResult dry_result = act(readme_cand, dry);
    CHECK(dry_result.ok && dry_result.changed);
    CHECK(dry_result.detail.find("dry run: would fix README.md -> #repo-agent") !=
          std::string::npos);
    CHECK(agent_read(repo.root / "README.md") == readme_before);

    ActionResult result = act(readme_cand, options);
    CHECK(result.ok && result.changed);
    CHECK(result.detail.find("fixed README.md -> #repo-agent") != std::string::npos);
    CHECK(agent_read(repo.root / "README.md").find("[Repo agent](#repo-agent)") !=
          std::string::npos);
    result = act(readme_cand, options);
    CHECK(result.ok && !result.changed);
    CHECK(result.detail.find("already resolve") != std::string::npos);

    result = act(build_cand, options);
    CHECK(result.ok && result.changed);
    CHECK(agent_read(repo.root / "docs" / "BUILD.md").find("[agent section](../README.md#repo-agent)") !=
          std::string::npos);
    obs = observe(options);
    anchors = agent_check(obs, "docs_anchors");
    CHECK(anchors && anchors->ok);
    if (anchors) CHECK(anchors->detail.find("3 anchors resolve in 3 docs") != std::string::npos);

    // An anchor with no matching heading fails honestly and blocks the file
    // after two failures.
    readme = agent_read(repo.root / "README.md");
    readme += "\nSee [nowhere](#missing-heading).\n";
    agent_write(repo.root / "README.md", readme);
    obs = observe(options);
    anchors = agent_check(obs, "docs_anchors");
    CHECK(anchors && !anchors->ok);
    if (anchors) {
        CHECK(anchors->detail.find("broken: README.md -> #missing-heading") != std::string::npos);
    }
    candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].kind == "fix_docs_anchors");
        CHECK(candidates[0].context == "README.md");
        result = act(candidates[0], options);
        CHECK(!result.ok);
        CHECK(result.detail.find("cannot resolve README.md -> #missing-heading") !=
              std::string::npos);
        learn(candidates[0], result, options);
        result = act(candidates[0], options);
        CHECK(!result.ok);
        const MemorySummary summary = learn(candidates[0], result, options);
        CHECK(summary.blocked.size() == 1);
        CHECK(is_blocked(load_memory(options.memory_path), "fix_docs_anchors", "README.md"));
        obs = observe(options);
        CHECK(decide(obs, options).empty());
    }
}

TEST(agent_release_inputs_render_refs_and_slowest_check) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* inputs = agent_check(obs, "release_inputs");
    CHECK(inputs && inputs->ok);
    if (inputs) CHECK(inputs->detail.find("release inputs present") != std::string::npos);
    const Check* renders = agent_check(obs, "render_refs");
    CHECK(renders && renders->ok);
    if (renders) {
        CHECK(renders->detail.find("named renders exist in docs/renders") != std::string::npos);
    }
    CHECK(!obs.slowest_check.empty());
    CHECK(obs.slowest_check_ms >= 0);
    const auto oj = json::parse(observation_json(obs), error);
    CHECK(oj.has_value());
    if (oj) {
        CHECK(oj->find("slowest_check") && oj->find("slowest_check_ms"));
        CHECK(oj->find("slowest_check")->as_string() == obs.slowest_check);
        CHECK(oj->find("slowest_check_ms")->as_number() >= 0.0);
    }

    const agent_fs::path run_vbs = repo.root / "scripts" / "installer" / "run.vbs";
    const std::string run_vbs_text = agent_read(run_vbs);
    CHECK(!run_vbs_text.empty());
    std::error_code remove_ec;
    agent_fs::remove(run_vbs, remove_ec);
    CHECK(!remove_ec);
    obs = observe(options);
    inputs = agent_check(obs, "release_inputs");
    CHECK(inputs && !inputs->ok);
    if (inputs) {
        CHECK(inputs->detail.find("missing: scripts/installer/run.vbs") != std::string::npos);
    }
    agent_write(run_vbs, run_vbs_text);
    obs = observe(options);
    inputs = agent_check(obs, "release_inputs");
    CHECK(inputs && inputs->ok);

    const agent_fs::path build_path = repo.root / "docs" / "BUILD.md";
    const std::string build_original = agent_read(build_path);
    std::string build = agent_replace(build_original, "`-tips`", "`-notreal`");
    CHECK(build != build_original);
    agent_write(build_path, build);
    obs = observe(options);
    renders = agent_check(obs, "render_refs");
    CHECK(renders && !renders->ok);
    if (renders) {
        CHECK(renders->detail.find("missing from docs/renders: -notreal") != std::string::npos);
    }
    agent_write(build_path, build_original);
    obs = observe(options);
    renders = agent_check(obs, "render_refs");
    CHECK(renders && renders->ok);
}

TEST(agent_streak_penalty_and_close_second_explore) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;

    Memory memory;
    memory.stats["fix_readme_render_count"] = Stat{8, 0, 8, 0, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_readme_render_count"]["docs/renders"] =
        Stat{8, 0, 8, 0, "2026-12-29T20:00:00Z"};
    memory.stats["fix_docs_index"] = Stat{8, 0, 8, 0, "2026-12-29T20:00:00Z"};
    memory.contexts["fix_docs_index"]["README docs"] = Stat{8, 0, 8, 0, "2026-12-29T20:00:00Z"};
    memory.cycles = 4;

    std::error_code remove_ec;
    agent_fs::remove(repo.root / "docs" / "renders" / "caesium-1024x768.png", remove_ec);
    CHECK(!remove_ec);
    agent_write(repo.root / "docs" / "research" / "round-0.133.0.md",
                "# Round 0.133.0 - Test round\n");

    CHECK(save_memory(options.memory_path, memory, error));
    Observation obs = observe(options);
    CHECK(agent_check(obs, "render_count") && !agent_check(obs, "render_count")->ok);
    CHECK(agent_check(obs, "docs_index") && !agent_check(obs, "docs_index")->ok);
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    if (candidates.size() == 2) {
        CHECK(candidates[0].kind == "fix_docs_index");
        CHECK(candidates[0].explore);
        CHECK(candidates[0].reason.find("exploring a close second action to learn") !=
              std::string::npos);
        CHECK(candidates[1].kind == "fix_readme_render_count");
        CHECK(!candidates[1].explore);
    }

    memory.cycles = 5;
    CHECK(save_memory(options.memory_path, memory, error));
    candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    if (candidates.size() == 2) {
        CHECK(candidates[0].kind == "fix_readme_render_count");
        CHECK(!candidates[0].explore);
        CHECK(candidates[1].kind == "fix_docs_index");
    }

    memory.cycles = 4;
    CHECK(save_memory(options.memory_path, memory, error));
    const CycleReport report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) {
        CHECK(report.chosen->kind == "fix_docs_index");
        CHECK(report.chosen->explore);
    }
    CHECK(report.result.ok && report.result.changed);
    CHECK(report.report_line.find("agent: update the README round docs index") == 0);
    const Memory after = load_memory(options.memory_path);
    CHECK(after.cycles == 5);
    CHECK(after.last_observation.top == "fix_docs_index:README docs");
    CHECK(after.last_observation.checks == 18 && after.last_observation.passed == 16);
}

TEST(agent_doc_paths_check_and_fix) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    Observation obs = observe(options);
    const Check* paths = agent_check(obs, "doc_paths");
    CHECK(paths && paths->ok);
    if (paths) CHECK(paths->detail.find("doc paths exist") != std::string::npos);

    std::string readme = agent_read(repo.root / "README.md");
    readme = agent_replace(readme, "`docs/BUILD.md`", "`docs/old/BUILD.md`");
    CHECK(readme.find("`docs/old/BUILD.md`") != std::string::npos);
    agent_write(repo.root / "README.md", readme);
    std::string build = agent_read(repo.root / "docs" / "BUILD.md");
    build = agent_replace(build, "`scripts/make-installer.ps1`",
                          "`scripts/tools/make-installer.ps1`");
    CHECK(build.find("`scripts/tools/make-installer.ps1`") != std::string::npos);
    agent_write(repo.root / "docs" / "BUILD.md", build);

    obs = observe(options);
    paths = agent_check(obs, "doc_paths");
    CHECK(paths && !paths->ok);
    if (paths) {
        CHECK(paths->detail.find("broken: README.md -> docs/old/BUILD.md") != std::string::npos);
        CHECK(paths->detail.find("docs/BUILD.md -> scripts/tools/make-installer.ps1") !=
              std::string::npos);
    }
    auto candidates = decide(obs, options);
    CHECK(candidates.size() == 2);
    Candidate readme_cand;
    Candidate build_cand;
    for (const Candidate& item : candidates) {
        if (item.context == "README.md") readme_cand = item;
        if (item.context == "docs/BUILD.md") build_cand = item;
    }
    CHECK(readme_cand.kind == "fix_docs_paths" && build_cand.kind == "fix_docs_paths");
    CHECK(readme_cand.reason.find("docs/old/BUILD.md") != std::string::npos);
    CHECK(std::fabs(readme_cand.score - 0.74 * 0.625) < 1e-9);
    CHECK(candidates[0].kind == "fix_docs_paths" && candidates[0].context == "README.md");

    const std::string readme_before = agent_read(repo.root / "README.md");
    ActionOptions dry = options;
    dry.dry_run = true;
    ActionResult dry_result = act(readme_cand, dry);
    CHECK(dry_result.ok && dry_result.changed);
    CHECK(dry_result.detail.find("dry run: would fix README.md -> docs/BUILD.md") !=
          std::string::npos);
    CHECK(agent_read(repo.root / "README.md") == readme_before);

    ActionResult result = act(readme_cand, options);
    CHECK(result.ok && result.changed);
    CHECK(result.detail.find("fixed README.md -> docs/BUILD.md") != std::string::npos);
    CHECK(agent_read(repo.root / "README.md").find("`docs/BUILD.md`") != std::string::npos);
    result = act(readme_cand, options);
    CHECK(result.ok && !result.changed);
    CHECK(result.detail.find("already exist") != std::string::npos);

    result = act(build_cand, options);
    CHECK(result.ok && result.changed);
    CHECK(result.detail.find("fixed docs/BUILD.md -> scripts/make-installer.ps1") !=
          std::string::npos);
    CHECK(agent_read(repo.root / "docs" / "BUILD.md").find("`scripts/make-installer.ps1`") !=
          std::string::npos);
    obs = observe(options);
    paths = agent_check(obs, "doc_paths");
    CHECK(paths && paths->ok);

    // A path whose basename matches nothing fails honestly, blocks that file
    // after two failures, and leaves nothing to decide.
    std::string sunc = agent_read(repo.root / "docs" / "SUNC.md");
    sunc += "\nSee `docs/old/nope-unique.md`.\n";
    agent_write(repo.root / "docs" / "SUNC.md", sunc);
    obs = observe(options);
    paths = agent_check(obs, "doc_paths");
    CHECK(paths && !paths->ok);
    if (paths) {
        CHECK(paths->detail.find("broken: docs/SUNC.md -> docs/old/nope-unique.md") !=
              std::string::npos);
    }
    candidates = decide(obs, options);
    CHECK(candidates.size() == 1);
    if (candidates.size() == 1) {
        CHECK(candidates[0].kind == "fix_docs_paths");
        CHECK(candidates[0].context == "docs/SUNC.md");
        result = act(candidates[0], options);
        CHECK(!result.ok && !result.changed);
        CHECK(result.detail.find("cannot resolve docs/SUNC.md -> docs/old/nope-unique.md") !=
              std::string::npos);
        learn(candidates[0], result, options);
        result = act(candidates[0], options);
        CHECK(!result.ok);
        const MemorySummary summary = learn(candidates[0], result, options);
        CHECK(summary.blocked.size() == 1);
        CHECK(is_blocked(load_memory(options.memory_path), "fix_docs_paths", "docs/SUNC.md"));
        obs = observe(options);
        CHECK(decide(obs, options).empty());
    }
}

TEST(agent_time_aware_recency) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;

    const long long now = 1800000000LL;
    Memory memory;
    memory.stats["fix_docs_links"] = Stat{1, 0, 1, 0, ""};
    memory.contexts["fix_docs_links"]["README.md"] = Stat{1, 0, 1, 0, ""};
    memory.history.push_back({iso_utc_from_epoch(now - kRecencyHalfLifeSeconds),
                              "fix_docs_links", "README.md", 0.4, false, "cannot resolve"});
    // One loss three days old counts half: 1 / (0.5 + 2) = 0.4.
    CHECK(std::fabs(recent_rate(memory, "fix_docs_links", now) - 0.4) < 1e-9);
    CHECK(std::fabs(context_recent_rate(memory, "fix_docs_links", "README.md", now) - 0.4) <
          1e-9);
    // The same loss today counts full: 1 / (1 + 2).
    Memory fresh = memory;
    fresh.history[0].ts = iso_utc_from_epoch(now);
    CHECK(std::fabs(recent_rate(fresh, "fix_docs_links", now) - 1.0 / 3.0) < 1e-9);
    CHECK(std::fabs(context_recent_rate(fresh, "fix_docs_links", "README.md", now) - 1.0 / 3.0) <
          1e-9);
    // A loss thirty days old is almost forgotten: 1 / (0.5^10 + 2).
    Memory old = memory;
    old.history[0].ts = iso_utc_from_epoch(now - 30 * 86400);
    const double old_rate = recent_rate(old, "fix_docs_links", now);
    CHECK(std::fabs(old_rate - 1.0 / (std::pow(0.5, 10.0) + 2.0)) < 1e-9);
    CHECK(old_rate > 0.49 && old_rate < 0.5);
    CHECK(learned_rate(old, "fix_docs_links", "README.md", now) >
          learned_rate(memory, "fix_docs_links", "README.md", now));
    CHECK(learned_rate(memory, "fix_docs_links", "README.md", now) >
          learned_rate(fresh, "fix_docs_links", "README.md", now));
    // A missing or future timestamp keeps the full weight.
    Memory bad_ts = fresh;
    bad_ts.history[0].ts.clear();
    CHECK(std::fabs(recent_rate(bad_ts, "fix_docs_links", now) - 1.0 / 3.0) < 1e-9);
    bad_ts.history[0].ts = iso_utc_from_epoch(now + 3600);
    CHECK(std::fabs(recent_rate(bad_ts, "fix_docs_links", now) - 1.0 / 3.0) < 1e-9);

    // decide scores a fresh loss lower than a month-old loss for the same kind.
    Observation obs;
    obs.version = version();
    obs.checks = {{"docs_links", false, "broken: README.md -> missing.md"}};
    Memory recent_loss;
    recent_loss.stats["fix_docs_links"] = Stat{1, 1, 2, 1, ""};
    recent_loss.contexts["fix_docs_links"]["README.md"] = Stat{1, 1, 2, 1, ""};
    recent_loss.history.push_back(
        {iso_utc_now(), "fix_docs_links", "README.md", 0.4, false, "cannot resolve"});
    Memory old_loss = recent_loss;
    old_loss.history[0].ts =
        iso_utc_from_epoch(epoch_from_iso(iso_utc_now()) - 30 * 86400);
    CHECK(save_memory(options.memory_path, recent_loss, error));
    const auto recent_candidates = decide(obs, options);
    CHECK(save_memory(options.memory_path, old_loss, error));
    const auto old_candidates = decide(obs, options);
    CHECK(recent_candidates.size() == 1 && old_candidates.size() == 1);
    if (recent_candidates.size() == 1 && old_candidates.size() == 1) {
        CHECK(old_candidates[0].kind == "fix_docs_links");
        CHECK(old_candidates[0].score > recent_candidates[0].score);
        const double rate = learned_rate(old_loss, "fix_docs_links", "README.md");
        CHECK(std::fabs(old_candidates[0].score - 0.78 * (0.25 + 0.75 * rate)) < 1e-6);
    }
}

TEST(agent_check_times_and_slowest_in_memory) {
    using namespace cae::agent;
    AgentTempRepo repo;
    ActionOptions options;
    options.repo_root = repo.root_text();
    options.memory_path = repo.memory_text();
    std::string error;
    CHECK(save_memory(options.memory_path, Memory{}, error));

    const Observation obs = observe(options);
    CHECK(obs.checks.size() == 18);
    CHECK(obs.check_times.size() == obs.checks.size());
    long long max_ms = -1;
    std::string max_name;
    for (const auto& [name, ms] : obs.check_times) {
        CHECK(ms >= 0);
        CHECK(agent_check(obs, name) != nullptr);
        if (ms > max_ms) {
            max_ms = ms;
            max_name = name;
        }
    }
    CHECK(!obs.slowest_check.empty());
    CHECK(obs.slowest_check_ms == max_ms);
    CHECK(obs.slowest_check == max_name);
    const auto oj = json::parse(observation_json(obs), error);
    CHECK(oj.has_value());
    if (oj) {
        const auto* times = oj->find("check_times");
        CHECK(times && times->is_object() && times->fields().size() == 18);
        CHECK(oj->find("slowest_check") &&
              oj->find("slowest_check")->as_string() == obs.slowest_check);
        CHECK(oj->find("slowest_check_ms") &&
              oj->find("slowest_check_ms")->as_number() ==
                  static_cast<double>(obs.slowest_check_ms));
    }

    const CycleReport report = run_cycle(options);
    CHECK(report.chosen.has_value());
    if (report.chosen) CHECK(report.chosen->kind == "verify_repo");
    const Memory memory = load_memory(options.memory_path);
    CHECK(memory.last_observation.checks == 18 && memory.last_observation.passed == 18);
    CHECK(memory.last_observation.slowest_check == report.observation.slowest_check);
    CHECK(memory.last_observation.slowest_check_ms == report.observation.slowest_check_ms);
    const std::string raw = agent_read(repo.root / "agent-memory.json");
    CHECK(raw.find("\"slowest_check\"") != std::string::npos);
    CHECK(raw.find("\"slowest_check_ms\"") != std::string::npos);
    const StatusSummary st = status(options);
    CHECK(st.last_observation.slowest_check == memory.last_observation.slowest_check);
    CHECK(st.last_observation.slowest_check_ms == memory.last_observation.slowest_check_ms);
    const auto sj = json::parse(status_json(st), error);
    CHECK(sj.has_value());
    if (sj) {
        const auto* last = sj->find("last_observation");
        CHECK(last && last->find("slowest_check") && last->find("slowest_check_ms"));
        CHECK(last->find("slowest_check")->as_string() == memory.last_observation.slowest_check);
    }

    // Old memory files without the slowest check fields still load cleanly.
    const agent_fs::path old_path = repo.root / "old-memory.json";
    agent_write(old_path,
                R"({"version":1,"cycles":2,"last_observation":{"ts":"2026-12-29T20:00:00Z","version":"0.131.0","checks":17,"passed":17,"failed":0,"duration_ms":900,"top":"verify_repo:repo"},"stats":{},"blocked":[],"history":[]})");
    const Memory old = load_memory(old_path.string());
    CHECK(old.cycles == 2);
    CHECK(old.last_observation.checks == 17);
    CHECK(old.last_observation.top == "verify_repo:repo");
    CHECK(old.last_observation.slowest_check.empty());
    CHECK(old.last_observation.slowest_check_ms == 0);
}
