#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "messages.hpp"

namespace nir::client {

struct Command {
    enum class Kind { Empty, Text, Typing, Photo, File, Voice, Help, Quit, Invalid };

    Kind kind = Kind::Empty;
    std::string arg;
    std::size_t seconds = 0;
};

inline constexpr std::size_t kMaxVoiceSeconds = 60;

Command parse_command(std::string_view line);
std::string help_text();
std::string describe(const Received& received, const std::string& saved_to);

}
