#pragma once

#include "core/types.hpp"
#include "common/player_memory.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cae {

// Resolves a symbol chain from caesium-signatures.json against one module.
// The resolver is real: patterns are scanned in readable committed memory,
// dereferences go through ReadProcessMemory so a wrong offset returns false
// instead of taking the process down. It does not call Roblox internals.
class PlayerBridge {
public:
    bool initialize(std::string& error);
    ExecResult execute(std::string_view source);
    std::string describe() const;
    bool available() const;

    // Re-reads the player's DataModel (PlaceId/GameId/LocalPlayer) through the
    // live build offsets. Cheap; called before diagnostics.
    void refresh_player();
    const playermem::PlayerInfo& player_info() const { return player_info_; }

    // Walks the live DataModel tree for the instance explorer and returns the
    // JSON reply: {"ok":true,"nodes":[...],"services":N,"scanned":N} or
    // {"ok":false,"error":"..."}.
    std::string explorer_json(int max_depth, std::size_t max_nodes);

    // Build offsets resolved from the live offsets table (for the running
    // Roblox version). Keys are "Class.Field"; -1 means absent.
    int field_offset(std::string_view key) const;
    int offsets_count() const { return offsets_count_; }
    const std::string& offsets_status() const { return offsets_status_; }

private:
    struct SymbolState {
        std::string name;
        bool required = false;
        bool found = false;
        uintptr_t chain_address = 0;
        uintptr_t final_address = 0;
        std::string error;
    };

    std::string module_;
    uintptr_t base_ = 0;
    size_t size_ = 0;
    bool module_found_ = false;
    std::vector<SymbolState> symbols_;
    std::string config_error_;
    // One-line offsets state for the live Roblox build; empty until initialize runs.
    std::string offsets_status_;
    // Fields read from the live offsets table ("Class.Field" -> offset).
    std::vector<std::pair<std::string, int>> offset_fields_;
    int offsets_count_ = 0;
    // Pointer chain inputs taken from the same table for the memory reader.
    playermem::BridgeOffsets bridge_offsets_;
    bool bridge_offsets_ready_ = false;
    playermem::PlayerInfo player_info_;
};

} // namespace cae
