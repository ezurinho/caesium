#pragma once

// Reads the player's DataModel out of the host process with the live build
// offsets. Header-only and reader-injected so the pointer chain can be tested
// against a fake memory image without Roblox.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cae::playermem {

struct BridgeOffsets {
    uint32_t fake_data_model_pointer = 0; // RVA inside the client module
    int real_data_model = -1;             // FakeDataModel.RealDataModel
    int place_id = -1;                    // DataModel.PlaceId
    int game_id = -1;                     // DataModel.GameId
    int local_player = -1;                // Player.LocalPlayer (on Players)
    int children_start = -1;              // Instance.ChildrenStart
    int children_end = -1;                // Instance.ChildrenEnd
    int parent = -1;                      // Instance.Parent
    int name = -1;                        // Instance.Name
    int current_camera = -1;              // Workspace.CurrentCamera
};

struct PlayerInfo {
    bool ok = false;        // DataModel reached and a place is loaded
    bool in_game = false;   // PlaceId/GameId non-zero
    std::uint64_t data_model = 0;
    std::uint64_t players = 0;
    std::uint64_t local_player = 0;
    std::int64_t place_id = 0;
    std::int64_t game_id = 0;
    int children_scanned = 0;
    std::string player_name;
    std::string stage; // where it stopped when !ok
    std::string error;
};

using Reader = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;

namespace detail {

inline bool plausible(std::uint64_t pointer) {
    // User-mode canonical addresses; reject null, low garbage and kernel space.
    return pointer >= 0x10000ULL && pointer < 0x00007FFFFFFF0000ULL &&
           (pointer & 0x3ULL) == 0;
}

template <typename T>
bool read_value(const Reader& read, std::uint64_t address, T& out) {
    return read(address, &out, sizeof(T));
}

inline bool read_chain(const Reader& read, std::uint64_t base, int offset, std::uint64_t& out) {
    if (offset < 0) return false;
    std::uint64_t value = 0;
    if (!read(base + static_cast<std::uint64_t>(offset), &value, sizeof(value))) return false;
    out = value;
    return true;
}

inline bool read_name(const Reader& read, std::uint64_t instance, int name_offset,
                      std::string& out) {
    if (name_offset < 0) return false;
    out.clear();
    char buffer[64] = {};
    if (!read(instance + static_cast<std::uint64_t>(name_offset), buffer, sizeof(buffer))) {
        return false;
    }
    for (char c : buffer) {
        if (c == '\0') break;
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u > 0x7E) {
            out.clear();
            return false;
        }
        out.push_back(c);
        if (out.size() >= sizeof(buffer) - 1) break;
    }
    return !out.empty();
}

} // namespace detail

// Chain: module_base + FakeDataModel.Pointer -> FakeDataModel* -> +RealDataModel
//        -> DataModel* -> PlaceId/GameId; then walk DataModel's children to find
//        "Players" and read Player.LocalPlayer and its name.
inline PlayerInfo resolve(std::uint64_t module_base, std::uint64_t module_size,
                          const BridgeOffsets& offsets, const Reader& read) {
    PlayerInfo info;
    if (!read) {
        info.error = "no memory reader";
        return info;
    }
    if (offsets.fake_data_model_pointer == 0 || offsets.real_data_model < 0 ||
        offsets.place_id < 0 || offsets.game_id < 0) {
        info.error = "offsets are incomplete";
        return info;
    }
    if (module_base == 0 || offsets.fake_data_model_pointer >= module_size) {
        info.stage = "module";
        info.error = "FakeDataModel.Pointer is outside the client module";
        return info;
    }

    std::uint64_t fake = 0;
    if (!detail::read_chain(read, module_base, static_cast<int>(offsets.fake_data_model_pointer),
                            fake) ||
        !detail::plausible(fake)) {
        info.stage = "fakedatamodel";
        info.error = "FakeDataModel is null (not in a game yet)";
        return info;
    }

    std::uint64_t data_model = 0;
    if (!detail::read_chain(read, fake, offsets.real_data_model, data_model) ||
        !detail::plausible(data_model)) {
        info.stage = "datamodel";
        info.error = "RealDataModel is null (game is still loading)";
        return info;
    }
    info.data_model = data_model;

    std::int32_t place = 0;
    std::int32_t game = 0;
    if (!detail::read_value(read, data_model + static_cast<std::uint64_t>(offsets.place_id),
                            place) ||
        !detail::read_value(read, data_model + static_cast<std::uint64_t>(offsets.game_id),
                            game)) {
        info.stage = "ids";
        info.error = "DataModel ids are unreadable";
        return info;
    }
    if (place < 0 || game < 0) {
        info.stage = "ids";
        info.error = "DataModel ids are invalid";
        return info;
    }
    info.place_id = place;
    info.game_id = game;
    info.in_game = place != 0 || game != 0;

    // Children walk: DataModel -> child named "Players". The children vector
    // sits on the instance: begin at ChildrenStart, end at ChildrenStart +
    // ChildrenEnd (std::vector layout). Bounded and sanity-checked.
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    if (offsets.children_start >= 0 && offsets.children_end >= 0 &&
        detail::read_chain(read, data_model, offsets.children_start, start) &&
        detail::plausible(start) &&
        detail::read_chain(read, data_model, offsets.children_start + offsets.children_end, end) &&
        detail::plausible(end) && end >= start) {
        const std::uint64_t span = end - start;
        const std::uint64_t count = span / sizeof(std::uint64_t);
        if (count <= 8192) {
            std::uint64_t players = 0;
            for (std::uint64_t i = 0; i < count && players == 0; ++i) {
                std::uint64_t child = 0;
                if (!read(start + i * sizeof(std::uint64_t), &child, sizeof(child))) break;
                ++info.children_scanned;
                if (!detail::plausible(child)) continue;
                std::string name;
                if (detail::read_name(read, child, offsets.name, name) && name == "Players") {
                    players = child;
                }
            }
            info.players = players;
        }
    }

    if (info.players != 0 && offsets.local_player >= 0) {
        std::uint64_t local = 0;
        if (detail::read_chain(read, info.players, offsets.local_player, local) &&
            detail::plausible(local)) {
            info.local_player = local;
            std::string name;
            if (detail::read_name(read, local, offsets.name, name)) info.player_name = name;
        }
    }

    if (!info.in_game) {
        info.stage = "loading";
        info.error = "DataModel has no place yet (still joining)";
        return info;
    }
    info.ok = true;
    return info;
}

} // namespace cae::playermem
