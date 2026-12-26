#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <array>
#include <vector>

namespace reht2::formats {
inline constexpr std::size_t shop_limit=128*1024;
// Resource order on disk. Tyres have two priced levels, and fuel
// occupies its own row. Panel layout belongs to the asset layer.
struct ResourcePrices {
    std::array<std::uint32_t,19> first{};
    std::uint32_t tyres_second=0;
};
struct OfferList {
    std::string node;
    unsigned number=0,available=0;
};
struct StationStock {
    std::uint64_t edition=0;
    std::vector<OfferList> shops;
};
base::Result<ResourcePrices> parse_shop(const std::string&,base::ByteView);
base::Result<StationStock> parse_stock(const std::string&,base::ByteView);
} // namespace reht2::formats
