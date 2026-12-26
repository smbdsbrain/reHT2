#pragma once

#include <reht2/model/trip.hpp>
#include <reht2/model/vehicle.hpp>

namespace reht2::sim {

[[nodiscard]] std::optional<double> height(const model::Passage& road, double x, double y) noexcept;
[[nodiscard]] std::optional<model::TripState> spawn(const model::VehicleSpec& spec,
                                                   const model::Passage& road, model::Spawn start) noexcept;
struct RoadLoad;
struct Strike;
// Returns true only on the first irreversible weight transfer.
bool overturn(model::TripState&,model::Body,double lateral_acceleration,const Strike* hit=nullptr) noexcept;
[[nodiscard]] bool step_trip(const model::VehicleSpec& spec, const model::Passage& road,
                             model::TripInput input, model::TripState& state,
                             const RoadLoad* freight=nullptr,Strike* hit=nullptr) noexcept;
// Apply a displacement caused by another vehicle without integrating a second time.
bool reposition(const model::VehicleSpec&,const model::Passage&,const model::TripState& before,
                model::TripState& after) noexcept;

} // namespace reht2::sim
