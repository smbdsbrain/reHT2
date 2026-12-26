#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace reht2::base {

struct ByteView {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
};

enum class ReadError {
    none,
    invalid_buffer,
    end_of_range,
    zero_stride,
    size_overflow
};

// The caller owns the bytes and must keep them alive for all child readers.
// A failed operation leaves the cursor in place. The next success clears error().
class Reader {
public:
    explicit Reader(ByteView bytes) noexcept;

    [[nodiscard]] std::size_t offset() const noexcept { return origin_ + position_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return view_.size - position_; }
    [[nodiscard]] ReadError error() const noexcept { return error_; }

    [[nodiscard]] std::optional<ByteView> bytes(std::uint64_t length) noexcept;
    [[nodiscard]] std::optional<Reader> subreader(std::uint64_t length) noexcept;
    [[nodiscard]] std::optional<Reader> table(std::uint64_t count, std::uint64_t stride) noexcept;

    [[nodiscard]] std::optional<std::uint8_t> u8() noexcept;
    [[nodiscard]] std::optional<std::uint16_t> u16_le() noexcept;
    [[nodiscard]] std::optional<std::uint32_t> u32_le() noexcept;
    [[nodiscard]] std::optional<std::uint64_t> u64_le() noexcept;
    [[nodiscard]] std::optional<float> f32_le() noexcept;
    [[nodiscard]] std::optional<double> f64_le() noexcept;

private:
    template<class UInt> std::optional<UInt> unsigned_le() noexcept;

    ByteView view_;
    std::size_t origin_ = 0;
    std::size_t position_ = 0;
    ReadError error_ = ReadError::none;
};

} // namespace reht2::base
