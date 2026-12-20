#pragma once

// Tab rename in place: the pure half of the "rename tab..." context-menu
// entry. The strip swaps the label for an inline edit; committing trims the
// trailing spaces off the candidate and an empty (all-whitespace) candidate
// keeps the old name, so a stray Enter can never blank a tab. Interior
// spaces are the user's business and survive untouched. Header-only and
// free of windows.h / ImGui so the unit tests can drive the helpers without
// a window or a GPU.

#include <string>

namespace cae::ui::rename_tab {

// The candidate with trailing spaces and tabs removed. Leading spaces are
// kept — only what a stray trailing keystroke leaves behind gets trimmed.
inline std::string trimmed(const std::string& name) {
    std::string out = name;
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
    return out;
}

// The name the tab ends up with: the trimmed candidate, or the current name
// when the candidate trims to empty.
inline std::string applied(const std::string& current, const std::string& candidate) {
    const std::string next = trimmed(candidate);
    return next.empty() ? current : next;
}

// Whether committing the candidate would change the tab at all: an
// all-whitespace candidate or a trimmed no-op reads as unchanged.
inline bool changed(const std::string& current, const std::string& candidate) {
    return applied(current, candidate) != current;
}

} // namespace cae::ui::rename_tab
