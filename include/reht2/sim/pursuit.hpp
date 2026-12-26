#pragma once

#include <reht2/sim/intervention.hpp>
#include <reht2/sim/patrol.hpp>
#include <cstdint>
#include <vector>

namespace reht2::sim {

class Fences;
struct RoadCar;
struct RoadUser;

// The helicopter is a free-moving observer, never an obstacle on a WAY.
// Durations are in simulation ticks, including across changes of contract.
struct AirPatrol {
    enum class Phase { ground, climb, follow, hover, intercept, depart };
    static constexpr unsigned warning=10*model::hz, attack=20*model::hz, timeout=60*model::hz;
    Phase phase=Phase::ground;
    model::TruckPose cab{};
    unsigned alert=0,launched=0,contact=0,leaving=0;
    unsigned sorties=0,warnings=0,intercepts=0,departures=0,hidden=0;
    double speed=0;
    bool sight=false;
    bool flying() const noexcept { return phase!=Phase::ground; }
    void step(unsigned now,const PatrolLog&,const RoadUser*,bool shelter) noexcept;
};

enum class Gun { none, gang, police, aircraft };
struct Shot {
    Gun gun=Gun::none;
    unsigned source=0,roll=0;
    double forward=0,left=0,power=0;
    bool hit=false;
};

struct Pursuit {
    static constexpr unsigned interval=3*model::hz/10;
    AirPatrol air{};
    Shot shot{};
    bool shelter=false;
    unsigned fired=0,hits=0,blocked=0,cut_ins=0;
    unsigned last=0,random=1,last_source=0;
    Gun last_gun=Gun::none;
    Gun under_fire(unsigned now,const PatrolLog&,const Intervention&) const noexcept;
    void step(unsigned now,const PatrolLog&,const Intervention&,const RoadUser*,
              const std::vector<RoadCar>&,const Fences*) noexcept;
    // Shift only the challenging car, before collision resolution.
    void steer(RoadCar&,const Intervention&,const RoadUser*,model::TruckPose&,double speed,
               const Fences*) noexcept;
};

} // namespace reht2::sim
