#pragma once

#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>
#include <windows.h>

namespace cae {

// Minimal append-only log used by the injected core. The pipe is the live
// channel; this file is the record that survives when no client is attached.
class FileLog {
public:
    void open(const std::wstring& path) {
        std::lock_guard lock(mutex_);
        if (file_) return;
        file_ = _wfopen(path.c_str(), L"ab");
    }

    void write(std::string_view level, std::string_view message) {
        std::lock_guard lock(mutex_);
        if (!file_) return;
        SYSTEMTIME time{};
        GetLocalTime(&time);
        std::fprintf(file_, "%04u-%02u-%02u %02u:%02u:%02u [%.*s] %.*s\n", time.wYear,
                     time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                     static_cast<int>(level.size()), level.data(),
                     static_cast<int>(message.size()), message.data());
        std::fflush(file_);
    }

    void info(std::string_view message) { write("info", message); }
    void error(std::string_view message) { write("error", message); }

    ~FileLog() {
        std::lock_guard lock(mutex_);
        if (file_) std::fclose(file_);
    }

private:
    std::mutex mutex_;
    std::FILE* file_ = nullptr;
};

} // namespace cae
