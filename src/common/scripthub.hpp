#pragma once

#include <string>
#include <vector>

namespace cae::hub {

// One script from RoScripts or ScriptBlox, normalised so the Script Hub window
// does not care which site it came from.
struct Entry {
    std::string source;   // "roscripts" | "scriptblox"
    std::string id;       // RoScripts listing id or ScriptBlox slug
    std::string title;
    std::string game;
    std::string code;     // loadstring(...) from the listing when the API sends it
    std::string key;      // empty when the script needs no key
    bool keyless = false;
    bool verified = false;
    bool patched = false;
    int views = 0;
};

// Real endpoints:
//   RoScripts  https://api.roscripts.io/v1/scripts/trending
//              https://api.roscripts.io/v1/scripts/search?q=<query>
//              https://api.roscripts.io/v1/scripts/<id>   (result.script.loadstring)
//   ScriptBlox https://scriptblox.com/api/script/search?page=1&q=<query>
//              (needs a browser User-Agent; each item carries its loadstring)
std::string trending_url();
std::string roscripts_search_url(const std::string& query);
std::string scriptblox_search_url(const std::string& query);
std::string roscripts_detail_url(const std::string& id);

// Percent-encodes a query for a URL (spaces become %20).
std::string url_encode(const std::string& text);

// Parses a RoScripts trending/search body: result.scripts[].
// `loadstring` is read when present (detail body), else left empty.
std::vector<Entry> parse_roscripts(const std::string& body, std::string& error);
// Parses a RoScripts detail body: result.script.loadstring.
std::string parse_roscripts_loadstring(const std::string& body);
// Parses a ScriptBlox search body: result.scripts[] with `script` loadstring.
std::vector<Entry> parse_scriptblox(const std::string& body, std::string& error);

// True for a script that is safe to run without a key: keyless flag or no key.
bool is_keyless(const Entry& entry);
// Client-side row filter: query is matched case-insensitively against the title,
// game and source; source is "" (any), "roscripts" or "scriptblox".
bool matches(const Entry& entry, const std::string& query, const std::string& source,
             bool only_keyless);
std::vector<Entry> filter_entries(const std::vector<Entry>& entries, const std::string& query,
                                  const std::string& source, bool only_keyless);

// Saved-list exchange for the hub's export and import buttons: a JSON array of
// entries. import_json skips entries without a title and reports a broken body
// through `error` instead of throwing.
std::string to_json(const std::vector<Entry>& entries);
std::vector<Entry> import_json(const std::string& text, std::string& error);
// Copies only the keyless entries when `only` is set.
std::vector<Entry> filtered(const std::vector<Entry>& entries, bool only_keyless);
// Short one-line summary for a row: "Blade Ball · keyless · unverified · 264 views".
std::string summary_line(const Entry& entry);

} // namespace cae::hub
