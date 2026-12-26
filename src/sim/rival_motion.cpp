#include <reht2/sim/rival_motion.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

void RivalMotion::observe(double metres,std::uint32_t tick) noexcept {
    if (!local() && metres<=enter_m) {
        ++entries;
        last_change=tick;
        mode=Mode::driving;
    } else if (local() && metres>=leave_m) {
        ++exits;
        last_change=tick;
        mode=Mode::aligning;
    }
    if (local()) ++ticks;
}

void RivalMotion::advance(double travel) noexcept {
    if (travel<=0.) return;
    const auto delta=static_cast<std::uint64_t>(std::llround(travel*1e6));
    total_um+=delta;
    if (local()) local_um+=delta;
}

bool RivalMotion::drive(TruckPose& cab,const TruckPose& target,double travel) noexcept {
    // Pure pursuit from the rear axle, using the same wheel and yaw
    // dynamics as the player's steering. Keep keyboard self-centring.
    const auto c=std::cos(cab.yaw),s=std::sin(cab.yaw);
    const auto x=target.x-cab.x,y=target.y-cab.y;
    const auto ahead=c*x+s*y+cab_lever_m;
    const auto side=c*y-s*x;
    const auto curvature=2.*side/std::max(1.,ahead*ahead+side*side);
    const auto wheel=std::atan(steering_base_m*curvature);
    auto turn=Turn::centre;
    if (std::abs(wheel)>.001 && std::abs(wheel-cab.wheel)>.0005)
        turn=wheel>cab.wheel ? Turn::left : Turn::right;
    return steer(cab,turn,travel);
}

TruckPose RivalMotion::align(const TruckPose& cab,const TruckPose& before,
                             const TruckPose& after,double travel) noexcept {
    const auto x=cab.x-before.x,y=cab.y-before.y,z=cab.z-before.z;
    constexpr double turn=6.283185307179586;
    const auto angle=std::remainder(cab.yaw-before.yaw,turn);
    const auto gap=std::max({std::hypot(x,y,z),4.*std::abs(angle),std::abs(cab.wheel),std::abs(cab.yaw_rate)});
    if (gap<=travel*.15) {
        mode=Mode::distant;
        return after;
    }
    if (travel<=0.) return cab;
    const auto keep=1.-travel*.15/gap;
    return {after.x+x*keep,after.y+y*keep,after.z+z*keep,
            std::remainder(after.yaw+angle*keep,turn),cab.wheel*keep,cab.yaw_rate*keep};
}

} // namespace reht2::sim
