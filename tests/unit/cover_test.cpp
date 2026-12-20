#include <gtest/gtest.h>

#include <algorithm>

#include "nir/cover.hpp"

using namespace std::chrono_literals;

TEST(Cover, IntervalForRate) {
    EXPECT_EQ(nir::interval_for_rate(5.0), std::chrono::duration_cast<nir::Duration>(200ms));
    EXPECT_EQ(nir::interval_for_rate(1.0), std::chrono::duration_cast<nir::Duration>(1s));
}

TEST(Cover, NoDummyNeverFires) {
    nir::NoDummy dummy;
    EXPECT_FALSE(dummy.next_deadline().has_value());
    EXPECT_FALSE(dummy.due(nir::Clock::now()));
    EXPECT_FALSE(dummy.fills_ticks());
}

TEST(Cover, ConstantRate) {
    const nir::TimePoint start{};
    nir::ConstantDummy dummy(start, 10.0);
    EXPECT_EQ(dummy.next_deadline(), start + 100ms);
    EXPECT_FALSE(dummy.due(start + 50ms));
    EXPECT_TRUE(dummy.due(start + 100ms));
    EXPECT_FALSE(dummy.due(start + 150ms));
    EXPECT_TRUE(dummy.due(start + 350ms));
    EXPECT_EQ(dummy.next_deadline(), start + 400ms);
}

TEST(Cover, PoissonAverageRate) {
    std::mt19937_64 rng(42);
    const nir::TimePoint start{};
    nir::PoissonDummy dummy(start, 5.0, rng);

    int fired = 0;
    for (nir::TimePoint t = start; t < start + 1000s; t += 1ms) {
        if (dummy.due(t)) {
            ++fired;
        }
    }
    EXPECT_NEAR(fired, 5000, 300);
}

TEST(Cover, PoissonIsReproducible) {
    std::mt19937_64 a(7);
    std::mt19937_64 b(7);
    const nir::TimePoint start{};
    nir::PoissonDummy first(start, 5.0, a);
    nir::PoissonDummy second(start, 5.0, b);
    EXPECT_EQ(first.next_deadline(), second.next_deadline());
}

TEST(Cover, TickFill) {
    nir::TickFillDummy dummy;
    EXPECT_TRUE(dummy.fills_ticks());
    EXPECT_FALSE(dummy.next_deadline().has_value());
}

TEST(DummySizer, DefaultSize) {
    nir::DummySizer sizer;
    std::mt19937_64 rng(1);
    EXPECT_EQ(sizer.sample(rng), nir::DummySizer::kDefaultSize);
}

TEST(DummySizer, SamplesFromHistory) {
    nir::DummySizer sizer;
    sizer.observe(10);
    sizer.observe(200);
    std::mt19937_64 rng(1);
    for (int i = 0; i < 100; ++i) {
        const std::size_t size = sizer.sample(rng);
        EXPECT_TRUE(size == 10 || size == 200);
    }
}

TEST(DummySizer, KeepsOnlyRecentHistory) {
    nir::DummySizer sizer;
    for (std::size_t i = 0; i < nir::DummySizer::kHistory; ++i) {
        sizer.observe(1);
    }
    for (std::size_t i = 0; i < nir::DummySizer::kHistory; ++i) {
        sizer.observe(2);
    }
    std::mt19937_64 rng(3);
    for (int i = 0; i < 100; ++i) {
        EXPECT_EQ(sizer.sample(rng), 2u);
    }
}
