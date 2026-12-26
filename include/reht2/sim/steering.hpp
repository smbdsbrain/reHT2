#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::sim {

// Effective dimensions used by both steering and the rival's aim.
inline constexpr double steering_base_m=3.8, cab_lever_m=4.6;

// Integrate one 120 Hz tick. Signed travel comes from the drivetrain.
// This function has no access to the navigator or its desired trajectory.
bool steer(model::TruckPose&, model::Turn, double travel_m,double side_limit=1000.) noexcept;
bool project(const model::Itinerary&, const model::TruckPose&, model::RoadPosition&) noexcept;
// Use a global search only on joining a new course or after leaving the
// local projection window. Height distinguishes overpasses.
bool nearest_station(const model::Itinerary&, const model::TruckPose&, model::RoadPosition&) noexcept;
bool inside(const model::ReceivingArea&, const model::TruckPose&) noexcept;
bool crosses(const model::ReceivingArea&, const model::TruckPose&, const model::TruckPose&) noexcept;

} // namespace reht2::sim
