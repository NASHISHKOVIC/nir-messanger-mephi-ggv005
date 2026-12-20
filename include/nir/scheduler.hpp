#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

namespace nir {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using Duration = Clock::duration;

struct Release {
    std::size_t frames = 0;
    bool tick = false;
};

class Scheduler {
public:
    virtual ~Scheduler() = default;
    virtual void wake(TimePoint now) { (void)now; }
    virtual std::optional<TimePoint> next_deadline(bool has_queued) const = 0;
    virtual Release release(TimePoint now, std::size_t queued) = 0;
    virtual std::size_t per_tick() const { return 0; }
};

class ImmediateScheduler : public Scheduler {
public:
    std::optional<TimePoint> next_deadline(bool has_queued) const override;
    Release release(TimePoint now, std::size_t queued) override;
};

class TickScheduler : public Scheduler {
public:
    TickScheduler(TimePoint start, Duration period, std::size_t per_tick, bool idle_ticks);

    void wake(TimePoint now) override;
    std::optional<TimePoint> next_deadline(bool has_queued) const override;
    Release release(TimePoint now, std::size_t queued) override;
    std::size_t per_tick() const override { return per_tick_; }

    TimePoint boundary_at_or_after(TimePoint t) const;

private:
    TimePoint start_;
    Duration period_;
    std::size_t per_tick_;
    bool idle_ticks_;
    TimePoint next_;
};

}
