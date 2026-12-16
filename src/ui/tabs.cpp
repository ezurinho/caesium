#include "ui/tabs.hpp"

#include "common/bookmarks.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"

#include <algorithm>

namespace cae::ui {

EditorTab* Tabs::active() {
    if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return nullptr;
    return &tabs_[static_cast<size_t>(active_)];
}

const EditorTab* Tabs::active() const {
    if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return nullptr;
    return &tabs_[static_cast<size_t>(active_)];
}

void Tabs::set_active(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    active_ = index;
}

int Tabs::add(const std::string& name, const std::string& path, const std::string& text) {
    if (tabs_.size() >= kMaxTabs) return -1;
    EditorTab tab;
    tab.name = name.empty() ? scratch_name(scratch_counter_++) : name;
    tab.path = path;
    tab.text = text.size() > kMaxTextBytes ? text.substr(0, kMaxTextBytes) : text;
    tabs_.push_back(std::move(tab));
    active_ = static_cast<int>(tabs_.size()) - 1;
    return active_;
}

int Tabs::add_scratch() {
    return add(scratch_name(scratch_counter_++), {}, {});
}

int Tabs::find_path(const std::string& path) const {
    if (path.empty()) return -1;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].path == path) return static_cast<int>(i);
    }
    return -1;
}

void Tabs::close(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    tabs_.erase(tabs_.begin() + index);
    if (tabs_.empty()) {
        active_ = -1;
        return;
    }
    if (active_ > index) {
        --active_;
    } else if (active_ == index) {
        active_ = std::min(index, static_cast<int>(tabs_.size()) - 1);
    }
}

TabsState Tabs::snapshot() const {
    TabsState state;
    state.tabs = tabs_;
    state.active = active_;
    return state;
}

void Tabs::restore(const TabsState& state) {
    tabs_.clear();
    active_ = -1;
    for (const auto& tab : state.tabs) {
        if (tabs_.size() >= kMaxTabs) break;
        EditorTab copy = tab;
        if (copy.text.size() > kMaxTextBytes) copy.text.resize(kMaxTextBytes);
        copy.dirty = false;
        if (copy.name.empty()) copy.name = scratch_name(scratch_counter_++);
        tabs_.push_back(std::move(copy));
    }
    if (!tabs_.empty()) {
        active_ = state.active;
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) {
            active_ = 0;
        }
    }
}

std::string Tabs::scratch_name(int number) {
    return "script-" + std::to_string(number) + ".lua";
}

bool load_tabs(const std::wstring& file, TabsState& state) {
    if (!paths::file_exists(file)) return false;
    const auto text = paths::read_text(file);
    if (!text || text->size() > Tabs::kMaxStateBytes) return false;

    std::string error;
    const auto root = json::parse(*text, error);
    if (!root || !root->is_object()) return false;

    const json::Value* tabs = root->find("tabs");
    if (!tabs || !tabs->is_array()) return false;

    TabsState loaded;
    size_t total = 0;
    for (const auto& item : tabs->items()) {
        if (loaded.tabs.size() >= Tabs::kMaxTabs) break;
        if (!item.is_object()) continue;
        const json::Value* name = item.find("name");
        const json::Value* path = item.find("path");
        const json::Value* body = item.find("text");
        if (!name || !name->is_string() || !body || !body->is_string()) continue;
        std::string tab_text = body->as_string();
        if (tab_text.size() > Tabs::kMaxTextBytes) continue;
        total += tab_text.size();
        if (total > Tabs::kMaxStateBytes) break;
        EditorTab tab;
        tab.name = name->as_string();
        tab.path = path && path->is_string() ? path->as_string() : std::string();
        tab.text = std::move(tab_text);
        if (const json::Value* marks = item.find("bookmarks"); marks && marks->is_array()) {
            for (const auto& mark : marks->items()) {
                if (!mark.is_number()) continue;
                const double raw = mark.as_number();
                if (raw < 0.0 || raw > 1000000.0) continue;
                cae::bookmarks::add(tab.bookmarks, static_cast<int>(raw));
            }
        }
        loaded.tabs.push_back(std::move(tab));
    }
    if (loaded.tabs.empty()) return false;

    const json::Value* active = root->find("active");
    loaded.active = active && active->is_number() ? static_cast<int>(active->as_number()) : 0;
    state = std::move(loaded);
    return true;
}

bool save_tabs(const std::wstring& file, const TabsState& state, std::string& error) {
    json::Value root = json::Value::object();
    root.set("active", json::Value(state.active));
    json::Value tabs = json::Value::array();
    for (const auto& tab : state.tabs) {
        json::Value item = json::Value::object();
        item.set("name", json::Value(tab.name));
        item.set("path", json::Value(tab.path));
        item.set("text", json::Value(tab.text));
        json::Value marks = json::Value::array();
        for (int line : tab.bookmarks) marks.push_back(json::Value(static_cast<double>(line)));
        item.set("bookmarks", std::move(marks));
        tabs.push_back(std::move(item));
    }
    root.set("tabs", std::move(tabs));
    return paths::write_text(file, json::dump(root), error);
}

} // namespace cae::ui
