#include "harness.hpp"

#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/pipe.hpp"
#include "inject/inject.hpp"
#include "inject/preflight.hpp"

#include <windows.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace cae;

namespace {

struct Process {
    HANDLE handle = nullptr;
    DWORD pid = 0;
    ~Process() {
        if (handle) {
            TerminateProcess(handle, 0);
            WaitForSingleObject(handle, 5000);
            CloseHandle(handle);
        }
    }
};

Process launch_target() {
    Process process;
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += L"inject-target.exe";

    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION created{};
    std::wstring command = L"\"" + path + L"\"";
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &info, &created)) {
        return process;
    }
    process.handle = created.hProcess;
    process.pid = created.dwProcessId;
    CloseHandle(created.hThread);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    return process;
}

std::wstring core_path() {
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += L"caesium-core.dll";
    return path;
}

bool send(HANDLE pipe, proto::MessageType type, std::string_view body) {
    return pipe::write_all(pipe, proto::encode(type, body));
}

} // namespace

TEST(injector_reaches_a_real_process_and_starts_the_core) {
    CHECK(inject::is_elevated() == inject::is_elevated());

    Process target = launch_target();
    CHECK(target.pid != 0);
    if (target.pid == 0) return;

    const std::string token = pipe::make_token();
    CHECK(!token.empty());
    std::string token_error;
    CHECK(pipe::write_token_file(target.pid, token, token_error));
    struct TokenCleanup {
        uint32_t pid = 0;
        ~TokenCleanup() { pipe::remove_token_file(pid); }
    } token_cleanup{target.pid};

    std::string error;
    const bool injected = inject::inject(target.pid, core_path(), error);
    CHECK(injected);
    if (!injected) {
        std::fprintf(stderr, "inject error: %s\n", error.c_str());
        return;
    }

    std::string module_error;
    CHECK(inject::module_loaded(target.pid, core_path(), module_error));

    std::string second_error;
    CHECK(!inject::inject(target.pid, core_path(), second_error));
    CHECK(!second_error.empty());

    const std::wstring name = pipe::name_for(L"workspace", target.pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 100 && !pipe::valid(pipe); ++attempt) {
        DWORD connect_error = 0;
        pipe = pipe::connect(name, 250, &connect_error);
        if (!pipe::valid(pipe)) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pipe::valid(pipe));
    if (!pipe::valid(pipe)) return;
    CHECK(send(pipe, proto::MessageType::Auth, token));

    proto::Reader reader;
    std::vector<char> buffer(8192);
    std::string read_error;
    bool got_hello = false;
    bool got_result = false;
    bool printed = false;
    json::Value result;

    CHECK(send(pipe, proto::MessageType::Execute, "print('injected hello')"));
    const auto deadline = GetTickCount64() + 8000;
    while (GetTickCount64() < deadline && !got_result) {
        DWORD available = 0;
        if (PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            DWORD read = 0;
            if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
                break;
            }
            CHECK(reader.feed(buffer.data(), read, read_error));
            while (const auto frame = reader.next()) {
                if (frame->type == proto::MessageType::Hello) got_hello = true;
                if (frame->type == proto::MessageType::Log) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body && body->find("text") &&
                        body->find("text")->as_string() == "injected hello") {
                        printed = true;
                    }
                }
                if (frame->type == proto::MessageType::Result) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body) result = *body;
                    got_result = true;
                }
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    CHECK(got_hello);
    CHECK(got_result);
    CHECK(result.find("ok") && result.find("ok")->as_bool());
    CHECK(printed);

    CHECK(send(pipe, proto::MessageType::Shutdown, ""));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    pipe::close(pipe);
}

TEST(roblox_target_matching_accepts_both_player_names_and_install_paths) {
    // Both executable names the player ships under, in any case.
    CHECK(inject::is_roblox_process_name(L"RobloxPlayerBeta.exe"));
    CHECK(inject::is_roblox_process_name(L"robloxplayerbeta.EXE"));
    CHECK(inject::is_roblox_process_name(L"RobloxPlayer.exe"));
    CHECK(inject::is_roblox_process_name(L"C:\\Roblox\\versions\\abc\\RobloxPlayerBeta.exe"));
    CHECK(!inject::is_roblox_process_name(L"RobloxStudioBeta.exe"));
    CHECK(!inject::is_roblox_process_name(L"RobloxPlayerBeta.exe.bak"));
    CHECK(!inject::is_roblox_process_name(L""));

    // A renamed client inside the Roblox versions folder is still a target.
    CHECK(inject::is_roblox_install_path(L"C:\\Users\\me\\AppData\\Local\\Roblox\\Versions\\version-123\\client.exe"));
    CHECK(!inject::is_roblox_install_path(L"C:\\Games\\Roblox\\client.exe"));
    CHECK(!inject::is_roblox_install_path(L""));
    CHECK(inject::is_roblox_target(L"client.exe", L"C:\\Roblox\\Versions\\version-1\\client.exe"));
    CHECK(!inject::is_roblox_target(L"notepad.exe", L"C:\\Windows\\notepad.exe"));

    // The UI hint names the executable the user has to open.
    CHECK(std::string(inject::kNoRobloxHint).find("RobloxPlayerBeta.exe") != std::string::npos);
    CHECK(inject::last_error_hint("OpenProcess", ERROR_ACCESS_DENIED).find("access denied") !=
          std::string::npos);
    CHECK(inject::last_error_hint("OpenProcess", ERROR_ACCESS_DENIED).find("administrator") !=
          std::string::npos);

    // find_roblox only ever returns Roblox Player processes; on a machine with
    // none running the list is empty rather than an error.
    for (const auto& target : inject::find_roblox()) {
        CHECK(inject::roblox_kind(target.name, target.path) != inject::RobloxKind::None);
    }
}

TEST(roblox_kind_classifies_player_store_and_home_launch) {
    using inject::RobloxKind;
    // The classic player and the new desktop app both run RobloxPlayerBeta.exe,
    // from AppData or from Program Files.
    CHECK(inject::roblox_kind(L"RobloxPlayerBeta.exe", L"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe") == RobloxKind::Player);
    CHECK(inject::roblox_kind(L"RobloxPlayerBeta.exe", L"C:\\Users\\me\\AppData\\Local\\Roblox\\Versions\\version-1\\RobloxPlayerBeta.exe") == RobloxKind::Player);
    CHECK(inject::roblox_kind(L"RobloxPlayer.exe", L"") == RobloxKind::Player);
    CHECK(inject::roblox_kind(L"client.exe", L"C:\\Roblox\\Versions\\version-1\\client.exe") == RobloxKind::Player);
    // Store shell names and WindowsApps paths are the home screen app.
    CHECK(inject::roblox_kind(L"Windows10Universal.exe", L"C:\\Program Files\\WindowsApps\\ROBLOXCORPORATION.ROBLOX_1.0.0.0_x64__abc\\Windows10Universal.exe") == RobloxKind::Store);
    CHECK(inject::roblox_kind(L"Roblox.exe", L"C:\\Program Files\\WindowsApps\\ROBLOXCORPORATION.ROBLOX_1.0.0.0_x64__abc\\Roblox.exe") == RobloxKind::Store);
    CHECK(inject::roblox_kind(L"Roblox.exe", L"") == RobloxKind::Store);
    // Studio, the crash handler and the installers are never the client.
    CHECK(inject::roblox_kind(L"RobloxStudioBeta.exe", L"C:\\Program Files\\Roblox\\Versions\\version-1\\RobloxStudioBeta.exe") == RobloxKind::None);
    CHECK(inject::roblox_kind(L"RobloxCrashHandler.exe", L"C:\\Program Files\\Roblox\\Versions\\version-dd\\RobloxCrashHandler.exe") == RobloxKind::None);
    CHECK(inject::roblox_kind(L"RobloxPlayerInstaller.exe", L"C:\\Program Files\\Roblox\\Versions\\version-dd\\RobloxPlayerInstaller.exe") == RobloxKind::None);
    CHECK(inject::roblox_kind(L"notepad.exe", L"C:\\Windows\\notepad.exe") == RobloxKind::None);
    CHECK(inject::roblox_kind(L"", L"") == RobloxKind::None);
    // Home screen: the desktop app starts the exe with --app; joining adds
    // -j / -t / --deeplink. A bare exe path carries no launch intent: Fishstrap
    // starts a loading game exactly like that (live 0.751 session), so it is
    // not a home launch and the client log decides.
    CHECK(!inject::looks_like_home_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe\" "));
    CHECK(inject::looks_like_bare_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe\" "));
    CHECK(inject::looks_like_home_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe\" --app --rloc en_us"));
    CHECK(!inject::looks_like_home_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe\" --play -a https://roblox.com/Login/Negotiate.ashx -t ticket -j https://assetgame.roblox.com/game/PlaceLauncher.ashx?request=RequestGame&placeId=1"));
    CHECK(!inject::looks_like_home_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-dd5930ab197f4590\\RobloxPlayerBeta.exe\" --app --deeplink roblox://experiences/start?placeId=1"));
    CHECK(!inject::looks_like_home_launch(L"RobloxPlayerBeta.exe -j https://example.test/join"));
    CHECK(!inject::looks_like_home_launch(L""));
    // The home-screen hint tells the user what to do instead of claiming that
    // Roblox is not running.
    CHECK(std::string(inject::kHomeScreenHint).find("home screen") != std::string::npos);
    CHECK(std::string(inject::kHomeScreenHint).find("join a game") != std::string::npos);
}

TEST(attach_robustness_ranks_windows_and_picks_the_game_copy) {
    using inject::RobloxKind;
    // Tray copies carry --launch-to-tray; a join line does not.
    CHECK(inject::looks_like_tray_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-1\\RobloxPlayerBeta.exe\" --launch-to-tray"));
    CHECK(inject::looks_like_tray_launch(L"RobloxPlayerBeta.exe --LAUNCH-TO-TRAY"));
    CHECK(!inject::looks_like_tray_launch(L"RobloxPlayerBeta.exe -j https://example.test/join"));
    CHECK(!inject::looks_like_tray_launch(L""));

    // Window ranking: hidden, owned and tool windows never count; a captioned
    // window beats an uncaptioned one; a minimised window still counts as 1.
    inject::WindowFacts hidden;
    hidden.width = 1280; hidden.height = 720; hidden.caption = true;
    CHECK(inject::window_rank(hidden) == -1);
    inject::WindowFacts owned = hidden; owned.visible = true; owned.owned = true;
    CHECK(inject::window_rank(owned) == -1);
    inject::WindowFacts tool = hidden; tool.visible = true; tool.tool = true;
    CHECK(inject::window_rank(tool) == -1);
    inject::WindowFacts empty = hidden; empty.visible = true; empty.width = 0;
    CHECK(inject::window_rank(empty) == -1);
    inject::WindowFacts iconic = hidden; iconic.visible = true; iconic.iconic = true;
    CHECK(inject::window_rank(iconic) == 1);
    inject::WindowFacts plain = hidden; plain.visible = true; plain.caption = false; plain.width = 1920; plain.height = 1080;
    inject::WindowFacts captioned = plain; captioned.caption = true;
    inject::WindowFacts small = captioned; small.width = 800; small.height = 600;
    CHECK(inject::window_rank(captioned) > inject::window_rank(plain));
    CHECK(inject::window_rank(captioned) > inject::window_rank(small));
    CHECK(inject::window_rank(small) > inject::window_rank(plain));

    // Picking among copies: the game with a window wins over a tray copy, a
    // home-screen copy and an older game copy; access denied is skipped.
    auto make = [](uint32_t pid, bool home, bool window, bool tray, bool accessible, uint64_t started, long long area) {
        inject::Target t;
        t.pid = pid; t.kind = RobloxKind::Player; t.home = home; t.has_window = window;
        t.tray = tray; t.accessible = accessible; t.started_at = started; t.window_area = area;
        return t;
    };
    std::vector<inject::Target> list;
    list.push_back(make(10, true, false, true, true, 500, 0));        // idle tray copy
    list.push_back(make(11, true, true, false, true, 900, 1280 * 720)); // home screen with window
    list.push_back(make(12, false, true, false, true, 700, 1920 * 1080)); // game, older
    list.push_back(make(13, false, true, false, true, 800, 1280 * 720));  // game, newer
    list.push_back(make(14, false, true, false, false, 999, 1920 * 1080)); // game, access denied
    CHECK(inject::pick_target(list) == 3);
    // Without the newer game the older game with the larger window wins.
    list.erase(list.begin() + 3);
    CHECK(inject::pick_target(list) == 2);
    // A game without a window still beats a home screen with a window.
    list[2].has_window = false; list[2].window_area = 0;
    CHECK(inject::pick_target(list) == 2);
    // No game: the windowed home copy is picked over the tray copy.
    list.erase(list.begin() + 2);
    CHECK(inject::pick_target(list) == 1);
    // Only tray copies: nothing usable.
    list.erase(list.begin() + 1);
    CHECK(inject::pick_target(list) == -1);
    // A Store shell is never picked.
    std::vector<inject::Target> store(1);
    store[0].pid = 20; store[0].kind = RobloxKind::Store; store[0].accessible = true;
    CHECK(inject::pick_target(store) == -1);
    CHECK(inject::pick_target({}) == -1);

    // Secondary copies (\??\ command line) and window titles: the home window
    // is "Roblox", a loaded place shows its own name.
    CHECK(inject::is_secondary_launch(L"\\??\\C:\\Program Files\\Roblox\\Versions\\version-1\\RobloxPlayerBeta.exe"));
    CHECK(!inject::is_secondary_launch(L"\"C:\\Program Files\\Roblox\\Versions\\version-1\\RobloxPlayerBeta.exe\" -j https://x/join"));
    CHECK(!inject::is_secondary_launch(L""));
    CHECK(!inject::is_secondary_launch(L"C:\\Roblox\\RobloxPlayerBeta.exe"));
    CHECK(!inject::looks_like_game_title(L""));
    CHECK(!inject::looks_like_game_title(L"Roblox"));
    CHECK(!inject::looks_like_game_title(L"ROBLOX"));
    CHECK(!inject::looks_like_game_title(L"Roblox Player"));
    CHECK(inject::looks_like_game_title(L"Blox Fruits"));
    CHECK(inject::looks_like_game_title(L"Roblox - Adopt Me"));

    // A home-screen copy whose window title is the place name counts as loaded,
    // and a crash-handler copy is never picked even when it has a window.
    list.clear();
    list.push_back(make(30, true, true, false, true, 900, 1280 * 720)); // home w/ window, title unknown
    list[0].window_title = L"Roblox";
    list.push_back(make(31, true, true, false, true, 500, 1280 * 720)); // home flag, but title is a place
    list[1].window_title = L"Blox Fruits";
    list[1].game_window = true;
    CHECK(inject::pick_target(list) == 1);
    list.clear();
    list.push_back(make(40, false, true, false, true, 999, 1920 * 1080)); // game, but secondary
    list[0].secondary = true;
    list.push_back(make(41, false, true, false, true, 500, 1280 * 720));  // real game, older
    CHECK(inject::pick_target(list) == 1);
    list.erase(list.begin() + 1);
    list[0].secondary = true;
    CHECK(inject::pick_target(list) == -1);
    CHECK(std::string(inject::kSecondaryOnlyHint).find("helper copies") != std::string::npos);

    // Retry rule: transient failures retry, final ones do not.
    CHECK(inject::is_retryable_inject_error("CreateRemoteThread failed (GetLastError=5)"));
    CHECK(inject::is_retryable_inject_error("LoadLibraryW timed out after 15 s"));
    CHECK(inject::is_retryable_inject_error("LoadLibraryW returned NULL; the DLL failed to load or a dependency is missing"));
    CHECK(inject::is_retryable_inject_error("OpenProcess failed (GetLastError=87)"));
    CHECK(!inject::is_retryable_inject_error("OpenProcess failed (GetLastError=5): access denied. Roblox Player may be elevated or protected; run Caesium as administrator"));
    CHECK(!inject::is_retryable_inject_error("the core is already loaded in the target"));
    CHECK(!inject::is_retryable_inject_error("the DLL does not exist: C:\\x.dll"));
    CHECK(!inject::is_retryable_inject_error("refusing to inject into pid 0 or the workspace itself"));
}

TEST(attach_stage_wait_and_retry_policy) {
    using inject::AttachStage;
    using inject::RobloxKind;
    auto make = [](uint32_t pid, RobloxKind kind, bool home, bool window, bool tray, bool secondary, bool accessible) {
        inject::Target t;
        t.pid = pid; t.kind = kind; t.home = home; t.has_window = window; t.tray = tray;
        t.secondary = secondary; t.accessible = accessible;
        return t;
    };
    // Empty list: nothing to attach to.
    CHECK(inject::attach_stage({}) == AttachStage::NoProcess);
    // A loaded game copy is ready.
    std::vector<inject::Target> list;
    list.push_back(make(1, RobloxKind::Player, false, true, false, false, true));
    CHECK(inject::attach_stage(list) == AttachStage::Ready);
    // Home screen only: the store shell or a home copy without a place title.
    list.clear();
    list.push_back(make(2, RobloxKind::Player, true, true, false, false, true));
    CHECK(inject::attach_stage(list) == AttachStage::HomeOnly);
    list.clear();
    list.push_back(make(3, RobloxKind::Store, false, false, false, false, true));
    CHECK(inject::attach_stage(list) == AttachStage::HomeOnly);
    // Home copy whose window title is the place name counts as loaded.
    list[0] = make(4, RobloxKind::Player, true, true, false, false, true);
    list[0].window_title = L"Blox Fruits";
    list[0].game_window = true;
    CHECK(inject::attach_stage(list) == AttachStage::Ready);
    // Only helper / tray copies: no game to attach to yet.
    list.clear();
    list.push_back(make(5, RobloxKind::Player, true, false, true, false, true));
    CHECK(inject::attach_stage(list) == AttachStage::SecondaryOnly);
    list.clear();
    list.push_back(make(6, RobloxKind::Player, false, true, false, true, true));
    CHECK(inject::attach_stage(list) == AttachStage::SecondaryOnly);
    // A game copy that is running but cannot be opened: access denied.
    list.clear();
    list.push_back(make(7, RobloxKind::Player, false, true, false, false, false));
    CHECK(inject::attach_stage(list) == AttachStage::AccessDenied);
    // A home copy and a loaded game together: attach to the game.
    list.push_back(make(8, RobloxKind::Player, false, true, false, false, true));
    CHECK(inject::attach_stage(list) == AttachStage::Ready);

    // Retry backoff: 350, 700, 1200, then 1800 ms for every later try.
    CHECK(inject::retry_delay_ms(1) == 350);
    CHECK(inject::retry_delay_ms(2) == 700);
    CHECK(inject::retry_delay_ms(3) == 1200);
    CHECK(inject::retry_delay_ms(4) == 1800);
    CHECK(inject::retry_delay_ms(9) == 1800);
    CHECK(inject::retry_delay_ms(0) == 350);

    // Wait for game window: 60 s, clamped, and the line names the seconds left.
    CHECK(inject::kWaitForGameMs == 60000);
    CHECK(inject::wait_remaining_ms(0) == 60000);
    CHECK(inject::wait_remaining_ms(17500) == 42500);
    CHECK(inject::wait_remaining_ms(60000) == 0);
    CHECK(inject::wait_remaining_ms(999999) == 0);
    CHECK(inject::wait_remaining_ms(-500) == 60000);
    CHECK(inject::wait_line(0).empty());
    CHECK(inject::wait_line(42500) == "waiting for the game \xc2\xb7 43s left");
    CHECK(inject::wait_line(1) == "waiting for the game \xc2\xb7 1s left");
    CHECK(inject::wait_line(60000) == "waiting for the game \xc2\xb7 60s left");
}
TEST(bootstrappers_and_loaded_game_detection) {
    using namespace cae::inject;
    const std::wstring blox = L"C:\\Users\\me\\AppData\\Local\\Bloxstrap\\Versions\\version-abc\\RobloxPlayerBeta.exe";
    const std::wstring fish = L"C:\\Users\\me\\AppData\\Local\\Fishstrap\\Versions\\version-abc\\RobloxPlayerBeta.exe";
    CHECK(roblox_kind(L"RobloxPlayerBeta.exe", blox) == RobloxKind::Player);
    CHECK(roblox_kind(L"RobloxPlayerBeta.exe", fish) == RobloxKind::Player);
    CHECK(bootstrapper_kind(blox) == "bloxstrap");
    CHECK(bootstrapper_kind(fish) == "fishstrap");
    CHECK(bootstrapper_kind(L"C:\\Users\\me\\AppData\\Local\\Rbxstrap\\Versions\\v\\RobloxPlayerBeta.exe") == "rbxstrap");
    CHECK(bootstrapper_kind(L"C:\\Users\\me\\AppData\\Local\\Voidstrap\\Versions\\v\\RobloxPlayerBeta.exe") == "voidstrap");
    CHECK(bootstrapper_kind(L"C:\\Program Files\\Roblox\\Versions\\version-abc\\RobloxPlayerBeta.exe") == "roblox");
    CHECK(bootstrapper_kind(L"") == "roblox");
    CHECK(!looks_like_home_launch(L"RobloxPlayerBeta.exe roblox-player:1+launchmode:play+gameinfo:abc+placelauncherurl:https://example"));
    CHECK(!looks_like_home_launch(L"RobloxPlayerBeta.exe +placelaunchid 12"));
    // A bare path from a bootstrapper is ambiguous (real Fishstrap launches
    // look like this), not home.
    CHECK(!looks_like_home_launch(L"C:\\Users\\me\\AppData\\Local\\Bloxstrap\\Versions\\v\\RobloxPlayerBeta.exe"));
    CHECK(looks_like_bare_launch(L"C:\\Users\\me\\AppData\\Local\\Bloxstrap\\Versions\\v\\RobloxPlayerBeta.exe"));
    CHECK(!looks_like_bare_launch(L"C:\\Users\\me\\AppData\\Local\\Bloxstrap\\Versions\\v\\RobloxPlayerBeta.exe --app"));

    std::vector<Target> list;
    Target home;
    home.pid = 1; home.kind = RobloxKind::Player; home.home = true; home.game_window = false; home.has_window = true;
    list.push_back(home);
    CHECK(attach_stage(list) == AttachStage::HomeOnly);
    Target loaded = home;
    loaded.pid = 2; loaded.home = false; loaded.game_window = true; loaded.window_title = L"Blox Fruits";
    loaded.bootstrapper = "bloxstrap";
    list.push_back(loaded);
    CHECK(attach_stage(list) == AttachStage::Ready);
    CHECK(pick_target(list) == 1);
}

TEST(preflight_names_loader_signal_and_next_step) {
    using namespace cae::inject;
    // No process at all.
    CHECK(preflight_line({}, false) == "preflight \xc2\xb7 no Roblox Player process");
    CHECK(game_detected_label({}) == "game detected - press attach");

    // Fishstrap copy in a loaded place: title still "Roblox", the client log
    // says a DataModel started. The log wins as the signal.
    Target fish;
    fish.pid = 4820; fish.kind = RobloxKind::Player; fish.home = false; fish.accessible = true;
    fish.has_window = true; fish.window_title = L"Roblox"; fish.in_game_log = true;
    fish.bootstrapper = "fishstrap";
    CHECK(loader_label(fish) == "fishstrap");
    CHECK(game_signal(fish) == "client log");
    CHECK(preflight_line({fish}, false) ==
          "preflight \xc2\xb7 fishstrap \xc2\xb7 client log \xc2\xb7 pid 4820 \xc2\xb7 attach ready");
    CHECK(game_detected_label({fish}) == "game detected \xc2\xb7 fishstrap \xc2\xb7 pid 4820 - press attach");

    // Same copy without the log: the experience title in the caption wins.
    Target blox = fish;
    blox.pid = 7001; blox.in_game_log = false; blox.game_window = true;
    blox.window_title = L"Blox Fruits"; blox.bootstrapper = "bloxstrap";
    CHECK(game_signal(blox) == "window title");
    CHECK(preflight_line({blox}, false) ==
          "preflight \xc2\xb7 bloxstrap \xc2\xb7 window title \xc2\xb7 pid 7001 \xc2\xb7 attach ready");

    // Classic launcher with a join command line (no window yet).
    Target join = fish;
    join.pid = 10; join.in_game_log = false; join.game_window = false; join.has_window = false;
    join.bootstrapper.clear();
    CHECK(loader_label(join) == "roblox");
    CHECK(game_signal(join) == "join command line");
    CHECK(preflight_line({join}, false) ==
          "preflight \xc2\xb7 roblox \xc2\xb7 join command line \xc2\xb7 pid 10 \xc2\xb7 attach ready");

    // Home screen copy: signal says home, the line says join a game.
    Target home = join;
    home.pid = 11; home.home = true;
    CHECK(game_signal(home) == "home screen");
    CHECK(preflight_line({home}, false) ==
          "preflight \xc2\xb7 home screen \xc2\xb7 join a game to attach");

    // Access denied: the hint depends on whether Caesium is elevated. A
    // non-elevated Caesium is told to restart as administrator; an elevated one
    // reads that the client is protected.
    Target denied;
    denied.pid = 900; denied.kind = RobloxKind::Player; denied.accessible = false;
    denied.bootstrapper = "fishstrap"; denied.in_game_log = true;
    CHECK(preflight_line({denied}, false) ==
          "preflight \xc2\xb7 fishstrap \xc2\xb7 pid 900 \xc2\xb7 access denied \xc2\xb7 restart Caesium as administrator");
    CHECK(preflight_line({denied}, true) ==
          "preflight \xc2\xb7 fishstrap \xc2\xb7 pid 900 \xc2\xb7 access denied \xc2\xb7 the client is protected");

    // Helper copies only (tray / crash handler): no game yet.
    Target tray = join;
    tray.pid = 12; tray.tray = true;
    CHECK(preflight_line({tray}, false) ==
          "preflight \xc2\xb7 only helper copies \xc2\xb7 join a game first");

    // Two copies: a home screen one and a Fishstrap game. The game is picked
    // and the preflight names it, not the first row in the list.
    std::vector<Target> both = {home, fish};
    CHECK(preflight_line(both, false) ==
          "preflight \xc2\xb7 fishstrap \xc2\xb7 client log \xc2\xb7 pid 4820 \xc2\xb7 attach ready");
    CHECK(game_detected_label(both) == "game detected \xc2\xb7 fishstrap \xc2\xb7 pid 4820 - press attach");
}

TEST(diagnostics_text_carries_version_preflight_elevation_and_counts) {
    using namespace cae::inject;
    CHECK(diagnostics_text("0.84.0", {}, false) ==
          "Caesium 0.84.0 diagnostics\npreflight \xc2\xb7 no Roblox Player process\nelevated: no\ntargets: 0 players, 0 helpers\n");
    Target home;
    home.pid = 11; home.kind = RobloxKind::Player; home.home = true; home.accessible = true;
    Target fish;
    fish.pid = 4820; fish.kind = RobloxKind::Player; fish.accessible = true;
    fish.bootstrapper = "fishstrap"; fish.in_game_log = true;
    Target tray;
    tray.pid = 12; tray.kind = RobloxKind::Player; tray.tray = true;
    CHECK(diagnostics_text("0.84.0", {home, fish, tray}, true) ==
          "Caesium 0.84.0 diagnostics\n"
          "preflight \xc2\xb7 fishstrap \xc2\xb7 client log \xc2\xb7 pid 4820 \xc2\xb7 attach ready\n"
          "elevated: yes\n"
          "targets: 2 players, 1 helper\n");
}

TEST(log_state_detects_loaded_place_with_roblox_and_bootstrapper_titles) {
    using namespace cae::inject;
    // Real client log lines (Roblox alt managers parse the same markers).
    const std::string line_home = "2026-12-18T10:00:00.000Z,0.0,0000,0000 [FLog::SingleSurfaceApp] returnToLuaApp: ... App has been initialized, returning from game.";
    const std::string line_init = "2026-12-18T10:01:00.000Z,0.0,0000,0000 [FLog::UGCGameController] UGCGameController, initialized DataModel(1a2b3c)";
    const std::string line_start = "2026-12-18T10:01:01.000Z,0.0,0000,0000 [FLog::SurfaceController] SurfaceController[_:1]::start dataModel(1a2b3c)";
    const std::string line_join = "2026-12-18T10:01:01.000Z,0.0,0000,0000 [FLog::Output] ! Joining game 'abc' place 123 at 1.2.3.4";
    const std::string line_stop = "2026-12-18T10:05:00.000Z,0.0,0000,0000 [FLog::SurfaceController] SurfaceController[_:1]::stop";
    const std::string line_pause = "2026-12-18T10:05:00.000Z,0.0,0000,0000 [FLog::SurfaceController] SurfaceController[_:1]::pause dataModel(1a2b3c), view(x), destroyView:1.";
    const std::string line_disc = "2026-12-18T10:05:00.000Z,0.0,0000,0000 [FLog::Network] Sending disconnect with reason: 0";

    CHECK(parse_log_state("") == LogGameState::Unknown);
    CHECK(parse_log_state(line_home) == LogGameState::Home);
    CHECK(parse_log_state(line_init) == LogGameState::InGame);
    CHECK(parse_log_state(line_start) == LogGameState::InGame);
    CHECK(parse_log_state(line_join) == LogGameState::InGame);
    CHECK(parse_log_state(line_stop) == LogGameState::Home);
    CHECK(parse_log_state(line_pause) == LogGameState::Home);
    CHECK(parse_log_state(line_disc) == LogGameState::Home);
    // Last event wins: join then a place load stays in game; leaving returns home.
    CHECK(parse_log_state(line_home + "\n" + line_join + "\n" + line_init + "\n") == LogGameState::InGame);
    CHECK(parse_log_state(line_init + "\n" + line_start + "\n" + line_stop + "\n" + line_home) == LogGameState::Home);
    // A log with only loading noise stays unknown.
    CHECK(parse_log_state("2026-12-18T10:00:00.000Z [FLog::Output] hello world\n") == LogGameState::Unknown);

    // Home-screen launch forms: the new desktop app starts with --app or
    // launchmode:app, Bloxstrap/Fishstrap pass the roblox-player URI.
    CHECK(looks_like_home_launch(L"\"C:\\Users\\me\\AppData\\Local\\Bloxstrap\\Versions\\v\\RobloxPlayerBeta.exe\" --app --rloc en_us --gloc en_us"));
    CHECK(looks_like_home_launch(L"RobloxPlayerBeta.exe roblox-player:1+launchmode:app+robloxLocale:en_us"));
    CHECK(!looks_like_home_launch(L"RobloxPlayerBeta.exe roblox-player:1+launchmode:play+gameinfo:abc"));
    CHECK(!looks_like_home_launch(L"\"RobloxPlayerBeta.exe\" --app --deeplink roblox://experiences/start?placeId=1"));
    CHECK(!looks_like_home_launch(L"\"RobloxPlayerBeta.exe\" -player \"roblox://placeId=920587237\""));

    // A title kept as "Roblox" (or a Fishstrap custom title that equals the
    // home title) is overridden by the log's in-game state.
    std::vector<Target> list;
    Target home;
    home.pid = 50; home.kind = RobloxKind::Player; home.home = true; home.has_window = true;
    home.window_title = L"Roblox";
    list.push_back(home);
    CHECK(attach_stage(list) == AttachStage::HomeOnly);
    CHECK(pick_target(list) == 0);  // home copy with window is still the best when nothing else exists
    list[0].in_game_log = true;
    CHECK(attach_stage(list) == AttachStage::Ready);
    list.clear();
    Target tray;
    tray.pid = 51; tray.kind = RobloxKind::Player; tray.home = false; tray.tray = true; tray.has_window = false;
    tray.in_game_log = true;
    list.push_back(tray);
    // A tray copy is never picked even when the log says a place is loaded.
    CHECK(pick_target(list) == -1);
    CHECK(attach_stage(list) == AttachStage::SecondaryOnly);
    list.push_back(home);
    list[1].in_game_log = true;
    CHECK(pick_target(list) == 1);
    CHECK(attach_stage(list) == AttachStage::Ready);
}

TEST(a_running_game_is_never_read_as_home_from_a_real_client_log) {
    using namespace cae::inject;
    // Lines copied from a real Fishstrap/Roblox 0.751 player log while a place
    // was loaded and the client hopped servers every few minutes.
    const std::string line_home = "2026-12-19T02:33:57.571Z,0.571535,87b4,6 [FLog::SingleSurfaceApp] returnToLuaApp: (stage:InitializedLuaApp).";
    const std::string line_start = "2026-12-19T05:55:11.752Z,12074.752930,87b4,6 [FLog::SurfaceController] SurfaceController[_:1]::start dataModel(000002A9AC5167D0)";
    const std::string line_pause_view = "2026-12-19T05:55:11.568Z,12074.568359,87b4,6,Warning [FLog::SurfaceController] SurfaceController[_:1]::pause destroyView:false.";
    const std::string line_stop_plain = "2026-12-19T05:55:20.558Z,12083.558594,87b4,6 [FLog::SurfaceController] stop";
    const std::string line_join = "2026-12-19T05:55:20.905Z,12083.905273,7b24,6 [FLog::Output] ! Joining game 'd4af518c-0b9a-45e2-895e-6a557d4ab5b5' place 88690722238020 at 10.37.0.227";
    const std::string line_loadtime = "2026-12-19T05:20:56.770Z,10019.770508,2234,6 [FLog::GameJoinLoadTime] Report game_join_loadtime: placeid:88690722238020, join_time:0, universeid:10772569320";
    const std::string line_teleport = "2026-12-19T05:20:56.515Z,10019.515625,87b4,6,Info [FLog::UgcExperienceController] UgcExperienceController: doTeleport: joinScriptUrl https://assetgame.roblox.com/Game/Join.ashx";
    const std::string line_pause_dm = "2026-12-18T10:05:00.000Z,0.0,0000,0000 [FLog::SurfaceController] SurfaceController[_:1]::pause dataModel(1a2b3c), view(x), destroyView:1.";
    const std::string line_disc = "2026-12-18T10:05:00.000Z,0.0,0000,0000 [FLog::Network] Sending disconnect with reason: 0";

    const std::string hop = line_start + "\n" + line_pause_view + "\n" + line_stop_plain + "\n" + line_start + "\n" + line_join + "\n";
    CHECK(parse_log_state(line_home + "\n" + hop) == LogGameState::InGame);
    CHECK(parse_log_state(hop + hop) == LogGameState::InGame);
    // A pause/stop between places does not send a loaded game back home.
    CHECK(parse_log_state(line_join + "\n" + line_pause_dm) == LogGameState::InGame);
    CHECK(parse_log_state(line_join + "\n" + "SurfaceController[_:1]::stop") == LogGameState::InGame);
    // Only an explicit return to the Lua app or a disconnect ends the game.
    CHECK(parse_log_state(line_join + "\n" + line_home) == LogGameState::Home);
    CHECK(parse_log_state(line_join + "\n" + line_disc) == LogGameState::Home);
    CHECK(parse_log_state(line_home + "\n" + line_join + "\n" + line_home) == LogGameState::Home);
    CHECK(parse_log_state(line_loadtime) == LogGameState::InGame);
    CHECK(parse_log_state(line_teleport) == LogGameState::InGame);
    // A stop before any join in a fresh log still means the home screen.
    CHECK(parse_log_state(line_stop_plain) == LogGameState::Home);

    // Crash handler logs are never the player state.
    CHECK(is_player_log_name(L"0.751.315.7511926_20261219T023357Z_Player_EA78F_last.log"));
    CHECK(!is_player_log_name(L"0.751.315.7511926_20261219T023357Z_Player_756DE_CrashHandler_last.log"));
    CHECK(!is_player_log_name(L"notes.txt"));

    // game_loaded: any player copy in a place counts, even if a stale home
    // flag is still set; tray/secondary copies and a real home screen do not.
    std::vector<Target> list;
    Target home;
    home.pid = 50; home.kind = RobloxKind::Player; home.home = true; home.has_window = true;
    list.push_back(home);
    CHECK(!game_loaded(list));
    list[0].in_game_log = true;
    CHECK(game_loaded(list));
    CHECK(attach_stage(list) == AttachStage::Ready);
    list[0].in_game_log = false; list[0].home = false;
    CHECK(game_loaded(list));
    Target tray;
    tray.pid = 51; tray.kind = RobloxKind::Player; tray.home = false; tray.tray = true; tray.in_game_log = true;
    std::vector<Target> only_tray = {tray};
    CHECK(!game_loaded(only_tray));
}

TEST(live_fishstrap_session_with_bare_command_line_and_teleports_reads_in_game) {
    using namespace cae::inject;
    // Copied from the live Fishstrap 0.751.0.7511602 session on this PC
    // (2026-12-19, paths shortened). The process command line was ONLY the exe
    // path, and the client teleported servers every ~17 minutes.
    const std::wstring live_cmd =
        L"\"C:\\Users\\Administrator\\AppData\\Local\\Fishstrap\\Versions\\version-c1f9d027352b4852\\RobloxPlayerBeta.exe\"";
    CHECK(looks_like_bare_launch(live_cmd));
    CHECK(!looks_like_home_launch(live_cmd));
    // The same exe opened at home by the desktop app carries --app.
    CHECK(!looks_like_bare_launch(live_cmd + L" --app --rloc en_us --gloc en_us"));
    CHECK(looks_like_home_launch(live_cmd + L" --app --rloc en_us --gloc en_us"));

    const std::string home =
        "2026-12-19T09:29:53.071Z,1.071430,1768,6 [FLog::SingleSurfaceApp] returnToLuaApp: (stage:InitializedLuaApp).";
    const std::string hop =
        "2026-12-19T10:32:06.459Z,3734.459473,1768,6,Info [FLog::UgcExperienceController] UgcExperienceController: doTeleport: joinScriptUrl https://assetgame.roblox.com/Game/Join.ashx?ticketVersion=2\n"
        "2026-12-19T10:32:06.459Z,3734.459473,1768,6,Warning [FLog::SurfaceController] SurfaceController[_:1]::pause destroyView:false.\n"
        "2026-12-19T10:32:06.459Z,3734.459473,1768,6 [FLog::SurfaceController] stop\n"
        "2026-12-19T10:32:06.485Z,3734.485596,8308,7 [FLog::Network] Time to disconnect replication data: 0.018800\n"
        "2026-12-19T10:32:06.502Z,3734.502686,1768,6 [FLog::SurfaceController] SurfaceController[_:1]::start dataModel(00000193AAF935D0)\n"
        "2026-12-19T10:32:06.647Z,3734.647461,8034,6 [FLog::Output] ! Joining game '9de0e348-d292-4616-8639-1c668e9b8265' place 110299964561316 at 10.8.4.219\n"
        "2026-12-19T10:32:06.647Z,3734.647461,8034,6 [FLog::GameJoinLoadTime] Report game_join_loadtime: placeid:110299964561316, join_time:0, universeid:10776386215\n"
        "2026-12-19T10:32:06.780Z,3734.780518,3cec,6 [FLog::SurfaceController] SurfaceController::RenderJob::stepDataModelJob: No DM yet. Continue...\n"
        "2026-12-19T10:32:06.834Z,3734.834473,24f4,6,Info [DFLog::NetworkClient] Client:Disconnect\n"
        "2026-12-19T10:32:06.893Z,3734.893555,8308,7 [FLog::Network] NetworkClient:Remove\n"
        "2026-12-19T10:32:07.283Z,3735.283936,4374,6 [FLog::Output] Server RobloxGitHash: a9eee1b1c513425fb8a6740f1bc3a95315a0b55a\n"
        "2026-12-19T10:32:08.211Z,3736.211670,2020,6,Info [FLog::CreatorOutput] [Teach AI to Drive] client ready\n"
        "2026-12-19T10:34:58.961Z,3906.961426,87f4,6,Info [DFLog::RbxTransportStunPopProbe] burst: 27 sent, 0 failed\n";
    // Home at startup, then a teleport hop and quiet gameplay: still in game.
    CHECK(parse_log_state(home + "\n" + hop) == LogGameState::InGame);
    CHECK(log_state_in_game(parse_log_state(home + "\n" + hop)));
    // A second hop (the live client does this every ~17 min) changes nothing.
    CHECK(parse_log_state(home + "\n" + hop + hop) == LogGameState::InGame);
    // Only the explicit return to the Lua app ends the place.
    CHECK(parse_log_state(home + "\n" + hop + home + "\n") == LogGameState::Home);

    // Only the player client's own logs count as the live state. Fishstrap's
    // own log and the installer share the folder and end in .log too.
    CHECK(is_player_log_name(L"0.751.0.7511602_20261219T092952Z_Player_9DC9E_last.log"));
    CHECK(!is_player_log_name(L"Fishstrap_20261219T092956Z.log"));
    CHECK(!is_player_log_name(L"RobloxPlayerInstaller_CD2ED.log"));
    CHECK(!is_player_log_name(L"0.751.315.7511926_20261219T023357Z_Player_756DE_CrashHandler_last.log"));

    // A bare Fishstrap launch with an Unknown log keeps the copy eligible
    // (home=false) so auto-attach never says "home screen" in a game.
    Target bare;
    bare.pid = 5644; bare.kind = RobloxKind::Player; bare.home = false;
    bare.bootstrapper = "fishstrap"; bare.has_window = true;
    std::vector<Target> only = {bare};
    CHECK(game_loaded(only));
    CHECK(attach_stage(only) == AttachStage::Ready);
}
