#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::txn {

constexpr size_t kMaxEntries = 40;

// One completed editor conversion: what ran, how many bytes the document had
// before and after, how long it took and the local clock time. `param` carries
// the values needed to repeat the same conversion (replace find/replace/case).
struct Entry {
    std::string op;
    std::string label;
    std::string param;
    size_t bytes_before = 0;
    size_t bytes_after = 0;
    double ms = 0.0;
    std::string at;
};

// True when `op` is one of the conversions the history modal can repeat.
bool repeatable(const std::string& op);

// Newest first, capped at kMaxEntries. Empty operations are rejected.
bool add(std::vector<Entry>& list, Entry entry);
void clear(std::vector<Entry>& list);

std::string size_text(size_t bytes);
std::string delta_text(const Entry& entry);
std::string duration_text(double ms);
// "sort lines a-z · 120 B -> 118 B (-2 B) · 0.4 ms · 12:04:10"
std::string describe(const Entry& entry);

std::string to_json(const std::vector<Entry>& list);
bool from_json(const std::string& text, std::vector<Entry>& out, std::string& error);

} // namespace cae::txn
