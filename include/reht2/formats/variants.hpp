#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <vector>

namespace reht2::formats {
inline constexpr std::size_t variants_limit=512*1024;
struct VariantRow {
    std::string key, node, category;
    std::uint32_t color=0, price=0, horsepower=0;
    bool tanker=false;
    std::vector<std::string> roles, trailers;
    std::size_t offset=0;
};

[[nodiscard]] base::Result<std::vector<VariantRow>> parse_variants(
    const std::string& path, base::ByteView bytes);
} // namespace reht2::formats
