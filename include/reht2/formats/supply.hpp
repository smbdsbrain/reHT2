#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <array>
#include <vector>

namespace reht2::formats {
inline constexpr std::size_t supply_limit=65536;
struct SupplyTable {
    std::uint64_t catalogue;
    std::uint32_t count;
    std::array<std::vector<unsigned>,11> stock;
};
base::Result<SupplyTable> supply_table(const std::string&,base::ByteView);
} // namespace reht2::formats
