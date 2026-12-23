#include "core/player_bridge.hpp"

#include "common/json.hpp"
#include "common/offsets_feed.hpp"
#include "common/paths.hpp"
#include "common/signature.hpp"

#include <ctime>

#include <windows.h>
#include <psapi.h>

#include <cstring>
#include <optional>
#include <vector>

namespace cae {

namespace {

bool readable(DWORD protect) {
    if (protect & PAGE_GUARD) return false;
    const DWORD base = protect & 0xFF;
    return base == PAGE_READONLY || base == PAGE_READWRITE || base == PAGE_WRITECOPY ||
           base == PAGE_EXECUTE_READ || base == PAGE_EXECUTE_READWRITE ||
           base == PAGE_EXECUTE_WRITECOPY;
}

std::optional<uintptr_t> scan_module(uintptr_t base, size_t size,
                                     const signature::Pattern& pattern) {
    if (!base || !size || pattern.bytes.empty()) return std::nullopt;
    uintptr_t cursor = base;
    const uintptr_t end = base + size;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &info, sizeof(info))) break;
        const uintptr_t region = reinterpret_cast<uintptr_t>(info.BaseAddress);
        const size_t length = info.RegionSize;
        if (readable(info.Protect) && region >= base && region + length <= end) {
            const auto* data = reinterpret_cast<const uint8_t*>(region);
            if (const auto hit = signature::find(data, length, pattern)) {
                return region + *hit;
            }
        }
        if (region + length <= cursor) break;
        cursor = region + length;
    }
    return std::nullopt;
}

std::optional<uintptr_t> read_pointer(uintptr_t address) {
    uintptr_t value = 0;
    SIZE_T read = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), &value,
                           sizeof(value), &read) ||
        read != sizeof(value)) {
        return std::nullopt;
    }
    return value;
}

} // namespace

bool PlayerBridge::initialize(std::string& error) {
    error.clear();
    module_ = "RobloxPlayerBeta.dll";
    const HMODULE module = GetModuleHandleW(L"RobloxPlayerBeta.dll");
    if (!module) {
        error = "RobloxPlayerBeta.dll is not loaded in this process";
        return false;
    }

    MODULEINFO info{};
    if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info))) {
        error = "GetModuleInformation failed";
        return false;
    }
    base_ = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
    size_ = info.SizeOfImage;
    module_found_ = true;

    // Offsets must match the build that is running right now. The hash comes from
    // the client's own folder (Host exe sits in Versions\version-<hash>\); when
    // the host path does not carry it, the newest installed build is used. A build
    // without published offsets is refused instead of running with older numbers.
    wchar_t host_path[MAX_PATH * 2] = {};
    const DWORD host_size = GetModuleFileNameW(
        nullptr, host_path, static_cast<DWORD>(sizeof(host_path) / sizeof(host_path[0])));
    std::string hash = offsets::version_from_path(std::wstring(host_size ? host_path : L""));
    if (hash.empty()) hash = offsets::newest_installed_hash(offsets::default_versions_root());
    const offsets::EnsureResult live = offsets::ensure(
        offsets::default_cache_path(hash), hash, offsets::win_http_fetch(),
        static_cast<long long>(std::time(nullptr)));
    offsets_status_ = live.status;
    offsets_count_ = live.count;
    offset_fields_.clear();
    if (!live.ok) {
        error = live.error + " - not attaching";
        return false;
    }
    // Use the feed: pick the instance fields this bridge reads out of the live
    // offsets table. A table without them is refused instead of falling back to
    // older numbers; the signature scan below is only a fallback for symbols
    // the table does not describe.
    {
        std::string field_error;
        const std::string picked = offsets::select_player_fields(live.offsets_json, field_error);
        if (picked.empty()) {
            offsets_status_ =
                "offsets: version-" + live.hash + " incomplete - not attaching";
            error = "offsets for version-" + live.hash + " are incomplete (" + field_error +
                    ") - not attaching";
            return false;
        }
        std::string parse_error;
        const auto fields = json::parse(picked, parse_error);
        if (!fields || !fields->is_object()) {
            offsets_status_ = "offsets: version-" + live.hash + " unreadable - not attaching";
            error = "offsets table for version-" + live.hash + " could not be read - not attaching";
            return false;
        }
        for (const auto& [key, value] : fields->fields()) {
            if (value.is_number()) {
                offset_fields_.emplace_back(key, static_cast<int>(value.as_number()));
            }
        }
        if (offset_fields_.empty()) {
            offsets_status_ = "offsets: version-" + live.hash + " empty - not attaching";
            error = "offsets table for version-" + live.hash + " has no fields - not attaching";
            return false;
        }
    }

    // Pointer-chain inputs for the in-process memory reader. FakeDataModel.Pointer
    // is a module RVA, so it is read separately from the instance fields.
    {
        std::string pointer_error;
        const uint32_t pointer =
            offsets::parse_fake_datamodel_pointer(live.offsets_json, pointer_error);
        const int real_dm = field_offset("FakeDataModel.RealDataModel");
        const int place = field_offset("DataModel.PlaceId");
        const int game = field_offset("DataModel.GameId");
        const int local = field_offset("Player.LocalPlayer");
        const int cstart = field_offset("Instance.ChildrenStart");
        const int cend = field_offset("Instance.ChildrenEnd");
        const int parent = field_offset("Instance.Parent");
        const int name = field_offset("Instance.Name");
        const int camera = field_offset("Workspace.CurrentCamera");
        const int name_container = field_offset("Instance.NameContainer");
        const int class_descriptor = field_offset("Instance.ClassDescriptor");
        const int class_name = field_offset("Instance.ClassName");
        if (pointer == 0) {
            offsets_status_ = "offsets: version-" + live.hash + " incomplete - not attaching";
            error = "offsets for version-" + live.hash + " are incomplete (" + pointer_error +
                    ") - not attaching";
            return false;
        }
        bridge_offsets_.fake_data_model_pointer = pointer;
        bridge_offsets_.real_data_model = real_dm;
        bridge_offsets_.place_id = place;
        bridge_offsets_.game_id = game;
        bridge_offsets_.local_player = local;
        bridge_offsets_.children_start = cstart;
        bridge_offsets_.children_end = cend;
        bridge_offsets_.parent = parent;
        bridge_offsets_.name = name;
        bridge_offsets_.current_camera = camera;
        bridge_offsets_.name_container = name_container;
        bridge_offsets_.class_descriptor = class_descriptor;
        bridge_offsets_.class_name = class_name;
        bridge_offsets_ready_ = real_dm >= 0 && place >= 0 && game >= 0;
    }

    const std::wstring config_path =
        paths::join(paths::module_directory(nullptr), L"caesium-signatures.json");
    const auto text = paths::read_text(config_path);
    if (!text) {
        config_error_ = "caesium-signatures.json is missing next to caesium-core.dll";
        error = config_error_;
        return false;
    }

    std::string parse_error;
    const auto root = json::parse(*text, parse_error);
    if (!root || !root->is_object()) {
        config_error_ = "caesium-signatures.json is invalid: " + parse_error;
        error = config_error_;
        return false;
    }
    if (const auto* module_name = root->find("module"); module_name && module_name->is_string()) {
        module_ = module_name->as_string();
    }

    symbols_.clear();
    if (const auto* symbols = root->find("symbols"); symbols && symbols->is_array()) {
        for (const auto& entry : symbols->items()) {
            if (!entry.is_object()) continue;
            SymbolState state;
            if (const auto* name = entry.find("name"); name && name->is_string()) {
                state.name = name->as_string();
            }
            if (state.name.empty()) continue;
            state.required = entry.find("required") && entry.find("required")->as_bool(false);

            uintptr_t address = base_;
            bool resolved = true;
            std::string failure;
            if (const auto* pattern_text = entry.find("pattern");
                pattern_text && pattern_text->is_string()) {
                std::string compile_error;
                const auto pattern = signature::compile(pattern_text->as_string(), compile_error);
                if (!pattern) {
                    resolved = false;
                    failure = "bad pattern: " + compile_error;
                } else if (const auto hit = scan_module(base_, size_, *pattern)) {
                    address = *hit;
                } else {
                    resolved = false;
                    failure = "pattern not found in the module";
                }
            } else {
                resolved = false;
                failure = "entry has no pattern";
            }

            if (resolved) {
                state.chain_address = address;
                if (const auto* derefs = entry.find("deref"); derefs && derefs->is_array()) {
                    for (const auto& step : derefs->items()) {
                        if (!step.is_number()) continue;
                        const auto next = read_pointer(address + static_cast<uintptr_t>(step.as_number()));
                        if (!next) {
                            resolved = false;
                            failure = "dereference failed";
                            break;
                        }
                        address = *next;
                    }
                }
            }

            state.found = resolved;
            state.final_address = resolved ? address : 0;
            state.error = failure;
            symbols_.push_back(std::move(state));
        }
    }

    if (symbols_.empty()) {
        config_error_ = "caesium-signatures.json has no symbols to resolve";
        error = config_error_;
        refresh_player();
        return false; // no symbols means no script context to call
    }
    refresh_player();
    error.clear();
    return true;
}

void PlayerBridge::refresh_player() {
    if (!module_found_ || !bridge_offsets_ready_) return;
    const auto reader = [](uint64_t address, void* out, size_t size) {
        SIZE_T read = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), out,
                                 size, &read) != 0 && read == size;
    };
    player_info_ = playermem::resolve(base_, size_, bridge_offsets_, reader);
}

std::string PlayerBridge::explorer_json(int max_depth, std::size_t max_nodes) {
    json::Value root = json::Value::object();
    if (!module_found_ || !bridge_offsets_ready_) {
        root["ok"] = false;
        root["error"] = "the player bridge is not ready";
        return json::dump(root);
    }
    if (!player_info_.ok) {
        root["ok"] = false;
        root["error"] = player_info_.error.empty() ? "the DataModel is not ready" : player_info_.error;
        return json::dump(root);
    }
    const auto reader = [](uint64_t address, void* out, size_t size) {
        SIZE_T read = 0;
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), out,
                                 size, &read) != 0 && read == size;
    };
    const playermem::TreeResult tree =
        playermem::walk_tree(player_info_.data_model, bridge_offsets_, reader, max_depth, max_nodes);
    if (!tree.ok) {
        root["ok"] = false;
        root["error"] = tree.error;
        return json::dump(root);
    }
    root["ok"] = true;
    root["place_id"] = static_cast<double>(player_info_.place_id);
    root["game_id"] = static_cast<double>(player_info_.game_id);
    root["services"] = tree.services;
    root["scanned"] = tree.scanned;
    json::Value nodes = json::Value::array();
    for (const auto& node : tree.nodes) {
        json::Value entry = json::Value::object();
        entry["depth"] = node.depth;
        entry["class"] = node.cls;
        entry["name"] = node.name;
        entry["path"] = node.path;
        entry["service"] = node.service;
        nodes.push_back(std::move(entry));
    }
    root["nodes"] = std::move(nodes);
    return json::dump(root);
}

ExecResult PlayerBridge::execute(std::string_view source) {
    ExecResult result;
    (void)source;
    if (!module_found_) {
        result.error = "Roblox module not found";
        return result;
    }
    for (const auto& symbol : symbols_) {
        if (symbol.required && !symbol.found) {
            result.error = "required signature '" + symbol.name + "' is unresolved (" +
                           symbol.error + ")";
            return result;
        }
    }
    std::string note;
    if (player_info_.ok) {
        note = "player data read: PlaceId " + std::to_string(player_info_.place_id) +
               ", GameId " + std::to_string(player_info_.game_id);
        if (!player_info_.player_name.empty()) note += ", LocalPlayer " + player_info_.player_name;
        note += "; ";
    } else if (!player_info_.error.empty()) {
        note = "player data not ready (" + player_info_.error + "); ";
    }
    result.error = note + "signatures resolved and " + std::to_string(offset_fields_.size()) +
                   " build offsets loaded (" + std::to_string(offsets_count_) +
                   " in table), but calling Roblox's script context is not implemented in this "
                   "build; use --sandbox-attach for the offline Luau target and read "
                   "docs/limitations.md";
    return result;
}

std::string PlayerBridge::describe() const {
    json::Value root = json::Value::object();
    root["mode"] = "player";
    root["module"] = module_;
    root["module_found"] = module_found_;
    root["base"] = static_cast<double>(base_);
    root["size"] = static_cast<double>(size_);
    if (!config_error_.empty()) root["config_error"] = config_error_;
    if (!offsets_status_.empty()) root["offsets"] = offsets_status_;
    {
        json::Value table = json::Value::object();
        table["count"] = offsets_count_;
        table["used"] = static_cast<int>(offset_fields_.size());
        json::Value fields = json::Value::object();
        for (const auto& [key, value] : offset_fields_) fields[key] = value;
        if (bridge_offsets_ready_) {
            fields["FakeDataModel.Pointer"] = static_cast<double>(bridge_offsets_.fake_data_model_pointer);
        }
        table["fields"] = std::move(fields);
        root["offsets_table"] = std::move(table);
    }
    {
        json::Value player = json::Value::object();
        player["ok"] = player_info_.ok;
        player["in_game"] = player_info_.in_game;
        if (player_info_.ok) {
            player["place_id"] = static_cast<double>(player_info_.place_id);
            player["game_id"] = static_cast<double>(player_info_.game_id);
            player["data_model"] = static_cast<double>(player_info_.data_model);
            player["players"] = static_cast<double>(player_info_.players);
            player["local_player"] = static_cast<double>(player_info_.local_player);
            if (!player_info_.player_name.empty()) player["player_name"] = player_info_.player_name;
            player["children_scanned"] = player_info_.children_scanned;
        } else {
            if (!player_info_.stage.empty()) player["stage"] = player_info_.stage;
            if (!player_info_.error.empty()) player["error"] = player_info_.error;
        }
        root["player"] = std::move(player);
    }
    json::Value symbols = json::Value::array();
    for (const auto& symbol : symbols_) {
        json::Value entry = json::Value::object();
        entry["name"] = symbol.name;
        entry["required"] = symbol.required;
        entry["found"] = symbol.found;
        if (symbol.found) entry["address"] = static_cast<double>(symbol.final_address);
        if (!symbol.error.empty()) entry["error"] = symbol.error;
        symbols.push_back(std::move(entry));
    }
    root["symbols"] = std::move(symbols);
    return json::dump(root, true);
}

int PlayerBridge::field_offset(std::string_view key) const {
    for (const auto& [name, value] : offset_fields_) {
        if (name == key) return value;
    }
    return -1;
}

bool PlayerBridge::available() const { return module_found_; }

} // namespace cae
