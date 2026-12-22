#include "inject/inject.hpp"

#include "common/paths.hpp"
#include "inject/hyperion_guard.hpp"
#include "inject/manual_map.hpp"

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <chrono>
#include <cstdio>
#include <filesystem>

namespace cae::inject {

namespace {

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(other.value) { other.value = nullptr; }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
    HANDLE get() const { return value; }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

std::string last_error_text(const char* step) {
    return std::string(step) + " failed (GetLastError=" + std::to_string(GetLastError()) + ")";
}

std::wstring lower_ascii_w(std::wstring text) {
    for (wchar_t& ch : text) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return text;
}

std::wstring process_path(DWORD pid, DWORD* error = nullptr) {
    if (error) *error = 0;
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) {
        if (error) *error = GetLastError();
        return {};
    }
    wchar_t buffer[MAX_PATH * 2] = {};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    if (!QueryFullProcessImageNameW(process.get(), 0, buffer, &size)) {
        if (error) *error = GetLastError();
        return {};
    }
    return std::wstring(buffer, size);
}

bool same_module(const std::wstring& left, const std::wstring& right) {
    return _wcsicmp(std::filesystem::path(left).filename().c_str(),
                    std::filesystem::path(right).filename().c_str()) == 0;
}

} // namespace

std::string wide_to_utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

bool is_roblox_process_name(const std::wstring& name) {
    // The player ships as RobloxPlayerBeta.exe; newer installers also use the
    // shorter RobloxPlayer.exe name. Compare the file name only, case-folded.
    const std::wstring file = lower_ascii_w(std::filesystem::path(name).filename().wstring());
    return file == L"robloxplayerbeta.exe" || file == L"robloxplayer.exe";
}

bool is_roblox_install_path(const std::wstring& path) {
    if (path.empty()) return false;
    return lower_ascii_w(path).find(L"\\roblox\\versions\\") != std::wstring::npos;
}

RobloxKind roblox_kind(const std::wstring& name, const std::wstring& path) {
    const std::wstring file = lower_ascii_w(std::filesystem::path(name).filename().wstring());
    const std::wstring lower_path = lower_ascii_w(path);
    // Studio, the crash handler and the installers live in the same folders as
    // the client but are never the game itself.
    if (file == L"robloxstudiobeta.exe" || file == L"robloxstudio.exe" ||
        file == L"robloxcrashhandler.exe" || file == L"robloxplayerlauncher.exe" ||
        file == L"robloxplayerinstaller.exe") {
        return RobloxKind::None;
    }
    if (file == L"robloxplayerbeta.exe" || file == L"robloxplayer.exe") return RobloxKind::Player;
    // The Store app shell and the legacy Universal app open on the home screen.
    if (file == L"windows10universal.exe" || file == L"roblox.exe") return RobloxKind::Store;
    if (!lower_path.empty() && lower_path.find(L"\\roblox\\versions\\") != std::wstring::npos) {
        return RobloxKind::Player;
    }
    if (lower_path.find(L"\\windowsapps\\") != std::wstring::npos &&
        (lower_path.find(L"roblox") != std::wstring::npos || file.find(L"roblox") != std::wstring::npos)) {
        return RobloxKind::Store;
    }
    return RobloxKind::None;
}

bool is_roblox_target(const std::wstring& name, const std::wstring& path) {
    return roblox_kind(name, path) != RobloxKind::None;
}

std::string bootstrapper_kind(const std::wstring& path) {
    const std::wstring lower = lower_ascii_w(path);
    if (lower.find(L"\\bloxstrap\\") != std::wstring::npos) return "bloxstrap";
    if (lower.find(L"\\fishstrap\\") != std::wstring::npos) return "fishstrap";
    if (lower.find(L"\\rbxstrap\\") != std::wstring::npos) return "rbxstrap";
    if (lower.find(L"\\voidstrap\\") != std::wstring::npos) return "voidstrap";
    return "roblox";
}

bool looks_like_tray_launch(const std::wstring& command_line) {
    if (command_line.empty()) return false;
    return lower_ascii_w(command_line).find(L"--launch-to-tray") != std::wstring::npos;
}

bool is_secondary_launch(const std::wstring& command_line) {
    // Roblox alt managers skip secondary copies whose command line starts
    // with the NT path prefix "\??\" (crash handler, elevated helper).
    if (command_line.size() < 4) return false;
    return command_line.rfind(L"\\??\\", 0) == 0;
}

bool looks_like_game_title(const std::wstring& title) {
    if (title.empty()) return false;
    const std::wstring lower = lower_ascii_w(title);
    return lower != L"roblox" && lower != L"roblox player";
}

LogGameState parse_log_state(std::string_view log_text) {
    LogGameState state = LogGameState::Unknown;
    size_t pos = 0;
    while (pos <= log_text.size()) {
        size_t end = log_text.find('\n', pos);
        if (end == std::string_view::npos) end = log_text.size();
        const std::string_view line = log_text.substr(pos, end - pos);
        // In-game markers: a DataModel started, a join request was sent, a
        // join load report was written, or the client started a teleport.
        if (line.find("initialized DataModel(") != std::string_view::npos ||
            line.find("::start dataModel(") != std::string_view::npos ||
            line.find("Joining game '") != std::string_view::npos ||
            line.find("Report game_join_loadtime") != std::string_view::npos ||
            line.find("UgcExperienceController: doTeleport") != std::string_view::npos) {
            state = LogGameState::InGame;
        } else if (line.find("returnToLuaApp") != std::string_view::npos ||
                   line.find("Sending disconnect with reason") != std::string_view::npos) {
            // Explicit return to the home screen or a full disconnect.
            state = LogGameState::Home;
        } else if (line.find("::stop") != std::string_view::npos ||
                   line.find("] stop") != std::string_view::npos ||
                   line.find("::pause dataModel(") != std::string_view::npos) {
            // Surface pause/stop. The client emits these between places while
            // it teleports or re-joins a server, so once a place is loaded they
            // do not mean the user is back on the home screen. A stop seen
            // before any join (fresh log) still reads as home.
            if (state != LogGameState::InGame) state = LogGameState::Home;
        }
        if (end >= log_text.size()) break;
        pos = end + 1;
    }
    return state;
}

bool is_player_log_name(const std::wstring& name) {
    const std::wstring lower = lower_ascii_w(name);
    if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, L".log") != 0) return false;
    // Crash handler logs share the folder and carry no DataModel events.
    if (lower.find(L"crashhandler") != std::wstring::npos) return false;
    // Only the player client's own logs: "<ver>_<stamp>_Player_<id>[_last].log".
    // Bootstrapper logs (Fishstrap_*.log, Bloxstrap*.log) and installers share
    // these folders and end in .log too; picking one of those as the live
    // client log returned Unknown and made a loaded game look like home.
    if (lower.find(L"_player_") == std::wstring::npos) return false;
    return true;
}

LogGameState read_roblox_log_state() {
    wchar_t local[MAX_PATH * 2] = {};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)));
    if (length == 0 || length >= std::size(local)) return LogGameState::Unknown;
    const std::wstring base(local, length);
    const std::vector<std::wstring> folders = {
        base + L"\\Roblox\\logs",  base + L"\\Roblox\\Logs",
        base + L"\\Bloxstrap\\Logs", base + L"\\Fishstrap\\Logs",
        base + L"\\Fishstrap\\logs",
    };
    std::error_code code;
    std::filesystem::path newest;
    std::filesystem::file_time_type newest_at{};
    for (const auto& folder : folders) {
        if (!std::filesystem::exists(folder, code)) continue;
        for (const auto& entry : std::filesystem::directory_iterator(folder, code)) {
            if (code || !entry.is_regular_file(code)) continue;
            const std::wstring name = entry.path().filename().wstring();
            if (!is_player_log_name(name)) continue;
            // An empty or truncated file (rotated right now) has no state.
            const auto size = entry.file_size(code);
            if (code || size < 64) continue;
            // Any recent player log counts; the newest one is the live client.
            const auto stamp = entry.last_write_time(code);
            if (code) continue;
            if (newest.empty() || stamp > newest_at) {
                newest = entry.path();
                newest_at = stamp;
            }
        }
    }
    if (newest.empty()) return LogGameState::Unknown;
    // A log older than 15 minutes belongs to a session that already ended.
    const auto now = std::filesystem::file_time_type::clock::now();
    if (now - newest_at > std::chrono::minutes(15)) return LogGameState::Unknown;
    const auto text = paths::read_text(newest.wstring());
    if (!text) return LogGameState::Unknown;
    // Only the tail matters: the last state event is the current state.
    std::string_view tail(*text);
    if (tail.size() > 512u * 1024u) tail.remove_prefix(tail.size() - 512u * 1024u);
    return parse_log_state(tail);
}

long long window_rank(const WindowFacts& facts) {
    if (!facts.visible || facts.owned || facts.tool) return -1;
    if (facts.iconic) return 1;
    if (facts.width <= 0 || facts.height <= 0) return -1;
    const long long area = facts.width * facts.height;
    // A captioned window is the game window; an uncaptioned helper window
    // (overlay host, splash) ranks below any captioned one of any size.
    return (facts.caption ? (1LL << 40) : 0) + area;
}

int pick_target(const std::vector<Target>& targets) {
    int best = -1;
    // Lexicographic key: game loaded, window shown, not a tray copy, newer
    // process, larger window. Compared field by field so a big window can
    // never outweigh a newer process.
    auto better = [](const Target& a, const Target& b) {
        // A loaded place is a join command line, or a window whose caption is
        // the experience name (the home screen window reads "Roblox").
        const bool ag = !a.home || a.game_window || a.in_game_log;
        const bool bg = !b.home || b.game_window || b.in_game_log;
        if (ag != bg) return ag;
        if (a.has_window != b.has_window) return a.has_window;
        if (a.tray != b.tray) return !a.tray;
        if (a.started_at != b.started_at) return a.started_at > b.started_at;
        return a.window_area > b.window_area;
    };
    for (int i = 0; i < static_cast<int>(targets.size()); ++i) {
        const Target& t = targets[static_cast<size_t>(i)];
        if (t.kind != RobloxKind::Player || !t.accessible) continue;
        // An idle tray copy (--launch-to-tray) has no window and hands its
        // next launch to another process; it is never the game to attach to.
        if (t.tray) continue;
        // Crash-handler and elevated helper copies (\??\ command line) never
        // hold a place.
        if (t.secondary) continue;
        if (best < 0 || better(t, targets[static_cast<size_t>(best)])) best = i;
    }
    return best;
}

bool is_retryable_inject_error(const std::string& error) {
    if (error.find("access denied") != std::string::npos) return false;
    if (error.find("already loaded") != std::string::npos) return false;
    if (error.find("does not exist") != std::string::npos) return false;
    if (error.find("refusing") != std::string::npos) return false;
    if (error.find("must be absolute") != std::string::npos) return false;
    return error.find("OpenProcess failed") != std::string::npos ||
           error.find("CreateRemoteThread failed") != std::string::npos ||
           error.find("LoadLibraryW timed out") != std::string::npos ||
           error.find("LoadLibraryW returned NULL") != std::string::npos ||
           error.find("the DLL was accepted then unloaded immediately") != std::string::npos ||
           error.find("NO_ACCESS") != std::string::npos ||
           error.find("WaitForSingleObject failed") != std::string::npos ||
           error.find("VirtualAllocEx failed") != std::string::npos ||
           error.find("WriteProcessMemory failed") != std::string::npos;
}

AttachStage attach_stage(const std::vector<Target>& targets) {
    if (targets.empty()) return AttachStage::NoProcess;
    bool assistant = false;
    bool home = false;
    bool denied = false;
    for (const auto& t : targets) {
        if (t.kind == RobloxKind::Store) {
            home = true;
            continue;
        }
        if (t.kind != RobloxKind::Player) continue;
        if (t.tray || t.secondary) {
            assistant = true;
            continue;
        }
        // A join command line or a window titled with the place name means a
        // loaded game; the windowed home copy alone is still the home screen.
        if (!t.home || t.game_window || t.in_game_log) {
            if (t.accessible) return AttachStage::Ready;
            denied = true;
            continue;
        }
        home = true;
    }
    if (home) return AttachStage::HomeOnly;
    if (assistant && !denied) return AttachStage::SecondaryOnly;
    return AttachStage::AccessDenied;
}

bool game_loaded(const std::vector<Target>& targets) {
    for (const auto& t : targets) {
        if (t.kind != RobloxKind::Player || t.tray || t.secondary) continue;
        if (!t.home || t.game_window || t.in_game_log) return true;
    }
    return false;
}

int retry_delay_ms(int attempt) {
    if (attempt <= 1) return 350;
    if (attempt == 2) return 700;
    if (attempt == 3) return 1200;
    return 1800;
}

int wait_remaining_ms(int elapsed_ms) {
    int left = kWaitForGameMs - elapsed_ms;
    if (left < 0) left = 0;
    if (left > kWaitForGameMs) left = kWaitForGameMs;
    return left;
}

std::string wait_line(int remaining_ms) {
    if (remaining_ms <= 0) return "";
    const int secs = (remaining_ms + 999) / 1000;
    return "waiting for the game \xc2\xb7 " + std::to_string(secs) + "s left";
}

bool looks_like_home_launch(const std::wstring& command_line) {
    if (command_line.empty()) return false;
    const std::wstring lower = lower_ascii_w(command_line);
    // Joining an experience passes a join script (-j), a ticket (-t), --play or
    // a deeplink to an experience. The home screen in the new desktop app
    // starts the exe with --app, or launchmode:app in the roblox-player URI.
    static const wchar_t* const kJoinTokens[] = {
        L"-j ",          L"-j\"",        L"--joinscripturl", L"--deeplink",
        L"roblox://",    L"placeid=",    L" -t ",            L"--authenticationticket",
        L" --play",      L"launchmode:play", L"gameinfo:",   L"roblox-player:",
        L"launchmode:joinexisting", L"+placelaunchid",
    };
    // The new desktop app opens on its home screen with --app or
    // launchmode:app; a place can load later in the same process. A deeplink
    // or place id on the same line is still a join.
    if (lower.find(L"launchmode:app") != std::wstring::npos) {
        const bool join = lower.find(L"--deeplink") != std::wstring::npos ||
                          lower.find(L"placeid=") != std::wstring::npos ||
                          lower.find(L"gameinfo:") != std::wstring::npos ||
                          lower.find(L"launchmode:play") != std::wstring::npos;
        return !join;
    }
    for (const wchar_t* token : kJoinTokens) {
        if (lower.find(token) != std::wstring::npos) return false;
    }
    // A bare executable path carries no launch intent at all. Fishstrap and
    // some launchers start RobloxPlayerBeta.exe exactly like that while a
    // place loads (verified on a live Fishstrap session: the command line was
    // only the quoted path). Calling it home made the UI say "home screen" in
    // the middle of a game. The client log decides for a bare launch.
    if (looks_like_bare_launch(lower)) return false;
    return true;
}

bool looks_like_bare_launch(const std::wstring& command_line) {
    size_t i = 0;
    const size_t n = command_line.size();
    while (i < n && (command_line[i] == L' ' || command_line[i] == L'\t')) ++i;
    if (i >= n) return true;  // empty command line: no intent
    if (command_line[i] == L'"') {
        const size_t close = command_line.find(L'"', i + 1);
        if (close == std::wstring::npos) return false;
        i = close + 1;
    } else {
        while (i < n && command_line[i] != L' ' && command_line[i] != L'\t') ++i;
    }
    while (i < n && (command_line[i] == L' ' || command_line[i] == L'\t')) ++i;
    return i >= n;
}

std::string last_error_hint(const char* step, unsigned long code) {
    std::string text = std::string(step) + " failed (GetLastError=" + std::to_string(code) + ")";
    if (code == ERROR_ACCESS_DENIED) {
        text += ": access denied. Roblox Player may be elevated or protected; run Caesium as "
                "administrator";
    }
    return text;
}

std::wstring process_command_line(DWORD pid, bool& ok) {
    ok = false;
    if (pid == 0 || pid == GetCurrentProcessId()) return {};
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) return {};
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return {};
    using QueryFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<QueryFn>(GetProcAddress(ntdll, "NtQueryInformationProcess"));
    if (!query) return {};
    // ProcessCommandLineInformation = 60 (Windows 8.1+). The answer is one
    // block: a UNICODE_STRING header followed by the command line text, with
    // Buffer pointing inside that block. Ask for the required size first.
    ULONG needed = 0;
    query(process.get(), 60, nullptr, 0, &needed);
    if (needed < 16 || needed > 128 * 1024) return {};
    std::vector<unsigned char> buffer(static_cast<size_t>(needed) + 64, 0);
    ULONG returned = 0;
    const LONG status =
        query(process.get(), 60, buffer.data(), static_cast<ULONG>(buffer.size()), &returned);
    if (status < 0) return {};
    struct UnicodeString {
        USHORT Length;
        USHORT MaximumLength;
        PWSTR Buffer;
    };
    const auto* text = reinterpret_cast<const UnicodeString*>(buffer.data());
    if (text->Length == 0 || text->Length % 2 != 0 || !text->Buffer) return {};
    const auto base = reinterpret_cast<uintptr_t>(buffer.data());
    const auto pointer = reinterpret_cast<uintptr_t>(text->Buffer);
    if (pointer < base || pointer - base + text->Length > buffer.size()) return {};
    ok = true;
    return std::wstring(text->Buffer, text->Length / 2);
}

namespace {

struct WindowScan {
    DWORD pid = 0;
    long long best_rank = -1;
    long long best_area = 0;
    std::wstring best_title;
};

std::wstring window_caption(HWND hwnd) {
    const int length = GetWindowTextLengthW(hwnd);
    if (length <= 0 || length > 512) return {};
    std::wstring title(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(hwnd, title.data(), length + 1);
    if (copied <= 0) return {};
    title.resize(static_cast<size_t>(copied));
    return title;
}

BOOL CALLBACK scan_window(HWND hwnd, LPARAM data) {
    auto* scan = reinterpret_cast<WindowScan*>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != scan->pid) return TRUE;
    WindowFacts facts;
    facts.visible = IsWindowVisible(hwnd) != FALSE;
    facts.owned = GetWindow(hwnd, GW_OWNER) != nullptr;
    facts.tool = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0;
    facts.iconic = IsIconic(hwnd) != FALSE;
    facts.caption = (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    RECT rect{};
    if (GetWindowRect(hwnd, &rect)) {
        facts.width = rect.right - rect.left;
        facts.height = rect.bottom - rect.top;
    }
    const long long rank = window_rank(facts);
    if (rank > scan->best_rank) {
        scan->best_rank = rank;
        scan->best_area = facts.width > 0 && facts.height > 0 ? facts.width * facts.height : 0;
        scan->best_title = window_caption(hwnd);
    }
    return TRUE;
}

uint64_t process_start_time(DWORD pid) {
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) return 0;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) return 0;
    ULARGE_INTEGER ticks{};
    ticks.LowPart = created.dwLowDateTime;
    ticks.HighPart = created.dwHighDateTime;
    return ticks.QuadPart;
}

} // namespace

std::vector<Target> find_roblox() {
    std::vector<Target> targets;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return targets;
    // The client log knows whether a place is loaded even when the window
    // title stays "Roblox" or a bootstrapper custom title hides it.
    const LogGameState log_state = read_roblox_log_state();

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.get(), &entry)) return targets;
    do {
        const std::wstring file = lower_ascii_w(std::filesystem::path(entry.szExeFile).filename().wstring());
        // Cheap name filter before opening the process for its path: the player
        // and store names, plus any Roblox*.exe the store app may ship.
        const bool candidate = file == L"windows10universal.exe" || file.rfind(L"roblox", 0) == 0;
        if (!candidate) continue;
        Target target;
        target.pid = entry.th32ProcessID;
        target.name = entry.szExeFile;
        DWORD path_error = 0;
        target.path = process_path(entry.th32ProcessID, &path_error);
        if (target.path.empty()) {
            // Still listed: the name matched, so the user has the app open.
            // The workspace explains the access problem instead of hiding it.
            target.kind = roblox_kind(target.name, L"");
            if (target.kind == RobloxKind::None) continue;
            target.accessible = false;
            target.access_error = path_error ? last_error_hint("reading the player path", path_error)
                                             : "the player path could not be read";
        } else {
            target.kind = roblox_kind(target.name, target.path);
            if (target.kind == RobloxKind::None) continue;
        }
        if (target.kind == RobloxKind::Player) {
            bool command_ok = false;
            const std::wstring command_line = process_command_line(entry.th32ProcessID, command_ok);
            target.home = command_ok && looks_like_home_launch(command_line);
            // A bare exe path has no launch intent; only an explicit Home log
            // state (returnToLuaApp / disconnect, no join after it) makes it a
            // home-screen copy. Unknown or stale logs keep it eligible so a
            // running game is never mislabelled home.
            if (command_ok && looks_like_bare_launch(command_line) &&
                log_state == LogGameState::Home) {
                target.home = true;
            }
            target.tray = command_ok && looks_like_tray_launch(command_line);
            target.secondary = command_ok && is_secondary_launch(command_line);
            target.started_at = process_start_time(entry.th32ProcessID);
            WindowScan scan;
            scan.pid = entry.th32ProcessID;
            EnumWindows(scan_window, reinterpret_cast<LPARAM>(&scan));
            target.has_window = scan.best_rank > 0;
            target.window_area = scan.best_area;
            target.window_title = scan.best_title;
            target.game_window = looks_like_game_title(scan.best_title);
            // A real game window (experience name, not "Roblox") wins over the
            // command line: Bloxstrap/Fishstrap can launch without a token the
            // parser knows, and the old rule then called a loaded game home.
            if (target.game_window) target.home = false;
            if (log_state == LogGameState::InGame) {
                target.home = false;
                target.in_game_log = true;
            }
            // A Home log state never turns a join command line into a home
            // copy: the log can lag the launch by seconds, and calling a
            // loading game "home screen" is the false positive to avoid.
            target.bootstrapper = bootstrapper_kind(target.path);
        }
        targets.push_back(std::move(target));
    } while (Process32NextW(snapshot.get(), &entry));
    return targets;
}

bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error) {
    error.clear();
    Handle process(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid));
    if (!process.valid()) {
        error = last_error_text("OpenProcess");
        return false;
    }
    HMODULE modules[1024];
    DWORD needed = 0;
    if (!EnumProcessModulesEx(process.get(), modules, sizeof(modules), &needed, LIST_MODULES_ALL)) {
        error = last_error_text("EnumProcessModulesEx");
        return false;
    }
    const DWORD count = needed / sizeof(HMODULE);
    for (DWORD i = 0; i < count && i < 1024; ++i) {
        wchar_t name[MAX_PATH] = {};
        if (!GetModuleFileNameExW(process.get(), modules[i], name, MAX_PATH)) continue;
        if (same_module(name, dll_path)) return true;
    }
    return false;
}

static bool inject_once(uint32_t pid, const std::wstring& dll_path, std::string& error) {
    error.clear();
    if (pid == 0 || pid == GetCurrentProcessId()) {
        error = "refusing to inject into pid 0 or the workspace itself";
        return false;
    }
    if (dll_path.empty() || !std::filesystem::path(dll_path).is_absolute()) {
        error = "the DLL path must be absolute";
        return false;
    }
    if (GetFileAttributesW(dll_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        error = "the DLL does not exist: " + wide_to_utf8(dll_path);
        return false;
    }

    std::string module_error;
    if (module_loaded(pid, dll_path, module_error)) {
        error = "the core is already loaded in the target";
        return false;
    }

    Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                               FALSE, pid));
    if (!process.valid()) {
        error = last_error_hint("OpenProcess", GetLastError());
        return false;
    }

    const SIZE_T bytes = (dll_path.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process.get(), nullptr, bytes, MEM_COMMIT | MEM_RESERVE,
                                  PAGE_READWRITE);
    if (!remote) {
        error = last_error_text("VirtualAllocEx");
        return false;
    }

    bool ok = false;
    do {
        SIZE_T written = 0;
        if (!WriteProcessMemory(process.get(), remote, dll_path.c_str(), bytes, &written) ||
            written != bytes) {
            error = last_error_text("WriteProcessMemory");
            break;
        }

        const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        const auto load_library =
            reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel, "LoadLibraryW"));
        if (!load_library) {
            error = last_error_text("GetProcAddress(LoadLibraryW)");
            break;
        }

        Handle thread(CreateRemoteThread(process.get(), nullptr, 0, load_library, remote, 0,
                                         nullptr));
        if (!thread.valid()) {
            error = last_error_text("CreateRemoteThread");
            break;
        }

        const DWORD wait = WaitForSingleObject(thread.get(), 15000);
        if (wait != WAIT_OBJECT_0) {
            error = wait == WAIT_TIMEOUT ? "LoadLibraryW timed out after 15 s"
                                         : last_error_text("WaitForSingleObject");
            break;
        }

        DWORD exit_code = 0;
        if (!GetExitCodeThread(thread.get(), &exit_code)) {
            error = last_error_text("GetExitCodeThread");
            break;
        }
        if (exit_code == 0xC000071C) {
            // Hyperion's thread-start guard terminates a remote thread that
            // starts in private memory (STATUS_INVALID_THREAD). The auto chain
            // moves on to the manually mapped image, which runs on a hijacked
            // game thread instead (0.88.0).
            error = "LoadLibraryW thread was killed by the game (exit 0xc000071c, STATUS_INVALID_THREAD)";
            break;
        }
        if (exit_code == 0) {
            error = "LoadLibraryW returned NULL; the DLL failed to load or a dependency is missing";
            break;
        }
        // A non-zero exit code also comes back when the game's anti-tamper
        // unloads the module right after LoadLibrary, or when the DLL was
        // already resident (the call only bumps the refcount and DllMain does
        // not run again, so no engine starts). Check the module list so the
        // workspace reports the real reason instead of "core pipe timeout".
        std::string after_error;
        if (!module_loaded(pid, dll_path, after_error) && after_error.empty()) {
            error = "the DLL was accepted then unloaded immediately (refused by the game)";
            break;
        }
        ok = true;
    } while (false);

    VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE);
    return ok;
}

namespace {

std::string inject_mode_env() {
    char value[64] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_INJECT_MODE", value, sizeof(value));
    if (n == 0 || n >= sizeof(value)) return {};
    return std::string(value, n);
}

// LoadLibrary path with the small retry loop for the Hyperion unload race.
std::string try_load_library(uint32_t pid, const std::wstring& dll_path) {
    std::string last;
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::string attempt_error;
        if (inject_once(pid, dll_path, attempt_error)) return {};
        last = attempt_error;
        const bool retryable =
            attempt_error.find("the DLL was accepted then unloaded immediately") != std::string::npos ||
            attempt_error.find("CreateRemoteThread failed") != std::string::npos ||
            attempt_error.find("LoadLibraryW timed out") != std::string::npos ||
            attempt_error.find("OpenProcess failed") != std::string::npos;
        if (!retryable) break;
        Sleep(250);
    }
    return last;
}

}  // namespace

bool inject(uint32_t pid, const std::wstring& dll_path, std::string& error) {
    if (pid == 0 || pid == GetCurrentProcessId()) {
        error = "refusing to inject into pid 0 or the workspace itself";
        return false;
    }
    if (dll_path.empty() || !std::filesystem::path(dll_path).is_absolute()) {
        error = "the DLL path must be absolute";
        return false;
    }
    if (GetFileAttributesW(dll_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        error = "the DLL does not exist: " + wide_to_utf8(dll_path);
        return false;
    }
    std::string module_error;
    if (module_loaded(pid, dll_path, module_error)) {
        error = "the core is already loaded in the target";
        return false;
    }

    // Strategy chain from CAESIUM_INJECT_MODE. Auto: LoadLibraryW (with the
    // unload retry), then manual map, then manual map with the client's
    // anti-tamper threads paused (the Charon/thorioum race). Every strategy
    // maps the same core; the first one that survives wins.
    // 0.100.0: on RobloxPlayerBeta.exe / RobloxPlayer.exe skip the
    // LoadLibrary remote thread entirely; Hyperion kills it with 0xC000071C
    // (STATUS_INVALID_THREAD) before any code runs.
    const bool protected_target = protected_target_pid(pid);
    const std::vector<InjectStrategy> chain = inject_strategy_chain(inject_mode_env(), protected_target);
    std::string last_error;
    for (const InjectStrategy strategy : chain) {
        if (strategy == InjectStrategy::LoadLibraryThread) {
            const std::string load_error = try_load_library(pid, dll_path);
            if (load_error.empty()) {
                error.clear();
                return true;
            }
            last_error = load_error;
            // Access denied / missing file fail the same way for every later
            // strategy: stop with the readable hint instead of repeating it.
            if (load_error.find("access denied") != std::string::npos ||
                load_error.find("does not exist") != std::string::npos) {
                error = last_error;
                return false;
            }
            continue;
        }
        SuspendedThreads paused;
        if (strategy == InjectStrategy::ManualMapPaused) {
            paused = suspend_watcher_threads(pid);
        }
        uint64_t base = 0;
        uint64_t size = 0;
        bool in_flight = false;
        std::string manual_error;
        bool ok = manual_inject(pid, dll_path, manual_error, &base, &size, &in_flight);
        if (ok) {
            // Hyperion hashes executable pages and turns non-whitelisted ones
            // to PAGE_NOACCESS (thorioum.net/blog/robloxhyp1). Wait a moment
            // after DllMain and check that every page of the image is still
            // readable. A wiped page is a failure with a clear reason, not a
            // success.
            Sleep(strategy == InjectStrategy::ManualMapPaused ? 60 : 180);
            uint32_t protect = 0;
            if (!image_still_readable(pid, base, size, &protect)) {
                char code[32] = {};
                std::snprintf(code, sizeof(code), "0x%03x", protect);
                manual_error = std::string("the mapped image was marked NO_ACCESS by the game after DllMain (guard ") +
                               code + ", Hyperion page guard)";
                ok = false;
            }
        }
        resume_watcher_threads(paused);
        if (ok) {
            error.clear();
            return true;
        }
        last_error = std::string("manual map (") + strategy_name(strategy) + ") failed: " + manual_error;
        if (in_flight) {
            // A call may still finish inside the target (DllMain is already
            // running). Mapping the core again would run it twice.
            error = last_error + " (the call is still running in the target; not retrying another strategy)";
            return false;
        }
        // A hard manual-map error (bad file, unsupported PE, refused pid) is
        // not fixed by pausing watcher threads; stop there.
        if (manual_error.find("NO_ACCESS") == std::string::npos &&
            manual_error.find("unloaded") == std::string::npos &&
            strategy == InjectStrategy::ManualMapImage) {
            break;
        }
    }
    error = last_error;
    return false;
}

bool is_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const bool elevated =
        GetTokenInformation(token, TokenElevation, &elevation, size, &size) && elevation.TokenIsElevated;
    CloseHandle(token);
    return elevated;
}

} // namespace cae::inject
