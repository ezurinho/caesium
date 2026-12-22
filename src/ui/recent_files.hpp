#pragma once

// Recently closed files: the closed-file stack behind Ctrl+Alt+O. Closing a
// tab with a path remembers that path (most recent first); the command pops
// the front entry and loads it again through the same open_path route the
// "open" command uses. Header-only and free of windows.h / ImGui so the unit
// tests can drive the dedupe, cap and label maths without a window or a GPU.

#include <cstddef>
#include <string>
#include <vector>

namespace cae::ui::recentfiles {

// Closed-file memory: past this the oldest path drops so a long session of
// closes never grows the stack.
inline constexpr size_t kMaxRecentFiles = 8;

// One closed file: the path it was loaded from and the strip name it showed.
struct RecentClosed {
    std::string path;
    std::string name;
};

// The tab name for a path: whatever follows the last slash or backslash, the
// whole path when it has neither.
inline std::string recent_file_name(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) return path;
    return path.substr(slash + 1);
}

// Prepend a closed path, deduping by path: a re-close of a file already on
// the stack moves that entry to the front instead of duplicating it. The
// stack never holds more than `cap` entries (the oldest drops); an empty
// path or a zero cap is a no-op so a scratch tab can never pollute it.
inline void recent_files_push(std::vector<RecentClosed>& stack, const std::string& path,
                              size_t cap = kMaxRecentFiles) {
    if (path.empty() || cap == 0) return;
    for (size_t i = 0; i < stack.size(); ++i) {
        if (stack[i].path == path) {
            RecentClosed moved = std::move(stack[i]);
            stack.erase(stack.begin() + static_cast<std::ptrdiff_t>(i));
            stack.insert(stack.begin(), std::move(moved));
            return;
        }
    }
    RecentClosed entry;
    entry.path = path;
    entry.name = recent_file_name(path);
    stack.insert(stack.begin(), std::move(entry));
    if (stack.size() > cap) stack.resize(cap);
}

// The palette label for the entry at 1-based `index`: "reopen file (1/8)".
// Out-of-range indexes read an empty string so a stale index never draws.
inline std::string recent_file_label(const std::vector<RecentClosed>& stack, size_t index) {
    if (index == 0 || index > stack.size()) return "";
    return "reopen file (" + std::to_string(index) + "/" + std::to_string(stack.size()) + ")";
}

} // namespace cae::ui::recentfiles
