#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject {

// What a matching process is. Player is the game client (classic or new
// desktop app). Store is the Roblox app shell that opens on the home screen
// before any experience loads (WindowsApps, Windows10Universal.exe, Roblox.exe).
enum class RobloxKind { None, Player, Store };

struct Target {
    uint32_t pid = 0;
    std::wstring path;
    std::wstring name;
    RobloxKind kind = RobloxKind::Player;
    // True when the player command line has no experience join (-j ticket,
    // deeplink): the new desktop app opens RobloxPlayerBeta.exe on its home
    // screen with no game loaded.
    bool home = false;
    // False when the process matched by name but its path could not be read
    // (usually ERROR_ACCESS_DENIED: the player is elevated or protected).
    bool accessible = true;
    std::string access_error;
    // True when the process owns a visible, unowned top-level window with a
    // caption (the game window). Roblox leaves windowless background copies
    // behind (--launch-to-tray), so the window is the reliable sign of the
    // client the user is looking at.
    bool has_window = false;
    // Window area in pixels of the best top-level window (0 when none).
    long long window_area = 0;
    // True when the command line carries --launch-to-tray: an idle copy that
    // shows no window and hands the next launch its game.
    bool tray = false;
    // Process creation time in FILETIME ticks (0 when unreadable). Newer wins
    // when two copies look equally good.
    uint64_t started_at = 0;
    // Caption of the best top-level window (empty when none or unreadable).
    // The home screen window is titled "Roblox"; a loaded place shows the
    // experience name.
    std::wstring window_title;
    // True when window_title names a loaded place (not empty, not "Roblox").
    bool game_window = false;
    // True when the Roblox client log's last state event says a place is
    // loaded (DataModelInit / Joining game). Bloxstrap/Fishstrap can keep the
    // window title as "Roblox" or a custom one while a game runs, and the new
    // desktop app runs the place in the same process that opened on home, so
    // the log is the reliable in-game signal (same source Roblox alt managers
    // use). Set from read_roblox_log_state().
    bool in_game_log = false;
    // True for elevated / crash-handler secondary copies whose command line
    // starts with "\??\" (as Roblox alt managers filter out): never a target.
    bool secondary = false;
    // Which launcher installed the client: "roblox", "bloxstrap", "fishstrap",
    // "rbxstrap" or "voidstrap". Bootstrappers reuse RobloxPlayerBeta.exe under
    // their own Versions folder; the tag is informational for the picker.
    std::string bootstrapper = "roblox";
};

// Launcher tag from the executable path: "bloxstrap", "fishstrap", "rbxstrap",
// "voidstrap" or "roblox". Case-folded; empty path gives "roblox".
std::string bootstrapper_kind(const std::wstring& path);

// True when the command line carries --launch-to-tray (an idle tray copy).
bool looks_like_tray_launch(const std::wstring& command_line);

// True for a secondary copy: the kernel command line starts with "\??\"
// (crash handler, elevated helper). Such a copy never loads a place.
bool is_secondary_launch(const std::wstring& command_line);

// True when a window title names a loaded place: non-empty and not the home
// screen title "Roblox" (also "Roblox Player"). Case-folded.
bool looks_like_game_title(const std::wstring& title);

// State read from the Roblox client log: the client writes DataModel init and
// stop lines (UGCGameController / SurfaceController) as it joins and leaves a
// place. Last event wins.
enum class LogGameState { Unknown, Home, InGame };
LogGameState parse_log_state(std::string_view log_text);
// Reads the newest Roblox player log under %LOCALAPPDATA% (Roblox, Bloxstrap
// and Fishstrap logs folders) and parses its last state event. Unknown when no
// recent log exists.
LogGameState read_roblox_log_state();

// One top-level window's facts, as read from the window itself. Kept plain so
// the ranking is a pure function the tests can drive.
struct WindowFacts {
    bool visible = false;
    bool owned = false;
    bool tool = false;
    bool iconic = false;
    bool caption = false;
    long long width = 0;
    long long height = 0;
};

// Score for a candidate main window: -1 when it is not one (hidden, owned,
// tool window, or no area). A captioned window outranks an uncaptioned one,
// then larger area wins; an iconic (minimised) window scores 1.
long long window_rank(const WindowFacts& facts);

// Index of the best process to attach to, or -1 when none is usable. Order:
// an accessible player in a game with a window, then an accessible player in
// a game, then an accessible player with a window, then any accessible
// player. Ties go to the newest process, then the largest window. Tray copies
// and home-screen copies without a window are never picked over a game.
int pick_target(const std::vector<Target>& targets);

// True when an inject error is worth another try a moment later (the client
// was still starting or the remote thread was refused once). Access denied,
// a missing DLL and an already loaded core are final.
bool is_retryable_inject_error(const std::string& error);

// What the current target list means for attach, as one value. Lets the UI
// show one hint and decide whether a wait makes sense without repeating the
// scan in two places.
enum class AttachStage { NoProcess, HomeOnly, SecondaryOnly, AccessDenied, Ready };
AttachStage attach_stage(const std::vector<Target>& targets);

// True when at least one player copy (not a tray or secondary helper) is in a
// loaded place: join command line, experience title, or the client log saying
// a DataModel started. Used by the UI so a stale home flag never wins over a
// running game.
bool game_loaded(const std::vector<Target>& targets);

// True when a log file name belongs to the Roblox player itself. Crash handler
// logs live in the same folder and are written on a crash; they carry no
// state and must never be chosen as the newest log.
bool is_player_log_name(const std::wstring& name);

// True when a parsed log state means a place is loaded right now.
// Home is only returned for an explicit returnToLuaApp / disconnect line; a
// stop/pause seen between server hops does not end a loaded place.
inline bool log_state_in_game(LogGameState state) { return state == LogGameState::InGame; }

// Delay before retry `attempt` (1-based, the attempt that just failed):
// 350, 700, 1200 then 1800 ms for later attempts.
int retry_delay_ms(int attempt);

// The "wait for game" window: 60 s from the moment the wait is armed.
constexpr int kWaitForGameMs = 60000;
// Milliseconds left in the wait, clamped to [0, kWaitForGameMs].
int wait_remaining_ms(int elapsed_ms);
// "waiting for the game \xc2\xb7 42s left", empty when nothing is left.
std::string wait_line(int remaining_ms);

// Classifies a process by executable name and path. Player: RobloxPlayerBeta.exe,
// RobloxPlayer.exe or any exe under the Roblox Versions folder. Store:
// Windows10Universal.exe, Roblox.exe, or a Roblox exe under WindowsApps.
// Studio, crash handler and launcher names are None.
RobloxKind roblox_kind(const std::wstring& name, const std::wstring& path);

// True when a player command line has no join arguments (just the exe path).
// Recognises the join forms used by the classic launcher and by Bloxstrap /
// Fishstrap / Rbxstrap (roblox-player:1+launchmode:play+gameinfo:..., -j, -t,
// roblox://, placeId=, --deeplink, --play).
// A bare executable path (no switches at all) is NOT a home launch: Fishstrap
// and some launchers start RobloxPlayerBeta.exe with no arguments even when a
// place is loading, so the log decides (see looks_like_bare_launch).
bool looks_like_home_launch(const std::wstring& command_line);

// True when the command line only names the executable: no switches after the
// (quoted or unquoted) program path. Fishstrap launches the client this way.
bool looks_like_bare_launch(const std::wstring& command_line);

// True when a log file name belongs to the Roblox player client itself:
// "<version>_<stamp>_Player_<id>[_last].log". Bootstrapper logs
// (Fishstrap_*.log, Bloxstrap*.log) and installers share the folders and are
// rejected here so they can never be chosen as the live client log.

// True when the executable name is a Roblox Player client. Both the classic
// RobloxPlayerBeta.exe and the shorter RobloxPlayer.exe name match, without
// regard to case.
bool is_roblox_process_name(const std::wstring& name);

// True when the path lives under a Roblox install: "\Roblox\Versions\...".
bool is_roblox_install_path(const std::wstring& path);

// Name or path match, so a renamed client inside the Roblox folder still counts.
bool is_roblox_target(const std::wstring& name, const std::wstring& path);

// "<step> failed (GetLastError=N)" plus a readable hint for access denied.
std::string last_error_hint(const char* step, unsigned long code);

// Enumerates Roblox Player processes. A process that matches by name is listed
// even when its path cannot be read; Target::accessible and access_error then
// say why, so the workspace can explain the problem instead of an empty list.
std::vector<Target> find_roblox();

// Standard LoadLibraryW remote thread, then manual mapping when the client
// unloads the loaded module immediately (Hyperion) or when
// CAESIUM_INJECT_MODE=manual. The DLL path must be absolute and the caller
// needs PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE on the
// target. Returns false with a readable error on any failed step and releases
// every handle it opened. A manually mapped core is not listed by
// module_loaded (no loader entry by design).
bool inject(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool is_elevated();

std::string wide_to_utf8(const std::wstring& text);

// Fixed text for the UI when no Roblox Player process exists. English and
// explicit: it names the executable the user has to open.
// True when a module with the same file name as dll_path is loaded in pid.
// Returns false with an empty error when the module is not loaded; a non-empty
// error means the module list could not be read.
bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error);

const char* const kNoRobloxHint = "Roblox Player is not running - open RobloxPlayerBeta.exe first";

// Shown instead of kNoRobloxHint when the new desktop app is open on its home
// screen (or only the Store app shell is running): there is no experience yet.
const char* const kHomeScreenHint =
    "Roblox is open at the home screen - join a game to attach";

// Shown when only crash-handler / elevated helper copies (\??\ command line)
// or idle tray copies exist: there is no game process to attach to yet.
const char* const kSecondaryOnlyHint =
    "only Roblox helper copies are running - open the game to attach";

} // namespace cae::inject
