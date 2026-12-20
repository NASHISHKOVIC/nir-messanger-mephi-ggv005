#pragma once

#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>

namespace nir {

std::int64_t now_us();
bool ensure_directory(const std::string& path);
std::string csv_field(std::string_view value);

class CsvLog {
public:
    bool open(const std::string& path, std::string_view header);
    bool is_open() const { return out_.is_open(); }
    void row(std::initializer_list<std::string> fields);

private:
    std::ofstream out_;
};

}
