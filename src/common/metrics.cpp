#include "nir/metrics.hpp"

#include <algorithm>
#include <format>

#include "nir/log.hpp"

namespace nir {

void Metrics::add_real(const Frame& frame, double delay_ms) {
    ++real_frames;
    payload_bytes += frame.payload.size();
    header_bytes += kHeaderSize;
    padding_bytes += frame.padding;
    delay_sum_ms += delay_ms;
    delay_max_ms = std::max(delay_max_ms, delay_ms);
}

void Metrics::add_dummy(const Frame& frame) {
    ++dummy_frames;
    dummy_bytes += frame.size();
}

std::uint64_t Metrics::wire_bytes() const {
    return header_bytes + payload_bytes + padding_bytes + dummy_bytes +
           (real_frames + dummy_frames) * kTlsOverhead;
}

double Metrics::overhead_percent() const {
    if (payload_bytes == 0) {
        return 0.0;
    }
    const auto extra = static_cast<double>(wire_bytes() - payload_bytes);
    return extra / static_cast<double>(payload_bytes) * 100.0;
}

double Metrics::delay_avg_ms() const {
    return real_frames == 0 ? 0.0 : delay_sum_ms / static_cast<double>(real_frames);
}

std::string Metrics::csv_header() {
    return "ts_us,who,mode,real_frames,dummy_frames,payload_bytes,header_bytes,padding_bytes,"
           "dummy_bytes,wire_bytes,overhead_pct,delay_avg_ms,delay_max_ms";
}

std::string Metrics::csv_row(std::string_view who, std::string_view mode) const {
    return std::format("{},{},{},{},{},{},{},{},{},{},{:.2f},{:.3f},{:.3f}", now_us(), csv_field(who), mode,
                       real_frames, dummy_frames, payload_bytes, header_bytes, padding_bytes, dummy_bytes,
                       wire_bytes(), overhead_percent(), delay_avg_ms(), delay_max_ms);
}

std::string Metrics::summary() const {
    return std::format("фреймов {} (+{} фиктивных), полезных байт {}, на проводе {}, накладные расходы {:.1f} %, "
                       "задержка в среднем {:.1f} мс, максимум {:.1f} мс",
                       real_frames, dummy_frames, payload_bytes, wire_bytes(), overhead_percent(), delay_avg_ms(),
                       delay_max_ms);
}

}
