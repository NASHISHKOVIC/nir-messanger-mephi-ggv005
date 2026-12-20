#include <gtest/gtest.h>

#include <stdexcept>

#include "nir/config.hpp"
#include "nir/shaper.hpp"

using namespace std::chrono_literals;

namespace {

nir::Frame text_frame(std::size_t size, std::uint32_t id = 1) {
    nir::Frame frame;
    frame.type = nir::FrameType::Text;
    frame.flags = nir::kFlagLast;
    frame.msg_id = id;
    frame.payload.assign(size, 'x');
    return frame;
}

nir::ShaperConfig config_for(std::string_view text) {
    auto config = nir::Config::parse(text);
    EXPECT_TRUE(config.has_value());
    auto shaper = nir::shaper_config_from(*config);
    EXPECT_TRUE(shaper.has_value()) << shaper.error();
    return *shaper;
}

}

TEST(ShaperConfig, Defaults) {
    const auto m0 = config_for("mode = M0");
    EXPECT_EQ(m0.padder, nir::PadderKind::None);
    EXPECT_EQ(m0.tick.count(), 0);
    EXPECT_EQ(m0.dummy, nir::DummyKind::None);

    const auto m1 = config_for("mode = M1");
    EXPECT_EQ(m1.padder, nir::PadderKind::Block);
    EXPECT_EQ(m1.block, 512u);

    const auto m2 = config_for("mode = M2");
    EXPECT_EQ(m2.tick, 100ms);

    const auto m3 = config_for("mode = M3");
    EXPECT_EQ(m3.dummy, nir::DummyKind::Poisson);
    EXPECT_DOUBLE_EQ(m3.rate, 5.0);

    const auto m4 = config_for("mode = M4");
    EXPECT_EQ(m4.padder, nir::PadderKind::Max);
    EXPECT_EQ(m4.tick, 100ms);
    EXPECT_EQ(m4.per_tick, 5u);
    EXPECT_EQ(m4.dummy, nir::DummyKind::Fill);
}

TEST(ShaperConfig, Overrides) {
    const auto c = config_for("mode = M1\nB = 256\npadder = padme\nseed = 9");
    EXPECT_EQ(c.block, 256u);
    EXPECT_EQ(c.padder, nir::PadderKind::Padme);
    EXPECT_EQ(c.seed, 9u);
}

TEST(ShaperConfig, Errors) {
    for (const char* text : {"mode = M9", "mode = M1\nB = 0", "mode = M2\nT = -1", "mode = M3\nlambda = 0",
                             "mode = M0\npadder = big", "mode = M0\ndummy = fill", "mode = M2\nT = abc"}) {
        auto config = nir::Config::parse(text);
        ASSERT_TRUE(config.has_value());
        EXPECT_FALSE(nir::shaper_config_from(*config).has_value()) << text;
    }
}

TEST(Shaper, M0PassesThrough) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M0), start);
    shaper.enqueue(text_frame(5), start);
    shaper.enqueue(text_frame(7, 2), start);

    const auto out = shaper.poll_due(start);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].padding, 0u);
    EXPECT_EQ(out[1].size(), nir::kHeaderSize + 7);
    EXPECT_EQ(shaper.queued(), 0u);
    EXPECT_FALSE(shaper.next_deadline().has_value());
    EXPECT_EQ(shaper.metrics().real_frames, 2u);
    EXPECT_EQ(shaper.metrics().padding_bytes, 0u);
}

TEST(Shaper, M1PadsToBlock) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M1), start);
    shaper.enqueue(text_frame(5), start);
    shaper.enqueue(text_frame(600, 2), start);

    const auto out = shaper.poll_due(start);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].size(), 512u);
    EXPECT_EQ(out[1].size(), 1024u);
    EXPECT_EQ(nir::encode(out[0]).size(), 512u);
}

TEST(Shaper, M2WaitsForTick) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M2), start);
    shaper.enqueue(text_frame(5), start + 30ms);

    EXPECT_EQ(shaper.next_deadline(), start + 100ms);
    EXPECT_TRUE(shaper.poll_due(start + 60ms).empty());
    const auto out = shaper.poll_due(start + 100ms);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_NEAR(shaper.metrics().delay_avg_ms(), 70.0, 0.001);
    EXPECT_FALSE(shaper.next_deadline().has_value());
}

TEST(Shaper, M3SendsDummiesWhenIdle) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M3), start);

    std::size_t dummies = 0;
    for (nir::TimePoint t = start; t < start + 100s; t += 1ms) {
        for (const nir::Frame& f : shaper.poll_due(t)) {
            EXPECT_EQ(f.type, nir::FrameType::Dummy);
            ++dummies;
        }
    }
    EXPECT_NEAR(static_cast<double>(dummies), 500.0, 80.0);
    EXPECT_EQ(shaper.metrics().dummy_frames, dummies);
    EXPECT_EQ(shaper.metrics().real_frames, 0u);
}

TEST(Shaper, M3DummyUsesRealSizes) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M3), start);
    shaper.enqueue(text_frame(333), start);
    ASSERT_EQ(shaper.poll_due(start).size(), 1u);

    for (nir::TimePoint t = start; t < start + 20s; t += 1ms) {
        for (const nir::Frame& f : shaper.poll_due(t)) {
            EXPECT_EQ(f.payload.size(), 333u);
        }
    }
}

TEST(Shaper, M4ConstantShape) {
    const nir::TimePoint start{};
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M4), start);
    for (std::uint32_t i = 0; i < 7; ++i) {
        shaper.enqueue(text_frame(10 + i, i), start + 1ms);
    }

    EXPECT_EQ(shaper.next_deadline(), start + 100ms);
    const auto first = shaper.poll_due(start + 100ms);
    ASSERT_EQ(first.size(), 5u);
    for (const nir::Frame& f : first) {
        EXPECT_EQ(f.size(), nir::kMaxFrameSize);
        EXPECT_NE(f.type, nir::FrameType::Dummy);
    }

    const auto second = shaper.poll_due(start + 200ms);
    ASSERT_EQ(second.size(), 5u);
    int real = 0;
    for (const nir::Frame& f : second) {
        EXPECT_EQ(f.size(), nir::kMaxFrameSize);
        real += f.type != nir::FrameType::Dummy;
    }
    EXPECT_EQ(real, 2);

    const auto idle = shaper.poll_due(start + 300ms);
    ASSERT_EQ(idle.size(), 5u);
    EXPECT_EQ(shaper.metrics().real_frames, 7u);
    EXPECT_EQ(shaper.metrics().dummy_frames, 8u);
    EXPECT_EQ(shaper.metrics().wire_bytes(), 15 * (nir::kMaxFrameSize + nir::kTlsOverhead));
}

TEST(Shaper, M4EqualizesWithoutMaxPadding) {
    const nir::TimePoint start{};
    auto config = nir::defaults_for(nir::Mode::M4);
    config.padder = nir::PadderKind::None;
    nir::Shaper shaper(config, start);
    shaper.enqueue(text_frame(10), start);
    shaper.enqueue(text_frame(300, 2), start);

    const auto out = shaper.poll_due(start + 100ms);
    ASSERT_EQ(out.size(), 5u);
    for (const nir::Frame& f : out) {
        EXPECT_EQ(f.size(), nir::kHeaderSize + 300);
    }
}

TEST(Shaper, RejectsOversizedPayload) {
    nir::Shaper shaper(nir::defaults_for(nir::Mode::M0), nir::TimePoint{});
    EXPECT_THROW(shaper.enqueue(text_frame(nir::kMaxPayload + 1), nir::TimePoint{}), std::length_error);
}

TEST(Metrics, Overhead) {
    nir::Metrics m;
    nir::Frame real = text_frame(100);
    real.padding = 50;
    m.add_real(real, 10.0);
    nir::Frame dummy;
    dummy.type = nir::FrameType::Dummy;
    dummy.payload.assign(34, 0);
    m.add_dummy(dummy);

    EXPECT_EQ(m.payload_bytes, 100u);
    EXPECT_EQ(m.padding_bytes, 50u);
    EXPECT_EQ(m.wire_bytes(), (16 + 150 + 22) + (16 + 34 + 22));
    EXPECT_NEAR(m.overhead_percent(), (260.0 - 100.0) / 100.0 * 100.0, 0.001);
    EXPECT_DOUBLE_EQ(m.delay_avg_ms(), 10.0);
}
