#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>

namespace reht2::assets {

// Stable FNV-1a fingerprints for local cache invalidation, never for authentication.
class Fingerprint {
public:
    void field(std::string_view text) {
        for (char c : text) byte(static_cast<std::uint8_t>(c));
        byte(0);
    }

    void word(std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            byte(static_cast<std::uint8_t>(value));
            value >>= 8;
        }
    }

    void byte(std::uint8_t value) {
        value_ = (value_ ^ value) * 1099511628211ULL;
    }

    void real(float number) {
        std::uint32_t bits;
        std::memcpy(&bits, &number, sizeof(bits));
        word(bits);
    }

    std::uint64_t value() const { return value_; }

private:
    std::uint64_t value_ = 14695981039346656037ULL;
};

} // namespace reht2::assets
