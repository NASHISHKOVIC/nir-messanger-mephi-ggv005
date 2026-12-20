#include "console.hpp"

#include <charconv>
#include <format>

namespace nir::client {

namespace {

std::string_view trim(std::string_view s) {
    const auto begin = s.find_first_not_of(" \t\r");
    if (begin == std::string_view::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(" \t\r");
    return s.substr(begin, end - begin + 1);
}

Command invalid(std::string message) {
    return {Command::Kind::Invalid, std::move(message), 0};
}

}

Command parse_command(std::string_view line) {
    line = trim(line);
    if (line.empty()) {
        return {};
    }
    if (line.front() != '/') {
        return {Command::Kind::Text, std::string(line), 0};
    }
    if (line.starts_with("//")) {
        return {Command::Kind::Text, std::string(line.substr(1)), 0};
    }

    const auto space = line.find(' ');
    const std::string_view name = line.substr(0, space);
    const std::string_view arg = space == std::string_view::npos ? std::string_view{} : trim(line.substr(space));

    if (name == "/typing") {
        return {Command::Kind::Typing, {}, 0};
    }
    if (name == "/help") {
        return {Command::Kind::Help, {}, 0};
    }
    if (name == "/quit") {
        return {Command::Kind::Quit, {}, 0};
    }
    if (name == "/photo" || name == "/file") {
        if (arg.empty()) {
            return invalid(std::string(name) + ": укажите путь к файлу");
        }
        return {name == "/photo" ? Command::Kind::Photo : Command::Kind::File, std::string(arg), 0};
    }
    if (name == "/voice") {
        std::size_t seconds = 0;
        auto [end, ec] = std::from_chars(arg.data(), arg.data() + arg.size(), seconds);
        if (ec != std::errc{} || end != arg.data() + arg.size() || seconds == 0 || seconds > kMaxVoiceSeconds) {
            return invalid("/voice: укажите длительность от 1 до " + std::to_string(kMaxVoiceSeconds) + " с");
        }
        return {Command::Kind::Voice, {}, seconds};
    }
    return invalid("неизвестная команда " + std::string(name) + ", список: /help");
}

std::string help_text() {
    return "текст            отправить сообщение\n"
           "/typing          отправить «печатает»\n"
           "/photo <путь>    отправить фото\n"
           "/file <путь>     отправить файл\n"
           "/voice <секунды> отправить голосовое (поток кадров по 20 мс)\n"
           "/help            эта справка\n"
           "/quit            выйти (или Ctrl+D)\n"
           "//текст          отправить текст, который начинается с «/»";
}

std::string describe(const Received& r, const std::string& saved_to) {
    switch (r.kind) {
    case Received::Kind::Text:
        return std::format("<< #{}: {}", r.msg_id, r.text);
    case Received::Kind::Typing:
        return "<< собеседник печатает…";
    case Received::Kind::Read:
        return std::format("<< #{} прочитано", r.read_id);
    case Received::Kind::Voice:
        return std::format("<< #{}: голосовое, {} кадров, {:.1f} с", r.msg_id, r.frames,
                           static_cast<double>(r.frames) / static_cast<double>(kVoiceFramesPerSecond));
    case Received::Kind::Photo:
    case Received::Kind::File: {
        const char* what = r.kind == Received::Kind::Photo ? "фото" : "файл";
        if (!r.intact) {
            return std::format("<< #{}: {} повреждён, SHA-256 не совпадает", r.msg_id, what);
        }
        return std::format("<< #{}: {} {} байт, SHA-256 совпадает, сохранён в {}", r.msg_id, what, r.data.size(),
                           saved_to);
    }
    }
    return {};
}

}
