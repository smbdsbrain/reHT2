#include <reht2/sim/traffic.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
namespace {
using namespace model;

double separation(const TruckPose& a,const TruckPose& b) noexcept {
    return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z);
}

// Check only on a firing tick. A vehicle crossing the line of fire or a
// wall can shield the cab. Roadside fences end below the flight path.
bool clear(const TruckPose& from,const TruckPose& to,const RoadCar* source,const std::vector<RoadCar>& cars,
           const Fences* walls) noexcept {
    const double x=to.x-from.x,y=to.y-from.y,z=to.z-from.z;
    const auto length=separation(from,to);
    if (length<.5) return false;
    for (const auto& other:cars) if (other.physical() && &other!=source) {
        const auto dx=other.cab.x-from.x,dy=other.cab.y-from.y,dz=other.cab.z-from.z;
        const double t=(dx*x+dy*y+dz*z)/(length*length);
        if (t>0 && t<1 && std::hypot(dx-t*x,dy-t*y,dz-t*z)<1.8) return false;
    }
    if (walls) for (double d=.5;d<length-.5;d+=.5) {
        const auto t=d/length;
        if (!walls->clear({from.x+t*x,from.y+t*y,from.z+t*z},.3)) return false;
    }
    return true;
}

void translate(TruckPose& p,double side) noexcept {
    p.x-=side*std::sin(p.yaw);
    p.y+=side*std::cos(p.yaw);
}
} // namespace

void AirPatrol::step(unsigned now,const PatrolLog& log,const RoadUser* user,bool shelter) noexcept {
    sight=false;
    if (!flying()) {
        if (!user || shelter || !log.warning || log.alerts==alert ||
            (!log.restricted() && std::abs(user->speed)<1.)) return;
        ++sorties;
        alert=log.alerts;
        launched=now;
        phase=Phase::climb;
        cab=user->cab;
        cab.x+=45.*std::cos(cab.yaw);
        cab.y+=45.*std::sin(cab.yaw);
        cab.z+=3.;
        translate(cab,-7.);
        speed=0;
    }
    if (phase!=Phase::depart && (!user || !log.warning || log.alerts!=alert ||
        (!log.restricted() && now-launched>timeout) || separation(cab,user->cab)>500.)) {
        phase=Phase::depart;
        leaving=now;
        ++departures;
    }
    if (phase==Phase::depart) {
        speed=40.;
        cab.x+=speed*std::cos(cab.yaw)/hz;
        cab.y+=speed*std::sin(cab.yaw)/hz;
        cab.z+=8./hz;
        if (now-leaving>=5*hz) { phase=Phase::ground; speed=0; }
        return;
    }
    if (shelter) ++hidden;
    if (phase==Phase::climb) {
        cab.z+=10./hz;
        if (now-launched<hz) return;
        phase=Phase::follow;
    }
    const auto& p=user->cab;
    const auto lead=std::clamp(std::abs(user->speed)*.5,8.,20.);
    const auto dx=p.x+lead*std::cos(p.yaw)-cab.x,dy=p.y+lead*std::sin(p.yaw)-cab.y;
    const auto distance=std::hypot(dx,dy);
    speed=std::min(60.,distance*2.);
    if (distance>0.) {
        cab.x+=dx*speed/(distance*hz);
        cab.y+=dy*speed/(distance*hz);
    }
    cab.z+=std::clamp(p.z+15.-cab.z,-8./hz,8./hz);
    const auto bearing=std::atan2(p.y-cab.y,p.x-cab.x)-cab.yaw;
    cab.yaw+=std::clamp(std::atan2(std::sin(bearing),std::cos(bearing)),-3./hz,3./hz);
    sight=!shelter && separation(cab,p)<50.;
    if (!sight) { phase=Phase::follow; return; }
    if (log.restricted() && phase!=Phase::intercept) {
        contact=now;
        phase=Phase::intercept;
        ++intercepts;
    }
    if (phase==Phase::follow) {
        phase=Phase::hover;
        contact=now;
        ++warnings;
    }
    if (phase==Phase::hover && now-contact>=attack && std::abs(user->speed)>1.) {
        phase=Phase::intercept;
        ++intercepts;
    }
}

Gun Pursuit::under_fire(unsigned now,const PatrolLog& log,const Intervention& street) const noexcept {
    if (!fired || now-last>=model::hz) return Gun::none;
    if (last_gun==Gun::gang) {
        if (street.challenger!=last_source || street.covered(now)) return Gun::none;
    } else if (!log.warning || (last_gun==Gun::aircraft && log.alerts!=last_source)) return Gun::none;
    return last_gun;
}

void Pursuit::step(unsigned now,const PatrolLog& log,const Intervention& street,const RoadUser* player,
                   const std::vector<RoadCar>& cars,const Fences* walls) noexcept {
    shot={};
    if (!player || (fired && now-last<interval)) return;
    const bool stopped=std::abs(player->speed)<1.;
    if (stopped && !log.restricted()) return;
    const TruckPose* source=nullptr;
    const RoadCar* ground=nullptr;
    auto gun=Gun::none;
    unsigned id=0;
    double range=30.;
    for (const auto& car:cars) {
        if (stopped || !car.physical() || car.recovery.active()) continue;
        const bool gang=car.gang && street.challenger==car.revision &&
            street.threat==Intervention::Threat::pursuing && !street.covered(now);
        const bool cop=car.priority() && car.patrol->condition>.3 && log.warning==4;
        if (!gang && !cop) continue;
        const auto d=separation(car.cab,player->cab);
        if (d>=range || std::abs(car.cab.z-player->cab.z)>3.) continue;
        range=d;
        gun=gang ? Gun::gang : Gun::police;
        source=&car.cab;
        ground=&car;
        id=car.revision;
    }
    if (log.warning && air.phase==AirPatrol::Phase::intercept && air.sight && !shelter &&
        separation(air.cab,player->cab)<range) {
        source=&air.cab;
        ground=nullptr;
        id=air.alert;
        gun=Gun::aircraft;
    }
    if (!source) return;
    last=now;
    last_source=id;
    last_gun=gun;
    ++fired;
    const auto view=traffic_sight(player->cab,*source);
    shot.gun=gun;
    shot.source=id;
    shot.forward=view.forward;
    shot.left=view.lateral;
    if (!clear(*source,player->cab,ground,cars,walls)) { ++blocked; return; }
    // Keep shot dispersion independent of radio offers and inspection rolls.
    random=random*1664525u+1013904223u;
    if ((random>>16)<static_cast<unsigned>(separation(*source,player->cab)*500.)) return;
    ++hits;
    shot.hit=true;
    shot.power=gun==Gun::aircraft ? 1. : .3;
    random=random*1664525u+1013904223u;
    shot.roll=random>>17;
}

void Pursuit::steer(RoadCar& car,const Intervention& street,const RoadUser* player,TruckPose& next,
                    double speed,const Fences* walls) noexcept {
    if (!car.gang) return;
    if (car.pass.active() || car.queue.active() || car.recovery.active()) { car.cut=0; return; }
    double target=0;
    if (player && street.threat==Intervention::Threat::pursuing && street.challenger==car.revision) {
        const auto sight=traffic_sight(next,player->cab);
        if (!sight.facing && sight.forward<0 && sight.forward>=-25. && std::abs(sight.lateral)<6. &&
            std::abs(next.z-player->cab.z)<3.) target=std::clamp(sight.lateral,-1.8,1.8);
    }
    const auto limit=std::clamp(speed*.35,0.,2.)/hz;
    const auto delta=std::clamp(target-car.cut,-limit,limit);
    auto p=next;
    translate(p,car.cut+delta);
    if (!walls || walls->clear(p,1.1)) {
        if (car.cut==0. && delta!=0.) ++cut_ins;
        car.cut+=delta;
        if (std::abs(car.cut)<1.e-9) car.cut=0;
        if (speed>.1) p.yaw+=std::atan2(delta*hz,speed);
        next=p;
    } else translate(next,car.cut);
}

} // namespace reht2::sim
