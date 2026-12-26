#include <reht2/base/reader.hpp>

#include <climits>
#include <cstring>
#include <limits>

namespace reht2::base {

static_assert(CHAR_BIT == 8);
static_assert(sizeof(void*) == 4 || sizeof(void*) == 8);
static_assert(sizeof(std::size_t) == 4 || sizeof(std::size_t) == 8);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

Reader::Reader(ByteView bytes) noexcept : view_(bytes) {
    if (!bytes.data && bytes.size != 0) {
        view_ = {};
        error_ = ReadError::invalid_buffer;
    }
}

std::optional<ByteView> Reader::bytes(std::uint64_t length) noexcept {
    if (error_ == ReadError::invalid_buffer) {
        return std::nullopt;
    }
    if (length > remaining()) {
        error_ = ReadError::end_of_range;
        return std::nullopt;
    }
    const auto size = static_cast<std::size_t>(length);
    const auto* start = view_.data ? view_.data + position_ : nullptr;
    position_ += size;
    error_ = ReadError::none;
    return ByteView{start, size};
}

std::optional<Reader> Reader::subreader(std::uint64_t length) noexcept {
    const auto origin = offset();
    const auto part = bytes(length);
    if (!part) {
        return std::nullopt;
    }
    Reader child(*part);
    child.origin_ = origin;
    return child;
}

std::optional<Reader> Reader::table(std::uint64_t count, std::uint64_t stride) noexcept {
    if (error_ == ReadError::invalid_buffer) {
        return std::nullopt;
    }
    if (stride == 0) {
        error_ = ReadError::zero_stride;
        return std::nullopt;
    }
    if (count > std::numeric_limits<std::size_t>::max() / stride) {
        error_ = ReadError::size_overflow;
        return std::nullopt;
    }
    return subreader(count * stride);
}

template<class UInt>
std::optional<UInt> Reader::unsigned_le() noexcept {
    const auto part = bytes(sizeof(UInt));
    if (!part) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(UInt); ++i) {
        value |= static_cast<std::uint64_t>(part->data[i]) << (8 * i);
    }
    return static_cast<UInt>(value);
}

std::optional<std::uint8_t> Reader::u8() noexcept { return unsigned_le<std::uint8_t>(); }
std::optional<std::uint16_t> Reader::u16_le() noexcept { return unsigned_le<std::uint16_t>(); }
std::optional<std::uint32_t> Reader::u32_le() noexcept { return unsigned_le<std::uint32_t>(); }
std::optional<std::uint64_t> Reader::u64_le() noexcept { return unsigned_le<std::uint64_t>(); }

std::optional<float> Reader::f32_le() noexcept {
    const auto bits = u32_le();
    if (!bits) {
        return std::nullopt;
    }
    float value;
    std::memcpy(&value, &*bits, sizeof(value));
    return value;
}

std::optional<double> Reader::f64_le() noexcept {
    const auto bits = u64_le();
    if (!bits) {
        return std::nullopt;
    }
    double value;
    std::memcpy(&value, &*bits, sizeof(value));
    return value;
}

} // namespace reht2::base
