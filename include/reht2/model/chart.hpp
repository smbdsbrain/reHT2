#pragma once
#include <reht2/model/map.hpp>
#include <reht2/model/roam.hpp>

namespace reht2::model {
struct RoadChart {
    RoadAtlas atlas;
    std::vector<std::vector<RoadPoint>> lines;
};
} // namespace reht2::model
