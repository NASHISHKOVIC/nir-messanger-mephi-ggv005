#include "nir/shaper.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace nir {

namespace {

std::expected<Mode, std::string> parse_mode(const std::string& text) {
    if (text == "M0") return Mode::M0;
    if (text == "M1") return Mode::M1;
    if (text == "M2") return Mode::M2;
    if (text == "M3") return Mode::M3;
    if (text == "M4") return Mode::M4;
    return std::unexpected("mode: ожидается M0–M4, получено «" + text + "»");
}

std::expected<PadderKind, std::string> parse_padder(const std::string& text) {
    if (text == "none") return PadderKind::None;
    if (text == "block") return PadderKind::Block;
    if (text == "padme") return PadderKind::Padme;
    if (text == "max") return PadderKind::Max;
    return std::unexpected("padder: ожидается none, block, padme или max, получено «" + text + "»");
}

std::expected<DummyKind, std::string> parse_dummy(const std::string& text) {
    if (text == "none") return DummyKind::None;
    if (text == "constant") return DummyKind::Constant;
    if (text == "poisson") return DummyKind::Poisson;
    if (text == "fill") return DummyKind::Fill;
    return std::unexpected("dummy: ожидается none, constant, poisson или fill, получено «" + text + "»");
}

std::string_view padder_name(PadderKind kind) {
    switch (kind) {
    case PadderKind::None: return "none";
    case PadderKind::Block: return "block";
    case PadderKind::Padme: return "padme";
    case PadderKind::Max: return "max";
    }
    return "?";
}

std::string_view dummy_name(DummyKind kind) {
    switch (kind) {
    case DummyKind::None: return "none";
    case DummyKind::Constant: return "constant";
    case DummyKind::Poisson: return "poisson";
    case DummyKind::Fill: return "fill";
    }
    return "?";
}

double to_ms(Duration d) {
    return std::chrono::duration<double, std::milli>(d).count();
}

}

std::string_view mode_name(Mode mode) {
    switch (mode) {
    case Mode::M0: return "M0";
    case Mode::M1: return "M1";
    case Mode::M2: return "M2";
    case Mode::M3: return "M3";
    case Mode::M4: return "M4";
    }
    return "?";
}

ShaperConfig defaults_for(Mode mode) {
    ShaperConfig config;
    config.mode = mode;
    switch (mode) {
    case Mode::M0:
        break;
    case Mode::M1:
        config.padder = PadderKind::Block;
        break;
    case Mode::M2:
        config.tick = std::chrono::milliseconds{100};
        break;
    case Mode::M3:
        config.dummy = DummyKind::Poisson;
        break;
    case Mode::M4:
        config.padder = PadderKind::Max;
        config.tick = std::chrono::milliseconds{100};
        config.per_tick = 5;
        config.dummy = DummyKind::Fill;
        break;
    }
    return config;
}

std::expected<ShaperConfig, std::string> shaper_config_from(const Config& source) {
    auto mode = parse_mode(source.get("mode", "M0"));
    if (!mode) {
        return std::unexpected(mode.error());
    }
    ShaperConfig config = defaults_for(*mode);

    if (source.has("padder")) {
        auto padder = parse_padder(source.get("padder"));
        if (!padder) {
            return std::unexpected(padder.error());
        }
        config.padder = *padder;
    }
    if (source.has("dummy")) {
        auto dummy = parse_dummy(source.get("dummy"));
        if (!dummy) {
            return std::unexpected(dummy.error());
        }
        config.dummy = *dummy;
    }

    auto block = source.get_int("B", static_cast<long long>(config.block));
    auto tick = source.get_int("T", config.tick.count());
    auto per_tick = source.get_int("k", static_cast<long long>(config.per_tick));
    auto rate = source.get_double("lambda", config.rate);
    auto seed = source.get_int("seed", static_cast<long long>(config.seed));
    for (const auto* value : {&block, &tick, &per_tick, &seed}) {
        if (!*value) {
            return std::unexpected(value->error());
        }
    }
    if (!rate) {
        return std::unexpected(rate.error());
    }

    if (*block <= 0 || *block > static_cast<long long>(kMaxFrameSize)) {
        return std::unexpected("B: ожидается от 1 до 16384");
    }
    if (*tick < 0 || *tick > 10000) {
        return std::unexpected("T: ожидается от 0 до 10000 мс");
    }
    if (*per_tick < 0 || *per_tick > 1000) {
        return std::unexpected("k: ожидается от 0 до 1000");
    }
    if (*rate <= 0.0 || *rate > 1000.0) {
        return std::unexpected("lambda: ожидается больше 0 и не больше 1000");
    }

    config.block = static_cast<std::size_t>(*block);
    config.tick = std::chrono::milliseconds{*tick};
    config.per_tick = static_cast<std::size_t>(*per_tick);
    config.rate = *rate;
    config.seed = static_cast<std::uint64_t>(*seed);

    if (config.dummy == DummyKind::Fill && (config.tick.count() == 0 || config.per_tick == 0)) {
        return std::unexpected("dummy=fill работает только с T > 0 и k > 0");
    }
    return config;
}

std::string describe(const ShaperConfig& c) {
    return std::format("{}: padder={} B={} T={} мс k={} dummy={} lambda={} seed={}", mode_name(c.mode),
                       padder_name(c.padder), c.block, c.tick.count(), c.per_tick, dummy_name(c.dummy), c.rate,
                       c.seed);
}

Shaper::Shaper(const ShaperConfig& config, TimePoint start)
    : config_(config), rng_(config.seed), padder_(make_padder(config.padder, config.block)) {
    if (config.tick.count() > 0) {
        scheduler_ = std::make_unique<TickScheduler>(start, config.tick, config.per_tick,
                                                     config.dummy == DummyKind::Fill);
    } else {
        scheduler_ = std::make_unique<ImmediateScheduler>();
    }

    switch (config.dummy) {
    case DummyKind::Constant:
        dummy_ = std::make_unique<ConstantDummy>(start, config.rate);
        break;
    case DummyKind::Poisson:
        dummy_ = std::make_unique<PoissonDummy>(start, config.rate, rng_);
        break;
    case DummyKind::Fill:
        dummy_ = std::make_unique<TickFillDummy>();
        break;
    case DummyKind::None:
        dummy_ = std::make_unique<NoDummy>();
        break;
    }
}

void Shaper::enqueue(Frame frame, TimePoint now) {
    if (frame.payload.size() > kMaxPayload) {
        throw std::length_error("нагрузка фрейма больше 16368 байт");
    }
    frame.padding = 0;
    const bool was_empty = queue_.empty();
    queue_.push_back({std::move(frame), now});
    if (was_empty) {
        scheduler_->wake(now);
    }
}

std::optional<TimePoint> Shaper::next_deadline() const {
    std::optional<TimePoint> deadline = scheduler_->next_deadline(!queue_.empty());
    if (auto dummy = dummy_->next_deadline()) {
        if (!deadline || *dummy < *deadline) {
            deadline = dummy;
        }
    }
    return deadline;
}

std::vector<Frame> Shaper::poll_due(TimePoint now) {
    std::vector<Frame> out;
    std::vector<double> delays;
    const Release release = scheduler_->release(now, queue_.size());

    for (std::size_t i = 0; i < release.frames; ++i) {
        Queued item = std::move(queue_.front());
        queue_.pop_front();
        pad(item.frame);
        delays.push_back(to_ms(now - item.since));
        sizer_.observe(item.frame.payload.size());
        out.push_back(std::move(item.frame));
    }

    if (dummy_->fills_ticks()) {
        if (release.tick) {
            while (out.size() < scheduler_->per_tick()) {
                out.push_back(make_dummy());
            }
            equalize(out);
        }
    } else if (dummy_->due(now) && out.empty() && queue_.empty()) {
        out.push_back(make_dummy());
    }

    for (std::size_t i = 0; i < out.size(); ++i) {
        if (i < delays.size()) {
            metrics_.add_real(out[i], delays[i]);
        } else {
            metrics_.add_dummy(out[i]);
        }
    }
    return out;
}

void Shaper::pad(Frame& frame) const {
    frame.padding = 0;
    const std::size_t base = frame.size();
    frame.padding = static_cast<std::uint32_t>(padder_->target_size(base) - base);
}

Frame Shaper::make_dummy() {
    Frame dummy;
    dummy.type = FrameType::Dummy;
    dummy.payload.assign(std::min(sizer_.sample(rng_), kMaxPayload), 0);
    pad(dummy);
    return dummy;
}

void Shaper::equalize(std::vector<Frame>& frames) const {
    std::size_t longest = 0;
    for (const Frame& f : frames) {
        longest = std::max(longest, f.size());
    }
    for (Frame& f : frames) {
        f.padding += static_cast<std::uint32_t>(longest - f.size());
    }
}

}
