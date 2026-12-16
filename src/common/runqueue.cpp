#include "common/runqueue.hpp"

#include <algorithm>

namespace cae::runqueue {

namespace {

std::string short_name(const std::string& name, const std::string& path) {
    if (!name.empty()) return name;
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

bool empty(const Queue& queue) { return queue.jobs.empty(); }

size_t pending_count(const Queue& queue) {
    return static_cast<size_t>(std::count_if(queue.jobs.begin(), queue.jobs.end(), [](const Job& job) {
        return job.state == State::Pending;
    }));
}

size_t done_count(const Queue& queue) {
    return static_cast<size_t>(std::count_if(queue.jobs.begin(), queue.jobs.end(), [](const Job& job) {
        return job.state == State::Done;
    }));
}

size_t failed_count(const Queue& queue) {
    return static_cast<size_t>(std::count_if(queue.jobs.begin(), queue.jobs.end(), [](const Job& job) {
        return job.state == State::Failed;
    }));
}

bool has_path(const Queue& queue, const std::string& path) {
    if (path.empty()) return false;
    return std::any_of(queue.jobs.begin(), queue.jobs.end(),
                       [&](const Job& job) { return job.path == path; });
}

bool enqueue(Queue& queue, const std::string& name, const std::string& path) {
    if (path.empty() || has_path(queue, path) || queue.jobs.size() >= kMaxJobs) return false;
    Job job;
    job.name = short_name(name, path);
    job.path = path;
    job.state = State::Pending;
    queue.jobs.push_back(std::move(job));
    return true;
}

bool start_next(Queue& queue) {
    if (queue.active) return false;
    for (size_t i = 0; i < queue.jobs.size(); ++i) {
        if (queue.jobs[i].state == State::Pending) {
            queue.jobs[i].state = State::Running;
            queue.current = static_cast<int>(i);
            queue.active = true;
            return true;
        }
    }
    queue.current = -1;
    return false;
}

void finish_current(Queue& queue, bool ok) {
    if (queue.current >= 0 && queue.current < static_cast<int>(queue.jobs.size())) {
        Job& job = queue.jobs[static_cast<size_t>(queue.current)];
        if (job.state == State::Running) job.state = ok ? State::Done : State::Failed;
    }
    queue.active = false;
    queue.current = -1;
}

void cancel(Queue& queue) {
    queue.jobs.clear();
    queue.current = -1;
    queue.active = false;
}

const Job* current_job(const Queue& queue) {
    if (queue.current < 0 || queue.current >= static_cast<int>(queue.jobs.size())) return nullptr;
    return &queue.jobs[static_cast<size_t>(queue.current)];
}

void clear_finished(Queue& queue) {
    if (queue.active) return;
    queue.jobs.erase(std::remove_if(queue.jobs.begin(), queue.jobs.end(), [](const Job& job) {
                         return job.state == State::Done || job.state == State::Failed;
                     }),
                     queue.jobs.end());
}

std::string progress_text(const Queue& queue) {
    if (queue.jobs.empty()) return {};
    const Job* job = current_job(queue);
    if (!job) {
        const size_t finished = done_count(queue) + failed_count(queue);
        return "queue " + std::to_string(finished) + "/" + std::to_string(queue.jobs.size());
    }
    size_t position = 1;
    for (int i = 0; i < queue.current; ++i) {
        if (queue.jobs[static_cast<size_t>(i)].state != State::Pending) ++position;
    }
    return "queue " + std::to_string(position) + "/" + std::to_string(queue.jobs.size()) + " · " +
           job->name;
}

const char* state_label(State state) {
    switch (state) {
    case State::Pending: return "pending";
    case State::Running: return "running";
    case State::Done: return "done";
    case State::Failed: return "failed";
    }
    return "pending";
}

} // namespace cae::runqueue
