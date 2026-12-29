#pragma once

// Pure text helpers for the repo agent row and panel. Header-only so the
// window-free UI tests can check the labels without ImGui or Windows.

#include "agent.hpp"

#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace cae::ui::agent_panel {

inline std::string percent_text(double rate) {
    const long percent = std::lround(rate * 100.0);
    return std::to_string(percent) + "%";
}

inline std::string stat_line(const std::string& kind, const cae::agent::Stat& stat) {
    const double rate =
        (static_cast<double>(stat.wins) + 1.0) / (static_cast<double>(stat.wins + stat.losses) + 2.0);
    return kind + " \xC2\xB7 " + std::to_string(stat.wins) + "/" + std::to_string(stat.tries) +
           " wins \xC2\xB7 rate " + percent_text(rate);
}

inline std::string blocked_line(const cae::agent::Blocked& entry) {
    return entry.kind + " \xC2\xB7 " + entry.context + " \xC2\xB7 " + std::to_string(entry.failures) +
           " failures";
}

inline std::string check_badge(bool ok) { return ok ? "ok" : "fail"; }

inline std::string check_line(const cae::agent::Check& check) {
    return check_badge(check.ok) + " \xC2\xB7 " + check.name + " \xC2\xB7 " + check.detail;
}

inline std::string history_line(const cae::agent::HistoryEntry& entry) {
    return (entry.ok ? "ok" : "fail") + std::string(" \xC2\xB7 ") + entry.kind + " \xC2\xB7 " +
           entry.detail;
}

inline std::vector<std::string> stat_lines(const std::map<std::string, cae::agent::Stat>& stats) {
    std::vector<std::string> out;
    for (const auto& [kind, stat] : stats) out.push_back(stat_line(kind, stat));
    return out;
}

inline std::string panel_line(const cae::agent::StatusSummary& status) {
    return status.report_line;
}

inline std::string checks_summary(int passed, int total) {
    return std::to_string(passed) + "/" + std::to_string(total) + " checks ok";
}

} // namespace cae::ui::agent_panel
