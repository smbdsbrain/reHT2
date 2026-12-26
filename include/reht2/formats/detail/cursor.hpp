#pragma once

#include <reht2/formats/detail/decode.hpp>

#include <cmath>
#include <cstring>

namespace reht2::formats::detail {

// A checked cursor on a parent-bounded stream. Offsets always refer to the full input.
class Cursor : public Decoder {
public:
    Cursor(const std::string& path, base::Reader reader) : Decoder(path), r(reader) {}

    base::Reader r;
    [[noreturn]] void error(const char* field, const char* reason) const {
        fail(r.offset(), field, reason);
    }
    base::ByteView take(std::uint64_t size, const char* field) {
        const auto part = r.bytes(size);
        if (!part) error(field, "truncated");
        return *part;
    }
    base::Reader section(std::uint64_t size, const char* field) {
        const auto section = r.subreader(size);
        if (!section) error(field, "outside_parent");
        return *section;
    }
    std::uint32_t word(const char* field) {
        const auto n = r.u32_le();
        if (!n) error(field, "truncated");
        return *n;
    }
    std::uint32_t count(const char* field, std::uint32_t maximum) {
        const auto n = word(field);
        if (n > maximum) fail(r.offset() - 4, field, "count_limit");
        return n;
    }
    void words(std::uint64_t n, const char* field) { take(n * 4, field); }
    float real(const char* field) {
        const auto n = r.f32_le();
        if (!n) error(field, "truncated");
        if (!std::isfinite(*n) || std::abs(*n) > 1e7f) fail(r.offset() - 4, field, "invalid_number");
        return *n;
    }
    void expect(std::uint32_t value, const char* field) {
        if (word(field) != value) fail(r.offset() - 4, field, "invalid_value");
    }
    void magic(const char* text) {
        if (std::memcmp(take(4, text).data, text, 4)) fail(r.offset() - 4, text, "bad_signature");
    }
    void finish(const char* field) const {
        if (r.remaining()) error(field, "trailing_bytes");
    }
};

} // namespace reht2::formats::detail
