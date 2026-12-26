#pragma once

#include <reht2/sim/collision.hpp>
#include <reht2/model/traffic_network.hpp>

namespace reht2::sim {

bool prepare_slide(model::Rockfall&,const model::TrafficNetwork&);
bool slide_clear(const model::RoadEvents&,const model::TruckPose&,double radius) noexcept;
Contact resolve_slide(const model::RoadEvents&,Motion&) noexcept;

} // namespace reht2::sim
