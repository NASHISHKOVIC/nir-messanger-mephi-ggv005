#include <gtest/gtest.h>

#include "nir/frame.hpp"
#include "nir/padding.hpp"

TEST(Padme, KnownValues) {
    EXPECT_EQ(nir::padme(0), 0u);
    EXPECT_EQ(nir::padme(1), 1u);
    EXPECT_EQ(nir::padme(9), 10u);
    EXPECT_EQ(nir::padme(100), 104u);
    EXPECT_EQ(nir::padme(1000), 1024u);
    EXPECT_EQ(nir::padme(1024), 1024u);
}

TEST(Padme, NeverShrinksAndOverheadBounded) {
    for (std::size_t n = 2; n <= 20000; ++n) {
        const std::size_t padded = nir::padme(n);
        ASSERT_GE(padded, n);
        ASSERT_LE(static_cast<double>(padded - n) / static_cast<double>(n), 0.12) << n;
    }
}

TEST(Padding, None) {
    nir::NoPadding padder;
    EXPECT_EQ(padder.target_size(17), 17u);
}

TEST(Padding, Block) {
    nir::BlockPadding padder(256);
    EXPECT_EQ(padder.target_size(16), 256u);
    EXPECT_EQ(padder.target_size(256), 256u);
    EXPECT_EQ(padder.target_size(257), 512u);
    EXPECT_EQ(padder.target_size(16300), 16384u);
    EXPECT_EQ(padder.name(), "block(256)");
}

TEST(Padding, BlockNeverExceedsMaxFrame) {
    nir::BlockPadding padder(5000);
    EXPECT_EQ(padder.target_size(16000), nir::kMaxFrameSize);
}

TEST(Padding, Padme) {
    nir::PadmePadding padder;
    EXPECT_EQ(padder.target_size(100), 104u);
    EXPECT_EQ(padder.target_size(16383), nir::kMaxFrameSize);
}

TEST(Padding, Max) {
    nir::MaxPadding padder;
    EXPECT_EQ(padder.target_size(16), 16384u);
    EXPECT_EQ(padder.target_size(16384), 16384u);
}

TEST(Padding, Factory) {
    EXPECT_EQ(nir::make_padder(nir::PadderKind::None, 0)->name(), "none");
    EXPECT_EQ(nir::make_padder(nir::PadderKind::Block, 512)->name(), "block(512)");
    EXPECT_EQ(nir::make_padder(nir::PadderKind::Padme, 0)->name(), "padme");
    EXPECT_EQ(nir::make_padder(nir::PadderKind::Max, 0)->name(), "max");
}
