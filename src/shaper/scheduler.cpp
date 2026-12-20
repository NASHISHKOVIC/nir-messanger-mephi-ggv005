#include "nir/scheduler.hpp"

#include <algorithm>

namespace nir {

std::optional<TimePoint> ImmediateScheduler::next_deadline(bool has_queued) const {
    if (!has_queued) {
        return std::nullopt;
    }
    return TimePoint::min();
}

Release ImmediateScheduler::release(TimePoint now, std::size_t queued) {
    (void)now;
    return {queued, false};
}

TickScheduler::TickScheduler(TimePoint start, Duration period, std::size_t per_tick, bool idle_ticks)
    : start_(start), period_(period), per_tick_(per_tick), idle_ticks_(idle_ticks), next_(start + period) {}

TimePoint TickScheduler::boundary_at_or_after(TimePoint t) const {
    if (t <= start_) {
        return start_;
    }
    const auto ticks = (t - start_) / period_;
    TimePoint boundary = start_ + ticks * period_;
    if (boundary < t) {
        boundary += period_;
    }
    return boundary;
}

void TickScheduler::wake(TimePoint now) {
    if (!idle_ticks_) {
        next_ = boundary_at_or_after(now);
    }
}

std::optional<TimePoint> TickScheduler::next_deadline(bool has_queued) const {
    if (has_queued || idle_ticks_) {
        return next_;
    }
    return std::nullopt;
}

Release TickScheduler::release(TimePoint now, std::size_t queued) {
    if (now < next_) {
        return {};
    }
    const auto ticks = (now - start_) / period_;
    next_ = start_ + (ticks + 1) * period_;
    const std::size_t frames = per_tick_ == 0 ? queued : std::min(per_tick_, queued);
    return {frames, true};
}

}
