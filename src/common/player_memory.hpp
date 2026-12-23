#pragma once

// Reads the player's DataModel out of the host process with the live build
// offsets. Header-only and reader-injected so the pointer chain can be tested
// against a fake memory image without Roblox.

#include <cctype>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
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
    int name = -1;                        // Instance.Name (old: on the instance, new: inside the name container)
    int current_camera = -1;              // Workspace.CurrentCamera
    int name_container = -1;              // Instance.NameContainer (modern layout)
    int class_descriptor = -1;            // Instance.ClassDescriptor (modern layout)
    int class_name = -1;                  // Instance.ClassName (inside the class descriptor)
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

// One row of the instance tree. depth 0 is the DataModel ("game"), depth 1
// are services, deeper rows are their children.
struct TreeNode {
    int depth = 0;
    std::string cls;
    std::string name;
    std::string path;
    bool service = false;
};

struct TreeResult {
    bool ok = false;
    std::string error;
    std::vector<TreeNode> nodes;
    int services = 0;
    int scanned = 0;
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

// Old layout: a NUL-terminated name buffer sits right on the instance.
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

// MSVC std::string: length at +0x10, capacity at +0x18, 16-byte buffer at +0.
// A string of 16 or more chars keeps its bytes behind a pointer at +0; shorter
// strings keep them inline.
inline bool read_string(const Reader& read, std::uint64_t address, std::string& out,
                        std::size_t max_len = 128) {
    out.clear();
    if (!plausible(address)) return false;
    std::int64_t length = 0;
    if (!read(address + 0x10, &length, sizeof(length))) return false;
    if (length <= 0 || length > 1024) return false;
    std::uint64_t data = address;
    if (length >= 16) {
        if (!read(address, &data, sizeof(data)) || !plausible(data)) return false;
    }
    const std::size_t want = static_cast<std::size_t>(
        length < static_cast<std::int64_t>(max_len) ? length : static_cast<std::int64_t>(max_len));
    char buffer[128] = {};
    if (want > sizeof(buffer)) return false;
    if (!read(data, buffer, want)) return false;
    for (std::size_t i = 0; i < want; ++i) {
        const unsigned char c = static_cast<unsigned char>(buffer[i]);
        if (c == 0) break;
        if (c < 0x20 || c > 0x7E) {
            out.clear();
            return false;
        }
        out.push_back(static_cast<char>(c));
    }
    return !out.empty();
}

inline bool modern_layout(const BridgeOffsets& offsets) {
    return offsets.name_container >= 0 && offsets.class_descriptor >= 0 && offsets.class_name >= 0;
}

// Modern layout: Instance + NameContainer -> std::string at container + Name.
// Old layout: the name buffer sits at Instance + Name.
inline bool read_instance_name(const Reader& read, std::uint64_t instance,
                               const BridgeOffsets& offsets, std::string& out) {
    out.clear();
    if (offsets.name_container >= 0) {
        std::uint64_t container = 0;
        if (!read_chain(read, instance, offsets.name_container, container) ||
            !plausible(container)) {
            return false;
        }
        const int name_offset = offsets.name >= 0 ? offsets.name : 0;
        return read_string(read, container + static_cast<std::uint64_t>(name_offset), out);
    }
    return read_name(read, instance, offsets.name, out);
}

// Modern layout: Instance + ClassDescriptor -> descriptor, descriptor +
// ClassName -> pointer to the class name string.
inline bool read_class_name(const Reader& read, std::uint64_t instance,
                            const BridgeOffsets& offsets, std::string& out) {
    out.clear();
    if (offsets.class_descriptor < 0 || offsets.class_name < 0) return false;
    std::uint64_t descriptor = 0;
    if (!read_chain(read, instance, offsets.class_descriptor, descriptor) ||
        !plausible(descriptor)) {
        return false;
    }
    std::uint64_t text = 0;
    if (!read_chain(read, descriptor, offsets.class_name, text) || !plausible(text)) return false;
    return read_string(read, text, out);
}

struct ChildList {
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::size_t stride = 8;
    bool modern = false;
};

inline bool read_children(const Reader& read, std::uint64_t instance, const BridgeOffsets& offsets,
                          ChildList& out) {
    out = {};
    if (offsets.children_start < 0 || offsets.children_end < 0) return false;
    if (modern_layout(offsets)) {
        // Modern layout: Instance + ChildrenStart -> CHILDREN_STRUCT { start at
        // +0, end at +ChildrenEnd }; entries are 16-byte shared_ptr pairs with
        // the raw instance pointer first.
        std::uint64_t container = 0;
        if (!read_chain(read, instance, offsets.children_start, container) ||
            !plausible(container)) {
            return false;
        }
        std::uint64_t start = 0;
        std::uint64_t end = 0;
        if (!read_chain(read, container, 0, start) || !plausible(start)) return false;
        if (!read_chain(read, container, offsets.children_end, end) || !plausible(end)) return false;
        if (end < start) return false;
        const std::uint64_t span = end - start;
        if (span % 16 != 0 || span / 16 > 8192) return false;
        out.start = start;
        out.end = end;
        out.stride = 16;
        out.modern = true;
        return true;
    }
    // Old layout: ChildrenStart points at the child array itself; the end
    // pointer sits at Instance + ChildrenStart + ChildrenEnd.
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    if (!read_chain(read, instance, offsets.children_start, start) || !plausible(start)) {
        return false;
    }
    if (!read_chain(read, instance, offsets.children_start + offsets.children_end, end) ||
        !plausible(end)) {
        return false;
    }
    if (end < start) return false;
    const std::uint64_t span = end - start;
    if (span % 8 != 0 || span / 8 > 8192) return false;
    out.start = start;
    out.end = end;
    out.stride = 8;
    out.modern = false;
    return true;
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

    // Children walk: DataModel -> child named "Players". Bounded and
    // sanity-checked.
    detail::ChildList list;
    if (detail::read_children(read, data_model, offsets, list)) {
        const std::uint64_t count = (list.end - list.start) / list.stride;
        std::uint64_t players = 0;
        for (std::uint64_t i = 0; i < count && players == 0; ++i) {
            std::uint64_t child = 0;
            if (!read(list.start + i * list.stride, &child, sizeof(child))) break;
            ++info.children_scanned;
            if (!detail::plausible(child)) continue;
            std::string name;
            if (detail::read_instance_name(read, child, offsets, name) && name == "Players") {
                players = child;
            }
        }
        info.players = players;
    }

    if (info.players != 0 && offsets.local_player >= 0) {
        std::uint64_t local = 0;
        if (detail::read_chain(read, info.players, offsets.local_player, local) &&
            detail::plausible(local)) {
            info.local_player = local;
            std::string name;
            if (detail::read_instance_name(read, local, offsets, name)) info.player_name = name;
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

// Lua path for a child: services read as game:GetService("Name"), plain
// identifiers as parent.Name, anything else as parent["Name"].
inline std::string child_path(const std::string& parent, const std::string& name, bool service) {
    if (service) return "game:GetService(\"" + name + "\")";
    bool identifier = !name.empty() && !std::isdigit(static_cast<unsigned char>(name[0]));
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (!(std::isalnum(u) || c == '_')) {
            identifier = false;
            break;
        }
    }
    if (identifier) return parent + "." + name;
    std::string escaped;
    for (char c : name) {
        if (c == '"' || c == '\\') escaped.push_back('\\');
        escaped.push_back(c);
    }
    return parent + "[\"" + escaped + "\"]";
}

// Walks the DataModel tree up to max_depth levels and max_nodes rows. The top
// of the tree is collected breadth-first so every service shows up even when
// the cap hits inside a big one like Workspace; the rows are then emitted
// depth-first so each node is followed by its children.
inline TreeResult walk_tree(std::uint64_t data_model, const BridgeOffsets& offsets,
                            const Reader& read, int max_depth = 3, std::size_t max_nodes = 400) {
    TreeResult result;
    if (!read) {
        result.error = "no memory reader";
        return result;
    }
    if (!detail::plausible(data_model)) {
        result.error = "the DataModel is not ready";
        return result;
    }
    if (max_depth < 0) max_depth = 0;
    if (max_nodes == 0) max_nodes = 1;
    struct WalkNode {
        std::uint64_t instance = 0;
        TreeNode node;
        std::size_t parent = 0;
    };
    std::vector<WalkNode> collected;
    collected.push_back({data_model, TreeNode{0, "DataModel", "game", "game", true}, 0});
    for (std::size_t head = 0; head < collected.size() && collected.size() < max_nodes; ++head) {
        const int depth = collected[head].node.depth;
        if (depth >= max_depth) continue;
        detail::ChildList list;
        if (!detail::read_children(read, collected[head].instance, offsets, list)) continue;
        const std::uint64_t count = (list.end - list.start) / list.stride;
        const std::uint64_t limit = count > 64 ? 64 : count;
        for (std::uint64_t i = 0; i < limit && collected.size() < max_nodes; ++i) {
            std::uint64_t child = 0;
            if (!read(list.start + i * list.stride, &child, sizeof(child))) break;
            ++result.scanned;
            if (!detail::plausible(child)) continue;
            std::string name;
            if (!detail::read_instance_name(read, child, offsets, name)) continue;
            std::string cls;
            if (!detail::read_class_name(read, child, offsets, cls)) cls = "Instance";
            TreeNode node;
            node.depth = depth + 1;
            node.cls = cls;
            node.name = name;
            node.service = depth == 0;
            node.path = child_path(collected[head].node.path, name, node.service);
            if (node.service) ++result.services;
            collected.push_back({child, std::move(node), head});
        }
    }
    std::vector<std::vector<std::size_t>> kids(collected.size());
    for (std::size_t i = 1; i < collected.size(); ++i) kids[collected[i].parent].push_back(i);
    std::vector<std::size_t> stack{0};
    while (!stack.empty()) {
        const std::size_t index = stack.back();
        stack.pop_back();
        result.nodes.push_back(collected[index].node);
        for (auto it = kids[index].rbegin(); it != kids[index].rend(); ++it) stack.push_back(*it);
    }
    result.ok = true;
    return result;
}

} // namespace cae::playermem
