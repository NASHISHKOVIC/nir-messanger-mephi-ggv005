#include <gtest/gtest.h>

#include "nir/scheduler.hpp"

using namespace std::chrono_literals;

TEST(ImmediateScheduler, ReleasesEverything) {
    nir::ImmediateScheduler scheduler;
    const nir::TimePoint now = nir::Clock::now();
    EXPECT_FALSE(scheduler.next_deadline(false).has_value());
    ASSERT_TRUE(scheduler.next_deadline(true).has_value());
    EXPECT_LE(*scheduler.next_deadline(true), now);

    const nir::Release release = scheduler.release(now, 7);
    EXPECT_EQ(release.frames, 7u);
    EXPECT_FALSE(release.tick);
}

TEST(TickScheduler, Boundaries) {
    const nir::TimePoint start{};
    nir::TickScheduler scheduler(start, 100ms, 0, false);
    EXPECT_EQ(scheduler.boundary_at_or_after(start), start);
    EXPECT_EQ(scheduler.boundary_at_or_after(start + 1ms), start + 100ms);
    EXPECT_EQ(scheduler.boundary_at_or_after(start + 100ms), start + 100ms);
    EXPECT_EQ(scheduler.boundary_at_or_after(start + 250ms), start + 300ms);
}

TEST(TickScheduler, WaitsForTick) {
    const nir::TimePoint start{};
    nir::TickScheduler scheduler(start, 100ms, 0, false);
    scheduler.wake(start + 30ms);
    EXPECT_EQ(scheduler.next_deadline(true), start + 100ms);
    EXPECT_FALSE(scheduler.next_deadline(false).has_value());

    EXPECT_EQ(scheduler.release(start + 50ms, 3).frames, 0u);
    const nir::Release release = scheduler.release(start + 100ms, 3);
    EXPECT_EQ(release.frames, 3u);
    EXPECT_TRUE(release.tick);
    EXPECT_EQ(scheduler.next_deadline(true), start + 200ms);
}

TEST(TickScheduler, LimitsFramesPerTick) {
    const nir::TimePoint start{};
    nir::TickScheduler scheduler(start, 100ms, 5, true);
    const nir::Release release = scheduler.release(start + 100ms, 12);
    EXPECT_EQ(release.frames, 5u);
    EXPECT_EQ(scheduler.per_tick(), 5u);
}

TEST(TickScheduler, IdleTicksAlwaysHaveDeadline) {
    const nir::TimePoint start{};
    nir::TickScheduler scheduler(start, 100ms, 5, true);
    EXPECT_EQ(scheduler.next_deadline(false), start + 100ms);
    const nir::Release release = scheduler.release(start + 100ms, 0);
    EXPECT_TRUE(release.tick);
    EXPECT_EQ(release.frames, 0u);
    EXPECT_EQ(scheduler.next_deadline(false), start + 200ms);
}

TEST(TickScheduler, SkipsMissedTicks) {
    const nir::TimePoint start{};
    nir::TickScheduler scheduler(start, 100ms, 0, true);
    EXPECT_TRUE(scheduler.release(start + 750ms, 1).tick);
    EXPECT_EQ(scheduler.next_deadline(true), start + 800ms);
}
