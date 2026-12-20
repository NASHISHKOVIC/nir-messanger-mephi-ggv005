#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "nir/frame.hpp"

namespace nir {

struct Metrics {
    std::uint64_t real_frames = 0;
    std::uint64_t dummy_frames = 0;
    std::uint64_t payload_bytes = 0;
    std::uint64_t header_bytes = 0;
    std::uint64_t padding_bytes = 0;
    std::uint64_t dummy_bytes = 0;
    double delay_sum_ms = 0.0;
    double delay_max_ms = 0.0;

    void add_real(const Frame& frame, double delay_ms);
    void add_dummy(const Frame& frame);

    std::uint64_t wire_bytes() const;
    double overhead_percent() const;
    double delay_avg_ms() const;

    static std::string csv_header();
    std::string csv_row(std::string_view who, std::string_view mode) const;
    std::string summary() const;
};

}
