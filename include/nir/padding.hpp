#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace nir {

enum class PadderKind { None, Block, Padme, Max };

std::size_t padme(std::size_t length);

class Padder {
public:
    virtual ~Padder() = default;
    virtual std::size_t target_size(std::size_t frame_size) const = 0;
    virtual std::string name() const = 0;
};

class NoPadding : public Padder {
public:
    std::size_t target_size(std::size_t frame_size) const override { return frame_size; }
    std::string name() const override { return "none"; }
};

class BlockPadding : public Padder {
public:
    explicit BlockPadding(std::size_t block) : block_(block) {}
    std::size_t target_size(std::size_t frame_size) const override;
    std::string name() const override { return "block(" + std::to_string(block_) + ")"; }

private:
    std::size_t block_;
};

class PadmePadding : public Padder {
public:
    std::size_t target_size(std::size_t frame_size) const override;
    std::string name() const override { return "padme"; }
};

class MaxPadding : public Padder {
public:
    std::size_t target_size(std::size_t frame_size) const override;
    std::string name() const override { return "max"; }
};

std::unique_ptr<Padder> make_padder(PadderKind kind, std::size_t block);

}
