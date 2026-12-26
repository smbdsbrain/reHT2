#pragma once

#include <reht2/model/drive.hpp>
#include <reht2/model/vehicle.hpp>
#include <reht2/model/wheels.hpp>

#include <optional>

namespace reht2::sim {

[[nodiscard]] std::optional<model::DriveState> initial_drive(
    const model::VehicleSpec& vehicle, model::TimeProfile time, std::int32_t speed_mm_s) noexcept;

// Bring a background cab under control without advancing the simulation.
[[nodiscard]] std::optional<model::DriveState> resume_drive(
    const model::VehicleSpec&,std::uint32_t gear,double speed) noexcept;

// Unfiltered tachometer of the running automatic gearbox on a delivery.
// The P3 flat-v1 profile retains its original coupled-engine estimate.
[[nodiscard]] double tachometer(const model::VehicleSpec&,const model::DriveState&,
                                model::DriverInput) noexcept;

// The freight drivetrain compares wheel forces across the available
// ratios. Its grade is rise per horizontal metre along the truck's heading.
class RunningGear;
struct RoadLoad {
    double grade=0;
    bool economy=false;
    bool forced_engine=false,engine_brake=false;
    double engine=1.;
    model::Tyre tyres=model::Tyre::standard;
    double wear_left=1.,brake_health=1.;
    bool assist=false;
    RunningGear* running=nullptr; // non-owning, valid for one contact step
    // Physical cab. The projected WAY driver keeps the earlier instantaneous shift.
    bool timed_automatic=false;
    bool air_suspension=false;
    double payload_ratio=0; // added sprung mass divided by unladen cab mass
};
[[nodiscard]] bool step_loaded(const model::VehicleSpec&,model::TimeProfile,
                               model::DriverInput,RoadLoad,model::DriveState&,double support=1.) noexcept;

// One step on a horizontal plane. Invalid input leaves every field unchanged.
[[nodiscard]] bool step_drive(const model::VehicleSpec& vehicle, model::TimeProfile time,
                              model::DriverInput input, model::DriveState& state) noexcept;
[[nodiscard]] bool step_on_road(const model::VehicleSpec& vehicle, model::TimeProfile time,
                                model::DriverInput input, double support, double gravity_along,
                                model::DriveState& state) noexcept;

} // namespace reht2::sim
