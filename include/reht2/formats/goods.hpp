#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <vector>

namespace reht2::formats {

// Plain text merchandise table supplied separately from the game directory.
inline constexpr std::size_t goods_limit = 512 * 1024;
struct GoodsRow {
    std::string key;
    double mass{}, volume{}, value{}, pricing{}, resistance{};
    bool cars{}, trucks{}, fuel{}, illegal{}, mafia{};
    double illicit_factor=1.;
};

[[nodiscard]] base::Result<std::vector<GoodsRow>> parse_goods(
    const std::string& path, base::ByteView bytes);

} // namespace reht2::formats
