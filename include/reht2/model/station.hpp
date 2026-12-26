#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::model {

// Service panel order. Tyre variants occupy two buttons but one resource.
inline constexpr std::array<unsigned,19> option_resource{
    3,4,5,6,7,17,0,1,18,9,9,13,2,15,16,10,12,8,11};
inline constexpr std::uint32_t option_mask=(1u<<19)-1, highway=1u<<9, offroad=1u<<10;
inline constexpr std::uint32_t tyre_pair=highway|offroad;
struct ShopTable {
    std::array<std::uint32_t,19> prices{}; // whole currency units
};
struct Station {
    std::string node,room;
    Location centre{};
    double c=1,s=0,half_x=0,half_y=0;
    bool pump=false;
    unsigned number=0,available=0;
};
struct Stations {
    std::vector<Station> sites;
    ShopTable table;
};

} // namespace reht2::model
