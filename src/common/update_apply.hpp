#pragma once

#include "common/update_feed.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cae::update_apply {

// File names the updater knows. caesium.exe and caesium-core.dll are always
// replaced; the sandbox runner and the signature list follow when the release
// ships them.
inline constexpr std::string_view kExeName = "caesium.exe";
inline constexpr std::string_view kCoreName = "caesium-core.dll";
inline constexpr std::string_view kSandboxName = "caesium-sandbox.exe";
inline constexpr std::string_view kSignaturesName = "caesium-signatures.json";

// Marker files in the app data folder. apply_update writes the pending marker
// before the swap; the new build writes the ok marker once it starts; the
// installer script waits for the ok marker and rolls back if it never shows
// up.
inline constexpr std::string_view kPendingFile = "update-pending.json";
inline constexpr std::string_view kOkFile = "update-ok.txt";

inline constexpr int kDefaultStartWaitSeconds = 20;

struct InstallSpec {
    std::string pid;
    std::string staged_dir;
    std::string install_dir;
    std::string backup_dir;
    std::string ok_path;
    std::vector<update_feed::UpdateFile> files;
    int start_wait_seconds = kDefaultStartWaitSeconds;
};

namespace detail {

inline bool hex_digest(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

inline bool safe_path(std::string_view text) {
    if (text.empty()) return false;
    for (const char c : text) {
        if (c == '"' || c == '\r' || c == '\n' || c == '\0') return false;
    }
    return true;
}

inline bool safe_name(std::string_view text) {
    if (text.empty() || text.find("..") != std::string_view::npos) return false;
    for (const char c : text) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

inline bool known_name(std::string_view name) {
    return name == kExeName || name == kCoreName || name == kSandboxName ||
           name == kSignaturesName;
}

// Paths sit inside double quotes in the batch file; a percent sign still
// expands there, so it is doubled.
inline std::string batch_path(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text) {
        if (c == '%') {
            out += "%%";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

} // namespace detail

// Batch script that waits for the app to exit, backs up the old files, copies
// the new ones, re-hashes every installed file with certutil, starts the new
// app and waits for its ok marker. Any failed step restores the backup and
// starts the old build. Returns an empty string on an invalid spec.
inline std::string installer_script(const InstallSpec& spec) {
    if (spec.pid.empty() || !detail::safe_path(spec.staged_dir) ||
        !detail::safe_path(spec.install_dir) || !detail::safe_path(spec.backup_dir) ||
        !detail::safe_path(spec.ok_path) || spec.files.empty() || spec.start_wait_seconds <= 0) {
        return {};
    }
    for (const char c : spec.pid) {
        if (c < '0' || c > '9') return {};
    }
    bool has_exe = false;
    for (size_t i = 0; i < spec.files.size(); ++i) {
        const auto& file = spec.files[i];
        if (!detail::known_name(file.name) || !detail::safe_name(file.name) ||
            !detail::hex_digest(file.sha256)) {
            return {};
        }
        if (file.name == kExeName) has_exe = true;
        for (size_t j = 0; j < i; ++j) {
            if (spec.files[j].name == file.name) return {};
        }
    }
    if (!has_exe) return {};

    const std::string stage = detail::batch_path(spec.staged_dir);
    const std::string dest = detail::batch_path(spec.install_dir);
    const std::string bak = detail::batch_path(spec.backup_dir);
    const std::string ok = detail::batch_path(spec.ok_path);
    const std::string exe = std::string(kExeName);

    std::string script;
    auto line = [&script](std::string_view text) {
        script += text;
        script += "\r\n";
    };
    line("@echo off");
    line("setlocal EnableExtensions DisableDelayedExpansion");
    line("set \"SYS=%SystemRoot%\\System32\"");
    line("set \"STAGE=" + stage + "\"");
    line("set \"DEST=" + dest + "\"");
    line("set \"BAK=" + bak + "\"");
    line("set \"OKFILE=" + ok + "\"");
    line("set \"PID=" + spec.pid + "\"");
    line("\"%SYS%\\ping.exe\" -n 2 127.0.0.1 >nul");
    line(":wait");
    line("\"%SYS%\\tasklist.exe\" /FI \"PID eq %PID%\" /NH 2>nul | \"%SYS%\\find.exe\" /I \" %PID% \" >nul");
    line("if not errorlevel 1 (");
    line("  \"%SYS%\\ping.exe\" -n 2 127.0.0.1 >nul");
    line("  goto wait");
    line(")");
    line("if exist \"%BAK%\" rmdir /S /Q \"%BAK%\" >nul 2>nul");
    line("mkdir \"%BAK%\" >nul 2>nul");
    line("if not exist \"%BAK%\" goto abort");
    for (const auto& file : spec.files) {
        line("call :backup " + file.name);
        line("if errorlevel 1 goto abort");
    }
    line("set /a TRIES=0");
    line(":copy");
    for (const auto& file : spec.files) {
        line("copy /Y \"%STAGE%\\" + file.name + "\" \"%DEST%\\" + file.name + "\" >nul 2>nul");
        line("if errorlevel 1 goto copy_retry");
    }
    line("goto verify");
    line(":copy_retry");
    line("set /a TRIES+=1");
    line("if %TRIES% GEQ 25 goto rollback");
    line("\"%SYS%\\ping.exe\" -n 2 127.0.0.1 >nul");
    line("goto copy");
    line(":verify");
    for (const auto& file : spec.files) {
        line("call :check " + file.name + " " + file.sha256);
        line("if errorlevel 1 goto rollback");
    }
    line("goto start_new");
    line(":start_new");
    line("cd /D \"%DEST%\"");
    line("start \"\" \"%DEST%\\" + exe + "\"");
    line("set /a WAIT=0");
    line(":wait_ok");
    line("if exist \"%OKFILE%\" goto success");
    line("set /a WAIT+=1");
    line("if %WAIT% GEQ " + std::to_string(spec.start_wait_seconds) + " goto rollback");
    line("\"%SYS%\\ping.exe\" -n 2 127.0.0.1 >nul");
    line("goto wait_ok");
    line(":success");
    line("del /Q \"%OKFILE%\" >nul 2>nul");
    line("if exist \"%BAK%\" rmdir /S /Q \"%BAK%\" >nul 2>nul");
    for (const auto& file : spec.files) {
        line("del /Q \"%STAGE%\\" + file.name + "\" >nul 2>nul");
    }
    line("(goto) 2>nul & del \"%~f0\" >nul 2>nul & exit /b 0");
    line(":rollback");
    for (const auto& file : spec.files) {
        line("call :restore " + file.name);
    }
    line("\"%SYS%\\ping.exe\" -n 2 127.0.0.1 >nul");
    line("cd /D \"%DEST%\"");
    line("start \"\" \"%DEST%\\" + exe + "\"");
    line("del /Q \"%OKFILE%\" >nul 2>nul");
    for (const auto& file : spec.files) {
        line("del /Q \"%STAGE%\\" + file.name + "\" >nul 2>nul");
    }
    line("(goto) 2>nul & del \"%~f0\" >nul 2>nul & exit /b 1");
    line(":abort");
    line("cd /D \"%DEST%\"");
    line("start \"\" \"%DEST%\\" + exe + "\"");
    line("(goto) 2>nul & del \"%~f0\" >nul 2>nul & exit /b 2");
    line(":backup");
    line("if not exist \"%DEST%\\%~1\" exit /b 0");
    line("copy /Y \"%DEST%\\%~1\" \"%BAK%\\%~1\" >nul 2>nul");
    line("exit /b %errorlevel%");
    line(":check");
    line("\"%SYS%\\certutil.exe\" -hashfile \"%DEST%\\%~1\" SHA256 2>nul | \"%SYS%\\find.exe\" /I \"%~2\" >nul");
    line("exit /b %errorlevel%");
    line(":restore");
    line("if not exist \"%BAK%\\%~1\" goto restore_missing");
    line("copy /Y \"%BAK%\\%~1\" \"%DEST%\\%~1\" >nul 2>nul");
    line("exit /b %errorlevel%");
    line(":restore_missing");
    line("if /I not \"%~1\"==\"caesium.exe\" del /Q \"%DEST%\\%~1\" >nul 2>nul");
    line("exit /b 0");
    return script;
}

} // namespace cae::update_apply
