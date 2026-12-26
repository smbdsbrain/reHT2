#pragma once
#include <reht2/sim/haulage.hpp>
#include <reht2/sim/fuel.hpp>

namespace reht2::session {

// Pose and speed on an active waybill live only in Haul. A parked truck can
// have no recorded position, e.g. in a career imported before the first trip.
struct Cab {
    std::optional<model::TruckPose> parked;
    unsigned gear=1;
    double speed=0;
};
struct CrewCab {
    sim::DriverId account=0;
    std::uint32_t original=0;
    Cab cab;
    std::optional<sim::Condition> condition;
};
struct Control {
    Cab human;
    sim::Money equipment=0,cargo=0;
    std::optional<sim::Haul> order;
    // Keys are world drivers, distinct from both contracts and vehicle types.
    std::map<sim::DriverId,CrewCab> crew;
};
struct FleetMarker {
    sim::DriverId driver,carrier;
    std::uint32_t variant;
    unsigned logo;
    bool controlled;
    std::optional<model::TruckPose> pose;
    double speed;
    std::optional<unsigned> cargo;
    std::uint64_t due;
};
struct CabInput {
    model::DriverInput pedals;
    model::Turn wheel=model::Turn::centre;
};
} // namespace reht2::session
