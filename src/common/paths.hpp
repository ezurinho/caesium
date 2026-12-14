#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <windows.h>

namespace cae::paths {

std::wstring executable_directory();
std::wstring module_directory(HMODULE module);
std::wstring app_data_directory();
std::wstring temp_directory();

std::wstring join(std::wstring_view directory, std::wstring_view leaf);
std::wstring file_name(std::wstring_view path);
std::wstring stem(std::wstring_view path);
bool file_exists(const std::wstring& path);

std::optional<std::string> read_text(const std::wstring& path);
bool write_text(const std::wstring& path, std::string_view text, std::string& error);
bool write_binary(const std::wstring& path, const void* data, size_t size, std::string& error);

} // namespace cae::paths
