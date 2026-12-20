#pragma once

#include <map>
#include <string>
#include <utility>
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

// Favorites and recently-run history (0.66.0). A listing is identified by
// "source:id" (source only when a listing has no id), so the same script from
// a fresh search, a saved list or an import keeps its star and its history.
std::string entry_key(const Entry& entry);
bool is_favorite(const std::vector<std::string>& favorites, const Entry& entry);
// Adds or removes the entry's key. Returns true when the entry is now a
// favorite, false when it was removed.
bool toggle_favorite(std::vector<std::string>& favorites, const Entry& entry);
// Moves the entry to the front of `recent` (most recent first), drops the
// oldest keys past `limit` (20 by default) and never stores duplicates.
void remember_recent(std::vector<std::string>& recent, const Entry& entry, size_t limit = 20);
// Full hub filter: the original query/source/keyless match plus the
// favorites-only and recently-run-only switches.
bool matches_list(const Entry& entry, const std::string& query, const std::string& source,
                  bool only_keyless, bool favorites_only, bool recent_only,
                  const std::vector<std::string>& favorites,
                  const std::vector<std::string>& recent);
// Per-listing run counts (0.67.0), keyed like the favorites ("source:id") and
// persisted in hub.json next to them. A listing never run simply is absent.
using RunCounts = std::map<std::string, int>;
// Times the listing has been run; 0 when never run.
int run_count(const RunCounts& runs, const Entry& entry);
// Increments the listing's counter and returns the new count (first run -> 1).
int bump_run(RunCounts& runs, const Entry& entry);

// Persisted sidecar (hub.json):
// {"favorites":[...],"history":[...],"runs":{"source:id":N}}.
std::string meta_to_json(const std::vector<std::string>& favorites,
                         const std::vector<std::string>& recent, const RunCounts& runs);
// Reads hub.json; a broken or missing body leaves all three out empty.
void meta_from_json(const std::string& text, std::vector<std::string>& favorites,
                    std::vector<std::string>& recent, RunCounts& runs);

} // namespace cae::hub
