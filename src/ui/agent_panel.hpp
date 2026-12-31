#pragma once

// Pure text helpers for the repo agent row and panel. Header-only so the
// window-free UI tests can check the labels without ImGui or Windows.
// 0.130.0 adds the learned rate on each kind row, the cycle count and the
// last saved observation line. 0.131.0 keeps the same rows and shows the new
// docs_anchors, release_inputs and render_refs check lines as they come.
// 0.132.0 adds the slowest check and its time to the observation line and
// shows the new doc_paths check line as it comes.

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

inline double stat_rate(const cae::agent::Stat& stat) {
    return (static_cast<double>(stat.wins) + 1.0) /
           (static_cast<double>(stat.wins + stat.losses) + 2.0);
}

inline std::string stat_line(const std::string& kind, const cae::agent::Stat& stat,
                             double learned = -1.0) {
    std::string line = kind + " \xC2\xB7 " + std::to_string(stat.wins) + "/" +
                       std::to_string(stat.tries) + " wins \xC2\xB7 rate " +
                       percent_text(stat_rate(stat));
    if (learned >= 0.0) line += " \xC2\xB7 learned " + percent_text(learned);
    line += " \xC2\xB7 confidence " + percent_text(cae::agent::stat_confidence(stat)) +
            " \xC2\xB7 streak " + std::to_string(stat.streak);
    return line;
}

inline std::string observation_line(const cae::agent::LastObservation& seen) {
    if (seen.ts.empty()) return "no cycle saved yet";
    std::string line = "last cycle \xC2\xB7 " + std::to_string(seen.passed) + "/" +
                       std::to_string(seen.checks) + " checks in " +
                       std::to_string(seen.duration_ms) + " ms";
    if (!seen.slowest_check.empty()) {
        line += " \xC2\xB7 slowest " + seen.slowest_check + " " +
                std::to_string(seen.slowest_check_ms) + " ms";
    }
    return line + " \xC2\xB7 " + (seen.top.empty() ? std::string("nothing to do") : seen.top);
}

inline std::string context_line(const std::string& kind, const std::string& context,
                                const cae::agent::Stat& stat) {
    return kind + " / " + context + " \xC2\xB7 " + std::to_string(stat.wins) + "/" +
           std::to_string(stat.tries) + " wins \xC2\xB7 rate " + percent_text(stat_rate(stat)) +
           " \xC2\xB7 confidence " + percent_text(cae::agent::stat_confidence(stat));
}

inline std::string blocked_line(const cae::agent::Blocked& entry) {
    std::string line = entry.kind + " \xC2\xB7 " + entry.context + " \xC2\xB7 " +
                       std::to_string(entry.failures) + " failures";
    if (!entry.retry_after.empty()) line += " \xC2\xB7 retry after " + entry.retry_after;
    return line;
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

inline std::vector<std::string> context_lines(
    const std::map<std::string, std::map<std::string, cae::agent::Stat>>& contexts) {
    std::vector<std::string> out;
    for (const auto& [kind, by_context] : contexts) {
        for (const auto& [context, stat] : by_context) {
            if (stat.tries > 0) out.push_back(context_line(kind, context, stat));
        }
    }
    return out;
}

inline std::string panel_line(const cae::agent::StatusSummary& status) {
    return status.report_line;
}

inline std::string checks_summary(int passed, int total) {
    return std::to_string(passed) + "/" + std::to_string(total) + " checks ok";
}

} // namespace cae::ui::agent_panel
