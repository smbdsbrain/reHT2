#include <reht2/sim/signals.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

SignalClock signal_clock(std::uint64_t tick,unsigned offset) noexcept {
    const auto t=static_cast<unsigned>((tick%SignalClock::period+offset%SignalClock::period)%SignalClock::period);
    const auto phase=t/(SignalClock::period/12);
    const auto blink=t/(hz/2)%2;
    const auto frame=[blink](unsigned step) {
        constexpr unsigned table[]={0,0,0,0,0,2,3,3,3,3,3,5};
        return table[step]+((step==4 || step==10) ? blink : 0u);
    };
    return {phase,t,{frame(phase),frame((phase+6)%12)}};
}

bool SignalClock::allows(unsigned code) const noexcept {
    if (code>41 || code%10>1) return false;
    if (code>=40) return true;
    const bool secondary=(code/10%2)!=(code%10);
    return secondary!=(phase>=6 && phase<=10);
}

bool SignalClock::stop(unsigned code,double gap,double speed) const noexcept {
    if (gap<=0. || code>=40) return false;
    if (!allows(code)) return true;
    // Start braking on a permissive approach when the truck won't reach
    // the line in time. Keep a rolling car on its way if it will clear it.
    const auto close=phase<6 ? 6*period/12 : phase==11 ? 18*period/12 : 11*period/12;
    const auto left=static_cast<double>(close-cycle_tick)/hz;
    return left<=6. && gap>std::max(3.,speed)*std::max(0.,left-.35);
}

const SignalArm* approach(const TrafficSignals& grid,const std::string& room,const TruckPose& p) noexcept {
    const auto it=grid.rooms.find(room);
    if (it==grid.rooms.end()) return nullptr;
    for (const auto& arm:it->second) {
        if (!(arm.line.side(p)<0.)) continue;
        if (!std::all_of(arm.bounds.begin(),arm.bounds.end(),[&](const auto& b){ return b.side(p)>=0.; }))
            continue;
        if (arm.line.x*std::cos(p.yaw)+arm.line.y*std::sin(p.yaw)>0.) return &arm;
    }
    return nullptr;
}

const SignalArm* approach(const TrafficSignals& grid,const Itinerary& route,double metres,
                          const TruckPose& p) noexcept {
    if (grid.rooms.empty()) return nullptr;
    const auto leg=std::upper_bound(route.legs.begin(),route.legs.end(),metres*1000.,
        [](double d,const RoadLeg& l){ return d<l.end_mm; });
    return leg==route.legs.end() ? nullptr : approach(grid,leg->room,p);
}

void SignalCounts::observe(const SignalArm* arm,const SignalClock& clock,const TruckPose& before,
                           const TruckPose& after,double speed,bool& waiting) noexcept {
    if (!arm) {
        waiting=false;
        return;
    }
    const auto allowed=clock.allows(arm->code);
    if (arm->line.side(after)>=0.) {
        ++crossed;
        if (!allowed) ++forbidden;
    }
    if (!allowed && std::abs(speed)<.1 && arm->line.side(before)>=-15.) {
        if (!waiting) ++stops;
        waiting=true;
        ++waiting_ticks;
    } else if (waiting && speed>=.1 && allowed) {
        ++restarts;
        waiting=false;
    }
}

} // namespace reht2::sim
