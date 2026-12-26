#pragma once
#include <reht2/model/scene.hpp>
#include <array>
#include <cstddef>
#include <cstdint>

namespace reht2::model {
// Each material batch is rigidly attached to the body or to one wheel.
// Coordinates remain in the asset's right/forward/up basis until placement.
struct VisualModel {
    static constexpr unsigned body=8,steering=9,speed=10,tachometer=11,fuel=12,blade=13,upper_rotor=14,lower_rotor=15,parts=16;
    Scene scene{};
    std::vector<unsigned> attachment;
    std::vector<bool> shared_material;
    // One bit per combination of brake, reverse and running lights.
    static constexpr unsigned brake=1,reverse=2,running=4,always=255;
    std::vector<unsigned> states;
    std::array<Vec3,parts> hubs{};
    std::array<bool,parts> mounted{};
    Vec3 low{},high{};
    std::size_t instances=0,shared=0,switches=0,unresolved=0,triangles=0;
};
} // namespace reht2::model
