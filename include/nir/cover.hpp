#pragma once

#include <cstddef>
#include <optional>
#include <random>
#include <vector>

#include "nir/scheduler.hpp"

namespace nir {

enum class DummyKind { None, Constant, Poisson, Fill };

Duration interval_for_rate(double rate);

class DummyGenerator {
public:
    virtual ~DummyGenerator() = default;
    virtual std::optional<TimePoint> next_deadline() const { return std::nullopt; }
    virtual bool due(TimePoint now) {
        (void)now;
        return false;
    }
    virtual bool fills_ticks() const { return false; }
};

class NoDummy : public DummyGenerator {};

class ConstantDummy : public DummyGenerator {
public:
    ConstantDummy(TimePoint start, double rate);
    std::optional<TimePoint> next_deadline() const override { return next_; }
    bool due(TimePoint now) override;

private:
    Duration period_;
    TimePoint next_;
};

class PoissonDummy : public DummyGenerator {
public:
    PoissonDummy(TimePoint start, double rate, std::mt19937_64& rng);
    std::optional<TimePoint> next_deadline() const override { return next_; }
    bool due(TimePoint now) override;

private:
    Duration draw();

    std::exponential_distribution<double> interval_;
    std::mt19937_64& rng_;
    TimePoint next_;
};

class TickFillDummy : public DummyGenerator {
public:
    bool fills_ticks() const override { return true; }
};

class DummySizer {
public:
    void observe(std::size_t payload_size);
    std::size_t sample(std::mt19937_64& rng) const;

    static constexpr std::size_t kHistory = 512;
    static constexpr std::size_t kDefaultSize = 64;

private:
    std::vector<std::size_t> sizes_;
    std::size_t next_slot_ = 0;
};

}
