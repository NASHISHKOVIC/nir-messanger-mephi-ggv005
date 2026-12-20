#include <gtest/gtest.h>

#include "nir/frame.hpp"

namespace {

nir::Frame sample_frame() {
    nir::Frame frame;
    frame.type = nir::FrameType::Photo;
    frame.flags = nir::kFlagLast;
    frame.msg_id = 0x01020304;
    frame.seq = 0x0506;
    frame.payload = nir::to_bytes("привет");
    frame.padding = 10;
    return frame;
}

}

TEST(Frame, HeaderLayout) {
    const nir::Frame frame = sample_frame();
    const auto bytes = nir::encode(frame);

    ASSERT_EQ(bytes.size(), frame.size());
    EXPECT_EQ(bytes[0], 0x04);
    EXPECT_EQ(bytes[1], nir::kFlagLast);
    EXPECT_EQ(nir::get_u32(bytes.data() + 2), frame.payload.size() + 10);
    EXPECT_EQ(nir::get_u32(bytes.data() + 6), frame.payload.size());
    EXPECT_EQ(nir::get_u32(bytes.data() + 10), 0x01020304u);
    EXPECT_EQ(bytes[14], 0x05);
    EXPECT_EQ(bytes[15], 0x06);
    for (std::size_t i = nir::kHeaderSize + frame.payload.size(); i < bytes.size(); ++i) {
        EXPECT_EQ(bytes[i], 0);
    }
}

TEST(Frame, RoundTrip) {
    const nir::Frame original = sample_frame();
    nir::FrameReader reader;
    reader.append(nir::encode(original));

    auto result = reader.next();
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->has_value());
    const nir::Frame& decoded = **result;
    EXPECT_EQ(decoded.type, original.type);
    EXPECT_TRUE(decoded.last());
    EXPECT_EQ(decoded.msg_id, original.msg_id);
    EXPECT_EQ(decoded.seq, original.seq);
    EXPECT_EQ(decoded.payload, original.payload);
    EXPECT_EQ(decoded.padding, original.padding);
    EXPECT_EQ(reader.buffered(), 0u);
}

TEST(Frame, ByteByByte) {
    nir::Frame first = sample_frame();
    nir::Frame second;
    second.type = nir::FrameType::Text;
    second.msg_id = 7;
    second.payload = nir::to_bytes("второй");

    auto bytes = nir::encode(first);
    const auto more = nir::encode(second);
    bytes.insert(bytes.end(), more.begin(), more.end());

    nir::FrameReader reader;
    std::vector<nir::Frame> frames;
    for (std::uint8_t b : bytes) {
        reader.append(std::span(&b, 1));
        auto result = reader.next();
        ASSERT_TRUE(result.has_value());
        if (*result) {
            frames.push_back(std::move(**result));
        }
    }
    ASSERT_EQ(frames.size(), 2u);
    EXPECT_EQ(nir::to_text(frames[0].payload), "привет");
    EXPECT_EQ(nir::to_text(frames[1].payload), "второй");
}

TEST(Frame, MaxSize) {
    nir::Frame frame;
    frame.payload.assign(nir::kMaxPayload, 0xAB);
    EXPECT_EQ(frame.size(), nir::kMaxFrameSize);

    nir::FrameReader reader;
    reader.append(nir::encode(frame));
    auto result = reader.next();
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->has_value());
    EXPECT_EQ((*result)->payload.size(), nir::kMaxPayload);
}

TEST(Frame, RejectsUnknownType) {
    auto bytes = nir::encode(sample_frame());
    bytes[0] = 0x42;
    nir::FrameReader reader;
    reader.append(bytes);
    EXPECT_FALSE(reader.next().has_value());
}

TEST(Frame, RejectsOversizedBody) {
    auto bytes = nir::encode(sample_frame());
    bytes[2] = 0x00;
    bytes[3] = 0x01;
    bytes[4] = 0x00;
    bytes[5] = 0x00;
    nir::FrameReader reader;
    reader.append(bytes);
    EXPECT_FALSE(reader.next().has_value());
}

TEST(Frame, RejectsPayloadLongerThanBody) {
    auto bytes = nir::encode(sample_frame());
    bytes[9] = static_cast<std::uint8_t>(bytes[9] + 100);
    nir::FrameReader reader;
    reader.append(bytes);
    EXPECT_FALSE(reader.next().has_value());
}

TEST(Frame, IncompleteHeaderWaits) {
    const auto bytes = nir::encode(sample_frame());
    nir::FrameReader reader;
    reader.append(std::span(bytes.data(), 5));
    auto result = reader.next();
    ASSERT_TRUE(result.has_value());
    EXPECT_FALSE(result->has_value());
}

TEST(Frame, TypeNames) {
    EXPECT_EQ(nir::type_name(nir::FrameType::Hello), "HELLO");
    EXPECT_EQ(nir::type_name(nir::FrameType::Dummy), "DUMMY");
    EXPECT_TRUE(nir::is_known_type(0x7F));
    EXPECT_FALSE(nir::is_known_type(0x00));
    EXPECT_FALSE(nir::is_known_type(0x08));
}
