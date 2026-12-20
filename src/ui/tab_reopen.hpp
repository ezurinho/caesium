#pragma once

// Reopen closed tab: the closed-tab stack behind Ctrl+Shift+T. Closing a tab
// pushes a snapshot (content, name, path, pin and bookmarks, plus the strip
// position it closed at); reopening pops the most recent one back. Header-only
// and free of windows.h / ImGui so the unit tests can drive the stack and the
// position maths without a window or a GPU.

#include "ui/tabs.hpp"

#include <cstddef>
#include <vector>

namespace cae::ui::reopen {

// Closed-tab memory: past this the oldest closed tab drops so a long session
// of closes never grows the stack.
inline constexpr size_t kMaxClosed = 10;

// One closed tab: the full EditorTab snapshot plus the strip index it closed
// at. The index is a wish, not a promise — the strip has kept moving, so the
// caller clamps it over the live count before inserting.
struct ClosedTab {
    EditorTab tab;
    int index = 0;
};

// The insert position for a reopened tab: its old strip spot when that still
// exists, clamped to the current count when the strip shrank (and 0 when the
// strip moved underneath a junk index).
inline int reopen_insert_index(int closed_at, int tab_count) {
    if (closed_at < 0) return 0;
    if (closed_at > tab_count) return tab_count;
    return closed_at;
}

// LIFO stack of closed tabs, the most recent close on the back. An empty pop
// is a no-op (returns false) so the chord is safe to hammer.
class ClosedTabStack {
public:
    void push(EditorTab tab, int index) {
        if (stack_.size() >= kMaxClosed) stack_.erase(stack_.begin());
        stack_.push_back(ClosedTab{std::move(tab), index});
    }

    bool pop(ClosedTab& out) {
        if (stack_.empty()) return false;
        out = std::move(stack_.back());
        stack_.pop_back();
        return true;
    }

    bool empty() const { return stack_.empty(); }
    size_t size() const { return stack_.size(); }
    void clear() { stack_.clear(); }

private:
    std::vector<ClosedTab> stack_;
};

} // namespace cae::ui::reopen
