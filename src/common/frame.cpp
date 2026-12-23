#include "common/frame.hpp"

#include <cstring>

namespace cae::proto {

namespace {

uint32_t load_le32(const unsigned char* bytes) {
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8u) |
           (static_cast<uint32_t>(bytes[2]) << 16u) | (static_cast<uint32_t>(bytes[3]) << 24u);
}

void store_le32(unsigned char* bytes, uint32_t value) {
    bytes[0] = static_cast<unsigned char>(value & 0xFF);
    bytes[1] = static_cast<unsigned char>((value >> 8) & 0xFF);
    bytes[2] = static_cast<unsigned char>((value >> 16) & 0xFF);
    bytes[3] = static_cast<unsigned char>((value >> 24) & 0xFF);
}

} // namespace

std::string encode(MessageType type, std::string_view body) {
    std::string frame;
    frame.resize(5 + body.size());
    const uint32_t payload = static_cast<uint32_t>(body.size() + 1);
    store_le32(reinterpret_cast<unsigned char*>(frame.data()), payload);
    frame[4] = static_cast<char>(type);
    if (!body.empty()) std::memcpy(frame.data() + 5, body.data(), body.size());
    return frame;
}

const char* name(MessageType type) {
    switch (type) {
    case MessageType::Hello: return "hello";
    case MessageType::Execute: return "execute";
    case MessageType::Log: return "log";
    case MessageType::Result: return "result";
    case MessageType::Error: return "error";
    case MessageType::Ping: return "ping";
    case MessageType::Pong: return "pong";
    case MessageType::Diagnose: return "diagnose";
    case MessageType::Diagnostics: return "diagnostics";
    case MessageType::Shutdown: return "shutdown";
    case MessageType::Drain: return "drain";
    case MessageType::Auth: return "auth";
    case MessageType::Explorer: return "explorer";
    }
    return "unknown";
}

bool Reader::feed(const void* data, size_t size, std::string& error) {
    error.clear();
    if (failed_) {
        error = "reader is in a failed state";
        return false;
    }
    if (size != 0) buffer_.append(static_cast<const char*>(data), size);
    return true;
}

std::optional<Frame> Reader::next() {
    if (failed_) return std::nullopt;
    const size_t available = buffer_.size() - offset_;
    if (available < 5) return std::nullopt;

    const auto* bytes = reinterpret_cast<const unsigned char*>(buffer_.data() + offset_);
    const uint32_t payload = load_le32(bytes);
    if (payload == 0 || payload > kMaxFrameBytes) {
        failed_ = true;
        return std::nullopt;
    }
    if (available < 4u + payload) return std::nullopt;

    Frame frame;
    const auto raw_type = static_cast<MessageType>(bytes[4]);
    switch (raw_type) {
    case MessageType::Hello:
    case MessageType::Execute:
    case MessageType::Log:
    case MessageType::Result:
    case MessageType::Error:
    case MessageType::Ping:
    case MessageType::Pong:
    case MessageType::Diagnose:
    case MessageType::Diagnostics:
    case MessageType::Shutdown:
    case MessageType::Drain:
    case MessageType::Auth:
    case MessageType::Explorer:
        frame.type = raw_type;
        break;
    default:
        failed_ = true;
        return std::nullopt;
    }
    frame.body.assign(buffer_.data() + offset_ + 5, payload - 1);
    offset_ += 4 + payload;
    compact();
    return frame;
}

size_t Reader::buffered() const { return buffer_.size() - offset_; }

bool Reader::failed() const { return failed_; }

void Reader::compact() {
    if (offset_ == 0) return;
    if (offset_ == buffer_.size()) {
        buffer_.clear();
        offset_ = 0;
        return;
    }
    if (offset_ > 64 * 1024 && offset_ * 2 > buffer_.size()) {
        buffer_.erase(0, offset_);
        offset_ = 0;
    }
}

} // namespace cae::proto
