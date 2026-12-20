#include "nir/config.hpp"

#include <charconv>
#include <fstream>
#include <sstream>

namespace nir {

namespace {

std::string_view trim(std::string_view s) {
    const auto begin = s.find_first_not_of(" \t\r");
    if (begin == std::string_view::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(" \t\r");
    return s.substr(begin, end - begin + 1);
}

template <typename T>
std::expected<T, std::string> parse_number(const std::string& key, const std::string& text) {
    T value{};
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end != text.data() + text.size()) {
        return std::unexpected("параметр " + key + ": «" + text + "» не число");
    }
    return value;
}

}

std::expected<Config, std::string> Config::parse(std::string_view text) {
    Config config;
    std::size_t line_no = 0;

    while (!text.empty()) {
        ++line_no;
        const auto newline = text.find('\n');
        std::string_view line = text.substr(0, newline);
        text = newline == std::string_view::npos ? std::string_view{} : text.substr(newline + 1);

        if (const auto hash = line.find('#'); hash != std::string_view::npos) {
            line = line.substr(0, hash);
        }
        line = trim(line);
        if (line.empty()) {
            continue;
        }

        const auto eq = line.find('=');
        if (eq == std::string_view::npos) {
            return std::unexpected("строка " + std::to_string(line_no) + ": нет '='");
        }
        const auto key = trim(line.substr(0, eq));
        if (key.empty()) {
            return std::unexpected("строка " + std::to_string(line_no) + ": пустой ключ");
        }
        config.values_[std::string(key)] = std::string(trim(line.substr(eq + 1)));
    }
    return config;
}

std::expected<Config, std::string> Config::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        return std::unexpected("не удалось открыть " + path);
    }
    std::ostringstream text;
    text << in.rdbuf();
    return parse(text.str());
}

std::string Config::get(const std::string& key, std::string fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

std::expected<long long, std::string> Config::get_int(const std::string& key, long long fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    return parse_number<long long>(key, it->second);
}

std::expected<double, std::string> Config::get_double(const std::string& key, double fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    return parse_number<double>(key, it->second);
}

}
