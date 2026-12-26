#include <reht2/base/reader.hpp>
#include "check.hpp"

#include <cmath>
#include <limits>

using reht2::base::Reader;
using reht2::base::ReadError;

namespace {

void unaligned_values() {
    alignas(8) const std::uint8_t buffer[] = {
        0xee, 0x78, 0x56, 0x34, 0x92,
        0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe,
        0x00, 0x00, 0xc0, 0xbf,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x40,
        0x34, 0xab, 0xff
    };
    Reader r({buffer + 1, sizeof(buffer) - 1});
    CHECK(r.u32_le() == 0x92345678u);
    CHECK(r.u64_le() == 0xfedcba9876543210ULL);
    CHECK(r.f32_le() == -1.5f);
    CHECK(r.f64_le() == 2.5);
    CHECK(r.u16_le() == 0xab34u);
    CHECK(r.u8() == 255);
    CHECK(r.remaining() == 0);
    CHECK(!r.u8());
    CHECK(r.error() == ReadError::end_of_range);
    CHECK(r.offset() == sizeof(buffer) - 1);

    const std::uint8_t negative_zero[]{0, 0, 0, 0x80};
    Reader zero({negative_zero, sizeof(negative_zero)});
    const auto value = zero.f32_le();
    CHECK(value && *value == 0 && std::signbit(*value));
}

void empty_and_short() {
    Reader empty({});
    CHECK(empty.bytes(0));
    CHECK(empty.table(0, 4));
    CHECK(!empty.u8());
    CHECK(empty.offset() == 0);
    Reader invalid({nullptr, 1});
    CHECK(!invalid.bytes(0));
    CHECK(!invalid.table(1, 0));
    CHECK(invalid.error() == ReadError::invalid_buffer);

    const std::uint8_t bytes[8]{};
    for (std::size_t n = 0; n < sizeof(bytes); ++n) {
        Reader r({bytes, n});
        CHECK(!r.u64_le());
        CHECK(!r.f64_le());
        if (n < 4) {
            CHECK(!r.u32_le());
            CHECK(!r.f32_le());
        }
        if (n < 2) {
            CHECK(!r.u16_le());
        }
        CHECK(r.error() == ReadError::end_of_range);
        CHECK(r.offset() == 0 && r.remaining() == n);
        CHECK(r.bytes(n));
        CHECK(r.error() == ReadError::none);
    }
}

void children_and_sizes() {
    const std::uint8_t data[]{0, 1, 2, 3, 4, 5, 6};
    Reader parent({data, sizeof(data)});
    CHECK(parent.u8() == 0);
    CHECK(!parent.bytes(UINT64_MAX));
    CHECK(!parent.bytes(0x100000001ULL));
    CHECK(!parent.table(0x100000001ULL, 1));
    CHECK(!parent.table(UINT64_MAX, 2));
    CHECK(parent.error() == ReadError::size_overflow);
    CHECK(!parent.table(std::numeric_limits<std::size_t>::max(), 2));
    CHECK(parent.error() == ReadError::size_overflow);
    CHECK(!parent.table(1, 0));
    CHECK(parent.error() == ReadError::zero_stride);
    CHECK(!parent.table(3, 3));
    CHECK(parent.error() == ReadError::end_of_range);
    CHECK(parent.offset() == 1);

    auto child = parent.table(2, 2);
    CHECK(child && child->offset() == 1 && child->remaining() == 4);
    CHECK(parent.offset() == 5 && parent.remaining() == 2);
    CHECK(child->u16_le() == 0x0201);
    CHECK(!child->subreader(3));
    CHECK(child->offset() == 3);
    auto inner = child->subreader(2);
    CHECK(inner && inner->offset() == 3);
    CHECK(!inner->u32_le());
    CHECK(inner->u16_le() == 0x0403);
    CHECK(!child->u8() && !inner->u8());
    CHECK(parent.u16_le() == 0x0605);
}

} // namespace

int main() {
    unaligned_values();
    empty_and_short();
    children_and_sizes();
}
