#include "common/workspace_search.hpp"

#include "common/replace.hpp"

namespace cae::wsearch {

std::string summarize(const search::Result& result) {
    if (result.matches.empty()) return "no matches";
    const size_t matches = result.matches.size();
    const size_t files = result.sources_matched;
    std::string out = std::to_string(matches) + (matches == 1 ? " match" : " matches") + " in " +
                      std::to_string(files) + (files == 1 ? " file" : " files");
    if (result.truncated) out += " (first " + std::to_string(matches) + " shown)";
    return out;
}

ApplyResult replace_all(const std::vector<FileText>& files, const std::string& query,
                        const std::string& replacement, bool match_case, bool whole_word,
                        bool regex) {
    ApplyResult out;
    if (query.empty()) return out;
    for (size_t i = 0; i < files.size(); ++i) {
        const replace::Result one = replace::replace_all(files[i].text, query, replacement,
                                                         match_case, whole_word, regex);
        if (!one.ok || one.count == 0) continue;
        Change change;
        change.file = i;
        change.text = one.text;
        change.count = one.count;
        out.total += one.count;
        out.changes.push_back(std::move(change));
    }
    return out;
}

} // namespace cae::wsearch
