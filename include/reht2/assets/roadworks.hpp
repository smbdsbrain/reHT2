#pragma once

#include <reht2/assets/itinerary.hpp>
#include <set>
#include <reht2/formats/scene.hpp>

namespace reht2::assets {
struct WorkReader {
    model::RoadEvents events;
    std::set<std::string> seen;
    void read(const Catalog&);
    void visit(const formats::B3d&,const std::string& path,std::set<std::size_t>& conditional);
    void finish();
};
} // namespace reht2::assets
