#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cae {

// Lowercase hex SHA-256 over the given bytes or file. Returns nullopt when
// the file cannot be read or the CNG provider refuses the request.
std::optional<std::string> sha256_bytes(std::string_view bytes);
std::optional<std::string> sha256_file(const std::wstring& path);

} // namespace cae
