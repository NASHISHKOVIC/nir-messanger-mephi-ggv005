#include "nir/cover.hpp"

namespace nir {

Duration interval_for_rate(double rate) {
    return std::chrono::duration_cast<Duration>(std::chrono::duration<double>(1.0 / rate));
}

ConstantDummy::ConstantDummy(TimePoint start, double rate)
    : period_(interval_for_rate(rate)), next_(start + period_) {}

bool ConstantDummy::due(TimePoint now) {
    if (now < next_) {
        return false;
    }
    while (next_ <= now) {
        next_ += period_;
    }
    return true;
}

PoissonDummy::PoissonDummy(TimePoint start, double rate, std::mt19937_64& rng)
    : interval_(rate), rng_(rng), next_(start) {
    next_ = start + draw();
}

Duration PoissonDummy::draw() {
    return std::chrono::duration_cast<Duration>(std::chrono::duration<double>(interval_(rng_)));
}

bool PoissonDummy::due(TimePoint now) {
    if (now < next_) {
        return false;
    }
    next_ = now + draw();
    return true;
}

void DummySizer::observe(std::size_t payload_size) {
    if (sizes_.size() < kHistory) {
        sizes_.push_back(payload_size);
        return;
    }
    sizes_[next_slot_] = payload_size;
    next_slot_ = (next_slot_ + 1) % kHistory;
}

std::size_t DummySizer::sample(std::mt19937_64& rng) const {
    if (sizes_.empty()) {
        return kDefaultSize;
    }
    std::uniform_int_distribution<std::size_t> pick(0, sizes_.size() - 1);
    return sizes_[pick(rng)];
}

}
