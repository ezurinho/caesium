#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace cae::ui {

struct UpdateSnapshot {
    enum class Phase { Idle, Checking, Current, Available, Downloading, Ready, Error };

    Phase phase = Phase::Idle;
    std::string installed;
    std::string latest;
    std::string release_url;
    std::string notes_url;
    std::string notes;
    std::string exe_url;
    std::string sums_url;
    std::string error;
    std::string staged_path;
    std::string staged_sha;  // 1.97: expected digest of the staged exe
    std::string checked_at;
    bool from_cache = false;
    bool auto_check = true;
};

// GitHub release checks with a six-hour on-disk cache. A background failure
// keeps the last answer; only an explicit check replaces it with an error.
class UpdateService {
public:
    ~UpdateService();

    void start();
    void stop();

    void check_now();
    void check_background();
    void download();

    UpdateSnapshot snapshot() const;
    bool busy() const;

    // --render only: replace the snapshot with a fixed one so a capture can
    // show the update chip and the updates panel without a network check.
    void preview(UpdateSnapshot next) { set(std::move(next)); }

private:
    void check_worker(bool force);
    void download_worker();
    void set(UpdateSnapshot next);
    void apply(UpdateSnapshot next);

    mutable std::mutex mutex_;
    UpdateSnapshot state_;
    std::thread worker_;
    bool stopping_ = false;
};

} // namespace cae::ui
