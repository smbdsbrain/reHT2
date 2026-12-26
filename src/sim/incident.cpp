#include <reht2/sim/traffic.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

bool Backout::step(double speed,bool permitted,bool rear_clear) noexcept {
    if (!permitted || !rear_clear) {
        *this={};
        return false;
    }
    if (!remaining) {
        if (std::abs(speed)>=slow) sampled=0;
        else if (sampled>delay+1) {
            remaining=duration;
            sampled=0;
        } else ++sampled; // First sample starts the clock at zero.
        if (!remaining) return false;
    }
    const double scale=std::min(1.,static_cast<double>(remaining)/hz);
    if (std::abs(speed)<lower*scale) pedal=Pedal::throttle;
    if (std::abs(speed)>upper*scale) pedal=Pedal::brake;
    --remaining;
    return true;
}

void TrafficStream::freight_impact(RoadCar& car,const Contact& hit) const {
    if (!car.route || car.parked() || hit.impulse<=2.*car.mass) return;
    car.recovery={RoadRecovery::Phase::braking,0,tick_};
    if (car.pass.active()) car.pass.aborting=true;
    if (!car.queue.active()) car.queue.waited=0;
}

void TrafficStream::impact(RoadCar& a,RoadCar& b,const Contact& hit,bool begin) {
    if (begin) ++incidents_.episodes;
    const bool ordered=a.revision<=b.revision;
    const auto& first=ordered ? a : b;
    const auto& second=ordered ? b : a;
    auto& last=incidents_.last;
    if (begin || (last.first==first.revision && last.second==second.revision && hit.impulse>last.impulse))
        last={tick_,first.revision,second.revision,hit.impulse,
              hit.impulse/first.mass,hit.impulse/second.mass,hit.x,hit.y};
    // Working response to a substantial speed change. A parked vehicle
    // remains anchored. Never bill a bystander for two other road users.
    const auto react=[&](RoadCar& car,const RoadCar& other) {
        if (!car.route || car.parked() || hit.impulse<=2.*car.mass) return;
        if (!begin && car.recovery.active() && car.recovery.partner==other.revision) return;
        car.recovery={RoadRecovery::Phase::braking,other.revision,tick_};
        if (car.pass.active()) car.pass.aborting=true;
        if (!car.queue.active()) car.queue.waited=0;
    };
    react(a,b);
    react(b,a);
}

namespace {
bool rear_free(const RoadCar& car,const std::vector<RoadCar>& cars,const RoadUser* users,
               std::size_t count,const Fences* walls,const TrafficPath& path) {
    // Stay on the part of the trip already travelled. Check the length of
    // the whole vehicle, including closing traffic and the bend behind us.
    const auto speed=std::max(0.,-car.speed);
    const auto stopping=speed*speed/11.+speed/hz+.1;
    if (car.station<=stopping) return false;
    const auto free=[&](const TruckPose& p,double v) {
        const auto sight=traffic_sight(car.cab,p);
        if (sight.forward>=0. || std::abs(p.z-car.cab.z)>3.) return true;
        const auto closing=std::max(0.,v*std::cos(p.yaw-car.cab.yaw));
        return -sight.forward>12.+stopping+closing ||
               std::abs(sight.lateral)>3.3+.08*std::abs(sight.forward);
    };
    for (const auto& other:cars)
        if (&other!=&car && other.physical() && !free(other.cab,other.speed)) return false;
    for (std::size_t i=0;i<count;++i)
        if (!free(users[i].cab,users[i].speed)) return false;
    if (walls && walls->size()) {
        const auto tail=car.body==Body::car ? 3. : 7.;
        for (double d=0.;d<=stopping+tail;d+=.75) {
            auto p=path.cab(car.station-d);
            if (d>car.station) {
                p.x-=(d-car.station)*std::cos(p.yaw);
                p.y-=(d-car.station)*std::sin(p.yaw);
            }
            if (!walls->clear(p,hull_radius(car.body)+.15)) return false;
        }
    }
    return true;
}
} // namespace

double TrafficStream::recover(RoadCar& car,double target,const std::vector<RoadCar>& cars,
                              const RoadUser* users,std::size_t count,const Fences* walls,
                              const TrafficPath& path) {
    using Phase=RoadRecovery::Phase;
    auto& r=car.recovery;
    const auto brake=5.5/hz;
    const auto coast=std::max(0.,car.speed-brake);
    if (r.phase==Phase::braking) {
        if (coast<=0.) {
            r.phase=Phase::stopped;
            ++incidents_.stops;
        }
        return coast;
    }
    const bool backing=r.phase==Phase::reversing;
    const auto* signal=approach(map_->signals,map_->links[car.route->link].room,car.cab);
    const bool allowed=!car.waiting && !car.queue.active() && !car.pass.active() &&
                       (!signal || clock_.allows(signal->code));
    // A clear path forward takes precedence over starting a reverse.
    const bool blocked=backing || (target==0. && car.speed<=0.);
    const bool clear=blocked && allowed && rear_free(car,cars,users,count,walls,path);
    if (r.reverse.step(car.speed,blocked && allowed,clear)) {
        if (!backing) {
            r.phase=Phase::reversing;
            ++incidents_.backouts;
        }
        const auto speed=r.reverse.pedal==Backout::Pedal::throttle ?
            car.speed-car.acceleration/hz : std::min(0.,car.speed+brake);
        return std::max(-car.station*hz,speed);
    }
    if (backing) {
        if (!clear) ++incidents_.interrupted;
        r.phase=Phase::shifting;
        r.reverse={};
    }
    // Brake to rest before engaging first gear. Never reverse through
    // another body or through the beginning of the sampled trajectory.
    if (car.speed<0.) return std::max(-car.station*hz,std::min(0.,car.speed+brake));
    if (r.phase==Phase::shifting) r.phase=Phase::stopped;
    if (car.speed>=Backout::slow && r.phase==Phase::departing) {
        ++incidents_.resumed;
        r={};
    } else if (target>0.) r.phase=Phase::departing;
    else if (car.speed==0.) r.phase=Phase::stopped;
    return car.speed+std::clamp(target-car.speed,-brake,car.acceleration/hz);
}
} // namespace reht2::sim
