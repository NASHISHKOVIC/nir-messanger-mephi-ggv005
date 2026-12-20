#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "nir/frame.hpp"
#include "nir/log.hpp"
#include "nir/sha256.hpp"

namespace nir::client {

inline constexpr std::size_t kFileHeaderSize = 8 + 32;
inline constexpr std::size_t kVoiceFramesPerSecond = 50;
inline constexpr std::size_t kVoiceMinFrame = 40;
inline constexpr std::size_t kVoiceMaxFrame = 120;

Frame make_hello(std::string_view name);
Frame make_text(std::uint32_t msg_id, std::string_view text);
Frame make_typing(std::uint32_t msg_id);
Frame make_read(std::uint32_t msg_id, std::uint32_t read_id);
std::vector<Frame> make_file(FrameType type, std::uint32_t msg_id, std::span<const std::uint8_t> data,
                             std::size_t max_payload);
std::vector<std::size_t> voice_frame_sizes(std::size_t frames, std::mt19937_64& rng);
Frame make_voice_frame(std::uint32_t msg_id, std::uint16_t seq, std::size_t size, bool last, std::mt19937_64& rng);

struct Received {
    enum class Kind { Text, Typing, Photo, File, Voice, Read };

    Kind kind = Kind::Text;
    std::uint32_t msg_id = 0;
    std::string text;
    std::vector<std::uint8_t> data;
    std::size_t frames = 0;
    bool intact = true;
    std::uint32_t read_id = 0;
};

class Assembler {
public:
    std::optional<Received> feed(const Frame& frame);

private:
    struct Partial {
        std::vector<std::uint8_t> bytes;
        std::size_t frames = 0;
    };

    std::optional<Received> finish_file(FrameType type, std::uint32_t msg_id, Partial&& partial);

    std::map<std::uint32_t, Partial> files_;
    std::map<std::uint32_t, Partial> voices_;
};

class LabelLog {
public:
    bool open(const std::string& path);
    void record(std::uint32_t msg_id, std::string_view label, std::size_t frames, std::size_t bytes);

private:
    CsvLog log_;
};

}
