#pragma once
#include <reht2/model/delivery.hpp>
#include <array>

namespace reht2::model {

struct WheelMount {
    // At nominal ride height. Positive right, forward and up from the centre of mass.
    double right=0,forward=0,up=0,radius=0,travel=0;
    bool driven=false,steered=false,braked=false;
};
struct WheelRig {
    unsigned slot=0,count=0,supports=0;
    double empty_kg=0;
    Location centre{};
    std::array<WheelMount,8> mounts{};
    Location saddle{},pin{},heat{};
    double pin_shift=0;
};

enum class Tyre : unsigned { standard,road,dirt };
struct Grip {
    std::array<float,14> longitudinal{},transverse{};
    std::array<std::array<float,14>,6> limit{};
};
struct Ground {
    unsigned kind=0;
    bool custom=false,wet=false;
    double coefficient=0,resistance=0;
    double moisture=0; // 0..1 for the transition, wet forces full saturation
};
struct RoadFace {
    std::array<std::array<float,3>,3> points;
    Ground material;
};

} // namespace reht2::model
