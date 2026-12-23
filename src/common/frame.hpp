#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cae::proto {

// Every message between the workspace and an injected core is one frame:
//   uint32_t little-endian payload length | uint8_t type | body bytes.
// The reader accepts arbitrary chunk boundaries so a pipe read can split a
// header or a body anywhere.
enum class MessageType : uint8_t {
    Hello = 1,
    Execute = 2,
    Log = 3,
    Result = 4,
    Error = 5,
    Ping = 6,
    Pong = 7,
    Diagnose = 8,
    Diagnostics = 9,
    Shutdown = 10,
    // Wait for background script threads to finish (body: timeout in ms).
    Drain = 11,
    // First frame from the host: the session token from the token file.
    Auth = 12,
    // Instance explorer: the core walks the live DataModel tree and replies
    // with the same type (ok, nodes, services, scanned).
    Explorer = 13,
};

constexpr uint32_t kMaxFrameBytes = 8u * 1024u * 1024u;
constexpr uint32_t kMaxScriptBytes = 1u * 1024u * 1024u;

struct Frame {
    MessageType type = MessageType::Log;
    std::string body;
};

std::string encode(MessageType type, std::string_view body);
const char* name(MessageType type);

class Reader {
public:
    // Feeds raw bytes. Returns false only when the stream is unrecoverable
    // (frame larger than kMaxFrameBytes); the reader then stays in error.
    bool feed(const void* data, size_t size, std::string& error);

    std::optional<Frame> next();

    size_t buffered() const;
    bool failed() const;

private:
    void compact();

    std::string buffer_;
    size_t offset_ = 0;
    bool failed_ = false;
};

} // namespace cae::proto
