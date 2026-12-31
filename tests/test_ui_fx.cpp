#include "harness.hpp"

#include "common/json.hpp"
#include "common/scripthub.hpp"
#include "common/settings_io.hpp"
#include "common/update_schedule.hpp"
#include "ui/backup_remind.hpp"
#include "ui/command_palette.hpp"
#include "ui/first_run.hpp"
#include "ui/focus_mode.hpp"
#include "ui/font_zoom.hpp"
#include "ui/line_ruler.hpp"
#include "ui/recent_files.hpp"
#include "ui/session_stats.hpp"
#include "ui/settings_search.hpp"
#include "ui/settings_transfer.hpp"
#include "ui/status_banner.hpp"
#include "ui/tab_pins.hpp"
#include "ui/theme_cycle.hpp"
#include "ui/toast_fx.hpp"
#include "ui/close_guard.hpp"
#include "ui/hub_search.hpp"
#include "ui/hub_sort.hpp"
#include "ui/hub_transfer.hpp"
#include "ui/backup_now.hpp"
#include "ui/log_filter.hpp"
#include "ui/problems_model.hpp"
#include "ui/modal_layout.hpp"
#include "ui/session_export.hpp"
#include "ui/tab_reopen.hpp"
#include "ui/tab_duplicate.hpp"
#include "ui/word_wrap.hpp"
#include "ui/title_uptime.hpp"
#include "ui/toast_history.hpp"
#include "ui/tab_rename.hpp"
#include "ui/hub_clear.hpp"
#include "ui/word_count.hpp"
#include "ui/palette_recents.hpp"
#include "ui/toast_copy.hpp"
#include "ui/session_streak.hpp"
#include "ui/hub_game.hpp"
#include "ui/toast_dismiss.hpp"
#include "ui/wc_popover.hpp"
#include "ui/auto_save.hpp"
#include "ui/session_words.hpp"
#include "ui/zoom_badge.hpp"
#include "ui/update_gate.hpp"
#include "ui/tab_dot.hpp"
#include "ui/close_others.hpp"
#include "ui/recovery.hpp"
#include "ui/search_scope.hpp"
#include "ui/design.hpp"
#include "ui/theme_data.hpp"
#include "ui/agent_panel.hpp"

using namespace cae::ui::fx;
using namespace cae::ui::pins;

TEST(toast_full_opacity_for_most_of_the_life) {
    CHECK(toast_opacity(0, 100, 4000, false) == 1.0f);
    CHECK(toast_opacity(100, 100, 4000, false) == 1.0f);
    // Halfway through the life, and one millisecond before the fade window.
    CHECK(toast_opacity(2100, 100, 4000, false) == 1.0f);
    CHECK(toast_opacity(100 + 4000 - 351, 100, 4000, false) == 1.0f);
}

TEST(toast_fades_only_over_the_final_window) {
    // Start of the fade window: still fully opaque.
    CHECK(toast_opacity(100 + 4000 - 350, 100, 4000, false) == 1.0f);
    // Inside the window the opacity falls monotonically from 1 to 0.
    float previous = 1.0f;
    for (unsigned long long i = 1; i < 350; ++i) {
        const float value = toast_opacity(100 + 4000 - 350 + i, 100, 4000, false);
        CHECK(value <= previous);
        CHECK(value > 0.0f);
        previous = value;
    }
    // At expiry it is gone.
    CHECK(toast_opacity(100 + 4000, 100, 4000, false) == 0.0f);
    CHECK(toast_opacity(100 + 4000 + 999, 100, 4000, false) == 0.0f);
}

TEST(toast_reduce_motion_skips_the_fade) {
    CHECK(toast_opacity(100, 100, 4000, true) == 1.0f);
    CHECK(toast_opacity(100 + 4000 - 1, 100, 4000, true) == 1.0f);
    // Reduce motion never holds a dead toast alive: expiry still clears it.
    CHECK(toast_opacity(100 + 4000, 100, 4000, true) == 1.0f);
}

TEST(toast_zero_ttl_is_never_visible) {
    CHECK(toast_opacity(0, 0, 0, false) == 0.0f);
    CHECK(toast_opacity(10, 0, 0, true) == 1.0f);
}

TEST(toast_fade_respects_short_ttl) {
    // A ttl shorter than the fade window fades over its whole life: it starts
    // easing down immediately and is gone at expiry.
    CHECK(toast_opacity(0, 0, 100, false) == 1.0f);
    const float half = toast_opacity(50, 0, 100, false);
    CHECK(half > 0.0f && half < 1.0f);
    CHECK(toast_opacity(100, 0, 100, false) == 0.0f);
}

#include <limits>

TEST(overlay_opacity_clamps) {
    CHECK(clamp_overlay_opacity(0.75f) == 0.75f);
    CHECK(clamp_overlay_opacity(0.40f) == kOverlayOpacityMin);
    CHECK(clamp_overlay_opacity(1.20f) == kOverlayOpacityMax);
    CHECK(clamp_overlay_opacity(kOverlayOpacityMin) == kOverlayOpacityMin);
    // Junk snaps to the normal opaque menu.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(clamp_overlay_opacity(nan) == kOverlayOpacityMax);
}

TEST(overlay_opacity_percent_round_trips) {
    CHECK(overlay_opacity_percent(1.0f) == 100);
    CHECK(overlay_opacity_percent(0.50f) == 50);
    CHECK(overlay_opacity_percent(0.4f) == 50);
    CHECK(overlay_opacity_percent(1.5f) == 100);
    for (int percent = 50; percent <= 100; ++percent) {
        CHECK(overlay_opacity_percent(overlay_opacity_from_percent(percent)) == percent);
    }
}

TEST(accent_preset_cycle_wraps_through_default) {
    CHECK(accent_preset_next(-1, 8) == 0);
    CHECK(accent_preset_next(0, 8) == 1);
    CHECK(accent_preset_next(6, 8) == 7);
    CHECK(accent_preset_next(7, 8) == -1);
    CHECK(accent_preset_next(-1, 1) == 0);
    CHECK(accent_preset_next(0, 1) == -1);
    // Corrupted state snaps to the default; no presets pins to the default.
    CHECK(accent_preset_next(9, 8) == -1);
    CHECK(accent_preset_next(-3, 8) == -1);
    CHECK(accent_preset_next(0, 0) == -1);
}

TEST(palette_score_ranks_prefix_over_word_start_over_substring) {
    CHECK(palette_score("save settings", "save") == 3);
    CHECK(palette_score("switch theme", "theme") == 2);
    CHECK(palette_score("save settings", "sett") == 2);
    CHECK(palette_score("save settings", "ings") == 1);
    CHECK(palette_score("save settings", "nosuch") == -1);
    // An empty query matches everything neutrally so the palette opens on the
    // full list in its natural order.
    CHECK(palette_score("anything", "") == 0);
    // Matching is case-insensitive, done on already-lowercased inputs.
    CHECK(palette_score(palette_lower("Switch Theme: Carbon"), palette_lower("switch")) == 3);
}

TEST(palette_matches_filter_and_rank) {
    const std::vector<CommandEntry> entries = {
        {"switch theme: carbon", "skin", "theme:carbon"},
        {"toggle rgb cycling", "accent", "toggle_rgb"},
        {"check for updates...", "current version", "updates"},
        {"save settings", "settings.json", "save_settings"},
        {"go to tab: settings.lua", "tab 2", "tab:1"},
    };
    // Empty query keeps the natural order and caps at max_shown.
    const std::vector<int> all = command_palette_matches(entries, "", 3);
    CHECK(all.size() == 3);
    CHECK(all[0] == 0);
    CHECK(all[1] == 1);
    CHECK(all[2] == 2);
    // "the" only prefixes the theme row.
    const std::vector<int> theme = command_palette_matches(entries, "the", 10);
    CHECK(theme.size() == 1);
    CHECK(entries[static_cast<size_t>(theme[0])].command == "theme:carbon");
    // "tab" matches only the tab row, over label or detail.
    const std::vector<int> tab = command_palette_matches(entries, "tab", 10);
    CHECK(tab.size() == 1);
    CHECK(entries[static_cast<size_t>(tab[0])].command == "tab:1");
    // Detail-only matches rank with their detail score.
    const std::vector<int> json = command_palette_matches(entries, "json", 10);
    CHECK(json.size() == 1);
    CHECK(entries[static_cast<size_t>(json[0])].command == "save_settings");
    // A word-start match outranks a plain substring match.
    const std::vector<CommandEntry> ranked = {
        {"unsave", "", "a"}, {"save", "", "b"},
    };
    const std::vector<int> save = command_palette_matches(ranked, "sav", 10);
    CHECK(save.size() == 2);
    CHECK(save[0] == 1);
    CHECK(save[1] == 0);
    // Ties keep the original order (stable sort).
    const std::vector<CommandEntry> tied = {{"save a", "", "a"}, {"save b", "", "b"}};
    const std::vector<int> tie = command_palette_matches(tied, "save", 10);
    CHECK(tie.size() == 2);
    CHECK(tie[0] == 0);
    CHECK(tie[1] == 1);
    // A non-positive cap returns nothing.
    CHECK(command_palette_matches(entries, "save", 0).empty());
}

TEST(palette_selection_step_wraps_both_ways) {
    CHECK(command_palette_step(0, 5, 1) == 1);
    CHECK(command_palette_step(4, 5, 1) == 0);
    CHECK(command_palette_step(0, 5, -1) == 4);
    CHECK(command_palette_step(0, 5, 5) == 0);
    // Empty and single-row lists pin the selection to zero.
    CHECK(command_palette_step(3, 0, 1) == 0);
    CHECK(command_palette_step(0, 1, 1) == 0);
    CHECK(command_palette_step(0, 1, -1) == 0);
}

TEST(last_tab_restore_clamps) {
    CHECK(clamp_last_tab(2, 5) == 2);
    // Corrupted or oversized values fall back to the first tab.
    CHECK(clamp_last_tab(-1, 5) == 0);
    CHECK(clamp_last_tab(5, 5) == 0);
    CHECK(clamp_last_tab(999, 5) == 0);
    // No tabs means no tab.
    CHECK(clamp_last_tab(0, 0) == -1);
    CHECK(clamp_last_tab(3, 0) == -1);
}

// ---------------------------------------------------------------------------
// Degraded-core banner

TEST(degraded_banner_shows_only_while_the_core_reports_an_error) {
    DegradedBanner banner;
    CHECK(!degraded_banner_visible(banner));
    degraded_banner_report(banner, "core init failed: offsets stale");
    CHECK(degraded_banner_visible(banner));
    // A healthy report (empty error) clears the strip.
    degraded_banner_report(banner, std::string());
    CHECK(!degraded_banner_visible(banner));
    CHECK(banner.message.empty());
}

TEST(degraded_banner_dismiss_covers_one_message_per_session) {
    DegradedBanner banner;
    degraded_banner_report(banner, "offsets stale");
    degraded_banner_dismiss(banner);
    CHECK(!degraded_banner_visible(banner));
    // The same message again does not fight the dismiss.
    degraded_banner_report(banner, "offsets stale");
    CHECK(!degraded_banner_visible(banner));
    // A different message re-opens the strip: the dismiss covered one message.
    degraded_banner_report(banner, "pipe degraded");
    CHECK(degraded_banner_visible(banner));
    CHECK(banner.message == "pipe degraded");
    // Dismissing again hides it; state is session-only, nothing persisted.
    degraded_banner_dismiss(banner);
    CHECK(!degraded_banner_visible(banner));
}

TEST(degraded_banner_report_repeating_the_healthy_state_keeps_seen) {
    DegradedBanner banner;
    degraded_banner_report(banner, "boom");
    degraded_banner_dismiss(banner);
    degraded_banner_report(banner, std::string());
    degraded_banner_report(banner, std::string());
    // Returning to the same error after a recovery re-opens the strip: the
    // seen message changed twice since the dismiss.
    degraded_banner_report(banner, "boom");
    CHECK(degraded_banner_visible(banner));
}

TEST(banner_appear_eases_in_over_a_short_window) {
    CHECK(banner_appear(0, 0, false) == 0.0f);
    CHECK(banner_appear(100, 100, false) == 0.0f);
    CHECK(banner_appear(100 + kBannerAppearMs, 100, false) == 1.0f);
    CHECK(banner_appear(100 + kBannerAppearMs + 500, 100, false) == 1.0f);
    // Monotonic between zero and one inside the appear window.
    float previous = 0.0f;
    for (unsigned long long i = 1; i <= kBannerAppearMs; ++i) {
        const float value = banner_appear(100 + i, 100, false);
        CHECK(value >= previous);
        CHECK(value <= 1.0f);
        previous = value;
    }
    // Reduce motion skips straight to settled.
    CHECK(banner_appear(100, 100, true) == 1.0f);
    CHECK(banner_appear(101, 100, true) == 1.0f);
}

// ---------------------------------------------------------------------------
// Settings search

TEST(settings_row_visibility_reuses_the_palette_scoring) {
    const std::string query = palette_lower("OPAC");
    CHECK(settings_row_visible(query, {"overlay opacity", "alpha"}));
    CHECK(!settings_row_visible(query, {"autosave", "save"}));
    // The empty query shows every row.
    const std::string empty;
    CHECK(settings_row_visible(empty, {"anything"}));
    CHECK(settings_row_visible(empty, {}));
}

TEST(settings_row_visibility_matches_any_keyword_case_insensitively) {
    const std::string query = palette_lower("Sidebar");
    CHECK(settings_row_visible(query, {"simple mode", "sidebar", "advanced"}));
    const std::string prefix = palette_lower("auto");
    CHECK(settings_row_visible(prefix, {"auto-attach"}));
    CHECK(settings_row_visible(prefix, {"auto-execute"}));
    CHECK(!settings_row_visible(prefix, {"format on save"}));
    // Substring hits count too: "save" is inside "format on save".
    const std::string save = palette_lower("save");
    CHECK(settings_row_visible(save, {"format on save"}));
    CHECK(!settings_row_visible(save, {"font", "size"}));
}

// ---------------------------------------------------------------------------
// Script Hub search: the filter row ranks with the palette scoring

TEST(hub_row_score_reuses_the_palette_scoring) {
    using cae::hub::Entry;
    Entry entry;
    entry.source = "scriptblox";
    entry.title = "Blox Fruits Auto Farm";
    entry.game = "Blox Fruits";
    const std::string blox = palette_lower("blox");   // prefix of title and game
    const std::string farm = palette_lower("farm");   // word start inside the title
    const std::string uto = palette_lower("uto");     // substring inside the title
    const std::string sb = palette_lower("scriptblox");  // prefix of the source
    CHECK(hub_row_score(entry, blox) == 3);
    CHECK(hub_row_score(entry, farm) == 2);
    CHECK(hub_row_score(entry, uto) == 1);
    CHECK(hub_row_score(entry, sb) == 3);
    CHECK(hub_row_score(entry, palette_lower("adopt me")) == -1);
    // An empty query matches neutrally, like the palette.
    CHECK(hub_row_score(entry, std::string()) == 0);
    // Word starts after the punctuation the palette treats as separators.
    CHECK(hub_row_score(entry, palette_lower("fruits")) == 2);
}

TEST(hub_search_rows_filters_gates_and_ranks) {
    using cae::hub::Entry;
    std::vector<Entry> entries;
    Entry a;
    a.source = "roscripts";
    a.id = "a";
    a.title = "Auto Parry";
    a.game = "Blade Ball";
    a.keyless = true;
    Entry b;
    b.source = "scriptblox";
    b.id = "b";
    b.title = "Blade Ball Auto Farm";
    b.game = "Blade Ball";
    Entry c;
    c.source = "roscripts";
    c.id = "c";
    c.title = "Pet Hatch";
    c.game = "Pet Simulator";
    c.keyless = true;
    entries = {a, b, c};

    // An empty query keeps the listing order and shows every row.
    const auto all = hub_search_rows(entries, "", "", false, false, false, {}, {});
    CHECK(all == std::vector<int>({0, 1, 2}));

    // "auto" is a prefix of row 0's title but only a word start of row 1's,
    // so the prefix ranks first; row 2 never matches and is dropped.
    const auto auto_rows = hub_search_rows(entries, "auto", "", false, false, false, {}, {});
    CHECK(auto_rows == std::vector<int>({0, 1}));

    // A game query ranks rows whose game starts with it above the rest.
    const auto pet = hub_search_rows(entries, "pet", "", false, false, false, {}, {});
    CHECK(pet == std::vector<int>({2}));

    // "ball" is a substring inside both Blade Ball rows: listing order wins
    // the tie, the non-matching row is hidden.
    const auto ball = hub_search_rows(entries, "ball", "", false, false, false, {}, {});
    CHECK(ball == std::vector<int>({0, 1}));

    // The hub's own gates still apply on top of the ranking.
    const auto keyless = hub_search_rows(entries, "", "", true, false, false, {}, {});
    CHECK(keyless == std::vector<int>({0, 2}));
    const auto roscripts = hub_search_rows(entries, "", "roscripts", false, false, false, {}, {});
    CHECK(roscripts == std::vector<int>({0, 2}));
    const std::vector<std::string> favorites = {"scriptblox:b"};
    const auto favs = hub_search_rows(entries, "", "", false, true, false, favorites, {});
    CHECK(favs == std::vector<int>({1}));
    const std::vector<std::string> recent = {"roscripts:a", "roscripts:c"};
    const auto recent_rows = hub_search_rows(entries, "", "", false, false, true, {}, recent);
    CHECK(recent_rows == std::vector<int>({0, 2}));

    // No row matches: the muted "no scripts match" row draws instead.
    const auto none = hub_search_rows(entries, "adopt me", "", false, false, false, {}, {});
    CHECK(none.empty());
}

// --- 0.68.0: keyboard-first hub selection (ui/hub_search.hpp) ---------------

TEST(hub_selection_move_on_an_empty_list_is_always_unset) {
    CHECK(hub_selection_move(-1, 0, 1) == -1);
    CHECK(hub_selection_move(-1, 0, -1) == -1);
    CHECK(hub_selection_move(-1, 0, 0) == -1);
    // A stale selection over an empty result list collapses to unset.
    CHECK(hub_selection_move(3, 0, 0) == -1);
}

TEST(hub_selection_move_clamps_out_of_range_selections) {
    // A filter shrunk the list under the selection: delta 0 clamps without
    // moving, an unset selection stays unset until a key moves it.
    CHECK(hub_selection_move(7, 4, 0) == 3);
    CHECK(hub_selection_move(2, 4, 0) == 2);
    CHECK(hub_selection_move(-1, 4, 0) == -1);
    // Re-entering a shrunk list comes in at the nearest end of the movement.
    CHECK(hub_selection_move(9, 4, 1) == 0);
    CHECK(hub_selection_move(9, 4, -1) == 3);
}

TEST(hub_selection_move_wraps_and_steps) {
    CHECK(hub_selection_move(-1, 4, 1) == 0);   // first Down lands on row 0
    CHECK(hub_selection_move(0, 4, 1) == 1);
    CHECK(hub_selection_move(3, 4, 1) == 0);    // Down from the last wraps up
    CHECK(hub_selection_move(0, 4, -1) == 3);   // Up from the first wraps down
    CHECK(hub_selection_move(2, 4, -1) == 1);
    // Larger steps land modulo the count, the same wrap rule.
    CHECK(hub_selection_move(1, 4, 6) == 3);
    CHECK(hub_selection_move(1, 4, -5) == 0);
}

// --- 0.68.0: toast history ring (ui/toast_history.hpp) ----------------------

TEST(toast_history_keeps_the_last_fifty_and_drops_the_oldest) {
    ToastHistory ring;
    for (int i = 0; i < 60; ++i) {
        ring.push("12:00:0" + std::to_string(i % 10), "info", "toast " + std::to_string(i));
    }
    CHECK(ring.size() == kToastHistoryMax);
    const auto rows = ring.snapshot();
    CHECK(rows.size() == 50);
    // Oldest first: toast 10 fell off the front, toast 59 is the newest tail.
    CHECK(rows.front().text == "toast 10");
    CHECK(rows.back().text == "toast 59");
}

TEST(toast_history_keeps_time_kind_and_text_and_clears) {
    ToastHistory ring;
    ring.push("12:03:41", "success", "theme \xc2\xb7 carbon");
    ring.push("12:04:19", "error", "run failed: attempt to index nil");
    const auto rows = ring.snapshot();
    CHECK(rows.size() == 2);
    CHECK(rows[0].time == "12:03:41" && rows[0].kind == "success");
    CHECK(rows[1].kind == "error" && rows[1].text == "run failed: attempt to index nil");
    ring.clear();
    CHECK(ring.size() == 0);
    CHECK(ring.snapshot().empty());
}

TEST(toast_history_clear_button_in_the_viewer_forgets_everything) {
    ToastHistory ring;
    ring.push("12:00:00", "info", "one");
    ring.push("12:00:01", "info", "two");
    ring.clear();
    ring.push("12:00:02", "info", "three");
    const auto rows = ring.snapshot();
    CHECK(rows.size() == 1);
    CHECK(rows[0].text == "three");
}

// ---------------------------------------------------------------------------
// Live diagnostics panel and the status-bar uptime clock

#include "ui/diagnostics.hpp"

using namespace cae::ui::fx;

TEST(format_uptime_picks_the_two_largest_units) {
    CHECK(format_uptime(0) == "0s");
    CHECK(format_uptime(999) == "0s");
    CHECK(format_uptime(1000) == "1s");
    CHECK(format_uptime(42'000) == "42s");
    CHECK(format_uptime(60'000) == "1m");
    CHECK(format_uptime(61'000) == "1m 1s");
    CHECK(format_uptime(5 * 60'000 + 5'000) == "5m 5s");
    CHECK(format_uptime(60 * 60'000) == "1h");
    CHECK(format_uptime((60 * 60 + 23 * 60) * 1000ULL) == "1h 23m");
    // Minutes dropped once the hour is alone at the coarse end.
    CHECK(format_uptime((2 * 3600 + 0 * 60 + 40) * 1000ULL) == "2h");
    CHECK(format_uptime((24 * 3600 + 3 * 3600) * 1000ULL) == "1d 3h");
    CHECK(format_uptime(3 * 86'400'000ULL) == "3d");
}

TEST(uptime_status_line_prefixes_up) {
    CHECK(uptime_status_line(83 * 60'000) == "up 1h 23m");
    CHECK(uptime_status_line(30'000) == "up 30s");
}

TEST(init_state_label_waits_ok_then_degrades) {
    CHECK(std::string(init_state_label(false, "")) == "waiting");
    CHECK(std::string(init_state_label(true, "")) == "ok");
    CHECK(std::string(init_state_label(true, "offsets stale")) == "degraded");
    // Waiting wins even if a stale error string lingers in the snapshot.
    CHECK(std::string(init_state_label(false, "boom")) == "waiting");
}

TEST(diagnostics_rows_order_and_degraded_row) {
    DiagSnapshot healthy;
    healthy.has_data = true;
    healthy.pid = "7040";
    healthy.version = "0.68.0";
    healthy.mode = "sandbox";
    healthy.pipe = R"(\.\pipe\caesium-workspace-7040)";
    healthy.uptime_ms = (60 * 60 + 23 * 60 + 7) * 1000ULL + 400;

    const auto rows = diagnostics_rows(healthy);
    CHECK(rows.size() == 6);
    CHECK(rows[0].first == "pid" && rows[0].second == "7040");
    CHECK(rows[1].first == "uptime" && rows[1].second == "1h 23m");
    CHECK(rows[2].first == "mode" && rows[2].second == "sandbox");
    CHECK(rows[3].first == "version" && rows[3].second == "0.68.0");
    CHECK(rows[4].first == "init" && rows[4].second == "ok");
    CHECK(rows[5].first == "pipe");

    DiagSnapshot degraded = healthy;
    degraded.init_error = "core init failed: offsets map is for a newer Roblox build";
    const auto bad = diagnostics_rows(degraded);
    CHECK(bad.size() == 7);
    CHECK(bad[4].first == "init" && bad[4].second == "degraded");
    CHECK(bad[5].first == "init error" && bad[5].second.find("offsets") != std::string::npos);
    // The pipe row stays last, after the error.
    CHECK(bad[6].first == "pipe");

    // No data yet: no rows at all.
    DiagSnapshot empty;
    CHECK(diagnostics_rows(empty).empty());
}

TEST(diagnostics_rows_tolerate_missing_optional_fields) {
    DiagSnapshot bare;
    bare.has_data = true;
    bare.pid = "12";
    const auto rows = diagnostics_rows(bare);
    CHECK(rows.size() == 3);
    CHECK(rows[0].first == "pid");
    CHECK(rows[1].first == "uptime");
    CHECK(rows[2].first == "init" && rows[2].second == "ok");
}

TEST(diagnostics_refresh_line_counts_seconds_and_never) {
    CHECK(diagnostics_refresh_line(false, 0) == "last refresh: never");
    CHECK(diagnostics_refresh_line(true, 0) == "last refresh: just now");
    CHECK(diagnostics_refresh_line(true, 999) == "last refresh: just now");
    CHECK(diagnostics_refresh_line(true, 1400) == "last refresh: 1 s ago");
    CHECK(diagnostics_refresh_line(true, 2 * 60 * 1000) == "last refresh: 120 s ago");
}

// ---------------------------------------------------------------------------
// Activity log

#include "ui/action_log.hpp"

TEST(action_log_ring_keeps_the_newest_200) {
    ActionLog log;
    for (int i = 0; i < 250; ++i) {
        log.push("12:00:00", "info", "event " + std::to_string(i));
    }
    CHECK(log.size() == kActionLogMax);
    const auto rows = log.snapshot();
    CHECK(rows.size() == 200);
    // The oldest kept event is number 50; the newest sits last (ring order).
    CHECK(rows.front().text == "event 50");
    CHECK(rows.back().text == "event 249");
}

TEST(action_log_clear_empties_the_ring) {
    ActionLog log;
    log.push("12:00:00", "error", "boom");
    CHECK(log.size() == 1);
    log.clear();
    CHECK(log.size() == 0);
    CHECK(log.snapshot().empty());
    // The ring still takes events after a clear.
    log.push("12:00:01", "info", "again");
    CHECK(log.size() == 1);
    CHECK(log.snapshot().back().text == "again");
}

TEST(action_log_clock_is_zero_padded) {
    CHECK(format_log_clock(9, 4, 7) == "09:04:07");
    CHECK(format_log_clock(23, 59, 59) == "23:59:59");
    CHECK(format_log_clock(0, 0, 0) == "00:00:00");
}

TEST(action_log_visible_reuses_the_palette_scoring) {
    const std::vector<ActionLogEntry> newest_first = {
        {"12:04:18", "update", "checked for updates"},
        {"12:03:57", "success", "settings saved"},
        {"12:03:41", "info", "theme \xc2\xb7 carbon"},
        {"12:03:02", "success", "attached to pid 7040"},
    };
    // Empty query keeps the newest-first order and shows everything.
    const std::vector<int> all = action_log_visible(newest_first, "", 10);
    CHECK(all.size() == 4);
    CHECK(all[0] == 0);
    CHECK(all[3] == 3);
    // "theme" only matches the theme row (word start over the kind + text).
    const std::vector<int> theme = action_log_visible(newest_first, "theme", 10);
    CHECK(theme.size() == 1);
    CHECK(newest_first[static_cast<size_t>(theme[0])].text == "theme \xc2\xb7 carbon");
    // Kind words filter too: every success row.
    const std::vector<int> success = action_log_visible(newest_first, "success", 10);
    CHECK(success.size() == 2);
    CHECK(success[0] == 1);
    CHECK(success[1] == 3);
    // No match: nothing.
    CHECK(action_log_visible(newest_first, "nosuch", 10).empty());
    // A non-positive cap returns nothing.
    CHECK(action_log_visible(newest_first, "", 0).empty());
}

// ---------------------------------------------------------------------------
// Update check schedule

using cae::update_schedule::next_check_in;
using cae::update_schedule::next_check_line;

TEST(next_check_in_counts_down_and_is_due_at_zero) {
    const int64_t interval = 600;
    // A clock that never ran is due now.
    CHECK(next_check_in(1000, 0, interval) == 0);
    CHECK(next_check_in(1000, -5, interval) == 0);
    // Inside the window: the remainder.
    CHECK(next_check_in(1000, 500, interval) == 100);
    CHECK(next_check_in(1000, 999, interval) == 599);
    // At and past the window: due now.
    CHECK(next_check_in(1000, 400, interval) == 0);
    CHECK(next_check_in(1000, 0, interval) == 0);
    CHECK(next_check_in(1600, 1000, interval) == 0);
    CHECK(next_check_in(9999, 1000, interval) == 0);
}

TEST(next_check_line_reads_due_now_or_a_countdown) {
    CHECK(next_check_line(1000, 0) == "next check: due now");
    CHECK(next_check_line(1000, 400) == "next check: due now");
    CHECK(next_check_line(1000, 401) == "next check: in 1s");
    CHECK(next_check_line(1000, 418) == "next check: in 18s");
    CHECK(next_check_line(1000, 981) == "next check: in 9m 41s");
    CHECK(next_check_line(1000, 460) == "next check: in 1m 0s");
}

// ---------------------------------------------------------------------------
// Session stats footer

TEST(parse_log_time_reads_stamps_and_refuses_junk) {
    CHECK(parse_log_time("09:07:03") == 9 * 3600 + 7 * 60 + 3);
    CHECK(parse_log_time("23:59:59") == 86399);
    CHECK(parse_log_time("00:00:00") == 0);
    CHECK(parse_log_time("24:00:00") == -1);
    CHECK(parse_log_time("12:60:00") == -1);
    CHECK(parse_log_time("12:00:60") == -1);
    CHECK(parse_log_time("1200:00") == -1);
    CHECK(parse_log_time("12-00-00") == -1);
    CHECK(parse_log_time("ab:cd:ef") == -1);
    CHECK(parse_log_time("") == -1);
}

TEST(format_log_span_stays_human) {
    CHECK(format_log_span(0) == "0s");
    CHECK(format_log_span(45) == "45s");
    CHECK(format_log_span(59) == "59s");
    // Rounding into minutes never rounds down to "0m".
    CHECK(format_log_span(60) == "1m");
    CHECK(format_log_span(89) == "1m");
    CHECK(format_log_span(91) == "2m");
    CHECK(format_log_span(360) == "6m");
    CHECK(format_log_span(3599) == "60m");
    // Hours carry zero-padded minutes; a rounded 60m rolls into the hour.
    CHECK(format_log_span(3600) == "1h 00m");
    CHECK(format_log_span(5400) == "1h 30m");
    CHECK(format_log_span(7199) == "2h 00m");
    // Days and a clamped hour roll.
    CHECK(format_log_span(86400) == "1d 00h");
    CHECK(format_log_span(172799) == "1d 23h");
    CHECK(format_log_span(172800) == "2d 00h");
    // Junk stamps never push the span negative.
    CHECK(format_log_span(-5) == "0s");
}

TEST(session_stats_counts_and_spans_the_ring) {
    std::vector<ActionLogEntry> ring = {
        {"09:00:00", "info", "started"},
        {"09:02:30", "error", "attach failed"},
        {"09:04:00", "warn", "slow pipe"},
        {"09:06:00", "success", "saved"},
        {"09:06:00", "error", "lint failed"},
    };
    const SessionStats stats = session_stats(ring);
    CHECK(stats.events == 5);
    CHECK(stats.errors == 2);
    CHECK(stats.warnings == 1);
    CHECK(stats.span_seconds == 360);
    CHECK(session_stats_line(ring) == "5 events · 2 errors · 1 warn · 6m span");
}

TEST(session_stats_line_handles_edges) {
    CHECK(session_stats_line({}) == "0 events");
    // A single event has no span to show.
    std::vector<ActionLogEntry> single = {{"10:00:00", "info", "hello"}};
    CHECK(session_stats_line(single) == "1 event");
    // No errors or warnings: those segments stay off the line.
    std::vector<ActionLogEntry> clean = {
        {"10:00:00", "info", "a"}, {"10:00:45", "success", "b"},
    };
    CHECK(session_stats_line(clean) == "2 events · 45s span");
    // Junk stamps count as events but never invent a span.
    std::vector<ActionLogEntry> junk = {
        {"garbage", "info", "a"}, {"10:00:00", "info", "b"},
    };
    CHECK(session_stats_line(junk) == "2 events");
    // The ring crossing midnight adds a day to the span.
    std::vector<ActionLogEntry> night = {
        {"23:58:00", "info", "a"}, {"00:03:00", "info", "b"},
    };
    CHECK(session_stats_line(night) == "2 events · 5m span");
    // The ring keeps insertion (chronological) order; the viewer reverses it.
    std::vector<ActionLogEntry> chronological = {
        {"12:02:31", "info", "a"}, {"12:03:57", "info", "b"},
        {"12:04:18", "info", "c"},
    };
    CHECK(session_stats_line(chronological) == "3 events · 2m span");
}

// ---------------------------------------------------------------------------
// Quick theme cycling

TEST(theme_cycle_next_wraps_forward) {
    CHECK(theme_cycle_next(0, 10) == 1);
    CHECK(theme_cycle_next(5, 10) == 6);
    // The last skin wraps back to the first.
    CHECK(theme_cycle_next(9, 10) == 0);
    CHECK(theme_cycle_next(0, 1) == 0);
}

TEST(theme_cycle_next_clamps_corrupt_state) {
    // A corrupted or empty count and a stale index fall back to the first skin.
    CHECK(theme_cycle_next(0, 0) == 0);
    CHECK(theme_cycle_next(3, -2) == 0);
    CHECK(theme_cycle_next(-1, 10) == 0);
    CHECK(theme_cycle_next(10, 10) == 0);
    CHECK(theme_cycle_next(99, 10) == 0);
}

TEST(settings_transfer_round_trips_every_field) {
    EffectiveSettings settings;
    settings.theme = "midnight";
    settings.mode = "advanced";
    settings.reduce_motion = true;
    settings.follow = false;
    settings.filter_print = false;
    settings.filter_warn = true;
    settings.filter_error = false;
    settings.filter_app = true;
    settings.console_height = 300.0;
    settings.font_size = 22;
    settings.window_opacity = 0.8;
    settings.overlay_opacity = 0.65;
    settings.format_on_save = true;
    settings.format_indent = 2;
    settings.autosave = true;
    settings.auto_save = false;
    settings.auto_attach = false;
    settings.autoexec = true;

    const std::string text = settings_transfer_to_json(settings);
    EffectiveSettings back;
    std::string error;
    CHECK(settings_transfer_from_json(text, back, error));
    CHECK(error.empty());
    CHECK(back.theme == settings.theme);
    CHECK(back.mode == settings.mode);
    CHECK(back.reduce_motion == settings.reduce_motion);
    CHECK(back.follow == settings.follow);
    CHECK(back.filter_print == settings.filter_print);
    CHECK(back.filter_warn == settings.filter_warn);
    CHECK(back.filter_error == settings.filter_error);
    CHECK(back.filter_app == settings.filter_app);
    CHECK(back.console_height == settings.console_height);
    CHECK(back.font_size == settings.font_size);
    CHECK(back.window_opacity == settings.window_opacity);
    CHECK(back.overlay_opacity == settings.overlay_opacity);
    CHECK(back.format_on_save == settings.format_on_save);
    CHECK(back.format_indent == settings.format_indent);
    CHECK(back.autosave == settings.autosave);
    CHECK(back.auto_save == settings.auto_save);
    CHECK(back.auto_attach == settings.auto_attach);
    CHECK(back.autoexec == settings.autoexec);
}

TEST(settings_transfer_defaults_round_trip) {
    const std::string text = settings_transfer_to_json(EffectiveSettings{});
    EffectiveSettings back;
    std::string error;
    CHECK(settings_transfer_from_json(text, back, error));
    CHECK(back.theme == "carbon");
    CHECK(back.font_size == cae::settings_io::kDefaultFontSize);
    CHECK(back.format_indent == 4);
}

TEST(settings_transfer_rejects_garbage) {
    EffectiveSettings out;
    std::string error;
    std::string parse_error;
    // Never applies on a refusal: out must stay untouched.
    const EffectiveSettings untouched = out;

    CHECK(!settings_transfer_from_json("this is not json", out, error));
    CHECK(!error.empty());
    CHECK(!settings_transfer_from_json("[]", out, error));
    CHECK(!settings_transfer_from_json("{}", out, error));
    // Wrong marker and wrong version: never half-apply another payload.
    CHECK(!settings_transfer_from_json("{\"format\":\"other\",\"version\":1}", out, error));
    CHECK(!settings_transfer_from_json("{\"format\":\"caesium-settings\",\"version\":2}", out,
                                       error));
    // A full well-formed payload with one bad field is still refused whole.
    const std::string good = settings_transfer_to_json(EffectiveSettings{});
    const auto mutate = [&good, &parse_error](const char* key, cae::json::Value value) {
        auto payload = cae::json::parse(good, parse_error);
        payload->set(key, std::move(value));
        return cae::json::dump(*payload);
    };
    CHECK(!settings_transfer_from_json(mutate("theme", cae::json::Value(42.0)), out, error));
    CHECK(!settings_transfer_from_json(mutate("font_size", cae::json::Value(99.0)), out, error));
    CHECK(!settings_transfer_from_json(mutate("theme", cae::json::Value("neon")), out, error));
    CHECK(!settings_transfer_from_json(mutate("format_indent", cae::json::Value(3.0)), out, error));
    CHECK(!settings_transfer_from_json(mutate("window_opacity", cae::json::Value(0.2)), out, error));
    CHECK(!settings_transfer_from_json(mutate("follow", cae::json::Value("yes")), out, error));

    // Every refusal left the output untouched.
    CHECK(out.theme == untouched.theme);
    CHECK(out.font_size == untouched.font_size);
    CHECK(out.console_height == untouched.console_height);
    CHECK(out.autoexec == untouched.autoexec);
}

TEST(should_show_tips_only_on_a_real_first_run) {
    // Fresh data dir: show the strip.
    CHECK(should_show_tips(false, false));
    // Marker written by a previous session: never again.
    CHECK(!should_show_tips(true, false));
    // Marker write failed but the user dismissed this session: never nag twice.
    CHECK(!should_show_tips(false, true));
    CHECK(!should_show_tips(true, true));
}

TEST(first_run_tips_pins_the_three_chords) {
    const auto tips = first_run_tips();
    CHECK(tips.size() == 3);
    CHECK(std::string(tips[0].chord) == "Ctrl+P");
    CHECK(std::string(tips[1].chord) == "Ctrl+K");
    CHECK(std::string(tips[2].chord) == "Ctrl+Alt+T");
    // Every tip carries a human description.
    for (const FirstRunTip& tip : tips) CHECK(tip.text != nullptr && tip.text[0] != '\0');
}

TEST(font_size_step_walks_the_ladder) {
    CHECK(font_size_step(12, 1) == 13);
    CHECK(font_size_step(16, 1) == 18);
    CHECK(font_size_step(16, -1) == 14);
    CHECK(font_size_step(13, -1) == 12);
    // Direction zero is a no-op.
    CHECK(font_size_step(16, 0) == 16);
}

TEST(font_size_step_clamps_at_both_ends) {
    // Top and bottom rungs stay put so the caller can show its limit toast.
    CHECK(font_size_step(28, 1) == 28);
    CHECK(font_size_step(12, -1) == 12);
    // Sizes outside the ladder window clamp in first.
    CHECK(font_size_step(40, 1) == 28);
    CHECK(font_size_step(4, -1) == 12);
}

TEST(font_size_step_snaps_off_ladder_sizes) {
    // The free-step slider can land between rungs (15, 17, ...): the next
    // chord walks to the nearest rung in the walking direction.
    CHECK(font_size_step(15, 1) == 16);
    CHECK(font_size_step(15, -1) == 14);
    CHECK(font_size_step(17, 1) == 18);
    CHECK(font_size_step(17, -1) == 16);
    CHECK(font_size_step(27, 1) == 28);
    CHECK(font_size_step(27, -1) == 26);
}

TEST(focus_chrome_visibility_follows_mode_and_editor) {
    // Off, or on but not typing: the chrome stays.
    CHECK(focus_chrome_visible(false, false));
    CHECK(focus_chrome_visible(false, true));
    CHECK(focus_chrome_visible(true, false));
    // On and typing: the hideable chrome steps aside.
    CHECK(!focus_chrome_visible(true, true));
}

TEST(focus_chrome_alpha_dims_banners_only_while_typing) {
    CHECK(focus_chrome_alpha(false, true) == 1.0f);
    CHECK(focus_chrome_alpha(true, false) == 1.0f);
    CHECK(focus_chrome_alpha(true, true) == kFocusDimAlpha);
    // Dimmed but still legible, never zero.
    CHECK(kFocusDimAlpha > 0.0f && kFocusDimAlpha < 1.0f);
}

// --- 0.63.0: tab pinning (ui/tab_pins.hpp) --------------------------------

TEST(pinned_first_order_puts_pins_in_front_stably) {
    // Pins first, relative order kept inside each group.
    const std::vector<bool> flags = {false, true, false, true, false};
    const std::vector<int> order = pinned_first_order(flags);
    CHECK(order == (std::vector<int>{1, 3, 0, 2, 4}));
}

TEST(pinned_first_order_degenerate_inputs) {
    CHECK(pinned_first_order({}) == std::vector<int>{});
    // All pinned: the identity order, nothing left to sort around.
    CHECK(pinned_first_order({true, true, true}) == (std::vector<int>{0, 1, 2}));
    // None pinned: identity too.
    CHECK(pinned_first_order({false, false}) == (std::vector<int>{0, 1}));
}

TEST(pinned_first_order_is_a_new_to_old_index_map) {
    // order[new] == old: applying it moves parallel per-tab storage the same
    // way. Pin the last of four and it lands at slot 0.
    const std::vector<int> order = pinned_first_order({false, false, false, true});
    CHECK(order == (std::vector<int>{3, 0, 1, 2}));
}

TEST(first_unpinned_index_skips_pinned_tabs) {
    // The eviction takes the oldest unpinned tab, never a pinned one.
    CHECK(first_unpinned_index({true, true, false, true}) == 2);
    CHECK(first_unpinned_index({true, false, false}) == 1);
    CHECK(first_unpinned_index({false}) == 0);
}

TEST(first_unpinned_index_never_suggests_a_pinned_tab) {
    // A bar of nothing but pins (or an empty bar) evicts nothing.
    CHECK(first_unpinned_index({true, true, true}) == -1);
    CHECK(first_unpinned_index({}) == -1);
}

// --- 0.63.0: backup reminder (ui/backup_remind.hpp) -----------------------

TEST(backup_remind_waits_for_the_threshold) {
    // Below 20 minutes of dirty, nothing shows.
    CHECK(!should_remind(false, 19.999, false));
    CHECK(should_remind(false, 20.0, false));
    CHECK(should_remind(false, 60.0, false));
}

TEST(backup_remind_never_fires_over_a_snapshot_or_a_dismissal) {
    // A durable snapshot of the current text silences it.
    CHECK(!should_remind(true, 90.0, false));
    // So does a dismissal earlier in the session.
    CHECK(!should_remind(false, 90.0, true));
    CHECK(!should_remind(true, 90.0, true));
}

TEST(backup_remind_threshold_is_configurable_and_20_minutes_by_default) {
    CHECK(kBackupRemindMinutes == 20.0);
    CHECK(!should_remind(false, 4.0, false, 5.0));
    CHECK(should_remind(false, 5.0, false, 5.0));
    CHECK(!should_remind(false, 4.999, false, 5.0));
}

TEST(backup_dirty_minutes_counts_from_the_dirty_tick) {
    // One hour of ms ticks is sixty minutes.
    // One hour of ms ticks is sixty minutes (the dirty tick is never 0,
    // that means "not timed").
    CHECK(dirty_minutes(60ull * 60000ull + 1000, 1000) == 60.0);
    CHECK(dirty_minutes(3 * 60000ull + 30'000ull, 30'000ull) == 3.0);
    // Not timed, or the clock not yet past the stamp: zero minutes.
    CHECK(dirty_minutes(12345, 0) == 0.0);
    CHECK(dirty_minutes(1000, 2000) == 0.0);
}

TEST(backup_remind_text_points_at_the_save_chord) {
    const std::string text = backup_remind_text();
    CHECK(text.find("ctrl+s") != std::string::npos);
    CHECK(text.find("no backup") != std::string::npos);
}

// --- 0.64.0: status-bar word count (ui/word_count.hpp) ----------------------

TEST(word_count_empty_buffers_cost_nothing) {
    // An empty buffer draws no segment at all.
    CHECK(word_count_segment("") == "");
    // Neither does a buffer that is only its final line ending.
    CHECK(word_count_segment("\n") == "");
    CHECK(word_count_segment("\r\n") == "");
    CHECK(count_words("") == 0);
    CHECK(count_chars("") == 0);
}

TEST(word_count_whitespace_runs_are_one_word) {
    CHECK(count_words("hello") == 1);
    CHECK(count_words("hello world") == 2);
    // Tabs, CR, FF and VT separate words the same way spaces do.
    CHECK(count_words("a\tb\rc\fd\ve f") == 6);
    // Leading, trailing and doubled whitespace never add words.
    CHECK(count_words("  hello   world  ") == 2);
    CHECK(count_words("   \t \n ") == 0);
}

TEST(word_count_chars_exclude_only_the_trailing_newline) {
    CHECK(count_chars("hello") == 5);
    // The final LF drops, interior and CR newlines stay.
    CHECK(count_chars("a\nb\n") == 3);
    CHECK(count_chars("a\r\nb\r\n") == 4);
    CHECK(count_chars("a\n\n") == 2);
    // A whitespace-only buffer still reports its (line-ending) characters.
    CHECK(count_chars("  ") == 2);
}

TEST(word_count_counts_multibyte_characters_once) {
    // é is two UTF-8 bytes but one character and one word.
    CHECK(count_words("h\xc3\xa9llo") == 1);
    CHECK(count_chars("h\xc3\xa9llo") == 5);
    CHECK(count_chars("\xc3\xa9\xc3\xa9\n") == 2);
}

TEST(word_count_segment_wording_singular_and_plural) {
    CHECK(word_count_segment("hello world") == "2 words · 11 chars");
    CHECK(word_count_segment("hi") == "1 word · 2 chars");
    // Only characters (a lone line ending aside): the zero reads honestly.
    CHECK(word_count_segment("   ") == "0 words · 3 chars");
}

// --- 0.65.0: close safeguard (ui/close_guard.hpp) ----------------------------

TEST(close_confirm_tracks_dirty_buffers) {
    const unsigned long long now = 1'000'000;
    // Clean buffers skip the strip entirely: the close just closes.
    CHECK(should_confirm_close(0, now, 0) == false);
    CHECK(should_confirm_close(0, now, now - kCloseGraceMs) == false);
    CHECK(close_confirm_text(0).empty());
    // Any dirty buffer asks once.
    CHECK(should_confirm_close(1, now, 0) == true);
    CHECK(should_confirm_close(3, now, 0) == true);
}

TEST(close_confirm_grace_window) {
    const unsigned long long confirmed = 1'000'000;
    // Inside the five-minute grace a second close goes straight through.
    CHECK(should_confirm_close(1, confirmed + 1, confirmed) == false);
    CHECK(should_confirm_close(2, confirmed + kCloseGraceMs - 1, confirmed) == false);
    // A tick before the window never reads as elapsed (wrap guard).
    CHECK(should_confirm_close(1, confirmed, confirmed) == false);
    // Past the grace the strip asks again.
    CHECK(should_confirm_close(1, confirmed + kCloseGraceMs, confirmed) == true);
}

TEST(close_confirm_text_singular_and_plural) {
    CHECK(close_confirm_text(1) == "1 unsaved edit \xe2\x80\x94 leave anyway?");
    CHECK(close_confirm_text(3) == "3 unsaved edits \xe2\x80\x94 leave anyway?");
}

// --- 0.69.0: session summary export (ui/session_export.hpp) -----------------

TEST(session_export_json_has_a_fixed_key_order) {
    const SessionStats stats{5, 2, 1, 360};
    const SessionToastCounts toasts{3, 2, 1};
    const std::string line = session_export_json("0.69.0", 4260, stats, toasts);
    CHECK(line ==
          "{\"version\":\"0.69.0\",\"uptime_seconds\":4260,"
          "\"session\":{\"events\":5,\"errors\":2,\"warnings\":1,\"span_seconds\":360},"
          "\"toasts\":{\"info\":3,\"success\":2,\"error\":1}}");
    // Same inputs, same line: the builder never reorders or re-renders keys.
    CHECK(line == session_export_json("0.69.0", 4260, stats, toasts));
}

TEST(session_export_json_zero_cases_read_as_zero) {
    const std::string line = session_export_json("0.69.0", 0, SessionStats{}, SessionToastCounts{});
    CHECK(line ==
          "{\"version\":\"0.69.0\",\"uptime_seconds\":0,"
          "\"session\":{\"events\":0,\"errors\":0,\"warnings\":0,\"span_seconds\":0},"
          "\"toasts\":{\"info\":0,\"success\":0,\"error\":0}}");
    // A negative uptime or span is a size, never a debt: it clamps to zero.
    const std::string clamped = session_export_json("0.69.0", -5, SessionStats{0, 0, 0, -7}, {});
    CHECK(clamped.find("\"uptime_seconds\":0") != std::string::npos);
    CHECK(clamped.find("\"span_seconds\":0") != std::string::npos);
}

TEST(toast_counts_by_kind_buckets_the_three_tints) {
    const std::vector<ToastHistoryEntry> ring = {
        {"12:00:01", "info", "a"},    {"12:00:02", "success", "b"},
        {"12:00:03", "error", "c"},   {"12:00:04", "success", "d"},
        {"12:00:05", "info", "e"},
    };
    const SessionToastCounts counts = toast_counts_by_kind(ring);
    CHECK(counts.info == 2);
    CHECK(counts.success == 2);
    CHECK(counts.error == 1);
    // An empty ring is three zeros, and an unknown kind never invents a bucket.
    const SessionToastCounts empty = toast_counts_by_kind({});
    CHECK(empty.info == 0 && empty.success == 0 && empty.error == 0);
    const SessionToastCounts odd = toast_counts_by_kind({{"12:00:00", "update", "x"}});
    CHECK(odd.info == 0 && odd.success == 0 && odd.error == 0);
}

// --- 0.69.0: hub sort by runs (ui/hub_sort.hpp) ------------------------------

TEST(hub_rows_by_runs_sorts_by_count_descending) {
    using namespace cae::hub;
    std::vector<Entry> entries(3);
    entries[0].source = "roscripts";  entries[0].id = "a";
    entries[1].source = "scriptblox"; entries[1].id = "b";
    entries[2].source = "roscripts";  entries[2].id = "c";
    RunCounts runs;
    bump_run(runs, entries[0]);
    bump_run(runs, entries[2]);
    bump_run(runs, entries[2]);
    // Most run first: c (2), a (1), b (never run, 0).
    CHECK(hub_rows_by_runs(entries, runs, {0, 1, 2}) == (std::vector<int>{2, 0, 1}));
    // The toggle works over the visible rows, whatever order they came in.
    CHECK(hub_rows_by_runs(entries, runs, {1, 2}) == (std::vector<int>{2, 1}));
}

TEST(hub_rows_by_runs_ties_keep_the_listing_order) {
    using namespace cae::hub;
    std::vector<Entry> entries(3);
    entries[0].source = "s"; entries[0].id = "a";
    entries[1].source = "s"; entries[1].id = "b";
    entries[2].source = "s"; entries[2].id = "c";
    // All zero counts: the rows come back exactly as they were listed.
    RunCounts none;
    CHECK(hub_rows_by_runs(entries, none, {2, 0, 1}) == (std::vector<int>{2, 0, 1}));
    // Equal nonzero counts are ties too.
    RunCounts runs;
    bump_run(runs, entries[1]);
    bump_run(runs, entries[2]);
    CHECK(hub_rows_by_runs(entries, runs, {0, 1, 2}) == (std::vector<int>{1, 2, 0}));
    // An empty visible list stays empty.
    CHECK(hub_rows_by_runs(entries, runs, {}).empty());
}

// --- 0.70.0: hub list import/export (ui/hub_transfer.hpp) --------------------

TEST(hub_lists_export_json_has_the_schema_key_and_fixed_order) {
    const HubLists lists;
    // Empty lists still carry the schema mark, the arrays and the runs object.
    CHECK(hub_lists_export_json(lists) ==
          "{\"schema\":\"caesium-hub-1\",\"favorites\":[],\"history\":[],\"runs\":{}}");
    HubLists filled;
    filled.favorites = {"roscripts:a", "scriptblox:b"};
    filled.recent = {"roscripts:a"};
    filled.runs = {{"roscripts:a", 3}, {"zero:ed", 0}};
    // Key order is fixed; a zero counter is skipped like hub.json does.
    CHECK(hub_lists_export_json(filled) ==
          "{\"schema\":\"caesium-hub-1\",\"favorites\":[\"roscripts:a\",\"scriptblox:b\"],"
          "\"history\":[\"roscripts:a\"],\"runs\":{\"roscripts:a\":3}}");
    // Same lists, same bytes: the builder never reorders keys.
    CHECK(hub_lists_export_json(filled) == hub_lists_export_json(filled));
}

TEST(hub_lists_merge_runs_takes_the_max_and_keeps_unknown_sources) {
    HubRunCounts local{{"roscripts:a", 3}, {"roscripts:c", 1}};
    const HubRunCounts incoming{{"roscripts:a", 7}, {"scriptblox:b", 2}, {"roscripts:c", 1}};
    hub_lists_merge_runs(local, incoming);
    // Shared keys take the max, never the sum, never the lower value.
    CHECK(local.at("roscripts:a") == 7);
    // A key only the import knows is added untouched.
    CHECK(local.at("scriptblox:b") == 2);
    // A key only the local side knows survives the merge.
    CHECK(local.at("roscripts:c") == 1);
    CHECK(local.size() == 3);
}

TEST(hub_lists_merge_favorites_unions_keeping_the_local_order) {
    std::vector<std::string> local{"roscripts:a", "roscripts:c"};
    const std::vector<std::string> incoming{"roscripts:a", "scriptblox:b", "roscripts:d"};
    hub_lists_merge_favorites(local, incoming);
    // Shared stars keep their place; new ones land at the back.
    CHECK(local == (std::vector<std::string>{"roscripts:a", "roscripts:c",
                                             "scriptblox:b", "roscripts:d"}));
    // A second import of the same list changes nothing.
    hub_lists_merge_favorites(local, incoming);
    CHECK(local.size() == 4);
}

TEST(hub_lists_round_trip_export_import_merge) {
    HubLists source;
    source.favorites = {"roscripts:a", "scriptblox:b"};
    source.recent = {"scriptblox:b", "roscripts:a"};
    source.runs = {{"roscripts:a", 3}, {"scriptblox:b", 5}};
    const std::string body = hub_lists_export_json(source);
    HubLists imported;
    std::string error;
    CHECK(hub_lists_import_json(body, imported, error));
    CHECK(error.empty());
    CHECK(imported.favorites == source.favorites);
    CHECK(imported.recent == source.recent);
    CHECK(imported.runs == source.runs);
    // Merging into empty locals is the identity: nothing is invented, nothing
    // is lost, and the counters ride over at their exported values.
    HubLists locals;
    hub_lists_merge_favorites(locals.favorites, imported.favorites);
    hub_lists_merge_recent(locals.recent, imported.recent);
    hub_lists_merge_runs(locals.runs, imported.runs);
    CHECK(locals.favorites == source.favorites);
    CHECK(locals.recent == source.recent);
    CHECK(locals.runs == source.runs);
}

TEST(hub_lists_import_accepts_plain_hub_json_and_refuses_foreign_schemas) {
    // A bare hub.json body (no schema key) imports fine.
    const std::string plain =
        "{\"favorites\":[\"roscripts:a\"],\"history\":[],\"runs\":{\"roscripts:a\":2}}";
    HubLists imported;
    std::string error;
    CHECK(hub_lists_import_json(plain, imported, error));
    CHECK(error.empty());
    CHECK(imported.favorites == std::vector<std::string>{"roscripts:a"});
    CHECK(imported.runs.at("roscripts:a") == 2);
    // A schema key from another writer is a refused order, not a silent merge.
    const std::string foreign = "{\"schema\":\"other-tool-9\",\"favorites\":[\"x\"]}";
    CHECK(!hub_lists_import_json(foreign, imported, error));
    CHECK(error == "unknown schema: other-tool-9");
    // Junk bodies refuse too.
    CHECK(!hub_lists_import_json("not json", imported, error));
    CHECK(!hub_lists_import_json("[1,2,3]", imported, error));
    // Junk keys and junk counters are skipped, not clamped, like hub.json.
    const std::string junk =
        "{\"favorites\":[\"\", \"ok:a\", 5],\"runs\":{\"bad:x\":1.5,\"ok:y\":-2,\"good:z\":4}}";
    CHECK(hub_lists_import_json(junk, imported, error));
    CHECK(imported.favorites == std::vector<std::string>{"ok:a"});
    CHECK(imported.runs.size() == 1 && imported.runs.at("good:z") == 4);
}

TEST(hub_lists_merge_recent_unions_and_caps_at_twenty) {
    // Room left: the import lands at the back, order kept.
    std::vector<std::string> local{"s:0", "s:1"};
    hub_lists_merge_recent(local, {"s:new"});
    CHECK(local == (std::vector<std::string>{"s:0", "s:1", "s:new"}));
    // A full history keeps the local order first; an import beyond the cap
    // is dropped from the back, never inserted over a local key.
    std::vector<std::string> full(20);
    for (size_t i = 0; i < full.size(); ++i) full[i] = "s:" + std::to_string(i);
    hub_lists_merge_recent(full, {"s:new", "s:newer"});
    CHECK(full.size() == 20);
    CHECK(full.front() == "s:0");
    CHECK(std::find(full.begin(), full.end(), "s:new") == full.end());
}

// --- 0.70.0: backup now gate (ui/backup_now.hpp) -----------------------------

TEST(backup_now_first_run_is_always_free) {
    CHECK(backup_can_run_again(0, 1000));
    CHECK(backup_can_run_again(0, 0));
}

TEST(backup_now_cools_down_for_sixty_seconds) {
    const unsigned long long last = 1000000ull;
    // Just ran: nothing yet, not even a millisecond early.
    CHECK(!backup_can_run_again(last, last));
    CHECK(!backup_can_run_again(last, last + 59999));
    // Exactly the interval is free again.
    CHECK(backup_can_run_again(last, last + 60000));
    CHECK(backup_can_run_again(last, last + 120000));
    // The interval is configurable for tests.
    CHECK(backup_can_run_again(last, last + 500, 500));
    CHECK(!backup_can_run_again(last, last + 499, 500));
}

TEST(backup_now_clock_behind_the_stamp_reads_as_just_ran) {
    // A clock that reads behind the last stamp never gets a free pass.
    CHECK(!backup_can_run_again(2000000ull, 1000000ull));
    CHECK(!backup_can_run_again(1000000ull, 1000000ull));
}

TEST(backup_now_wording_is_pinned) {
    CHECK(std::string(backup_now_button_text()) == "backup now");
    CHECK(std::string(backup_now_cooling_text()) ==
          "backup just ran \xc2\xb7 wait a minute for the next one");
}

// --- 0.71.0: activity log kind filter + copy (ui/log_filter.hpp) -------------

namespace {

std::vector<ActionLogEntry> log_filter_sample() {
    // Same shape the viewer keeps: newest-first already applied, so the oldest
    // row sits last and the helper must not reorder anything.
    return {{"12:04:18", "update", "checked for updates"},
            {"12:03:57", "success", "settings saved"},
            {"12:02:48", "warn", "core pipe timeout"},
            {"12:02:31", "error", "run failed: attempt to index nil"},
            {"12:02:20", "info", "theme · carbon"}};
}

} // namespace

TEST(log_kind_group_maps_kinds_to_their_chip) {
    // Warn and error are their own chips.
    CHECK(log_kind_group("warn") == LogKindGroup::Warn);
    CHECK(log_kind_group("error") == LogKindGroup::Error);
    // Everything else — info, success, update, a future kind — rides info.
    CHECK(log_kind_group("info") == LogKindGroup::Info);
    CHECK(log_kind_group("success") == LogKindGroup::Info);
    CHECK(log_kind_group("update") == LogKindGroup::Info);
    CHECK(log_kind_group("") == LogKindGroup::Info);
    CHECK(log_kind_group("debug") == LogKindGroup::Info);
}

TEST(log_kind_filter_hides_only_the_unchecked_groups_and_keeps_order) {
    const std::vector<ActionLogEntry> rows = log_filter_sample();
    const std::vector<int> all{0, 1, 2, 3, 4};
    // All on: the identity over the same order.
    const LogKindChips none_off;
    CHECK(log_kind_filter(rows, all, none_off) == all);
    // Warn off: only the warn row drops, order untouched.
    LogKindChips no_warn;
    no_warn.warn = false;
    CHECK(log_kind_filter(rows, all, no_warn) == (std::vector<int>{0, 1, 3, 4}));
    // Error off.
    LogKindChips no_error;
    no_error.error = false;
    CHECK(log_kind_filter(rows, all, no_error) == (std::vector<int>{0, 1, 2, 4}));
    // Info off hides the whole family: info, success and update together.
    LogKindChips no_info;
    no_info.info = false;
    CHECK(log_kind_filter(rows, all, no_info) == (std::vector<int>{2, 3}));
    // Warn and error off leave only the info family.
    LogKindChips only_info;
    only_info.warn = false;
    only_info.error = false;
    CHECK(log_kind_filter(rows, all, only_info) == (std::vector<int>{0, 1, 4}));
    // A subset of visible indices keeps its own order, not the ring's.
    CHECK(log_kind_filter(rows, {4, 2}, no_warn) == (std::vector<int>{4}));
    // Nothing visible stays nothing.
    CHECK(log_kind_filter(rows, {}, none_off).empty());
}

TEST(log_kind_filter_every_chip_off_falls_back_to_the_muted_row) {
    const std::vector<ActionLogEntry> rows = log_filter_sample();
    const LogKindChips all_off{false, false, false};
    // Empty result: the viewer's cue to draw "nothing matches" instead.
    CHECK(log_kind_filter(rows, {0, 1, 2, 3, 4}, all_off).empty());
    // Out-of-range indices are dropped, never dereferenced.
    const LogKindChips none_off;
    CHECK(log_kind_filter(rows, {-1, 5, 99}, none_off).empty());
    CHECK(log_kind_filter(rows, {-1, 2, 5}, none_off) == (std::vector<int>{2}));
}

TEST(log_kind_filter_composes_with_the_palette_text_filter) {
    const std::vector<ActionLogEntry> rows = log_filter_sample();
    // "pipe" matches only the warn row by the palette scoring; hiding warn
    // then leaves nothing, matching the viewer's muted fallback.
    std::vector<int> visible =
        action_log_visible(rows, "pipe", static_cast<int>(rows.size()));
    CHECK(visible.size() == 1);
    LogKindChips no_warn;
    no_warn.warn = false;
    CHECK(log_kind_filter(rows, visible, no_warn).empty());
    // The same query with warn lit keeps the row.
    CHECK(log_kind_filter(rows, visible, {}) == visible);
}

TEST(action_log_copy_text_joins_one_line_per_visible_entry) {
    const std::vector<ActionLogEntry> rows = log_filter_sample();
    // Newest first, the viewer's order, one line per entry.
    CHECK(action_log_copy_text(rows, {4, 3}) ==
          "12:02:20  theme · carbon\n"
          "12:02:31  error: run failed: attempt to index nil\n");
    // Warn and error get a kind prefix; info, success and update do not.
    CHECK(action_log_copy_text(rows, {2}) == "12:02:48  warn: core pipe timeout\n");
    CHECK(action_log_copy_text(rows, {3}) ==
          "12:02:31  error: run failed: attempt to index nil\n");
    CHECK(action_log_copy_text(rows, {1}) == "12:03:57  settings saved\n");
    CHECK(action_log_copy_text(rows, {0}) == "12:04:18  checked for updates\n");
    // Out-of-range indices contribute nothing.
    CHECK(action_log_copy_text(rows, {-1, 9, 1}) == "12:03:57  settings saved\n");
    // Nothing visible copies nothing.
    CHECK(action_log_copy_text(rows, {}).empty());
}

TEST(action_log_copy_text_matches_the_kind_filter_the_viewer_shows) {
    // The full pipeline the button runs: snapshot → palette filter → kind
    // chips → join. Hiding info hides the info-family lines on the clipboard
    // too, so what is copied is exactly what is on screen.
    const std::vector<ActionLogEntry> rows = log_filter_sample();
    const std::vector<int> all{0, 1, 2, 3, 4};
    LogKindChips no_info;
    no_info.info = false;
    CHECK(action_log_copy_text(rows, log_kind_filter(rows, all, no_info)) ==
          "12:02:48  warn: core pipe timeout\n"
          "12:02:31  error: run failed: attempt to index nil\n");
}

TEST(closed_tab_stack_pushes_and_pops_lifo) {
    cae::ui::reopen::ClosedTabStack stack;
    CHECK(stack.empty());
    cae::ui::EditorTab first;
    first.name = "farm.lua";
    first.path = "C:/scripts/farm.lua";
    first.text = "print('farm')";
    first.bookmarks.push_back(3);
    cae::ui::EditorTab second;
    second.name = "script-2.lua";
    second.text = "-- scratch";
    stack.push(first, 2);
    stack.push(second, 4);
    CHECK(stack.size() == 2);
    cae::ui::reopen::ClosedTab out;
    CHECK(stack.pop(out));
    CHECK(out.index == 4);
    CHECK(out.tab.name == "script-2.lua");
    CHECK(stack.pop(out));
    CHECK(out.index == 2);
    // The whole snapshot rides along: path, content, bookmarks.
    CHECK(out.tab.path == "C:/scripts/farm.lua");
    CHECK(out.tab.text == "print('farm')");
    CHECK(out.tab.bookmarks == std::vector<int>{3});
    CHECK(stack.empty());
    // Popping past the end is a no-op, not a crash.
    CHECK(!stack.pop(out));
}

TEST(closed_tab_stack_caps_at_ten_and_drops_the_oldest) {
    cae::ui::reopen::ClosedTabStack stack;
    for (int i = 0; i < 12; ++i) {
        cae::ui::EditorTab tab;
        tab.name = "tab-" + std::to_string(i) + ".lua";
        stack.push(tab, i);
    }
    CHECK(stack.size() == cae::ui::reopen::kMaxClosed);
    // The oldest six are gone; the pop order runs newest first.
    cae::ui::reopen::ClosedTab out;
    CHECK(stack.pop(out));
    CHECK(out.tab.name == "tab-11.lua");
    CHECK(out.index == 11);
    CHECK(stack.pop(out));
    CHECK(out.tab.name == "tab-10.lua");
    // Skipping to what would have been the cap boundary: tab-2 is the oldest
    // survivor, tab-0 and tab-1 dropped with the cap holding the line.
    for (int i = 9; i >= 2; --i) {
        CHECK(stack.pop(out));
        CHECK(out.tab.name == "tab-" + std::to_string(i) + ".lua");
    }
    CHECK(stack.empty());
}

TEST(reopen_insert_index_clamps_over_the_live_count) {
    // The old spot still exists.
    CHECK(cae::ui::reopen::reopen_insert_index(2, 5) == 2);
    // The strip shrank while the tab was closed.
    CHECK(cae::ui::reopen::reopen_insert_index(4, 2) == 2);
    // An empty strip appends at the front.
    CHECK(cae::ui::reopen::reopen_insert_index(3, 0) == 0);
    // Junk closed positions snap inside the range.
    CHECK(cae::ui::reopen::reopen_insert_index(-1, 3) == 0);
    CHECK(cae::ui::reopen::reopen_insert_index(-7, 0) == 0);
}

TEST(recent_files_push_dedupes_and_caps) {
    std::vector<cae::ui::recentfiles::RecentClosed> stack;
    cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/farm.lua", 3);
    cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/hud.lua", 3);
    cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/aim.lua", 3);
    CHECK(stack.size() == 3);
    CHECK(stack.front().path == "C:/scripts/aim.lua");
    // Re-closing a known path moves the entry to the front, no duplicate.
    cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/farm.lua", 3);
    CHECK(stack.size() == 3);
    CHECK(stack.front().path == "C:/scripts/farm.lua");
    CHECK(stack[1].path == "C:/scripts/aim.lua");
    CHECK(stack[2].path == "C:/scripts/hud.lua");
    // The cap drops the oldest, never the newest.
    cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/esp.lua", 3);
    CHECK(stack.size() == 3);
    CHECK(stack.front().path == "C:/scripts/esp.lua");
    CHECK(stack.back().path == "C:/scripts/aim.lua");
    // Scratch tabs (empty path) never enter the stack.
    cae::ui::recentfiles::recent_files_push(stack, "", 3);
    CHECK(stack.size() == 3);
    // Names come off the path's tail.
    CHECK(stack.front().name == "esp.lua");
    CHECK(stack[1].name == "farm.lua");
}

TEST(recent_files_default_cap_is_eight) {
    std::vector<cae::ui::recentfiles::RecentClosed> stack;
    for (int i = 0; i < 10; ++i) {
        cae::ui::recentfiles::recent_files_push(stack, "C:/scripts/file-" + std::to_string(i) + ".lua");
    }
    CHECK(stack.size() == cae::ui::recentfiles::kMaxRecentFiles);
    CHECK(stack.front().path == "C:/scripts/file-9.lua");
    // The oldest two dropped under the cap.
    CHECK(stack.back().path == "C:/scripts/file-2.lua");
}

TEST(recent_file_label_counts_from_both_ends) {
    std::vector<cae::ui::recentfiles::RecentClosed> stack;
    CHECK(cae::ui::recentfiles::recent_file_label(stack, 1).empty());
    cae::ui::recentfiles::recent_files_push(stack, "C:/a.lua");
    cae::ui::recentfiles::recent_files_push(stack, "C:/b.lua");
    CHECK(cae::ui::recentfiles::recent_file_label(stack, 1) == "reopen file (1/2)");
    CHECK(cae::ui::recentfiles::recent_file_label(stack, 2) == "reopen file (2/2)");
    // Stale indexes read empty, never out of bounds.
    CHECK(cae::ui::recentfiles::recent_file_label(stack, 0).empty());
    CHECK(cae::ui::recentfiles::recent_file_label(stack, 3).empty());
}

TEST(ruler_mark_crosses_column_80_only_with_content) {
    CHECK(cae::ui::ruler::ruler_mark("") == 0);
    const std::string short_line = "print('hi')";
    CHECK(cae::ui::ruler::ruler_mark(short_line) == 0);
    // 80 columns exactly: touching the ruler is not crossing it.
    const std::string exact(80, 'x');
    CHECK(cae::ui::ruler::ruler_mark(exact) == 0);
    // Tabs count as 4: 20 tabs reach column 80, one more column crosses.
    const std::string deep_tabs(20, '\t');
    CHECK(cae::ui::ruler::ruler_mark(deep_tabs) == 0);
    CHECK(cae::ui::ruler::ruler_mark(deep_tabs + "x") == 1);
    // Whitespace-only lines never mark, however far they reach.
    const std::string blank(100, ' ');
    CHECK(cae::ui::ruler::ruler_mark(blank) == 0);
    // A short indented line with content stays inside.
    CHECK(cae::ui::ruler::ruler_mark("\t\tx") == 0);
    const std::string long_line(100, 'x');
    CHECK(cae::ui::ruler::ruler_mark(long_line) == 1);
}

TEST(ruler_overhang_counts_columns_past_80) {
    CHECK(cae::ui::ruler::ruler_overhang("") == 0);
    CHECK(cae::ui::ruler::ruler_overhang(std::string(80, 'x')) == 0);
    CHECK(cae::ui::ruler::ruler_overhang(std::string(81, 'x')) == 1);
    CHECK(cae::ui::ruler::ruler_overhang(std::string(100, 'x')) == 20);
    // Tabs: 20 tabs are exactly 80 columns, one more column is overhang 1.
    const std::string deep_tabs(20, '\t');
    CHECK(cae::ui::ruler::ruler_overhang(deep_tabs) == 0);
    CHECK(cae::ui::ruler::ruler_overhang(deep_tabs + "x") == 1);
    // 19 tabs are 76 columns: +4 content chars lands on 80 exactly, one
    // more content char is one over.
    CHECK(cae::ui::ruler::ruler_overhang(std::string(19, '\t') + "abcd") == 0);
    CHECK(cae::ui::ruler::ruler_overhang(std::string(19, '\t') + "abcde") == 1);
    // Whitespace-only never counts.
    CHECK(cae::ui::ruler::ruler_overhang(std::string(100, ' ')) == 0);
}

TEST(title_uptime_zero_reads_bare_minutes) {
    CHECK(title_uptime_suffix(0) == " \xc2\xb7 up 0m");
    CHECK(format_title_uptime(0) == "0m");
    // Under a minute rounds down to the minute only.
    CHECK(format_title_uptime(59 * 1000) == "0m");
}

TEST(title_uptime_minutes_reads_unpadded) {
    CHECK(format_title_uptime(5 * 60 * 1000) == "5m");
    CHECK(format_title_uptime(59 * 60 * 1000 + 59 * 1000) == "59m");
}

TEST(title_uptime_hours_zero_pad_the_minutes) {
    CHECK(format_title_uptime((1ULL * 3600 + 2 * 60) * 1000) == "1h 02m");
    CHECK(format_title_uptime((10ULL * 3600 + 5 * 60) * 1000) == "10h 05m");
    CHECK(format_title_uptime(1ULL * 3600 * 1000) == "1h 00m");
}

TEST(title_uptime_days_zero_pad_the_hours) {
    CHECK(format_title_uptime((2ULL * 86400 + 3 * 3600) * 1000) == "2d 03h");
    CHECK(format_title_uptime(1ULL * 86400 * 1000) == "1d 00h");
    // The suffix carries the middle dot for the title join.
    CHECK(title_uptime_suffix((1ULL * 3600 + 2 * 60) * 1000) == " \xc2\xb7 up 1h 02m");
}

TEST(duplicate_tab_names_and_clones) {
    using namespace cae::ui::dup;
    CHECK(duplicated_name("farm.lua") == "farm.lua (copy)");
    CHECK(duplicated_name("") == " (copy)");
    CHECK(duplicate_insert_index(0) == 1);
    CHECK(duplicate_insert_index(7) == 8);

    cae::ui::EditorTab tab;
    tab.name = "farm.lua";
    tab.path = "C:/scripts/farm.lua";
    tab.text = "print('hi')\n";
    tab.dirty = true;
    tab.pinned = true;
    tab.dirty_since_ms = 4242;
    tab.bookmarks = {0, 3, 9};

    const cae::ui::EditorTab copy = clone_tab(tab);
    CHECK(copy.name == "farm.lua (copy)");
    CHECK(copy.path == tab.path);
    CHECK(copy.text == tab.text);
    CHECK(copy.dirty == tab.dirty);
    CHECK(copy.pinned == tab.pinned);
    CHECK(copy.dirty_since_ms == tab.dirty_since_ms);
    CHECK(copy.bookmarks == tab.bookmarks);

    // The clone is independent: mutating the original afterwards must not
    // reach into the copy.
    tab.text = "changed";
    tab.bookmarks.push_back(12);
    CHECK(copy.text == "print('hi')\n");
    CHECK(copy.bookmarks.size() == 3);
}

TEST(word_wrap_settings_round_trip) {
    using namespace cae::ui::wrap;
    // Off by default, and a wrong-typed value is junk, not false-negatives.
    CHECK(!from_settings(nullptr));
    {
        cae::json::Value settings = cae::json::Value::object();
        CHECK(!from_settings(settings.find(kSettingsKey)));
        settings.set(kSettingsKey, cae::json::Value("yes"));
        CHECK(!from_settings(settings.find(kSettingsKey)));
    }
    // The stored flag reads back as the exact bool it was written from.
    for (const bool enabled : {false, true}) {
        cae::json::Value settings = cae::json::Value::object();
        settings.set(kSettingsKey, to_settings(enabled));
        CHECK(from_settings(settings.find(kSettingsKey)) == enabled);
        // And a full dump/parse round trip keeps the flag.
        std::string error;
        const auto parsed = cae::json::parse(cae::json::dump(settings), error);
        CHECK(static_cast<bool>(parsed));
        CHECK(from_settings(parsed->find(kSettingsKey)) == enabled);
    }
    CHECK(toggled(false));
    CHECK(!toggled(true));
}

TEST(tab_rename_trims_trailing_spaces) {
    using namespace cae::ui::rename_tab;
    CHECK(trimmed("auto farm") == "auto farm");
    CHECK(trimmed("auto farm  ") == "auto farm");
    CHECK(trimmed("auto farm\t\t") == "auto farm");
    CHECK(trimmed("auto farm .lua ") == "auto farm .lua");
    // Leading spaces are the user's business; only the tail gets trimmed.
    CHECK(trimmed("  farm") == "  farm");
}

TEST(tab_rename_empty_candidate_keeps_the_current_name) {
    using namespace cae::ui::rename_tab;
    CHECK(applied("farm.lua", "") == "farm.lua");
    CHECK(applied("farm.lua", "   ") == "farm.lua");
    CHECK(applied("farm.lua", "\t\t") == "farm.lua");
    CHECK(!changed("farm.lua", "   "));
}

TEST(tab_rename_interior_spaces_survive_and_apply_names_the_next_name) {
    using namespace cae::ui::rename_tab;
    CHECK(applied("farm.lua", "blade ball farm  ") == "blade ball farm");
    CHECK(applied("scratch 1", "farm.lua") == "farm.lua");
    CHECK(changed("scratch 1", "farm.lua "));
    // A trimmed no-op candidate reads as unchanged so the wiring can skip
    // the toast and the log entry.
    CHECK(!changed("farm.lua", "farm.lua "));
}

TEST(hub_clear_recent_counts_and_wipes) {
    std::vector<std::string> recent = {"roscripts:r1", "scriptblox:s1", "roscripts:r2"};
    CHECK(hub_clear_recent(recent) == 3);
    CHECK(recent.empty());
    // Wiping again is a no-op that reads zero, not an error.
    CHECK(hub_clear_recent(recent) == 0);
}

TEST(hub_clear_recent_leaves_run_counters_alone) {
    using namespace cae::hub;
    Entry entry;
    entry.source = "roscripts";
    entry.id = "r1";
    entry.title = "Blade Ball Auto Parry";
    RunCounts runs;
    std::vector<std::string> recent;
    remember_recent(recent, entry);
    bump_run(runs, entry);
    CHECK(hub_clear_recent(recent) == 1);
    CHECK(recent.empty());
    // The counters are a separate map: the wipe never touches them.
    CHECK(run_count(runs, entry) == 1);
}

// --- 0.75.0: command palette recents (ui/palette_recents.hpp) ---------------

TEST(palette_recents_push_orders_and_dedupes) {
    using namespace cae::ui::fx;
    std::vector<RecentCommand> recents;
    recents = palette_recents_push(recents, {"a", "", "cycle_theme"});
    recents = palette_recents_push(recents, {"b", "", "open_diag"});
    recents = palette_recents_push(recents, {"c", "", "toggle_word_wrap"});
    CHECK(recents.size() == 3);
    CHECK(recents.front().command == "toggle_word_wrap");
    CHECK(recents.back().command == "cycle_theme");
    // Re-running a command moves it to the front instead of duplicating it.
    recents = palette_recents_push(recents, {"a again", "", "cycle_theme"});
    CHECK(recents.size() == 3);
    CHECK(recents.front().command == "cycle_theme");
    CHECK(recents.front().label == "a again");
    // An empty command id never enters: nothing to dispatch on, nothing to
    // dedupe against.
    recents = palette_recents_push(recents, {"ghost", "", ""});
    CHECK(recents.size() == 3);
}

TEST(palette_recents_cap_drops_the_oldest) {
    using namespace cae::ui::fx;
    std::vector<RecentCommand> recents;
    for (int i = 0; i < 8; ++i) {
        recents = palette_recents_push(std::move(recents),
                                       {"cmd " + std::to_string(i), "", "c" + std::to_string(i)});
    }
    CHECK(recents.size() == kPaletteRecentsMax);
    CHECK(recents.front().command == "c7");
    CHECK(recents.back().command == "c3");  // c0..c2 fell off the back
}

TEST(palette_recents_settings_round_trip) {
    using namespace cae::ui::fx;
    std::vector<RecentCommand> recents;
    recents = palette_recents_push(recents, {"cycle theme", "Ctrl+Alt+T", "cycle_theme"});
    recents = palette_recents_push(recents, {"open diagnostics...", "diag", "open_diag"});
    const cae::json::Value stored = palette_recents_to_settings(recents);
    // Read back from a dumped document: the exact list, newest first.
    std::string error;
    const auto parsed = cae::json::parse(cae::json::dump(stored), error);
    CHECK(static_cast<bool>(parsed));
    const std::vector<RecentCommand> loaded = palette_recents_from_settings(&*parsed);
    CHECK(loaded.size() == 2);
    CHECK(loaded.front().command == "open_diag");
    CHECK(loaded.front().label == "open diagnostics...");
    CHECK(loaded.front().detail == "diag");
    CHECK(loaded.back().command == "cycle_theme");
}

TEST(palette_recents_loader_refuses_junk) {
    using namespace cae::ui::fx;
    // Missing, wrong-typed and empty inputs all come back empty.
    CHECK(palette_recents_from_settings(nullptr).empty());
    const cae::json::Value object = cae::json::Value::object();
    CHECK(palette_recents_from_settings(&object).empty());
    const cae::json::Value number = cae::json::Value(3.0);
    CHECK(palette_recents_from_settings(&number).empty());
    // Junk rows are skipped, kept rows survive in order, and the cap holds
    // for a hand-edited file smuggling a bigger ring.
    cae::json::Value rows = cae::json::Value::array();
    cae::json::Value junk = cae::json::Value::object();
    junk.set("label", cae::json::Value("no command"));
    rows.push_back(junk);
    rows.push_back(cae::json::Value("a bare string"));
    for (int i = 0; i < 7; ++i) {
        cae::json::Value item = cae::json::Value::object();
        item.set("label", cae::json::Value("cmd " + std::to_string(i)));
        item.set("detail", cae::json::Value("d" + std::to_string(i)));
        item.set("command", cae::json::Value("c" + std::to_string(i)));
        rows.push_back(std::move(item));
    }
    // Junk rows are skipped, kept rows survive in stored order, and the cap
    // holds for a hand-edited file smuggling a bigger ring: the first five
    // kept rows win, exactly what a newest-first file means.
    const std::vector<RecentCommand> loaded = palette_recents_from_settings(&rows);
    CHECK(loaded.size() == kPaletteRecentsMax);
    CHECK(loaded.front().command == "c0");
    CHECK(loaded.back().command == "c4");
    CHECK(loaded.front().detail == "d0");
    // detail is optional: an absent one reads back empty.
    cae::json::Value bare = cae::json::Value::array();
    cae::json::Value item = cae::json::Value::object();
    item.set("label", cae::json::Value("cycle theme"));
    item.set("command", cae::json::Value("cycle_theme"));
    bare.push_back(std::move(item));
    const std::vector<RecentCommand> no_detail = palette_recents_from_settings(&bare);
    CHECK(no_detail.size() == 1);
    CHECK(no_detail.front().detail.empty());
}

// --- 0.75.0: click-to-copy toast (ui/toast_copy.hpp) ------------------------

TEST(toast_rect_contains_in_and_out_of_bounds) {
    using namespace cae::ui::fx;
    const ToastRect rect{100.0f, 50.0f, 200.0f, 36.0f};
    CHECK(toast_rect_contains(rect, 100.0f, 50.0f));
    CHECK(toast_rect_contains(rect, 299.0f, 85.0f));
    CHECK(toast_rect_contains(rect, 200.0f, 68.0f));
    // Every edge just outside misses.
    CHECK(!toast_rect_contains(rect, 99.5f, 68.0f));
    CHECK(!toast_rect_contains(rect, 300.0f, 68.0f));
    CHECK(!toast_rect_contains(rect, 200.0f, 49.0f));
    CHECK(!toast_rect_contains(rect, 200.0f, 86.0f));
    // A degenerate rect never contains anything.
    const ToastRect empty{100.0f, 50.0f, 0.0f, 36.0f};
    CHECK(!toast_rect_contains(empty, 100.0f, 50.0f));
}

TEST(toast_hit_index_picks_the_topmost_and_misses_cleanly) {
    using namespace cae::ui::fx;
    // Draw order: index 0 stacked at the bottom, later ones above it.
    const std::vector<ToastRect> rects = {{0.0f, 800.0f, 150.0f, 30.0f},
                                          {0.0f, 754.0f, 150.0f, 30.0f},
                                          {0.0f, 708.0f, 150.0f, 30.0f}};
    CHECK(toast_hit_index(rects, 75.0f, 820.0f) == 0);
    CHECK(toast_hit_index(rects, 75.0f, 720.0f) == 2);
    // The 16 px gap between the stacked rects is a clean miss.
    CHECK(toast_hit_index(rects, 75.0f, 745.0f) == -1);
    // Outside every rect, and an empty list: no hit.
    CHECK(toast_hit_index(rects, 400.0f, 720.0f) == -1);
    CHECK(toast_hit_index({}, 75.0f, 820.0f) == -1);
    // When two toasts do overlap (a tall toast drawn over a shorter one),
    // the last drawn — the topmost — wins the shared point.
    const std::vector<ToastRect> overlapped = {{0.0f, 0.0f, 100.0f, 100.0f},
                                               {0.0f, 50.0f, 100.0f, 100.0f}};
    CHECK(toast_hit_index(overlapped, 50.0f, 60.0f) == 1);
    CHECK(toast_hit_index(overlapped, 50.0f, 40.0f) == 0);
}

TEST(toast_copy_tick_window) {
    using namespace cae::ui::fx;
    // Never-clicked toasts (copied_at 0) never show the tick.
    CHECK(!toast_copy_tick_visible(0, 999999));
    CHECK(toast_copy_tick_visible(1000, 1000));
    CHECK(toast_copy_tick_visible(1000, 1000 + kToastCopyTickMs - 1));
    // The hold window closes at the deadline.
    CHECK(!toast_copy_tick_visible(1000, 1000 + kToastCopyTickMs));
    CHECK(!toast_copy_tick_visible(1000, 1000 + kToastCopyTickMs + 5000));
    // A stamp from the future is junk, not a stuck tick.
    CHECK(!toast_copy_tick_visible(5000, 1000));
    // A custom hold scales the window the same way.
    CHECK(toast_copy_tick_visible(1000, 1500, 750));
    CHECK(!toast_copy_tick_visible(1000, 1751, 750));
}

// --- 0.76.0: session streak (ui/session_streak.hpp) --------------------------

TEST(epoch_day_math_pins_known_dates) {
    using namespace cae::ui::fx;
    // The epoch anchor itself, the day after the Unix rollout and two leap
    // days pin the civil-date conversion.
    CHECK(epoch_day_from_civil(1970, 1, 1) == 0);
    CHECK(epoch_day_from_civil(1970, 1, 2) == 1);
    CHECK(epoch_day_from_civil(1972, 2, 29) == 789);
    CHECK(epoch_day_from_civil(2026, 12, 20) - epoch_day_from_civil(2026, 12, 19) == 1);
    // Year boundaries walk cleanly across the December -> January seam.
    CHECK(epoch_day_from_civil(2027, 1, 1) - epoch_day_from_civil(2026, 12, 31) == 1);
}

TEST(session_days_record_sorts_and_dedupes) {
    using namespace cae::ui::fx;
    std::vector<long long> days;
    CHECK(session_days_record(days, 20000));
    CHECK(session_days_record(days, 19998));
    CHECK(session_days_record(days, 19999));
    CHECK(!session_days_record(days, 19999));  // already recorded
    const std::vector<long long> expected{19998, 19999, 20000};
    CHECK(days == expected);
}

TEST(session_streak_counts_back_from_today) {
    using namespace cae::ui::fx;
    const long long today = 20000;
    // Today present: the run walks back over the recorded days.
    CHECK(session_streak({20000}, today) == 1);
    CHECK(session_streak({19999, 20000}, today) == 2);
    CHECK(session_streak({19996, 19997, 19998, 19999, 20000}, today) == 5);
    // A gap breaks the walk at the hole.
    CHECK(session_streak({19998, 20000}, today) == 1);
    CHECK(session_streak({19900, 20000}, today) == 1);
    // An empty set is a streak of zero.
    CHECK(session_streak({}, today) == 0);
}

TEST(session_streak_today_counts_only_if_present) {
    using namespace cae::ui::fx;
    const long long today = 20000;
    // Not opened yet today: a live streak anchors on yesterday instead of
    // breaking before the day is over.
    CHECK(session_streak({19999}, today) == 1);
    CHECK(session_streak({19997, 19998, 19999}, today) == 3);
    // But yesterday already gone means the streak is over.
    CHECK(session_streak({19998}, today) == 0);
    CHECK(session_streak({19900, 19950}, today) == 0);
}

TEST(session_streak_label_reads_day_n) {
    using namespace cae::ui::fx;
    CHECK(session_streak_label(3) == "day 3");
    CHECK(session_streak_label(1) == "day 1");
    // Zero and negative show nothing — the callers hide the badge.
    CHECK(session_streak_label(0).empty());
    CHECK(session_streak_label(-5).empty());
}

TEST(session_days_settings_round_trip_and_junk) {
    using namespace cae::ui::fx;
    const std::vector<long long> days = {1, 2, 3};
    const cae::json::Value encoded = session_days_to_settings(days);
    const auto decoded = session_days_from_settings(&encoded);
    CHECK(decoded == days);

    // Missing key, wrong type, junk rows and fractional epoch days come back
    // clean; the loader re-sorts and dedupes a hand-edited array.
    CHECK(session_days_from_settings(nullptr).empty());
    const cae::json::Value junk = cae::json::Value("nope");
    CHECK(session_days_from_settings(&junk).empty());
    cae::json::Value mixed = cae::json::Value::array();
    mixed.push_back(cae::json::Value(5.0));
    mixed.push_back(cae::json::Value("x"));
    mixed.push_back(cae::json::Value(2.5));   // never a real epoch day
    mixed.push_back(cae::json::Value(4.0));
    mixed.push_back(cae::json::Value(5.0));   // duplicate
    const auto cleaned = session_days_from_settings(&mixed);
    CHECK((cleaned == std::vector<long long>{4, 5}));
}

// --- 0.76.0: hub game filter (ui/hub_game.hpp) -------------------------------

namespace {
std::vector<cae::hub::Entry> game_filter_entries() {
    std::vector<cae::hub::Entry> entries;
    for (const char* game : {"Blade Ball", "Blade Ball", "Blox Fruits", "", "Rivals"}) {
        cae::hub::Entry entry;
        entry.title = "script";
        entry.game = game;
        entries.push_back(entry);
    }
    return entries;
}
} // namespace

TEST(hub_games_lists_distinct_games_in_listing_order) {
    using namespace cae::ui::fx;
    const auto entries = game_filter_entries();
    // First-occurrence order, stable, and the empty game field never becomes
    // a choice.
    const std::vector<std::string> distinct{"Blade Ball", "Blox Fruits", "Rivals"};
    CHECK(hub_games(entries) == distinct);
    // "All" rides in front for the dropdown.
    const auto choices = hub_game_choices(entries);
    CHECK(choices.size() == 4);
    CHECK(choices.front() == "All");
    CHECK(choices[1] == "Blade Ball");
    // No entries, no choices beyond All.
    const std::vector<std::string> all_only{"All"};
    CHECK(hub_game_choices({}) == all_only);
}

TEST(hub_rows_by_game_drops_and_keeps_order) {
    using namespace cae::ui::fx;
    const auto entries = game_filter_entries();
    // A ranked list across every game (say the palette ranking produced it).
    const std::vector<int> ranked = {4, 0, 2, 1, 3};
    // "Blade Ball" keeps the ranked order, only dropping the other games.
    const auto blades = hub_rows_by_game(entries, ranked, "Blade Ball");
    const std::vector<int> blade_rows{0, 1};
    CHECK(blades == blade_rows);
    // Rivals has just the one listing.
    const auto rivals = hub_rows_by_game(entries, ranked, "Rivals");
    const std::vector<int> rival_rows{4};
    CHECK(rivals == rival_rows);
    // "All" (or an empty pick) is a pass-through — the filter is cleared.
    CHECK(hub_rows_by_game(entries, ranked, "All") == ranked);
    CHECK(hub_rows_by_game(entries, ranked, "") == ranked);
    // A game with no rows (a listing that scrolled away) comes back empty;
    // the hub draws its muted row for that.
    CHECK(hub_rows_by_game(entries, ranked, "Adopt Me").empty());
    // An empty ranked list stays empty under any pick.
    CHECK(hub_rows_by_game(entries, {}, "Blade Ball").empty());
}

// --- 0.77.0: toast dismissal button (ui/toast_dismiss.hpp) -------------------

TEST(toast_close_square_sits_in_the_right_padding) {
    // An 18 px square vertically centred, 6 px off the right edge.
    const cae::ui::fx::ToastRect toast{100.0f, 50.0f, 220.0f, 40.0f};
    const cae::ui::fx::ToastRect close = cae::ui::fx::toast_close_rect(toast);
    CHECK(close.w == 18.0f);
    CHECK(close.h == 18.0f);
    CHECK(close.x == 100.0f + 220.0f - 6.0f - 18.0f);
    CHECK(close.y == 50.0f + (40.0f - 18.0f) * 0.5f);
    // The square stays inside the toast on both edges.
    CHECK(close.x >= toast.x);
    CHECK(close.x + close.w <= toast.x + toast.w);
    CHECK(close.y >= toast.y);
    CHECK(close.y + close.h <= toast.y + toast.h);
}

TEST(toast_close_hit_geometry) {
    const cae::ui::fx::ToastRect toast{100.0f, 50.0f, 220.0f, 40.0f};
    const cae::ui::fx::ToastRect close = cae::ui::fx::toast_close_rect(toast);
    // Inside: centre and corners.
    CHECK(cae::ui::fx::toast_close_hit(toast, close.x + 9.0f, close.y + 9.0f));
    CHECK(cae::ui::fx::toast_close_hit(toast, close.x, close.y));
    CHECK(cae::ui::fx::toast_close_hit(toast, close.x + close.w - 0.5f, close.y + close.h - 0.5f)); // half-open bounds
    // Just outside on every side misses.
    CHECK(!cae::ui::fx::toast_close_hit(toast, close.x - 0.5f, close.y + 9.0f));
    CHECK(!cae::ui::fx::toast_close_hit(toast, close.x + close.w + 0.5f, close.y + 9.0f));
    CHECK(!cae::ui::fx::toast_close_hit(toast, close.x + 9.0f, close.y - 0.5f));
    CHECK(!cae::ui::fx::toast_close_hit(toast, close.x + 9.0f, close.y + close.h + 0.5f));
    // A point on the toast body (left of the close square) is copy
    // territory, never the ×.
    CHECK(cae::ui::fx::toast_rect_contains(toast, toast.x + 10.0f, toast.y + toast.h * 0.5f));
    CHECK(!cae::ui::fx::toast_close_hit(toast, toast.x + 10.0f, toast.y + toast.h * 0.5f));
    // A degenerate toast rect has no close square at all.
    const cae::ui::fx::ToastRect flat{100.0f, 50.0f, 0.0f, 40.0f};
    const cae::ui::fx::ToastRect flat_close = cae::ui::fx::toast_close_rect(flat);
    CHECK(!cae::ui::fx::toast_close_hit(flat, 0.0f, 0.0f));
    CHECK(flat_close.w == 0.0f && flat_close.h == 0.0f);
}

TEST(toast_remove_at_drops_only_that_index) {
    // Middle removal keeps the order of the survivors.
    std::vector<int> toasts{0, 1, 2, 3, 4};
    CHECK(cae::ui::fx::toast_remove_at(toasts, 2));
    const std::vector<int> after{0, 1, 3, 4};
    CHECK(toasts == after);
    // First and last edges work too.
    CHECK(cae::ui::fx::toast_remove_at(toasts, 0));
    const std::vector<int> no_head{1, 3, 4};
    CHECK(toasts == no_head);
    CHECK(cae::ui::fx::toast_remove_at(toasts, toasts.size() - 1));
    const std::vector<int> no_tail{1, 3};
    CHECK(toasts == no_tail);
    // Out-of-bounds is a no-op that reports false — a stale hit can never
    // drop the wrong toast.
    CHECK(!cae::ui::fx::toast_remove_at(toasts, 2));
    CHECK(!cae::ui::fx::toast_remove_at(toasts, 99));
    std::vector<int> untouched{1, 3};
    CHECK(toasts == untouched);
    // An empty stack refuses quietly.
    std::vector<int> empty;
    CHECK(!cae::ui::fx::toast_remove_at(empty, 0));
    CHECK(empty.empty());
    // Down to a single element, then gone.
    CHECK(cae::ui::fx::toast_remove_at(untouched, 0));
    CHECK(untouched.size() == 1);
    CHECK(cae::ui::fx::toast_remove_at(untouched, 0));
    CHECK(untouched.empty());
}

// --- 0.77.0: word-count popover (ui/wc_popover.hpp) --------------------------

TEST(wc_line_count_follows_the_editor) {
    // A trailing newline closes the last line rather than opening an empty
    // one; an empty buffer has no lines.
    CHECK(cae::ui::fx::wc_line_count("") == 0);
    CHECK(cae::ui::fx::wc_line_count("a") == 1);
    CHECK(cae::ui::fx::wc_line_count("a\n") == 1);
    CHECK(cae::ui::fx::wc_line_count("a\nb") == 2);
    CHECK(cae::ui::fx::wc_line_count("a\nb\n") == 2);
    CHECK(cae::ui::fx::wc_line_count("a\r\nb\r\n") == 2);
    CHECK(cae::ui::fx::wc_line_count("\n\n") == 2);
    CHECK(cae::ui::fx::wc_line_count("\r\n") == 1);
}

TEST(wc_chars_no_spaces_counts_code_points) {
    // Spaces, tabs and line endings are dropped; multibyte characters count
    // once, over the trailing-newline-free view.
    CHECK(cae::ui::fx::wc_chars_no_spaces("") == 0);
    CHECK(cae::ui::fx::wc_chars_no_spaces("a  b") == 2);
    CHECK(cae::ui::fx::wc_chars_no_spaces("a b\nc\n") == 3);
    CHECK(cae::ui::fx::wc_chars_no_spaces("h\xc3\xa9llo") == 5);
    CHECK(cae::ui::fx::wc_chars_no_spaces("\t\r\n") == 0);
}

TEST(wc_popover_rows_label_and_value) {
    // Fixed display order: words, characters, characters (no spaces), lines,
    // bytes.
    const std::string text = "hello world\nsecond line\n";
    const auto rows = cae::ui::fx::wc_popover_rows(text);
    CHECK(rows.size() == 5);
    CHECK(rows[0].first == "words");
    CHECK(rows[0].second == "4");
    CHECK(rows[1].first == "characters");
    CHECK(rows[1].second == "23");  // the trailing newline is not counted
    CHECK(rows[2].first == "characters (no spaces)");
    CHECK(rows[2].second == "20");
    CHECK(rows[3].first == "lines");
    CHECK(rows[3].second == "2");
    CHECK(rows[4].first == "bytes");
    CHECK(rows[4].second == "24");  // raw size, trailing newline included
    // Singular values ride the same rows; an empty buffer draws no segment
    // in the status bar and gets no rows either.
    const auto one = cae::ui::fx::wc_popover_rows("x");
    CHECK(one.size() == 5);
    CHECK(one[0].second == "1");
    CHECK(cae::ui::fx::wc_popover_rows("").empty());
}

// --- 0.78.0: zoom badge (ui/zoom_badge.hpp) ----------------------------------

TEST(zoom_percent_rounds_half_up_over_the_ladder) {
    // Every ladder rung against the 16 px base: 75, 81, 88, 100, 113, 125,
    // 138, 150, 163 and 175 — the half-percent rungs round up (14 px is
    // 87.5 %, 18 px is 112.5 %, 26 px is 162.5 %).
    CHECK(cae::ui::fx::zoom_percent(12) == 75);
    CHECK(cae::ui::fx::zoom_percent(13) == 81);
    CHECK(cae::ui::fx::zoom_percent(14) == 88);
    CHECK(cae::ui::fx::zoom_percent(16) == 100);
    CHECK(cae::ui::fx::zoom_percent(18) == 113);
    CHECK(cae::ui::fx::zoom_percent(20) == 125);
    CHECK(cae::ui::fx::zoom_percent(22) == 138);
    CHECK(cae::ui::fx::zoom_percent(24) == 150);
    CHECK(cae::ui::fx::zoom_percent(26) == 163);
    CHECK(cae::ui::fx::zoom_percent(28) == 175);
    // Doubling the base doubles the percentage.
    CHECK(cae::ui::fx::zoom_percent(32) == 200);
    CHECK(cae::ui::fx::zoom_percent(8) == 50);
    // A non-positive size or base reads as 100 % rather than inventing a
    // negative or zero chip.
    CHECK(cae::ui::fx::zoom_percent(0) == 100);
    CHECK(cae::ui::fx::zoom_percent(-4) == 100);
    CHECK(cae::ui::fx::zoom_percent(16, 0) == 100);
}

TEST(zoom_percent_label_hides_at_100) {
    // The badge never draws at the default zoom: empty label.
    CHECK(cae::ui::fx::zoom_percent_label(16).empty());
    CHECK(cae::ui::fx::zoom_percent_label(16, 0).empty());
    CHECK(cae::ui::fx::zoom_percent_label(0).empty());
    // Off the default, the label names the rounded percentage.
    CHECK(cae::ui::fx::zoom_percent_label(20) == "125%");
    CHECK(cae::ui::fx::zoom_percent_label(12) == "75%");
    CHECK(cae::ui::fx::zoom_percent_label(28) == "175%");
    CHECK(cae::ui::fx::zoom_percent_label(14) == "88%");
    CHECK(cae::ui::fx::zoom_percent_label(18) == "113%");
}

TEST(zoom_badge_flashes_for_two_seconds_then_fades) {
    // A never-zoomed session never shows the badge.
    CHECK(!cae::ui::fx::zoom_badge_visible(0, 999999));
    CHECK(cae::ui::fx::zoom_badge_alpha(0, 999999) == 0.0f);
    // The hold window: born at 1000, on from the same tick to just under
    // two seconds, gone at exactly the hold.
    CHECK(cae::ui::fx::zoom_badge_visible(1000, 1000));
    CHECK(cae::ui::fx::zoom_badge_visible(1000, 2999));
    CHECK(!cae::ui::fx::zoom_badge_visible(1000, 3000));
    // A clock reading behind the stamp shows nothing (no negative age).
    CHECK(!cae::ui::fx::zoom_badge_visible(1000, 999));
    // Alpha runs full until the fade tail, then down to zero across it.
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 1000) == 1.0f);
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2700) == 1.0f);  // age 1700: fade not started
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2800) < 0.67f);  // age 1800: 100 ms into the 300 ms tail
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2850) == 0.5f);  // age 1850: halfway down the tail
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2999) < 0.01f);
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 3000) == 0.0f);  // past the hold
    // Reduced motion is a plain show/hide at full opacity — no fade tail.
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2800, true) == 1.0f);
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 2999, true) == 1.0f);
    CHECK(cae::ui::fx::zoom_badge_alpha(1000, 3000, true) == 0.0f);
}

// --- 0.78.0: unsaved-changes dot (ui/tab_dot.hpp) ----------------------------

TEST(tab_dot_shows_on_dirty_tabs_pinned_or_not) {
    // The whole story is dirty: an unpinned dirty tab shows the dot.
    CHECK(cae::ui::dots::tab_dot_visible(true, false, false, false));
    // A pin never suppresses the dot — the pin bar lives on the left edge,
    // the dot on the right, both read at once.
    CHECK(cae::ui::dots::tab_dot_visible(true, true, false, false));
    // A clean tab never shows one.
    CHECK(!cae::ui::dots::tab_dot_visible(false, false, false, false));
    CHECK(!cae::ui::dots::tab_dot_visible(false, true, false, false));
}

TEST(tab_dot_hides_while_renaming_or_overflowing) {
    // The inline rename replaces the label the dot would ride beside.
    CHECK(!cae::ui::dots::tab_dot_visible(true, false, true, false));
    CHECK(!cae::ui::dots::tab_dot_visible(true, true, true, false));
    // An overflowing label hides the dot rather than rendering it over the
    // clipped glyphs.
    CHECK(!cae::ui::dots::tab_dot_visible(true, false, false, true));
    // But a clean rename or overflow stays hidden regardless — dirty is
    // the gate, the rest only suppress.
    CHECK(!cae::ui::dots::tab_dot_visible(false, false, true, true));
}

TEST(tab_dot_overflow_follows_the_strip_clip) {
    // The strip clips the label 32 px short of the tab's right edge; the
    // dot is painted just right of that clip. A label at or under the clip
    // leaves a clear gap, past it collides.
    CHECK(!cae::ui::dots::tab_dot_overflows(80.0f, 124.0f));  // 80 <= 92: fits
    CHECK(cae::ui::dots::tab_dot_overflows(93.0f, 124.0f));   // past the clip
    CHECK(!cae::ui::dots::tab_dot_overflows(100.0f, 132.0f)); // exact fit
    CHECK(cae::ui::dots::tab_dot_overflows(101.0f, 132.0f));  // one px over
    // A degenerate tab width overflows.
    CHECK(cae::ui::dots::tab_dot_overflows(0.0f, 0.0f));
}

// --- 0.80.0: mandatory-update gate (ui/update_gate.hpp) ---------------------

TEST(attach_gate_blocks_a_build_below_the_minimum_offline) {
    // 0.40.0 is refused even with no cached answer, no network and no pending
    // update: the old exe never reaches the core.
    const auto old = cae::ui::fx::attach_gate("0.40.0", "", false);
    CHECK(old.blocked);
    CHECK(old.below_minimum);
    CHECK(old.reason.find("v0.40.0") != std::string::npos);
    CHECK(old.reason.find("minimum supported v0.75.0") != std::string::npos);
    CHECK(old.reason.find("0.75.0") != std::string::npos);
    CHECK(old.reason.find("update required") == 0);
    // The state phrase rides in the parentheses when the updater is working.
    const auto working = cae::ui::fx::attach_gate("0.40.0", "0.80.0", true, "downloading the update now");
    CHECK(working.blocked && working.below_minimum);
    CHECK(working.reason.find("(downloading the update now)") != std::string::npos);
    // The chip reads `update required` for a too-old build, `update` otherwise.
    CHECK(cae::ui::fx::gate_chip_label(old) == "update required");
    CHECK(cae::ui::fx::gate_chip_label(working) == "update required");
    // 0.74.9 is the last build below the line; 0.75.0 is the first allowed one.
    CHECK(cae::ui::fx::attach_gate("0.74.9", "", false).below_minimum);
    CHECK(!cae::ui::fx::attach_gate("0.75.0", "", false).blocked);
}

TEST(attach_gate_blocks_while_a_newer_release_is_known_or_pending) {
    // A current build with no answer is open.
    const auto idle = cae::ui::fx::attach_gate("0.80.0", "", false);
    CHECK(!idle.blocked);
    CHECK(!idle.below_minimum);
    CHECK(idle.reason.empty());
    CHECK(cae::ui::fx::gate_chip_label(idle).empty());
    // Same version known: open.
    CHECK(!cae::ui::fx::attach_gate("0.80.0", "0.80.0", false).blocked);
    // A newer release known: blocked with the old wording.
    const auto newer = cae::ui::fx::attach_gate("0.80.0", "0.80.1", false, "downloading the update now");
    CHECK(newer.blocked);
    CHECK(!newer.below_minimum);
    // ASCII-only checks: the middle dots are UTF-8 bytes and must not depend on source encoding.
    CHECK(newer.reason.rfind("update required ", 0) == 0);
    CHECK(newer.reason.find("v0.80.1 is newer than v0.80.0") != std::string::npos);
    CHECK(newer.reason.find("inject is locked until Caesium updates (downloading the update now)") != std::string::npos);
    CHECK(cae::ui::fx::gate_chip_label(newer) == "update");
    // Pending with no latest string: still blocked, generic target.
    const auto pending = cae::ui::fx::attach_gate("0.80.0", "", true);
    CHECK(pending.blocked);
    CHECK(pending.reason.find("a newer release is newer than v0.80.0") != std::string::npos);
    CHECK(pending.reason.find("(downloading the update now)") != std::string::npos);
    // Junk installed version is neither old nor newer.
    CHECK(!cae::ui::fx::attach_gate("nightly", "0.80.1", false).blocked);
}

// --- 0.81.0: modal layout on narrow windows (ui/modal_layout.hpp) -----------

TEST(updates_modal_fits_narrow_windows) {
    using namespace cae::ui::fx;
    // Wide window: the preferred 520x360 box is kept.
    const ModalBox wide = fit_modal(520.f, 360.f, 1920.f, 1080.f);
    CHECK(wide.width == 520.f && wide.height == 360.f);
    const ModalBox mid = fit_modal(520.f, 360.f, 1440.f, 900.f);
    CHECK(mid.width == 520.f && mid.height == 360.f);
    // 390 px window: the old fixed 520 box was wider than the window; now the
    // box leaves 12 px on each side and the left edge (mode line, buttons) is
    // inside the window.
    const ModalBox narrow = fit_modal(520.f, 360.f, 390.f, 844.f);
    CHECK(narrow.width == 366.f);
    CHECK(narrow.width < 390.f);
    CHECK(narrow.height == 360.f);
    // Short window: height leaves the outer frame margin, never under 180.
    const ModalBox shortw = fit_modal(520.f, 360.f, 1280.f, 220.f);
    CHECK(shortw.height == 160.f ? false : shortw.height == 180.f);
    const ModalBox tinier = fit_modal(520.f, 360.f, 1280.f, 200.f);
    CHECK(tinier.height == 180.f);
    // Footer buttons: three 110 px buttons fit at 320 px content width; at the
    // 326 px of the 390 modal (366 - 2*20 padding) they are shrunk, never 0.
    const float pad = 40.f;
    CHECK(modal_button_width(1000.f, 3, 110.f, 8.f) == 110.f);
    const float bw = modal_button_width(narrow.width - pad, 3, 110.f, 8.f);
    CHECK(bw > 90.f && bw < 110.f);
    CHECK(bw * 3.f + 8.f * 2.f <= narrow.width - pad + 0.01f);
    CHECK(modal_button_width(100.f, 3, 110.f, 8.f) == 40.f);
    // Scrolling child height: 360 - 164 = 196 as before on a full box, 80 on a
    // very short one.
    CHECK(modal_child_height(360.f, 164.f, 80.f) == 196.f);
    CHECK(modal_child_height(220.f, 164.f, 80.f) == 80.f);
    // 390 px box: taller (480) so wrapped lines above still leave 80 px of notes
    // and the footer row stays inside the box.
    const float notes390 = modal_child_height(480.f, 310.f + 58.f, 80.f);
    CHECK(notes390 == 112.f);
    // The 58 px reserved after the notes hold the gap, the 30 px button row
    // and the 16 px bottom padding: 8 + 30 + 16 = 54 <= 58.
    CHECK(480.f - (310.f + notes390) == 58.f);
}

// --- 0.90.0: idle auto-save (ui/auto_save.hpp) ------------------------------

TEST(auto_save_disabled_interval_never_fires) {
    // intervalMs 0 disables the whole thing, dirty or not, idle or not.
    CHECK(auto_save_should_fire(true, 1000, 60000, 1500, 0) == 0);
    CHECK(auto_save_should_fire(true, 0, 60000, 0, 0) == 0);
}

TEST(auto_save_fires_when_dirty_and_both_windows_reached) {
    // Five-plus minutes of a stale edit past both windows: it fires.
    CHECK(auto_save_should_fire(true, 1000, 60000, 1500, 1500) == 1);
    // A long idle window with a short interval still fires once both are met.
    CHECK(auto_save_should_fire(true, 1000, 60000, 10000, 1500) == 1);
    CHECK(auto_save_should_fire(true, 1000, 60000, 1500, 10000) == 1);
}

TEST(auto_save_clean_tab_never_fires) {
    CHECK(auto_save_should_fire(false, 1000, 60000, 1500, 1500) == 0);
    CHECK(auto_save_should_fire(false, 0, 0, 1500, 1500) == 0);
}

TEST(auto_save_not_idle_does_not_fire) {
    // One tick after the edit: neither window has passed.
    CHECK(auto_save_should_fire(true, 59999, 60000, 1500, 1500) == 0);
    // One millisecond short of both windows.
    CHECK(auto_save_should_fire(true, 60000 - 1499, 60000, 1500, 1500) == 0);
}

TEST(auto_save_exactly_at_the_boundary_fires) {
    CHECK(auto_save_should_fire(true, 58500, 60000, 1500, 1500) == 1);
    // Long idle window met exactly, interval passed long ago.
    CHECK(auto_save_should_fire(true, 50000, 60000, 10000, 1500) == 1);
}

TEST(auto_save_untimed_or_backwards_clock_never_fires) {
    // A zero last-edit tick reads as "not timed" (freshly restored dirty tab).
    CHECK(auto_save_should_fire(true, 0, 60000, 1500, 1500) == 0);
    // A clock reading behind the edit stamp is the same.
    CHECK(auto_save_should_fire(true, 61000, 60000, 1500, 1500) == 0);
}

TEST(auto_save_label_counts_the_seconds) {
    CHECK(auto_save_label(12000, 24500) == "autosave in 12s");
    CHECK(auto_save_label(12000, 13000) == "autosave in 1s");
    CHECK(auto_save_label(12000, 12000) == "autosave now");
    CHECK(auto_save_label(12000, 11999) == "autosave now");
    CHECK(auto_save_label(12000, 0) == "autosave now");
}

// --- 0.90.0: session word totals (ui/session_words.hpp) ---------------------

TEST(session_word_line_single_tab_is_silent) {
    CHECK(session_word_line({}) == "");
    CHECK(session_word_line({{5, 10}}) == "");
    // Even a single big tab stays quiet: its own segment already speaks.
    CHECK(session_word_line({{300, 4000}}) == "");
}

TEST(session_word_line_sums_every_open_tab) {
    // 3+120 words, 100+4467 chars, the shape the status bar shows.
    CHECK(session_word_line({{3, 100}, {120, 4467}}) == "123w 4567c");
    CHECK(session_word_line({{1, 1}, {1, 1}, {1, 1}}) == "3w 3c");
}

TEST(session_word_line_zero_words_still_reports_the_chars) {
    CHECK(session_word_line({{0, 0}, {0, 0}}) == "0w 0c");
    CHECK(session_word_line({{0, 40}, {0, 27}}) == "0w 67c");
}

using namespace cae::ui::close_others;
// --- 0.91.0: close other tabs (ui/close_others.hpp) --------------------------

TEST(close_other_indices_skips_only_the_keep) {
    // 3 tabs, keep the middle: 0 and 2 are the victims, ascending.
    const auto middle = close_other_indices(3, 1);
    CHECK(middle.size() == 2);
    CHECK(middle[0] == 0);
    CHECK(middle[1] == 2);
}

TEST(close_other_indices_keep_last_and_single_tab) {
    // Keeping the last tab still closes the two before it, ascending.
    const auto last = close_other_indices(3, 2);
    CHECK(last.size() == 2);
    CHECK(last[0] == 0);
    CHECK(last[1] == 1);
    // A single tab closes nobody — the menu item is its own keep.
    CHECK(close_other_indices(1, 0).empty());
}

TEST(close_others_protects_pinned_is_a_constant_yes) {
    // The guarantee lives in the wiring (the helper is pin-blind); the
    // constant just locks the contract so a future rewrite cannot drop it.
    CHECK(close_others_protects_pinned() == 1);
}

// --- 0.91.0: session line in the close guard (ui/close_guard.hpp) -----------

TEST(close_guard_session_summary_silent_without_a_story) {
    // Nothing dirty: the count line already says "0 unsaved edits" is not
    // showing, and the strip itself never fires clean.
    CHECK(close_guard_session_summary(0, 5).empty());
    // One open tab: "1 of 1" adds nothing the prompt does not say.
    CHECK(close_guard_session_summary(1, 1).empty());
    CHECK(close_guard_session_summary(2, 1).empty());
}

TEST(close_guard_session_summary_singular_and_plural) {
    CHECK(close_guard_session_summary(1, 5) == "1 of 5 tabs has unsaved edits");
    CHECK(close_guard_session_summary(2, 5) == "2 of 5 tabs have unsaved edits");
    CHECK(close_guard_session_summary(5, 5) == "5 of 5 tabs have unsaved edits");
}

// --- 0.92.0: crash recovery snapshots (ui/recovery.hpp) ----------------------

TEST(recovery_file_name_prefixes_and_keeps_spaces) {
    CHECK(recovery_file_name("demo.lua") == "recovery-demo.lua");
    // Spaces are filename-safe and ride along unchanged.
    CHECK(recovery_file_name("my script.lua") == "recovery-my script.lua");
    // An empty tab name has nothing to anchor a file on.
    CHECK(recovery_file_name("").empty());
}

TEST(recovery_file_name_replaces_unsafe_characters) {
    // Every character Windows refuses in a file name becomes exactly one dash.
    CHECK(recovery_file_name("a/b\\c:d*e?f\"g<h>i|j.lua") ==
          "recovery-a-b-c-d-e-f-g-h-i-j.lua");
    // No collapsing: two bad neighbours make two dashes.
    CHECK(recovery_file_name("x?.lua") == "recovery-x-.lua");
}

TEST(recovery_should_snapshot_gate_edges) {
    // Interval 0 disables the whole thing, even a dirty tab at a huge tick.
    CHECK(recovery_should_snapshot(true, 999999ull, 0ull, 0ull) == 0);
    // A clean tab never fires.
    CHECK(recovery_should_snapshot(false, 20000ull, 0ull, 10000ull) == 0);
    // One tick short of the interval stays quiet.
    CHECK(recovery_should_snapshot(true, 19999ull, 10000ull, 10000ull) == 0);
    // Exactly at the boundary fires, and any tick past it too.
    CHECK(recovery_should_snapshot(true, 20000ull, 10000ull, 10000ull) == 1);
    CHECK(recovery_should_snapshot(true, 123456ull, 10000ull, 10000ull) == 1);
}

// --- 0.92.0: hub run counter in the header (ui/session_streak.hpp) -----------

TEST(hub_runs_label_silent_singular_plural) {
    // A fresh profile has run nothing: the label hides.
    CHECK(hub_runs_label(0).empty());
    CHECK(hub_runs_label(1) == "1 run");
    CHECK(hub_runs_label(2) == "2 runs");
    CHECK(hub_runs_label(17) == "17 runs");
}

// --- 0.101.0: design tokens, contrast and topbar layout (ui/design.hpp) ------

TEST(design_contrast_ratio_matches_wcag) {
    // Black on white is the 21:1 ceiling; a colour against itself is 1:1.
    const float bw = cae::ui::design::contrast_ratio(0x000000, 0xFFFFFF);
    CHECK(bw > 20.9f && bw < 21.1f);
    CHECK(cae::ui::design::contrast_ratio(0x123456, 0x123456) > 0.99f);
    CHECK(cae::ui::design::contrast_ratio(0x123456, 0x123456) < 1.01f);
    // The ratio is symmetric: order never changes the answer.
    const float a = cae::ui::design::contrast_ratio(0x3BE8C8, 0x070B10);
    const float b = cae::ui::design::contrast_ratio(0x070B10, 0x3BE8C8);
    CHECK(a > 12.0f && a < 13.5f);
    CHECK(a == b);
}

TEST(theme_palettes_meet_contrast_targets) {
    const auto& list = cae::ui::theme_colors();
    CHECK(list.size() >= 9);
    for (size_t i = 0; i < list.size(); ++i) {
        const cae::ui::ThemeColors& t = list[i];
        // Every id is unique so theme_index_for finds the right skin.
        for (size_t j = i + 1; j < list.size(); ++j) CHECK(std::string(t.id) != list[j].id);
        const uint32_t grounds[] = {t.background, t.surface, t.surface_raised};
        for (const uint32_t ground : grounds) {
            // Body text is high contrast; dim and faint text still pass AA.
            CHECK(cae::ui::design::contrast_ratio(t.text, ground) >= 7.0f);
            CHECK(cae::ui::design::contrast_ratio(t.text_dim, ground) >= 4.5f);
            CHECK(cae::ui::design::contrast_ratio(t.text_faint, ground) >= 4.5f);
            // Accent is a UI colour: 3:1 against every surface step.
            CHECK(cae::ui::design::contrast_ratio(t.accent, ground) >= 3.0f);
            // Status colours carry small labels, so they pass AA too.
            CHECK(cae::ui::design::contrast_ratio(t.success, ground) >= 4.5f);
            CHECK(cae::ui::design::contrast_ratio(t.warning, ground) >= 4.5f);
            CHECK(cae::ui::design::contrast_ratio(t.danger, ground) >= 4.5f);
        }
        // Text on a filled accent button stays readable.
        CHECK(cae::ui::design::contrast_ratio(t.accent_text, t.accent) >= 4.5f);
    }
}

TEST(topbar_slots_never_overlap) {
    using cae::ui::design::topbar_slots;
    const float widths[] = {1920.0f, 1440.0f, 1366.0f, 1280.0f, 1024.0f, 860.0f, 760.0f, 390.0f};
    const float target_w = 208.0f;
    const float attach_w = 72.0f;
    const float sandbox_w = 84.0f;
    const float gap = 8.0f;
    for (const float width : widths) {
        // Same numbers draw_chrome feeds the solver: the compact bar drops the
        // text labels and the rgb chip, and the pill only exists when wide.
        const bool compact = width < 860.0f;
        const float brand_right = width < 520.0f ? 52.0f : (compact ? 112.0f : 190.0f);
        const float right_cluster = compact ? 318.0f : 600.0f;
        for (const float pill_w : {0.0f, compact ? 0.0f : 120.0f}) {
            const auto s = topbar_slots(width, brand_right, right_cluster, pill_w, target_w,
                                        attach_w, sandbox_w, gap);
            CHECK(s.right_x > 0.0f);
            if (s.show_pill) {
                CHECK(s.pill_x >= brand_right);
                CHECK(s.pill_x + s.pill_w <= s.right_x - gap + 0.01f);
            }
            if (s.show_target) {
                CHECK(s.target_x >= brand_right + gap - 0.01f);
                CHECK(s.attach_x >= s.target_x + s.target_w + gap - 0.01f);
            }
            if (s.show_attach) {
                if (s.sandbox_w > 0.0f) {
                    CHECK(s.sandbox_x >= s.attach_x + s.attach_w + gap - 0.01f);
                    CHECK(s.sandbox_x + s.sandbox_w <= s.right_x - gap + 0.01f);
                    if (s.show_pill) CHECK(s.sandbox_x + s.sandbox_w <= s.pill_x - gap + 0.01f);
                } else {
                    // Attach-only fallback: the sandbox button is hidden and
                    // the attach button still sits inside the free space.
                    CHECK(s.sandbox_x < 0.0f);
                    CHECK(s.attach_x + s.attach_w <= s.right_x - gap + 0.01f);
                }
            }
        }
    }
}

TEST(topbar_slots_hide_target_before_attach) {
    using cae::ui::design::topbar_slots;
    // Wide window: target, attach and sandbox all fit.
    const auto wide = topbar_slots(1920.0f, 190.0f, 600.0f, 120.0f, 208.0f, 72.0f, 84.0f);
    CHECK(wide.show_pill && wide.show_target && wide.show_attach);
    // 1280 with the connected pill: the target picker drops, attach stays.
    const auto mid = topbar_slots(1280.0f, 190.0f, 600.0f, 120.0f, 208.0f, 72.0f, 84.0f);
    CHECK(mid.show_pill);
    CHECK(!mid.show_target);
    CHECK(mid.show_attach);
    CHECK(mid.attach_x >= 190.0f + 8.0f);
    // 390: nothing fits between brand and cluster, so the attach group hides.
    const auto tiny = topbar_slots(390.0f, 190.0f, 600.0f, 0.0f, 208.0f, 72.0f, 84.0f);
    CHECK(!tiny.show_target);
    CHECK(!tiny.show_attach);
}

TEST(topbar_slots_attach_only_fallback) {
    using cae::ui::design::topbar_slots;
    // Phone width in simple mode: brand 52 and a 194 px right cluster (mode
    // switch, settings, minimize) leave room for the attach button alone.
    const auto phone = topbar_slots(390.0f, 52.0f, 194.0f, 0.0f, 208.0f, 72.0f, 84.0f);
    CHECK(!phone.show_target);
    CHECK(phone.show_attach);
    CHECK(phone.attach_w == 72.0f);
    CHECK(phone.sandbox_w == 0.0f);
    CHECK(phone.sandbox_x < 0.0f);
    CHECK(phone.attach_x >= 52.0f + 8.0f - 0.01f);
    CHECK(phone.attach_x + phone.attach_w <= phone.right_x - 8.0f + 0.01f);
    // No room at all: the attach button hides too.
    const auto none = topbar_slots(390.0f, 190.0f, 600.0f, 0.0f, 208.0f, 72.0f, 84.0f);
    CHECK(!none.show_attach);
    CHECK(none.attach_x < 0.0f);
}

TEST(topbar_chrome_keeps_simple_mode_clean) {
    using cae::ui::design::topbar_chrome;
    // Simple mode: no update chip while nothing needs attention, no themes or help.
    const auto simple = topbar_chrome(true, false, false);
    CHECK(!simple.update_chip);
    CHECK(!simple.themes);
    CHECK(!simple.help);
    // Simple mode still shows the update chip when an update needs attention.
    const auto simple_update = topbar_chrome(true, true, false);
    CHECK(simple_update.update_chip);
    CHECK(!simple_update.themes);
    CHECK(!simple_update.help);
    // Advanced mode shows everything on a normal window.
    const auto adv = topbar_chrome(false, false, false);
    CHECK(adv.update_chip);
    CHECK(adv.themes);
    CHECK(adv.help);
    // Tiny windows drop themes and help in advanced mode too.
    const auto tiny = topbar_chrome(false, false, true);
    CHECK(!tiny.update_chip);
    CHECK(!tiny.themes);
    CHECK(!tiny.help);
    // An update that needs attention shows the chip even on a tiny window.
    const auto tiny_update = topbar_chrome(false, true, true);
    CHECK(tiny_update.update_chip);
    CHECK(!tiny_update.themes);
    CHECK(!tiny_update.help);
}

TEST(toast_slide_offset_eases_in_and_respects_reduce_motion) {
    using cae::ui::design::toast_slide_offset;
    using cae::ui::design::kToastSlidePx;
    // At birth the toast sits one slide away, then settles to zero.
    CHECK(toast_slide_offset(100, 100, false) == kToastSlidePx);
    CHECK(toast_slide_offset(100 + 90, 100, false) > 0.0f);
    CHECK(toast_slide_offset(100 + 90, 100, false) < kToastSlidePx);
    CHECK(toast_slide_offset(100 + 180, 100, false) == 0.0f);
    CHECK(toast_slide_offset(100 + 500, 100, false) == 0.0f);
    // Reduce motion never slides.
    CHECK(toast_slide_offset(100, 100, true) == 0.0f);
    CHECK(toast_slide_offset(100 + 40, 100, true) == 0.0f);
}

TEST(welcome_visible_only_on_a_fresh_scratch_tab) {
    using cae::ui::design::welcome_visible;
    CHECK(welcome_visible(true, false, false, false));
    CHECK(!welcome_visible(false, false, false, false));
    CHECK(!welcome_visible(true, true, false, false));
    CHECK(!welcome_visible(true, false, true, false));
    CHECK(!welcome_visible(true, false, false, true));
}

TEST(problem_ref_reads_file_and_line) {
    using namespace cae::ui::fx;
    const auto file = parse_problem_ref("script.lua:9: attempt to index nil with 'Character'");
    CHECK(file.file == "script.lua" && file.line == 9);
    const auto path = parse_problem_ref("C:\\scripts\\farm.lua:21: boom");
    CHECK(path.file == "C:\\scripts\\farm.lua" && path.line == 21);
    const auto lint = parse_problem_ref("line 3: wait() is deprecated; use task.wait()");
    CHECK(lint.file.empty() && lint.line == 3);
    const auto bare = parse_problem_ref("script:7: bad");
    CHECK(bare.file.empty() && bare.line == 7);
    const auto none = parse_problem_ref("attempt to call a nil value");
    CHECK(none.file.empty() && none.line == 0);
    const auto online = parse_problem_ref("model line 12: missing");
    CHECK(online.file.empty() && online.line == 12);
    const auto weird = parse_problem_ref("online 4: not a ref");
    CHECK(weird.file.empty() && weird.line == 0);
}

TEST(problems_merge_editor_and_output_rows) {
    using namespace cae::ui::fx;
    std::vector<ProblemTab> tabs = {
        {"script.lua", "local spare = 1\nwait(0.5)\nprint(spare)\nreturn spare\nprint(spare)\n"},
    };
    auto live = editor_problems(tabs);
    CHECK(live.size() == 2);
    CHECK(live[0].source == ProblemSource::Editor);
    CHECK(live[0].severity == ProblemSeverity::Warn);
    CHECK(live[0].file == "script.lua" && live[0].line == 2);
    CHECK(live[0].text == "wait() is deprecated; use task.wait()");
    CHECK(live[0].fix == ProblemFix::Deprecated);
    CHECK(live[0].token == "wait" && live[0].column == 0 && live[0].length == 4);
    CHECK(live[1].line == 5 && live[1].fix == ProblemFix::None);
    CHECK(live[1].token.empty() && live[1].column == 0 && live[1].length == 12);
    CHECK(live[1].text == "code after return never runs");

    std::vector<ProblemLogLine> log = {
        {"print", "hello", "12:04:10"},
        {"warn", "lint: line 2: wait() is deprecated; use task.wait()", "12:04:11"},
        {"error", "script.lua:9: attempt to index nil with 'Character'", "12:04:12"},
        {"warn", "lint: line 7: variable 'old' is never used; prefix with '_' to silence", "12:04:12"},
        {"error", "HttpPost is not available in this core", "12:04:13"},
    };
    auto output = output_problems(log);
    CHECK(output.size() == 4);
    CHECK(output[0].severity == ProblemSeverity::Warn);
    CHECK(output[0].line == 2 && output[0].file.empty());
    CHECK(output[0].text == "wait() is deprecated; use task.wait()");
    CHECK(output[1].severity == ProblemSeverity::Error);
    CHECK(output[1].file == "script.lua" && output[1].line == 9);
    CHECK(output[1].text == "attempt to index nil with 'Character'");
    CHECK(output[1].time == "12:04:12");
    CHECK(output[2].line == 7 && output[2].text == "variable 'old' is never used; prefix with '_' to silence");
    CHECK(output[3].line == 0 && output[3].file.empty());
    CHECK(output[3].text == "HttpPost is not available in this core");

    auto merged = merge_problems(live, output);
    CHECK(merged.size() == 5);
    for (const auto& row : merged) {
        CHECK(!(row.source == ProblemSource::Output && row.text == "wait() is deprecated; use task.wait()"));
    }
    sort_problems(merged);
    CHECK(merged[0].severity == ProblemSeverity::Error);
    CHECK(merged[0].file == "script.lua" && merged[0].line == 9);
    CHECK(merged[1].severity == ProblemSeverity::Error && merged[1].file.empty());
    CHECK(merged[2].source == ProblemSource::Editor && merged[2].line == 2);
    CHECK(merged[3].source == ProblemSource::Editor && merged[3].line == 5);
    CHECK(merged[4].source == ProblemSource::Output && merged[4].line == 7);
}

TEST(problems_filter_search_and_counts) {
    using namespace cae::ui::fx;
    std::vector<ProblemRow> rows;
    ProblemRow warn;
    warn.source = ProblemSource::Editor;
    warn.severity = ProblemSeverity::Warn;
    warn.file = "script.lua";
    warn.line = 4;
    warn.text = "wait() is deprecated; use task.wait()";
    warn.fix = ProblemFix::Deprecated;
    rows.push_back(warn);
    ProblemRow err;
    err.source = ProblemSource::Output;
    err.severity = ProblemSeverity::Error;
    err.file = "script.lua";
    err.line = 9;
    err.text = "attempt to index nil with 'Character'";
    err.time = "12:04:12";
    rows.push_back(err);
    ProblemRow out_warn;
    out_warn.source = ProblemSource::Output;
    out_warn.severity = ProblemSeverity::Warn;
    out_warn.line = 12;
    out_warn.text = "side task is slow";
    out_warn.time = "12:04:13";
    rows.push_back(out_warn);

    const ProblemCounts counts = count_problems(rows);
    CHECK(counts.errors == 1 && counts.warnings == 2 && counts.fixable == 1);

    CHECK(filter_problems(rows, ProblemFilter::All, "").size() == 3);
    CHECK(filter_problems(rows, ProblemFilter::Errors, "").size() == 1);
    CHECK(filter_problems(rows, ProblemFilter::Warnings, "").size() == 2);
    CHECK(filter_problems(rows, ProblemFilter::All, "  DEPRECATED ").size() == 1);
    CHECK(filter_problems(rows, ProblemFilter::All, "script.lua:9").size() == 1);
    CHECK(filter_problems(rows, ProblemFilter::All, "line 12").size() == 1);
    CHECK(filter_problems(rows, ProblemFilter::All, "warning").size() == 2);
    CHECK(filter_problems(rows, ProblemFilter::Errors, "deprecated").empty());
    CHECK(filter_problems(rows, ProblemFilter::All, "zzz").empty());

    const std::string copied = problem_copy_text(rows);
    CHECK(copied ==
          "script.lua:4: warning: wait() is deprecated; use task.wait()\n"
          "[12:04:12] error: script.lua:9: attempt to index nil with 'Character'\n"
          "[12:04:13] warning: line 12: side task is slow\n");
}

TEST(problems_step_index_wraps_and_matches_tabs) {
    using namespace cae::ui::fx;
    CHECK(step_problem_index(0, -1, true) == -1);
    CHECK(step_problem_index(0, 0, false) == -1);
    CHECK(step_problem_index(3, -1, true) == 0);
    CHECK(step_problem_index(3, -1, false) == 2);
    CHECK(step_problem_index(3, 0, true) == 1);
    CHECK(step_problem_index(3, 2, true) == 0);
    CHECK(step_problem_index(3, 0, false) == 2);
    CHECK(step_problem_index(1, 0, true) == 0);
    CHECK(step_problem_index(4, 9, true) == 0);

    const std::vector<std::string> titles = {"outline-demo.lua", "script.lua", "farm"};
    CHECK(tab_index_for_file("script.lua", titles, 0) == 1);
    CHECK(tab_index_for_file("C:\\scripts\\farm.lua", titles, 0) == 2);
    CHECK(tab_index_for_file("Script.LUAU", titles, 0) == 1);
    CHECK(tab_index_for_file("gone.lua", titles, 2) == 2);
    CHECK(tab_index_for_file("", titles, 0) == 0);
    ProblemRow row;
    row.source = ProblemSource::Output;
    row.file = "gone.lua";
    row.line = 3;
    CHECK(problem_location(row) == "gone.lua:3");
    row.line = 0;
    row.file.clear();
    CHECK(problem_location(row) == "output");
    row.source = ProblemSource::Editor;
    CHECK(problem_location(row).empty());
}

TEST(problems_unused_row_gets_underscore_fix) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua", "local spare = 1\nprint(2)\nlocal function helper() end\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 2);
    CHECK(rows[0].fix == ProblemFix::Underscore);
    CHECK(rows[0].token == "spare");
    CHECK(rows[0].line == 1 && rows[0].column == 6 && rows[0].length == 5);
    CHECK(rows[1].fix == ProblemFix::Underscore);
    CHECK(rows[1].token == "helper");
    CHECK(rows[1].line == 3 && rows[1].column == 15 && rows[1].length == 6);
    const ProblemCounts counts = count_problems(rows);
    CHECK(counts.fixable == 2 && counts.warnings == 2 && counts.errors == 0);
    CHECK(filter_problems(rows, ProblemFilter::All, "spare").size() == 1);
    const cae::FixResult fixed = cae::fix_unused_name(tabs[0].text, 1, "spare");
    CHECK(fixed.changed && fixed.count == 1);
    CHECK(fixed.text == "local _spare = 1\nprint(2)\nlocal function helper() end\n");
    const auto after = editor_problems({{"script.lua", fixed.text}});
    CHECK(after.size() == 1 && after[0].token == "helper");
}

TEST(problems_new_lints_have_no_fix) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua",
         "local score = 1\n"
         "local score = 2\n"
         "if score == 1 then\n"
         "elseif score == 1 then\n"
         "end\n"
         "local pick = score and false or 1\n"
         "for i = 10, 1 do\n"
         "end\n"
         "local a, b = 1\n"
         "print(score, pick, i, a, b)\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 6);
    for (const auto& row : rows) {
        CHECK(row.severity == ProblemSeverity::Warn);
        CHECK(row.source == ProblemSource::Editor);
    }
    CHECK(rows[0].line == 2 && rows[0].text == "variable 'score' shadows a previous declaration at line 1");
    CHECK(rows[0].column == 6 && rows[0].length == 5 && rows[0].token == "score");
    CHECK(rows[0].fix == ProblemFix::None);
    CHECK(rows[1].line == 4 && rows[1].text == "condition 'score == 1' was already checked at line 3");
    CHECK(rows[1].column == 7 && rows[1].length == 10 && rows[1].token.empty());
    CHECK(rows[1].fix == ProblemFix::DropBranch);
    CHECK(rows[2].line == 6 &&
          rows[2].text == "'and' followed by false or nil always picks the value after 'or'; use an if expression");
    CHECK(rows[2].column == 23 && rows[2].length == 5 && rows[2].token == "false");
    CHECK(rows[2].fix == ProblemFix::DeadAndOr);
    CHECK(rows[3].line == 7 && rows[3].text == "this for loop never runs: start is greater than stop with step 1");
    CHECK(rows[3].column == 0 && rows[3].length == 3 && rows[3].token == "for");
    CHECK(rows[3].fix == ProblemFix::None);
    CHECK(rows[4].line == 9 && rows[4].text == "2 names but 1 value; extra names get nil");
    CHECK(rows[4].column == 6 && rows[4].length == 8 && rows[4].token.empty());
    CHECK(rows[4].fix == ProblemFix::None);
    CHECK(rows[5].line == 10 &&
          rows[5].text.find("variable 'b' defined at line 9 is never initialized") != std::string::npos);
    CHECK(rows[5].fix == ProblemFix::None);
}


TEST(problems_comparison_row_gets_parens_fix) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua", "local a = 1\nlocal b = 2\nif not a == b then\n    print(a, b)\nend\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 1);
    CHECK(rows[0].fix == ProblemFix::Parens);
    CHECK(rows[0].token == "not");
    CHECK(rows[0].line == 3 && rows[0].column == 3 && rows[0].length == 3);
    const cae::FixResult fixed = cae::fix_comparison_precedence(tabs[0].text, rows[0].line, rows[0].column);
    CHECK(fixed.changed && fixed.count == 1);
    CHECK(fixed.text == "local a = 1\nlocal b = 2\nif not (a == b) then\n    print(a, b)\nend\n");
    const auto after = editor_problems({{"script.lua", fixed.text}});
    CHECK(after.empty());
}

TEST(problems_chained_comparison_row_gets_chain_fix) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua", "local a = 1\nlocal b = 2\nlocal c = 3\nlocal same = a == b == c\nprint(same)\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 1);
    CHECK(rows[0].fix == ProblemFix::Chain);
    CHECK(rows[0].token == "==");
    CHECK(rows[0].line == 4);
    const cae::FixResult fixed = cae::fix_chained_comparison(tabs[0].text, rows[0].line, rows[0].column);
    CHECK(fixed.changed && fixed.count == 1);
    CHECK(fixed.text == "local a = 1\nlocal b = 2\nlocal c = 3\nlocal same = (a == b) == c\nprint(same)\n");
    const auto after = editor_problems({{"script.lua", fixed.text}});
    CHECK(after.empty());
}


TEST(problems_new_lints_and_fixes) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua",
         "local score = 1\n"
         "local bonus\n"
         "local pick = score and false or bonus\n"
         "if score == 1 then\n"
         "    print(\"one\")\n"
         "elseif score == 1 then\n"
         "    print(\"again\")\n"
         "end\n"
         "local cfg = { a = 1, a = 2 }\n"
         "local part = Instance.new(\"Partt\")\n"
         "local ok = ypcall(function() return part end)\n"
         "print(pick, cfg, ok, bonus)\n"},
    };
    const auto rows = editor_problems(tabs);
    auto row_with = [&](const std::string& text) -> const ProblemRow* {
        for (const ProblemRow& row : rows) {
            if (row.text.find(text) != std::string::npos) return &row;
        }
        return nullptr;
    };
    const ProblemRow* and_or = row_with("always picks the value after 'or'");
    CHECK(and_or != nullptr);
    if (and_or) {
        CHECK(and_or->fix == ProblemFix::DeadAndOr);
        CHECK(and_or->line == 3);
        const cae::FixResult fixed =
            cae::fix_misleading_and_or(tabs[0].text, and_or->line, and_or->column);
        CHECK(fixed.changed);
        CHECK(fixed.text.find("local pick = bonus") != std::string::npos);
    }
    const ProblemRow* dup = row_with("was already checked at line 4");
    CHECK(dup != nullptr);
    if (dup) {
        CHECK(dup->fix == ProblemFix::DropBranch);
        CHECK(dup->line == 6);
        const cae::FixResult fixed =
            cae::fix_duplicate_condition(tabs[0].text, dup->line, dup->column);
        CHECK(fixed.changed);
        CHECK(fixed.text.find("elseif") == std::string::npos);
    }
    const ProblemRow* table = row_with("table field 'a' is a duplicate");
    CHECK(table != nullptr && table->fix == ProblemFix::None);
    const ProblemRow* cls = row_with("unknown class 'Partt'");
    CHECK(cls != nullptr && cls->fix == ProblemFix::None);
    const ProblemRow* dep = row_with("global 'ypcall' is deprecated");
    CHECK(dep != nullptr && dep->fix == ProblemFix::None);
    const ProblemRow* uninit = row_with("never initialized or assigned");
    CHECK(uninit != nullptr && uninit->fix == ProblemFix::None);
    // A call on the left side of `and false or` gets no fix button.
    const auto call_rows = editor_problems(
        {{"call.lua", "local function getFlag() return true end\nlocal x = getFlag() and false or 5\nprint(x)\n"}});
    CHECK(call_rows.size() == 1);
    if (!call_rows.empty()) CHECK(call_rows[0].fix == ProblemFix::None);
}

TEST(problem_line_span_trims_the_line) {
    using namespace cae::ui::fx;
    const TextSpan plain = problem_line_span("    print(\"x\")   ");
    CHECK(plain.start == 4 && plain.length == 10);
    const TextSpan blank = problem_line_span("   \t ");
    CHECK(blank.length == 0);
    CHECK(problem_visual_column("\tlocal x", 1, 4) == 4);
    CHECK(problem_visual_column("\tlocal x", 3, 4) == 6);
    CHECK(problem_visual_column("ab\tcd", 3, 4) == 4);
    CHECK(problem_visual_column("local", 5, 4) == 5);
    CHECK(problem_visual_column("local", 99, 4) == 5);
    CHECK(problem_byte_at_column("\tlocal x", 4, 4) == 1);
    CHECK(problem_byte_at_column("\tlocal x", 6, 4) == 3);
    CHECK(problem_byte_at_column("local", 99, 4) == 5);
    CHECK(problem_byte_at_column("local", 0, 4) == 0);
    CHECK(problem_byte_at_column("ab\tcd", 3, 4) == 2);
}

TEST(problems_same_line_and_table_operation_fixes) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua",
         "local t = { 1, 2 }\n"
         "table.insert(t, #t + 1, 3)\n"
         "table.insert(t, 0, 4)\n"
         "table.insert(t, #t, 5)\n"
         "print(1) print(2)\n"
         "print(t)\n"},
    };
    const auto rows = editor_problems(tabs);
    auto row_with = [&](const std::string& text) -> const ProblemRow* {
        for (const ProblemRow& row : rows) {
            if (row.text.find(text) != std::string::npos) return &row;
        }
        return nullptr;
    };
    const ProblemRow* append = row_with("append the value to the table");
    CHECK(append != nullptr);
    if (append) {
        CHECK(append->fix == ProblemFix::TableOp);
        CHECK(append->line == 2);
        const cae::FixResult fixed =
            cae::fix_table_operation(tabs[0].text, append->line, append->column, append->token);
        CHECK(fixed.changed);
        CHECK(fixed.text.find("table.insert(t, 3)") != std::string::npos);
    }
    const ProblemRow* zero = row_with("table.insert uses index 0");
    CHECK(zero != nullptr);
    if (zero) {
        CHECK(zero->fix == ProblemFix::TableOp);
        CHECK(zero->line == 3);
        const cae::FixResult fixed =
            cae::fix_table_operation(tabs[0].text, zero->line, zero->column, zero->token);
        CHECK(fixed.changed);
        CHECK(fixed.text.find("table.insert(t, 1, 4)") != std::string::npos);
    }
    const ProblemRow* before_last = row_with("insert the value before the last element");
    CHECK(before_last != nullptr && before_last->fix == ProblemFix::None);
    const ProblemRow* same = row_with("a new statement is on the same line");
    CHECK(same != nullptr);
    if (same) {
        CHECK(same->fix == ProblemFix::SameLine);
        CHECK(same->line == 5);
        const cae::FixResult fixed = cae::fix_same_line_statement(tabs[0].text, same->line, same->column);
        CHECK(fixed.changed);
        CHECK(fixed.text.find("print(1)\nprint(2)") != std::string::npos);
    }
}

TEST(problems_api_rows_get_name_and_dot_fixes) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua",
         "local part = Instance.new(\"Part\")\n"
         "part.anchored = true\n"
         "part.Destroy()\n"
         "local m = Enum.Material.plastic\n"
         "local bad = Instance.new(\"part\")\n"
         "print(part, m, bad)\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 4);
    if (rows.size() != 4) return;
    CHECK(rows[0].line == 2 && rows[0].fix == ProblemFix::ApiName);
    CHECK(rows[0].token == "anchored" && rows[0].suggestion == "Anchored");
    CHECK(rows[0].column == 5 && rows[0].length == 8);
    CHECK(rows[1].line == 3 && rows[1].fix == ProblemFix::DotMethod);
    CHECK(rows[1].token == "Destroy" && rows[1].suggestion == ":");
    CHECK(rows[1].column == 4 && rows[1].length == 1);
    CHECK(rows[2].line == 4 && rows[2].fix == ProblemFix::ApiName);
    CHECK(rows[2].token == "plastic" && rows[2].suggestion == "Plastic");
    CHECK(rows[2].column == 24 && rows[2].length == 7);
    CHECK(rows[3].line == 5 && rows[3].fix == ProblemFix::ApiName);
    CHECK(rows[3].token == "part" && rows[3].suggestion == "\"Part\"");
    CHECK(rows[3].column == 25 && rows[3].length == 6);
    const ProblemCounts counts = count_problems(rows);
    CHECK(counts.fixable == 4 && counts.warnings == 4 && counts.errors == 0);
    std::string text = tabs[0].text;
    for (const ProblemRow& row : rows) {
        const std::string replacement =
            row.fix == ProblemFix::DotMethod ? ":" : row.suggestion;
        const cae::FixResult fixed =
            cae::fix_replace_span(text, row.line, row.column, row.length, replacement);
        CHECK(fixed.changed && fixed.count == 1);
        text = fixed.text;
    }
    CHECK(text ==
          "local part = Instance.new(\"Part\")\n"
          "part.Anchored = true\n"
          "part:Destroy()\n"
          "local m = Enum.Material.Plastic\n"
          "local bad = Instance.new(\"Part\")\n"
          "print(part, m, bad)\n");
    CHECK(editor_problems({{"script.lua", text}}).empty());
    // A typo that is not a case-only match gets the hint but no fix button.
    const auto typo = editor_problems({{"typo.lua", "local part = Instance.new(\"Part\")\npart.Anchord = true\nprint(part)\n"}});
    CHECK(typo.size() == 1);
    if (!typo.empty()) {
        CHECK(typo[0].fix == ProblemFix::None);
        CHECK(typo[0].suggestion == "Anchored");
        CHECK(typo[0].text == "unknown member 'Anchord' on Part; did you mean 'Anchored'?");
    }
}

TEST(problems_readonly_and_deprecated_enum_rows) {
    using namespace cae::ui::fx;
    const std::vector<ProblemTab> tabs = {
        {"script.lua",
         "local part = Instance.new(\"Part\")\n"
         "part.Mass = 10\n"
         "part.Anchored = true\n"
         "local style = Enum.Technology.Legacy\n"
         "print(part, style)\n"},
    };
    const auto rows = editor_problems(tabs);
    CHECK(rows.size() == 2);
    if (rows.size() != 2) return;
    CHECK(rows[0].line == 2 && rows[0].fix == ProblemFix::None);
    CHECK(rows[0].text == "property 'Mass' on Part is read-only");
    CHECK(rows[0].token == "Mass" && rows[0].suggestion.empty());
    CHECK(rows[0].column == 5 && rows[0].length == 4);
    CHECK(rows[1].line == 4 && rows[1].fix == ProblemFix::None);
    CHECK(rows[1].text == "item 'Legacy' on Enum.Technology is deprecated");
    CHECK(rows[1].token == "Legacy" && rows[1].suggestion.empty());
    const ProblemCounts counts = count_problems(rows);
    CHECK(counts.warnings == 2 && counts.errors == 0 && counts.fixable == 0);
    CHECK(filter_problems(rows, ProblemFilter::Warnings, "read-only").size() == 1);
    CHECK(filter_problems(rows, ProblemFilter::Warnings, "deprecated").size() == 1);
}

TEST(search_scope_labels_cover_both_scopes) {
    using namespace cae::ui::scope;
    const SearchLabels tabs = labels_for(false);
    const SearchLabels files = labels_for(true);
    CHECK(std::string(tabs.title) == "Find in all tabs");
    CHECK(std::string(files.title) == "Find in workspace files");
    CHECK(std::string(tabs.unit_single) == "tab" && std::string(tabs.unit_plural) == "tabs");
    CHECK(std::string(files.unit_single) == "file" && std::string(files.unit_plural) == "files");
    CHECK(std::string(tabs.replace_title) == "Replace in all tabs");
    CHECK(std::string(files.replace_title) == "Replace in workspace files");
    CHECK(std::string(tabs.apply_note).find("open tab") != std::string::npos);
    CHECK(std::string(files.apply_note).find("workspace file") != std::string::npos);
    CHECK(std::string(files.input_hint).find("workspace file") != std::string::npos);
    CHECK(std::string(files.no_files).find("workspace folder") != std::string::npos);
    CHECK(std::string(tabs.empty_status).find("open tab") != std::string::npos);
    CHECK(std::string(files.empty_status).find("workspace file") != std::string::npos);
}

TEST(agent_panel_formats_status_rows) {
    using namespace cae::ui::agent_panel;
    CHECK(percent_text(0.6667) == "67%");
    CHECK(percent_text(0.0) == "0%");
    cae::agent::Stat stat;
    stat.wins = 3;
    stat.losses = 1;
    stat.tries = 4;
    stat.streak = 1;
    CHECK(stat_line("fix_docs_index", stat) ==
          "fix_docs_index \xC2\xB7 3/4 wins \xC2\xB7 rate 67% \xC2\xB7 confidence 67% \xC2\xB7 streak 1");
    CHECK(stat_line("fix_docs_index", stat, 0.72) ==
          "fix_docs_index \xC2\xB7 3/4 wins \xC2\xB7 rate 67% \xC2\xB7 learned 72% \xC2\xB7 confidence 67% \xC2\xB7 streak 1");
    CHECK(context_line("fix_docs_links", "README.md", stat) ==
          "fix_docs_links / README.md \xC2\xB7 3/4 wins \xC2\xB7 rate 67% \xC2\xB7 confidence 67%");
    cae::agent::Blocked blocked{"fix_docs_index", "README docs", 2, "2026-12-29T20:00:00Z", ""};
    CHECK(blocked_line(blocked) == "fix_docs_index \xC2\xB7 README docs \xC2\xB7 2 failures");
    blocked.retry_after = "2026-12-29T22:00:00Z";
    CHECK(blocked_line(blocked) ==
          "fix_docs_index \xC2\xB7 README docs \xC2\xB7 2 failures \xC2\xB7 retry after 2026-12-29T22:00:00Z");
    cae::agent::Check check{"version_consistency", true, "all files name 0.132.0"};
    CHECK(check_line(check) == "ok \xC2\xB7 version_consistency \xC2\xB7 all files name 0.132.0");
    CHECK(check_badge(false) == "fail");
    cae::agent::HistoryEntry entry{"2026-12-29T20:00:00Z", "verify_repo", "repo", 0.3, true,
                                   "18 checks passed"};
    CHECK(history_line(entry) == "ok \xC2\xB7 verify_repo \xC2\xB7 18 checks passed");
    cae::agent::LastObservation seen{"2026-12-29T20:00:00Z", "0.132.0", 18, 18, 0, 320,
                                     "verify_repo:repo", "english", 120};
    CHECK(observation_line(seen) ==
          "last cycle \xC2\xB7 18/18 checks in 320 ms \xC2\xB7 slowest english 120 ms \xC2\xB7 verify_repo:repo");
    seen.slowest_check.clear();
    seen.slowest_check_ms = 0;
    CHECK(observation_line(seen) ==
          "last cycle \xC2\xB7 18/18 checks in 320 ms \xC2\xB7 verify_repo:repo");
    CHECK(observation_line(cae::agent::LastObservation{}) == "no cycle saved yet");
    cae::agent::StatusSummary summary;
    summary.report_line = "agent: verify repo checks \xC2\xB7 hit rate 100% (1/1) \xC2\xB7 0 blocked";
    CHECK(panel_line(summary) == summary.report_line);
    CHECK(checks_summary(18, 18) == "18/18 checks ok");
    const auto lines = stat_lines({{"verify_repo", stat}});
    CHECK(lines.size() == 1 && lines[0].find("verify_repo") == 0);
    const auto ctx_lines =
        context_lines({{"fix_docs_links", {{"README.md", stat}, {"empty.md", cae::agent::Stat{}}}}});
    CHECK(ctx_lines.size() == 1 && ctx_lines[0].find("fix_docs_links / README.md") == 0);
}
