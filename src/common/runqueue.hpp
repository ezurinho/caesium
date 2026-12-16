#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::runqueue {

constexpr size_t kMaxJobs = 64;

enum class State { Pending, Running, Done, Failed };

struct Job {
    std::string name;
    std::string path;
    State state = State::Pending;
};

// In-memory run queue for workspace scripts. One job runs at a time: start_next
// marks the next pending job running, finish_current records its result and
// the UI calls start_next again until no pending jobs remain.
struct Queue {
    std::vector<Job> jobs;
    int current = -1;
    bool active = false;
};

bool empty(const Queue& queue);
size_t pending_count(const Queue& queue);
size_t done_count(const Queue& queue);
size_t failed_count(const Queue& queue);
bool has_path(const Queue& queue, const std::string& path);

// Adds a pending job. A path already in the queue (pending, running or done)
// is skipped and returns false. The queue is capped at kMaxJobs.
bool enqueue(Queue& queue, const std::string& name, const std::string& path);

// Marks the next pending job running and makes the queue active. Returns false
// when another job is running or nothing is pending.
bool start_next(Queue& queue);

// Records the current job as done or failed and clears the active flag.
void finish_current(Queue& queue, bool ok);

// Drops all jobs and stops the queue. A script already running in the core
// finishes on its own; its result no longer advances anything.
void cancel(Queue& queue);

const Job* current_job(const Queue& queue);
void clear_finished(Queue& queue);

// "queue 2/3 · tasks.lua", or an empty string when the queue has no jobs.
std::string progress_text(const Queue& queue);

const char* state_label(State state);

} // namespace cae::runqueue
