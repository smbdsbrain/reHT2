#pragma once

#include <reht2/model/delivery.hpp>
#include <reht2/sim/drive.hpp>

namespace reht2::sim {

model::Location locate(const model::Itinerary&, std::uint32_t mm);
std::uint32_t car_position(const model::TrafficCar&, std::uint64_t drive_tick) noexcept;
bool at_dock(const model::Itinerary&, const model::DriveState&) noexcept;

// P6 advances along WAY. A waybill uses free steering and projects the cab
// onto nearby road spans only for navigation and traffic.
// The course and the three traffic plans are immutable for this contract.
bool advance_van(const model::VehicleSpec&, const model::Itinerary&,
                 const std::array<model::TrafficCar,3>&, model::DeliveryState&,
                 std::optional<model::DriverInput> input=std::nullopt,
                 model::Turn turn=model::Turn::centre, bool scripted_traffic=true,
                 std::optional<RoadLoad> load=std::nullopt) noexcept;

} // namespace reht2::sim
