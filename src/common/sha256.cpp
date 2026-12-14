#include "common/sha256.hpp"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdio>
#include <vector>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace cae {

namespace {

constexpr size_t kChunk = 64u * 1024u;

std::optional<std::string> finish_hash(BCRYPT_HASH_HANDLE hash) {
    std::array<unsigned char, 32> digest{};
    const NTSTATUS status = BCryptFinishHash(hash, digest.data(),
                                             static_cast<ULONG>(digest.size()), 0);
    if (!NT_SUCCESS(status)) return std::nullopt;
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(digest.size() * 2);
    for (const unsigned char byte : digest) {
        out.push_back(kHex[byte >> 4]);
        out.push_back(kHex[byte & 0x0F]);
    }
    return out;
}

struct Provider {
    BCRYPT_ALG_HANDLE handle = nullptr;
    ~Provider() {
        if (handle) BCryptCloseAlgorithmProvider(handle, 0);
    }
};

} // namespace

std::optional<std::string> sha256_bytes(std::string_view bytes) {
    Provider provider;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&provider.handle, BCRYPT_SHA256_ALGORITHM,
                                                nullptr, 0))) {
        return std::nullopt;
    }
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!NT_SUCCESS(BCryptCreateHash(provider.handle, &hash, nullptr, 0, nullptr, 0, 0))) {
        return std::nullopt;
    }
    const auto cleanup = [&]() {
        if (hash) BCryptDestroyHash(hash);
    };

    if (!bytes.empty()) {
        const NTSTATUS status =
            BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                           static_cast<ULONG>(bytes.size()), 0);
        if (!NT_SUCCESS(status)) {
            cleanup();
            return std::nullopt;
        }
    }
    auto digest = finish_hash(hash);
    cleanup();
    return digest;
}

std::optional<std::string> sha256_file(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    const auto close_file = [&]() { CloseHandle(file); };

    Provider provider;
    if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&provider.handle, BCRYPT_SHA256_ALGORITHM,
                                                nullptr, 0))) {
        close_file();
        return std::nullopt;
    }
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (!NT_SUCCESS(BCryptCreateHash(provider.handle, &hash, nullptr, 0, nullptr, 0, 0))) {
        close_file();
        return std::nullopt;
    }

    std::vector<unsigned char> buffer(kChunk);
    DWORD read = 0;
    while (ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) &&
           read != 0) {
        if (!NT_SUCCESS(BCryptHashData(hash, buffer.data(), read, 0))) {
            BCryptDestroyHash(hash);
            close_file();
            return std::nullopt;
        }
    }

    if (GetLastError() != ERROR_SUCCESS) {
        // ReadFile returns false on failure and leaves a stale success code on
        // some file systems, so re-check with a zero-length read at EOF.
        DWORD probe = 0;
        if (!ReadFile(file, buffer.data(), 0, &probe, nullptr)) {
            BCryptDestroyHash(hash);
            close_file();
            return std::nullopt;
        }
    }

    auto digest = finish_hash(hash);
    BCryptDestroyHash(hash);
    close_file();
    return digest;
}

} // namespace cae
