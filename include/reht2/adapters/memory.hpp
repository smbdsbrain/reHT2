#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/ports/input.hpp>
#include <reht2/ports/source.hpp>

#include <string_view>

namespace reht2::adapters {

// Both adapters borrow their storage. No copy or allocation is required.
class MemorySource final : public ports::IByteSource {
public:
    explicit MemorySource(base::ByteView bytes) noexcept : bytes_(bytes) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return bytes_.size; }
    [[nodiscard]] ports::Transfer read_at(std::uint64_t offset, std::uint8_t* dst,
                                          std::size_t length) const noexcept override;

private:
    base::ByteView bytes_;
};

class MemoryInput final : public ports::IInput {
public:
    explicit MemoryInput(std::string_view buttons) noexcept : buttons_(buttons) {}
    [[nodiscard]] ports::Sample sample(std::uint64_t tick) const noexcept override;

private:
    std::string_view buttons_;
};

} // namespace reht2::adapters
