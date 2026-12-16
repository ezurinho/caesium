#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::qh {

constexpr size_t kMaxEntries = 30;

// One finished workspace queue job: script, path, result, wall duration and
// local clock time. Kept newest first so a retry is one click away.
struct Entry {
    std::string name;
    std::string path;
    bool ok = false;
    double ms = 0.0;
    std::string at;
};

// Newest first, capped at kMaxEntries. Empty names or paths are rejected.
bool add(std::vector<Entry>& list, Entry entry);
void clear(std::vector<Entry>& list);

std::string duration_text(double ms);
// "hello.lua · ok · 12 ms · 12:04:10"
std::string describe(const Entry& entry);

std::string to_json(const std::vector<Entry>& list);
bool from_json(const std::string& text, std::vector<Entry>& out, std::string& error);

} // namespace cae::qh
