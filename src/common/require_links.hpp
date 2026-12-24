#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::reqlinks {

// One require("...") call in a script.
struct Link {
    int line = 1;        // 1-based line of the string literal
    int column = 0;      // 0-based byte column of the opening quote
    size_t start = 0;    // byte offset of the opening quote
    size_t end = 0;      // byte offset just past the closing quote
    std::string raw;     // the string content, like "./util"
    std::string target;  // workspace-relative path, empty when unresolved
    bool exists = false; // target is one of the workspace files
};

// Normalizes a path: forward slashes, resolves "." and "..", returns empty
// when the path escapes above the root.
std::string normalize_path(const std::string& path);

struct Resolved {
    std::string path;   // workspace-relative path, empty when unresolved
    bool exists = false;
};

// Resolves one require string from the workspace-relative file `file`
// against the workspace-relative `files`. `./`, `../` and `@self/` resolve
// from the file's folder, `@game/` from the workspace root, a leading `/`
// from the root, and a bare path from the file's folder. Tries the exact
// path, then `.luau`, `.lua`, `/init.luau` and `/init.lua`. Returns the
// matched file with exists=true, or the normalized candidate with
// exists=false. An unknown `@alias` or a path above the root gives an empty
// path.
Resolved resolve(const std::string& raw, const std::string& file,
                 const std::vector<std::string>& files);

// Every require("...") and require "..." call in `text`, in file order.
// Comments and other strings are skipped.
std::vector<Link> scan(const std::string& text, const std::string& file,
                       const std::vector<std::string>& files);

} // namespace cae::reqlinks
