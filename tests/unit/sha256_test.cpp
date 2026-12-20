#include <gtest/gtest.h>

#include "nir/frame.hpp"
#include "nir/sha256.hpp"

TEST(Sha256, Abc) {
    const auto data = nir::to_bytes("abc");
    EXPECT_EQ(nir::to_hex(nir::sha256(data)),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(Sha256, Empty) {
    EXPECT_EQ(nir::to_hex(nir::sha256({})),
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Sha256, MillionA) {
    const std::vector<std::uint8_t> data(1'000'000, 'a');
    EXPECT_EQ(nir::to_hex(nir::sha256(data)),
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(Sha256, Hex) {
    const std::vector<std::uint8_t> bytes{0x00, 0x0f, 0xa5, 0xff};
    EXPECT_EQ(nir::to_hex(bytes), "000fa5ff");
}
