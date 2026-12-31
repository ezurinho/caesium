#pragma once

// Caesium repo agent: observe, decide, act and learn with rules, no LLM.
// The loop runs on the repository's own light checks (version strings, README
// links, docs links, doc anchors, doc paths, CLI flags in README, pinned
// workflow actions, render count, docs index, English, signatures, fixtures,
// settings, memory, workflows, pinned dependencies, release inputs and render
// names in BUILD) and saves every outcome in agent-memory.json so the next
// decision ranks better actions first.
// 0.132.0 adds the doc_paths check and the fix_docs_paths action, time-aware
// recency in the recent and learned rates (three-day half-life), per-check
// timings in the observation and the slowest check saved in memory.

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cae::agent {

inline constexpr size_t kMaxHistory = 200;
inline constexpr long long kDefaultCooldownSeconds = 6 * 3600;
inline constexpr double kExploreFactor = 0.6;
inline constexpr int kMaxBackoffSteps = 3;
inline constexpr double kStreakPenalty = 0.08;
inline constexpr int kExploreEveryCycles = 5;
inline constexpr double kExploreConfidence = 0.75;
inline constexpr double kExploreMargin = 0.70;
inline constexpr long long kRecencyHalfLifeSeconds = 3 * 24 * 3600;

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
    long long duration_ms = 0;
    std::string git;
    std::string slowest_check;
    long long slowest_check_ms = 0;
    std::vector<std::pair<std::string, long long>> check_times;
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
    bool explore = false;
};

struct ActionOptions {
    bool dry_run = false;
    std::string repo_root;
    std::string memory_path;
    std::string start_dir;
    std::string extra_dir;
    long long cooldown_seconds = kDefaultCooldownSeconds;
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
    int streak = 0;
    std::string last;
};

struct Blocked {
    std::string kind;
    std::string context;
    int failures = 0;
    std::string since;
    std::string retry_after;
};

struct HistoryEntry {
    std::string ts;
    std::string kind;
    std::string context;
    double score = 0.0;
    bool ok = false;
    std::string detail;
};

struct LastObservation {
    std::string ts;
    std::string version;
    int checks = 0;
    int passed = 0;
    int failed = 0;
    long long duration_ms = 0;
    std::string top;
    std::string slowest_check;
    long long slowest_check_ms = 0;
};

struct Memory {
    int version = 1;
    int cycles = 0;
    LastObservation last_observation;
    std::map<std::string, Stat> stats;
    std::map<std::string, std::map<std::string, Stat>> contexts;
    std::vector<Blocked> blocked;
    std::vector<HistoryEntry> history;
};

struct MemorySummary {
    double hit_rate = 0.0;
    int wins = 0;
    int tries = 0;
    int cycles = 0;
    LastObservation last_observation;
    std::map<std::string, Stat> per_kind;
    std::map<std::string, std::map<std::string, Stat>> contexts;
    std::map<std::string, double> recent;
    std::map<std::string, double> learned;
    std::vector<Blocked> blocked;
    std::string report_line;
};

struct StatusSummary {
    double hit_rate = 0.0;
    int wins = 0;
    int tries = 0;
    int cycles = 0;
    LastObservation last_observation;
    std::map<std::string, Stat> per_kind;
    std::map<std::string, std::map<std::string, Stat>> contexts;
    std::map<std::string, double> recent;
    std::map<std::string, double> learned;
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
std::string iso_utc_from_epoch(long long epoch);
long long epoch_from_iso(const std::string& ts);
std::string find_repo_root(const std::string& start_dir = {}, const std::string& extra_dir = {});
std::string default_memory_path(const std::string& repo_root);
Memory load_memory(const std::string& path);
bool save_memory(const std::string& path, const Memory& memory, std::string& error);
double kind_rate(const Memory& memory, const std::string& kind);
double context_rate(const Memory& memory, const std::string& kind, const std::string& context);
double recent_rate(const Memory& memory, const std::string& kind, long long now_epoch = 0);
double context_recent_rate(const Memory& memory, const std::string& kind, const std::string& context,
                           long long now_epoch = 0);
double streak_factor(const Memory& memory, const std::string& kind, const std::string& context);
double learned_rate(const Memory& memory, const std::string& kind, const std::string& context,
                    long long now_epoch = 0);
double stat_confidence(const Stat& stat);
double explore_factor(int failures);
long long cooldown_for_failures(int failures, long long base_cooldown = kDefaultCooldownSeconds);
int blocked_failures(const Memory& memory, const std::string& kind, const std::string& context);
bool is_blocked(const Memory& memory, const std::string& kind, const std::string& context);
bool block_active(const Memory& memory, const std::string& kind, const std::string& context,
                  long long now_epoch = 0, long long cooldown_seconds = kDefaultCooldownSeconds);
bool block_expired(const Memory& memory, const std::string& kind, const std::string& context,
                   long long now_epoch = 0, long long cooldown_seconds = kDefaultCooldownSeconds);
MemorySummary summarize_memory(const Memory& memory);
std::string format_report_line(const std::string& decision, const MemorySummary& memory);
std::string kind_title(const std::string& kind);

// ---- JSON and CLI helpers -------------------------------------------------
std::string observation_json(const Observation& observation);
std::string cycle_json(const CycleReport& report);
std::string status_json(const StatusSummary& summary);
bool reset_memory(const ActionOptions& options, std::string& detail);

} // namespace cae::agent
