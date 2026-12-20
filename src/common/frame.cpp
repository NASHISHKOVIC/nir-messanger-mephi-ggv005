#include "nir/frame.hpp"

namespace nir {

namespace {

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

std::uint16_t get_u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((p[0] << 8) | p[1]);
}

}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24));
    out.push_back(static_cast<std::uint8_t>(value >> 16));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

std::uint32_t get_u32(const std::uint8_t* p) {
    return (std::uint32_t{p[0]} << 24) | (std::uint32_t{p[1]} << 16) |
           (std::uint32_t{p[2]} << 8) | std::uint32_t{p[3]};
}

std::vector<std::uint8_t> to_bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

std::string to_text(std::span<const std::uint8_t> bytes) {
    return {bytes.begin(), bytes.end()};
}

FrameInfo info_of(const Frame& frame) {
    return {frame.type, frame.msg_id, frame.seq, frame.payload.size(), frame.size()};
}

bool is_known_type(std::uint8_t value) {
    switch (value) {
    case 0x01:
    case 0x02:
    case 0x03:
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
    case 0x7F:
        return true;
    default:
        return false;
    }
}

std::string_view type_name(FrameType type) {
    switch (type) {
    case FrameType::Hello: return "HELLO";
    case FrameType::Text: return "TEXT";
    case FrameType::Typing: return "TYPING";
    case FrameType::Photo: return "PHOTO";
    case FrameType::Voice: return "VOICE";
    case FrameType::File: return "FILE";
    case FrameType::Read: return "READ";
    case FrameType::Dummy: return "DUMMY";
    }
    return "UNKNOWN";
}

std::vector<std::uint8_t> encode(const Frame& frame) {
    const auto payload_len = static_cast<std::uint32_t>(frame.payload.size());

    std::vector<std::uint8_t> out;
    out.reserve(frame.size());
    out.push_back(static_cast<std::uint8_t>(frame.type));
    out.push_back(frame.flags);
    put_u32(out, payload_len + frame.padding);
    put_u32(out, payload_len);
    put_u32(out, frame.msg_id);
    put_u16(out, frame.seq);
    out.insert(out.end(), frame.payload.begin(), frame.payload.end());
    out.resize(out.size() + frame.padding, 0);
    return out;
}

void FrameReader::append(std::span<const std::uint8_t> data) {
    if (offset_ > 0 && offset_ == buffer_.size()) {
        buffer_.clear();
        offset_ = 0;
    } else if (offset_ > kMaxFrameSize) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(offset_));
        offset_ = 0;
    }
    buffer_.insert(buffer_.end(), data.begin(), data.end());
}

std::expected<std::optional<Frame>, std::string> FrameReader::next() {
    const std::size_t available = buffer_.size() - offset_;
    if (available < kHeaderSize) {
        return std::optional<Frame>{};
    }

    const std::uint8_t* p = buffer_.data() + offset_;
    if (!is_known_type(p[0])) {
        return std::unexpected("неизвестный тип фрейма " + std::to_string(p[0]));
    }

    const std::uint32_t body_len = get_u32(p + 2);
    const std::uint32_t payload_len = get_u32(p + 6);
    if (body_len > kMaxPayload) {
        return std::unexpected("фрейм длиннее " + std::to_string(kMaxFrameSize) + " байт");
    }
    if (payload_len > body_len) {
        return std::unexpected("длина нагрузки больше длины тела");
    }
    if (available < kHeaderSize + body_len) {
        return std::optional<Frame>{};
    }

    Frame frame;
    frame.type = static_cast<FrameType>(p[0]);
    frame.flags = p[1];
    frame.msg_id = get_u32(p + 10);
    frame.seq = get_u16(p + 14);
    frame.payload.assign(p + kHeaderSize, p + kHeaderSize + payload_len);
    frame.padding = body_len - payload_len;

    offset_ += kHeaderSize + body_len;
    if (offset_ == buffer_.size()) {
        buffer_.clear();
        offset_ = 0;
    }
    return std::optional<Frame>{std::move(frame)};
}

}
