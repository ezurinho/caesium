#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::todos {

// One TODO-style comment found in a script.
struct Item {
    std::string tag;   // TODO, FIXME, HACK, NOTE, BUG or XXX
    std::string file;  // file name or workspace-relative path
    int line = 1;      // 1-based line of the tag
    int column = 0;    // 0-based byte column of the tag
    std::string text;  // comment text after the tag, trimmed and capped
};

constexpr size_t kMaxItems = 300;

// Every TODO, FIXME, HACK, NOTE, BUG and XXX tag inside a comment in `text`,
// in file order, one item per comment (the first tag wins). Strings are
// skipped. `file` is copied into every item.
std::vector<Item> scan(const std::string& text, const std::string& file,
                       size_t max_items = kMaxItems);

// Case-insensitive filter over tag, file and text. Empty query keeps all.
std::vector<Item> filter(const std::vector<Item>& items, const std::string& query);

// "3 todos in 2 files", "1 todo in 1 file", "no todos".
std::string summarize(const std::vector<Item>& items, size_t files_scanned);

} // namespace cae::todos
