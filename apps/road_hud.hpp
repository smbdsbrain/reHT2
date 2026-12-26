#pragma once
#include "trip.hpp"
#include <reht2/presentation/road_hud.hpp>

namespace trip {
std::unique_ptr<reht2::presentation::RoadHud> road_hud(const Run&);
void update_hud(reht2::presentation::RoadHud&,const Run&,const reht2::presentation::TruckRig&,
                reht2::presentation::TruckFrame&,unsigned width,unsigned height);
} // namespace trip
