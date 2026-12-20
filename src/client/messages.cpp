#include "messages.hpp"

#include <algorithm>

namespace nir::client {

namespace {

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    put_u32(out, static_cast<std::uint32_t>(value >> 32));
    put_u32(out, static_cast<std::uint32_t>(value));
}

std::uint64_t get_u64(const std::uint8_t* p) {
    return (std::uint64_t{get_u32(p)} << 32) | get_u32(p + 4);
}

Frame make_frame(FrameType type, std::uint32_t msg_id, std::vector<std::uint8_t> payload) {
    Frame frame;
    frame.type = type;
    frame.flags = kFlagLast;
    frame.msg_id = msg_id;
    frame.payload = std::move(payload);
    return frame;
}

}

Frame make_hello(std::string_view name) {
    return make_frame(FrameType::Hello, 0, to_bytes(name.substr(0, 64)));
}

Frame make_text(std::uint32_t msg_id, std::string_view text) {
    return make_frame(FrameType::Text, msg_id, to_bytes(text.substr(0, kMaxPayload)));
}

Frame make_typing(std::uint32_t msg_id) {
    return make_frame(FrameType::Typing, msg_id, {});
}

Frame make_read(std::uint32_t msg_id, std::uint32_t read_id) {
    std::vector<std::uint8_t> payload;
    put_u32(payload, read_id);
    return make_frame(FrameType::Read, msg_id, std::move(payload));
}

std::vector<Frame> make_file(FrameType type, std::uint32_t msg_id, std::span<const std::uint8_t> data,
                             std::size_t max_payload) {
    std::vector<std::uint8_t> stream;
    stream.reserve(kFileHeaderSize + data.size());
    put_u64(stream, data.size());
    const Digest digest = sha256(data);
    stream.insert(stream.end(), digest.begin(), digest.end());
    stream.insert(stream.end(), data.begin(), data.end());

    std::vector<Frame> frames;
    std::uint16_t seq = 0;
    for (std::size_t offset = 0; offset < stream.size(); offset += max_payload) {
        const std::size_t end = std::min(stream.size(), offset + max_payload);
        Frame frame;
        frame.type = type;
        frame.msg_id = msg_id;
        frame.seq = seq++;
        frame.payload.assign(stream.begin() + static_cast<std::ptrdiff_t>(offset),
                             stream.begin() + static_cast<std::ptrdiff_t>(end));
        frame.flags = end == stream.size() ? kFlagLast : 0;
        frames.push_back(std::move(frame));
    }
    return frames;
}

std::vector<std::size_t> voice_frame_sizes(std::size_t frames, std::mt19937_64& rng) {
    std::uniform_int_distribution<std::size_t> size(kVoiceMinFrame, kVoiceMaxFrame);
    std::vector<std::size_t> sizes(frames);
    for (auto& s : sizes) {
        s = size(rng);
    }
    return sizes;
}

Frame make_voice_frame(std::uint32_t msg_id, std::uint16_t seq, std::size_t size, bool last,
                       std::mt19937_64& rng) {
    std::uniform_int_distribution<int> byte(0, 255);
    std::vector<std::uint8_t> payload(size);
    for (auto& b : payload) {
        b = static_cast<std::uint8_t>(byte(rng));
    }
    Frame frame = make_frame(FrameType::Voice, msg_id, std::move(payload));
    frame.seq = seq;
    frame.flags = last ? kFlagLast : 0;
    return frame;
}

std::optional<Received> Assembler::feed(const Frame& frame) {
    Received r;
    r.msg_id = frame.msg_id;
    r.frames = 1;

    switch (frame.type) {
    case FrameType::Text:
        r.kind = Received::Kind::Text;
        r.text = to_text(frame.payload);
        return r;
    case FrameType::Typing:
        r.kind = Received::Kind::Typing;
        return r;
    case FrameType::Read:
        if (frame.payload.size() != 4) {
            return std::nullopt;
        }
        r.kind = Received::Kind::Read;
        r.read_id = get_u32(frame.payload.data());
        return r;
    case FrameType::Photo:
    case FrameType::File: {
        Partial& partial = files_[frame.msg_id];
        partial.bytes.insert(partial.bytes.end(), frame.payload.begin(), frame.payload.end());
        ++partial.frames;
        if (!frame.last()) {
            return std::nullopt;
        }
        Partial done = std::move(partial);
        files_.erase(frame.msg_id);
        return finish_file(frame.type, frame.msg_id, std::move(done));
    }
    case FrameType::Voice: {
        Partial& partial = voices_[frame.msg_id];
        partial.bytes.insert(partial.bytes.end(), frame.payload.begin(), frame.payload.end());
        ++partial.frames;
        if (!frame.last()) {
            return std::nullopt;
        }
        r.kind = Received::Kind::Voice;
        r.frames = partial.frames;
        r.data = std::move(partial.bytes);
        voices_.erase(frame.msg_id);
        return r;
    }
    case FrameType::Hello:
    case FrameType::Dummy:
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<Received> Assembler::finish_file(FrameType type, std::uint32_t msg_id, Partial&& partial) {
    Received r;
    r.kind = type == FrameType::Photo ? Received::Kind::Photo : Received::Kind::File;
    r.msg_id = msg_id;
    r.frames = partial.frames;

    if (partial.bytes.size() < kFileHeaderSize) {
        r.intact = false;
        return r;
    }
    const std::uint64_t size = get_u64(partial.bytes.data());
    Digest expected{};
    std::copy_n(partial.bytes.begin() + 8, expected.size(), expected.begin());
    r.data.assign(partial.bytes.begin() + kFileHeaderSize, partial.bytes.end());
    r.intact = r.data.size() == size && sha256(r.data) == expected;
    return r;
}

}
