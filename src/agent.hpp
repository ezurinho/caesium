#pragma once

// Caesium repo agent: observe, decide, act and learn with rules, no LLM.
// The loop runs on the repository's own light checks (version strings, README
// links, render count, docs index, English, signatures, fixtures, settings,
// memory, workflows and pinned dependencies) and saves every outcome in
// agent-memory.json so the next decision ranks better actions first.

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cae::agent {

struct Check {
    std::string name;
    bool ok = false;
    std::string detail;
};

struct TestsInfo {
    int total = 0;
    int passed = 0;
    int failed = 0;
    int skipped = 0;
    std::string command;
};

struct DepsInfo {
    int missing = 0;
    int outdated = 0;
    int pinned = 0;
    std::string detail;
};

struct Observation {
    std::string version;
    TestsInfo tests;
    std::vector<Check> checks;
    std::string ci;
    std::vector<std::string> errors;
    DepsInfo deps;
    std::string timestamp;
};

struct Candidate {
    std::string id;
    std::string kind;
    std::string context;
    std::string title;
    std::string reason;
    double base = 0.0;
    double score = 0.0;
    std::string expected;
};

struct ActionOptions {
    bool dry_run = false;
    std::string repo_root;
    std::string memory_path;
    std::string start_dir;
    std::string extra_dir;
};

struct ActionResult {
    bool ok = false;
    bool changed = false;
    std::string detail;
};

struct Stat {
    int wins = 0;
    int losses = 0;
    int tries = 0;
    std::string last;
};

struct Blocked {
    std::string kind;
    std::string context;
    int failures = 0;
    std::string since;
};

struct HistoryEntry {
    std::string ts;
    std::string kind;
    std::string context;
    double score = 0.0;
    bool ok = false;
    std::string detail;
};

struct Memory {
    int version = 1;
    std::map<std::string, Stat> stats;
    std::vector<Blocked> blocked;
    std::vector<HistoryEntry> history;
};

struct MemorySummary {
    double hit_rate = 0.0;
    int wins = 0;
    int tries = 0;
    std::map<std::string, Stat> per_kind;
    std::vector<Blocked> blocked;
    std::string report_line;
};

struct StatusSummary {
    double hit_rate = 0.0;
    int wins = 0;
    int tries = 0;
    std::map<std::string, Stat> per_kind;
    std::vector<Blocked> blocked;
    std::optional<HistoryEntry> last;
    std::string report_line;
};

struct CycleReport {
    Observation observation;
    std::vector<Candidate> candidates;
    std::optional<Candidate> chosen;
    ActionResult result;
    MemorySummary memory;
    std::string report_line;
    bool dry_run = false;
};

inline constexpr size_t kMaxHistory = 200;

// ---- entry points (shared names across every repo) ------------------------
Observation observe(const ActionOptions& options = {});
std::vector<Candidate> decide(const Observation& observation, const ActionOptions& options = {});
ActionResult act(const Candidate& candidate, const ActionOptions& options = {});
MemorySummary learn(const Candidate& candidate, const ActionResult& result,
                    const ActionOptions& options = {});
CycleReport run_cycle(const ActionOptions& options = {});
StatusSummary status(const ActionOptions& options = {});

// ---- memory helpers -------------------------------------------------------
std::string iso_utc_now();
std::string find_repo_root(const std::string& start_dir = {}, const std::string& extra_dir = {});
std::string default_memory_path(const std::string& repo_root);
Memory load_memory(const std::string& path);
bool save_memory(const std::string& path, const Memory& memory, std::string& error);
double kind_rate(const Memory& memory, const std::string& kind);
bool is_blocked(const Memory& memory, const std::string& kind, const std::string& context);
MemorySummary summarize_memory(const Memory& memory);
std::string format_report_line(const std::string& decision, const MemorySummary& memory);
std::string kind_title(const std::string& kind);

// ---- JSON and CLI helpers -------------------------------------------------
std::string observation_json(const Observation& observation);
std::string cycle_json(const CycleReport& report);
std::string status_json(const StatusSummary& summary);
bool reset_memory(const ActionOptions& options, std::string& detail);

} // namespace cae::agent
