#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nir {

enum class FrameType : std::uint8_t {
    Hello = 0x01,
    Text = 0x02,
    Typing = 0x03,
    Photo = 0x04,
    Voice = 0x05,
    File = 0x06,
    Read = 0x07,
    Dummy = 0x7F,
};

inline constexpr std::uint8_t kFlagLast = 0x01;
inline constexpr std::size_t kHeaderSize = 16;
inline constexpr std::size_t kMaxFrameSize = 16384;
inline constexpr std::size_t kMaxPayload = kMaxFrameSize - kHeaderSize;
inline constexpr std::size_t kTlsOverhead = 22;

struct Frame {
    FrameType type = FrameType::Text;
    std::uint8_t flags = 0;
    std::uint32_t msg_id = 0;
    std::uint16_t seq = 0;
    std::vector<std::uint8_t> payload;
    std::uint32_t padding = 0;

    bool last() const { return (flags & kFlagLast) != 0; }
    std::size_t size() const { return kHeaderSize + payload.size() + padding; }
};

struct FrameInfo {
    FrameType type = FrameType::Text;
    std::uint32_t msg_id = 0;
    std::uint16_t seq = 0;
    std::size_t payload_len = 0;
    std::size_t frame_len = 0;
};

FrameInfo info_of(const Frame& frame);
bool is_known_type(std::uint8_t value);
std::string_view type_name(FrameType type);

std::vector<std::uint8_t> encode(const Frame& frame);

class FrameReader {
public:
    void append(std::span<const std::uint8_t> data);
    std::expected<std::optional<Frame>, std::string> next();
    std::size_t buffered() const { return buffer_.size() - offset_; }

private:
    std::vector<std::uint8_t> buffer_;
    std::size_t offset_ = 0;
};

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value);
std::uint32_t get_u32(const std::uint8_t* p);
std::vector<std::uint8_t> to_bytes(std::string_view text);
std::string to_text(std::span<const std::uint8_t> bytes);

}
