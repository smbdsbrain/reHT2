#pragma once
#include <reht2/assets/catalog.hpp>
#include <reht2/model/depot.hpp>

namespace reht2::assets {
base::Result<model::DepotMap::Costs> depot_costs(const Catalog&,const std::string& closed={});
base::Result<model::DepotMap> depot_map(const ports::IReadStore&,const Catalog&,const std::string& closed={});
} // namespace reht2::assets
