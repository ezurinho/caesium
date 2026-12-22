#pragma once

namespace cae::roblox_api::data {

// Text chunks generated from the Roblox API dump by scripts/gen-api-data.py.
// Each chunk holds whole lines of the compact table:
//   #classes  Name|Superclass|flags   (s = service, c = creatable)
//   #members  Class|Name|F/P/E|detail
//   #enums    Enum|Item,Item,...
extern const char* const kChunks[];
extern const int kChunkCount;

} // namespace cae::roblox_api::data
