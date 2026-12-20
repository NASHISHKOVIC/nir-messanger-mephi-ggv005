#pragma once

#include <expected>
#include <map>
#include <string>
#include <string_view>

namespace nir {

class Config {
public:
    static std::expected<Config, std::string> parse(std::string_view text);
    static std::expected<Config, std::string> load(const std::string& path);

    bool has(const std::string& key) const { return values_.contains(key); }
    std::string get(const std::string& key, std::string fallback = {}) const;
    std::expected<long long, std::string> get_int(const std::string& key, long long fallback) const;
    std::expected<double, std::string> get_double(const std::string& key, double fallback) const;
    void set(const std::string& key, std::string value) { values_[key] = std::move(value); }

private:
    std::map<std::string, std::string> values_;
};

}
