#include "nir/log.hpp"

#include <chrono>
#include <filesystem>

namespace nir {

std::int64_t now_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

bool ensure_directory(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    return !ec;
}

std::string csv_field(std::string_view value) {
    if (value.find_first_of(",\"\n") == std::string_view::npos) {
        return std::string(value);
    }
    std::string quoted = "\"";
    for (char c : value) {
        if (c == '"') {
            quoted += '"';
        }
        quoted += c;
    }
    quoted += '"';
    return quoted;
}

bool CsvLog::open(const std::string& path, std::string_view header) {
    out_.open(path, std::ios::out | std::ios::trunc);
    if (!out_) {
        return false;
    }
    out_ << header << '\n';
    out_.flush();
    return true;
}

void CsvLog::row(std::initializer_list<std::string> fields) {
    if (!out_) {
        return;
    }
    bool first = true;
    for (const std::string& field : fields) {
        if (!first) {
            out_ << ',';
        }
        out_ << field;
        first = false;
    }
    out_ << '\n';
    out_.flush();
}

}
