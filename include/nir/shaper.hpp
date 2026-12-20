#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "nir/config.hpp"
#include "nir/cover.hpp"
#include "nir/frame.hpp"
#include "nir/metrics.hpp"
#include "nir/padding.hpp"
#include "nir/scheduler.hpp"

namespace nir {

enum class Mode { M0, M1, M2, M3, M4 };

struct ShaperConfig {
    Mode mode = Mode::M0;
    PadderKind padder = PadderKind::None;
    std::size_t block = 512;
    std::chrono::milliseconds tick{0};
    std::size_t per_tick = 0;
    DummyKind dummy = DummyKind::None;
    double rate = 5.0;
    std::uint64_t seed = 42;
};

std::string_view mode_name(Mode mode);
ShaperConfig defaults_for(Mode mode);
std::expected<ShaperConfig, std::string> shaper_config_from(const Config& config);
std::string describe(const ShaperConfig& config);

class Shaper {
public:
    Shaper(const ShaperConfig& config, TimePoint start);

    Shaper(const Shaper&) = delete;
    Shaper& operator=(const Shaper&) = delete;

    void enqueue(Frame frame, TimePoint now);
    std::optional<TimePoint> next_deadline() const;
    std::vector<Frame> poll_due(TimePoint now);

    std::size_t max_payload() const { return kMaxPayload; }
    std::size_t queued() const { return queue_.size(); }
    const Metrics& metrics() const { return metrics_; }
    const ShaperConfig& config() const { return config_; }

private:
    struct Queued {
        Frame frame;
        TimePoint since;
    };

    void pad(Frame& frame) const;
    Frame make_dummy();
    void equalize(std::vector<Frame>& frames) const;

    ShaperConfig config_;
    std::mt19937_64 rng_;
    std::unique_ptr<Padder> padder_;
    std::unique_ptr<Scheduler> scheduler_;
    std::unique_ptr<DummyGenerator> dummy_;
    std::deque<Queued> queue_;
    DummySizer sizer_;
    Metrics metrics_;
};

}
