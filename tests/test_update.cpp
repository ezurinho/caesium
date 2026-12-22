#include "harness.hpp"

#include "common/sha256.hpp"
#include "common/update_apply.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

std::string read_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

void write_bytes(const std::filesystem::path& path, const std::string& data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
}

std::filesystem::path helper_path() {
    wchar_t module[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(nullptr, module, static_cast<DWORD>(std::size(module)));
    std::filesystem::path dir(std::wstring(module, size));
    return dir.parent_path() / L"update-helper.exe";
}

// A pid that is already gone: start a short process, wait for it to exit and
// hand back its pid.
DWORD dead_pid() {
    wchar_t command[] = L"cmd.exe /c exit 0";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &info, &process)) {
        return 999999;
    }
    WaitForSingleObject(process.hProcess, 5000);
    const DWORD pid = process.dwProcessId;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return pid;
}

struct RunResult {
    DWORD exit_code = 999;
    bool started = false;
};

RunResult run_script(const std::filesystem::path& script) {
    RunResult result;
    std::wstring command = L"cmd.exe /c \"\"" + script.wstring() + L"\"\"";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &info, &process)) {
        return result;
    }
    result.started = true;
    WaitForSingleObject(process.hProcess, 60000);
    GetExitCodeProcess(process.hProcess, &result.exit_code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return result;
}

void set_env(const wchar_t* name, const std::wstring& value) {
    SetEnvironmentVariableW(name, value.empty() ? nullptr : value.c_str());
}

struct Fixture {
    std::filesystem::path root;
    std::filesystem::path stage;
    std::filesystem::path install;
    std::filesystem::path backup;
    std::filesystem::path ok_path;
    std::filesystem::path script;
    std::string old_exe;
    std::string new_exe;
    std::string new_core;
    std::string new_sandbox;
    std::string new_signatures;
    std::string new_exe_sha;
    std::string new_core_sha;
    std::string new_sandbox_sha;
    std::string new_signatures_sha;

    explicit Fixture(const std::string& name) {
        root = std::filesystem::temp_directory_path() / ("caesium-update-test-" + name);
        std::error_code code;
        std::filesystem::remove_all(root, code);
        stage = root / "stage";
        install = root / "install";
        backup = install / "update-backup";
        ok_path = root / "appdata" / "update-ok.txt";
        script = root / "install.cmd";
        std::filesystem::create_directories(stage);
        std::filesystem::create_directories(install);
        std::filesystem::create_directories(root / "appdata");
        // Both builds are the helper binary, so the script can start either
        // one without a window. The new build carries a trailing marker so
        // the test can tell the files apart.
        old_exe = read_bytes(helper_path());
        new_exe = old_exe + "new-build";
        new_core = "new caesium core\n";
        new_sandbox = "new caesium sandbox\n";
        new_signatures = "{\"symbols\": []}\n";
        write_bytes(install / "caesium.exe", old_exe);
        write_bytes(install / "caesium-core.dll", "old caesium core\n");
        write_bytes(stage / "caesium.exe", new_exe);
        write_bytes(stage / "caesium-core.dll", new_core);
        write_bytes(stage / "caesium-sandbox.exe", new_sandbox);
        write_bytes(stage / "caesium-signatures.json", new_signatures);
        new_exe_sha = *cae::sha256_bytes(new_exe);
        new_core_sha = *cae::sha256_bytes(new_core);
        new_sandbox_sha = *cae::sha256_bytes(new_sandbox);
        new_signatures_sha = *cae::sha256_bytes(new_signatures);
    }

    ~Fixture() {
        std::error_code code;
        std::filesystem::remove_all(root, code);
    }

    cae::update_apply::InstallSpec spec() const {
        cae::update_apply::InstallSpec spec;
        spec.pid = std::to_string(dead_pid());
        spec.staged_dir = stage.string();
        spec.install_dir = install.string();
        spec.backup_dir = backup.string();
        spec.ok_path = ok_path.string();
        spec.start_wait_seconds = 2;
        spec.files = {
            {"caesium.exe", "", new_exe_sha},
            {"caesium-core.dll", "", new_core_sha},
            {"caesium-sandbox.exe", "", new_sandbox_sha},
            {"caesium-signatures.json", "", new_signatures_sha},
        };
        return spec;
    }
};

} // namespace

TEST(update_apply_script_installs_verified_files_and_cleans_up) {
    Fixture fixture("good");
    set_env(L"CAESIUM_TEST_OK", fixture.ok_path.wstring());
    set_env(L"CAESIUM_TEST_SKIP_OK", L"");
    const std::string script = cae::update_apply::installer_script(fixture.spec());
    CHECK(!script.empty());
    write_bytes(fixture.script, script);
    const RunResult run = run_script(fixture.script);
    set_env(L"CAESIUM_TEST_OK", L"");
    CHECK(run.started);
    CHECK(run.exit_code == 0);
    CHECK(read_bytes(fixture.install / "caesium.exe") == fixture.new_exe);
    CHECK(read_bytes(fixture.install / "caesium-core.dll") == fixture.new_core);
    CHECK(read_bytes(fixture.install / "caesium-sandbox.exe") == fixture.new_sandbox);
    CHECK(read_bytes(fixture.install / "caesium-signatures.json") == fixture.new_signatures);
    CHECK(!std::filesystem::exists(fixture.backup));
    CHECK(!std::filesystem::exists(fixture.ok_path));
    CHECK(!std::filesystem::exists(fixture.script));
    CHECK(!std::filesystem::exists(fixture.stage / "caesium.exe"));
}

TEST(update_apply_script_rolls_back_on_checksum_mismatch) {
    Fixture fixture("badsum");
    // The staged core does not match the digest the plan promised.
    write_bytes(fixture.stage / "caesium-core.dll", "tampered core\n");
    set_env(L"CAESIUM_TEST_OK", fixture.ok_path.wstring());
    set_env(L"CAESIUM_TEST_SKIP_OK", L"1");
    const std::string script = cae::update_apply::installer_script(fixture.spec());
    CHECK(!script.empty());
    write_bytes(fixture.script, script);
    const RunResult run = run_script(fixture.script);
    set_env(L"CAESIUM_TEST_OK", L"");
    set_env(L"CAESIUM_TEST_SKIP_OK", L"");
    CHECK(run.started);
    CHECK(run.exit_code == 1);
    CHECK(read_bytes(fixture.install / "caesium.exe") == fixture.old_exe);
    CHECK(read_bytes(fixture.install / "caesium-core.dll") == "old caesium core\n");
    CHECK(!std::filesystem::exists(fixture.install / "caesium-sandbox.exe"));
    CHECK(!std::filesystem::exists(fixture.install / "caesium-signatures.json"));
    CHECK(!std::filesystem::exists(fixture.script));
}

TEST(update_apply_script_rolls_back_when_the_new_build_never_starts) {
    Fixture fixture("nostart");
    set_env(L"CAESIUM_TEST_OK", fixture.ok_path.wstring());
    set_env(L"CAESIUM_TEST_SKIP_OK", L"1");
    const std::string script = cae::update_apply::installer_script(fixture.spec());
    CHECK(!script.empty());
    write_bytes(fixture.script, script);
    const RunResult run = run_script(fixture.script);
    set_env(L"CAESIUM_TEST_OK", L"");
    set_env(L"CAESIUM_TEST_SKIP_OK", L"");
    CHECK(run.started);
    CHECK(run.exit_code == 1);
    CHECK(read_bytes(fixture.install / "caesium.exe") == fixture.old_exe);
    CHECK(read_bytes(fixture.install / "caesium-core.dll") == "old caesium core\n");
    CHECK(!std::filesystem::exists(fixture.install / "caesium-sandbox.exe"));
    CHECK(!std::filesystem::exists(fixture.script));
}
