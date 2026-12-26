#pragma once

#include <reht2/assets/catalog.hpp>
#include <reht2/formats/station.hpp>
#include <reht2/model/station.hpp>

namespace reht2::assets {
model::ShopTable shop_table(const formats::ResourcePrices&) noexcept;
base::Result<model::Stations> stations(const ports::IReadStore&,const Catalog&,const formats::StationStock* stock=nullptr,
                                       const formats::ResourcePrices* prices=nullptr);
} // namespace reht2::assets
