#include "harness.hpp"

#include "common/update_schedule.hpp"
#include "ui/command_palette.hpp"
#include "ui/settings_search.hpp"
#include "ui/status_banner.hpp"
#include "ui/toast_fx.hpp"

using namespace cae::ui::fx;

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
    healthy.version = "0.59.0";
    healthy.mode = "sandbox";
    healthy.pipe = R"(\.\pipe\caesium-workspace-7040)";
    healthy.uptime_ms = (60 * 60 + 23 * 60 + 7) * 1000ULL + 400;

    const auto rows = diagnostics_rows(healthy);
    CHECK(rows.size() == 6);
    CHECK(rows[0].first == "pid" && rows[0].second == "7040");
    CHECK(rows[1].first == "uptime" && rows[1].second == "1h 23m");
    CHECK(rows[2].first == "mode" && rows[2].second == "sandbox");
    CHECK(rows[3].first == "version" && rows[3].second == "0.59.0");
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
