#pragma once

// Duplicate tab: the pure half of Ctrl+Shift+D. Cloning an EditorTab is a plain
// copy — content, path, dirty flag, pin state, bookmarks — except the name,
// which gains a " (copy)" suffix so the strip can tell the two apart. The
// duplicate lands right after the original. Header-only and free of
// windows.h / ImGui so the unit tests can drive the naming and the clone
// without a window or a GPU.

#include "ui/tabs.hpp"

#include <string>
#include <utility>

namespace cae::ui::dup {

// The clone's name: the original's name plus " (copy)".
inline std::string duplicated_name(const std::string& name) {
    return name + " (copy)";
}

// Where the duplicate goes: immediately after the original, whatever the
// original's strip index is.
inline int duplicate_insert_index(int original_index) {
    return original_index + 1;
}

// The full clone: everything copied, only the name re-stamped. dirty_since_ms
// is session-only bookkeeping — the copy carries it like the reopen snapshot
// does, the backup reminder re-reads it from the live tab.
inline EditorTab clone_tab(const EditorTab& tab) {
    EditorTab copy = tab;
    copy.name = duplicated_name(tab.name);
    return copy;
}

} // namespace cae::ui::dup
