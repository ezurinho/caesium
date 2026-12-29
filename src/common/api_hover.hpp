#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace cae {

// Tooltip text for a Roblox API name under `offset`: a member access
// (`part.Mass`), an enum or enum item (`Enum.Material.Plastic`,
// `Enum.Material:FromName("Plastic")`), or a class name in
// `Instance.new("Part")` / `game:GetService("Players")`. Shows the kind,
// owner, type or signature, and the read-only and deprecated notes. Uses the
// same receiver resolution as the API lints. Empty when the token is not a
// known API name or the receiver class is unknown.
std::string api_hover_text(std::string_view source, size_t offset);

} // namespace cae
