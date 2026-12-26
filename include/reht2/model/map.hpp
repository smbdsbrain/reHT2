#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::model {
enum class Place { fuel,repair,park,town,number,name,store,oil };
struct Landmark {
    Place type;
    std::uint32_t node;
    std::string name;
    Location at;
};
struct RoadAtlas {
    Location low{},high{};
    std::vector<Landmark> points;
};
} // namespace reht2::model
