#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace reht2::model {

enum class Body { none, car, truck };
// Attached load body on a powered combination. trailer_type_raw remains
// the TECH class of the individual chassis (zero on a tractor).
enum class TrailerBody { none, general, tanker };
struct Capacity {
    double kg = 0, m3 = 0;
};

// Immutable parameters for one slot. Units are the P2 working interpretation.
// A zero ratio can also describe a non-powered vehicle.
struct VehicleSpec {
    std::uint32_t slot;
    std::string name;
    std::string key;
    float mass_kg;
    float wheel_radius_m;
    float wheel_aux_raw;
    std::uint32_t num_gear_raw;
    float roll_speed_factor_raw;
    float air_drag_raw;
    float max_torque_nm;
    float engine_brake_raw;
    float brake_power_raw;
    float final_drive;
    std::array<float, 15> ratios;
    float peak_rev_s;
    std::uint32_t trailer_type_raw;
    Body body = Body::none;
    Capacity capacity{};
    float tank_l=0, full_load_s=0, hub_span_m=0;
    TrailerBody attached=TrailerBody::none;
    float ai_cost_factor=0; // TECH +156, distance charges for other drivers
};

} // namespace reht2::model
