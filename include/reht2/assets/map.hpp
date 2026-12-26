#pragma once

#include <reht2/assets/catalog.hpp>
#include <reht2/model/map.hpp>

namespace reht2::assets {
base::Result<model::RoadAtlas> road_atlas(const Catalog&);
}
