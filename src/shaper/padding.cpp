#include "nir/padding.hpp"

#include <algorithm>
#include <bit>

#include "nir/frame.hpp"

namespace nir {

std::size_t padme(std::size_t length) {
    if (length < 2) {
        return length;
    }
    const std::size_t exponent = static_cast<std::size_t>(std::bit_width(length)) - 1;
    const std::size_t exponent_bits = static_cast<std::size_t>(std::bit_width(exponent));
    const std::size_t last_bits = exponent - exponent_bits;
    const std::size_t mask = (std::size_t{1} << last_bits) - 1;
    return (length + mask) & ~mask;
}

std::size_t BlockPadding::target_size(std::size_t frame_size) const {
    const std::size_t blocks = (frame_size + block_ - 1) / block_;
    return std::max(frame_size, std::min(blocks * block_, kMaxFrameSize));
}

std::size_t PadmePadding::target_size(std::size_t frame_size) const {
    return std::max(frame_size, std::min(padme(frame_size), kMaxFrameSize));
}

std::size_t MaxPadding::target_size(std::size_t frame_size) const {
    return std::max(frame_size, kMaxFrameSize);
}

std::unique_ptr<Padder> make_padder(PadderKind kind, std::size_t block) {
    switch (kind) {
    case PadderKind::Block: return std::make_unique<BlockPadding>(block);
    case PadderKind::Padme: return std::make_unique<PadmePadding>();
    case PadderKind::Max: return std::make_unique<MaxPadding>();
    case PadderKind::None: break;
    }
    return std::make_unique<NoPadding>();
}

}
