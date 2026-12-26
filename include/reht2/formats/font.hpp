#pragma once
#include <reht2/base/reader.hpp>
#include <array>
#include <cstdint>
#include <vector>
#include <optional>

namespace reht2::formats {
inline constexpr std::size_t font_limit=540000;
struct FontTable {
    unsigned width=0,height=0;
    std::array<std::uint8_t,256> start{},advance{};
    std::vector<std::uint32_t> ink;
};
std::optional<FontTable> font(base::ByteView);
} // namespace reht2::formats
