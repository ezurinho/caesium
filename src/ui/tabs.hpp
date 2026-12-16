#pragma once

#include <string>
#include <vector>

namespace cae::ui {

struct EditorTab {
    std::string name;
    std::string path; // empty for a scratch tab
    std::string text;
    bool dirty = false;
    std::vector<int> bookmarks; // 0-based lines, sorted, capped
};

struct TabsState {
    std::vector<EditorTab> tabs;
    int active = -1;
};

// Tab model for the editor. It bounds what is kept so a corrupt or oversized
// state file cannot turn startup into a memory problem.
class Tabs {
public:
    static constexpr size_t kMaxTabs = 24;
    static constexpr size_t kMaxTextBytes = 1u << 20;
    static constexpr size_t kMaxStateBytes = 8u << 20;

    size_t count() const { return tabs_.size(); }
    bool empty() const { return tabs_.empty(); }
    int active_index() const { return active_; }
    EditorTab* active();
    const EditorTab* active() const;

    std::vector<EditorTab>& items() { return tabs_; }
    const std::vector<EditorTab>& items() const { return tabs_; }

    void set_active(int index);
    int add_scratch();
    int add(const std::string& name, const std::string& path, const std::string& text);
    int find_path(const std::string& path) const;
    void close(int index);

    TabsState snapshot() const;
    void restore(const TabsState& state);

    static std::string scratch_name(int number);

private:
    std::vector<EditorTab> tabs_;
    int active_ = -1;
    int scratch_counter_ = 1;
};

bool load_tabs(const std::wstring& file, TabsState& state);
bool save_tabs(const std::wstring& file, const TabsState& state, std::string& error);

} // namespace cae::ui
