#pragma once

#include <reht2/model/vehicle.hpp>
#include <vector>

namespace reht2::model {
enum class VehicleKind { car, lorry, tractor, semitrailer };
struct Variant {
    std::uint32_t id=0, slot=0, color=0;
    std::string key;
    VehicleKind kind=VehicleKind::car;
    std::uint32_t price=0, horsepower=0;
    Capacity capacity{};
    bool tanker=false, trucker=false, traffic=false, police=false, mafia=false;
    std::vector<std::uint32_t> trailers;
    float ai_cost_factor=0;
};
} // namespace reht2::model
