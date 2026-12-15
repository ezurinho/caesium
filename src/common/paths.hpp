#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <windows.h>

namespace cae::paths {

std::wstring executable_directory();
std::wstring module_directory(HMODULE module);
std::wstring app_data_directory();

// A named profile keeps its own settings and tabs under Caesium\profiles\<slug>,
// so two windows can run side by side without overwriting each other. An empty
// slug returns the default directory.
std::wstring app_data_directory(std::wstring_view profile);

// Lower-case ASCII letters, digits, '-' and '_' only, at most 24 characters.
// Anything else is refused (empty result), so a profile name can never leave
// the profiles folder.
std::wstring profile_slug(std::wstring_view value);

// Value that follows `flag` on a Windows command line: spaces are skipped and a
// single pair of double quotes is removed. Empty when the flag is missing or
// has no value after it.
std::wstring arg_value(std::wstring_view command_line, std::wstring_view flag);

std::wstring temp_directory();

std::wstring join(std::wstring_view directory, std::wstring_view leaf);
std::wstring file_name(std::wstring_view path);
std::wstring stem(std::wstring_view path);
bool file_exists(const std::wstring& path);

std::optional<std::string> read_text(const std::wstring& path);
bool write_text(const std::wstring& path, std::string_view text, std::string& error);
bool write_binary(const std::wstring& path, const void* data, size_t size, std::string& error);

} // namespace cae::paths
