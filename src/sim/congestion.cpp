#include <reht2/sim/traffic.hpp>
#include <reht2/sim/delivery.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

void Congestion::sample(const RoadUser* users,std::size_t count,const std::vector<RoadCar>& cars) {
    // Count each participant just once, including disjoint pairs. A remote
    // entry in the route scheduler does not represent a nearby vehicle.
    std::vector<const TruckPose*> slow_cabs;
    for (std::size_t j=0;j<count;++j)
        if (users[j].local && std::abs(users[j].speed)<slow) slow_cabs.push_back(&users[j].cab);
    for (const auto& car:cars)
        if (car.local && car.live() && !car.parked() && std::abs(car.speed)<slow) slow_cabs.push_back(&car.cab);
    const auto was=active();
    neighbours=0;
    for (const auto* a:slow_cabs) {
        for (const auto* b:slow_cabs) if (a!=b) {
            const auto x=a->x-b->x,y=a->y-b->y,z=a->z-b->z;
            if (x*x+y*y+z*z<radius*radius) {
                ++neighbours;
                break;
            }
        }
    }
    ++samples;
    if (active() && !was) ++episodes;
}

namespace {
constexpr double change=12.,tail=13.,space=TrafficPath::lane_change;
double fraction(double distance) {
    const auto u=std::clamp(distance/change,0.,1.);
    return u*u*(3.-2.*u);
}

bool occupied(const TruckPose& p,const TruckPose& cab,double speed,double remaining) {
    const auto sight=traffic_sight(p,cab);
    const auto x=sight.forward;
    if (std::abs(p.z-cab.z)>3.+std::abs(x)*.1) return false;
    if (x< -10. && !sight.facing && std::abs(sight.lateral)<2. && std::abs(speed)<1.) return false;
    if (x>remaining+15. && speed>=0. && std::cos(p.yaw-cab.yaw)>.8) return false;
    const auto reach=std::abs(speed)*12.;
    return x>=-12.-reach && x<=remaining+15.+reach &&
           std::abs(sight.lateral-space*.5)<space*.5+3.+.08*std::abs(x);
}
} // namespace

// Both lane changes are measured along the road. Waiting for the blinker
// or an unexpected stop halfway through cannot slide a stationary truck.
double QueueResponse::offset(double at) const noexcept {
    return active() ? space*(fraction(at-from)-fraction(at-obstacle-tail)) : 0.;
}

int QueueResponse::signal(double at) const noexcept {
    if (!active()) return 0;
    if (at<from+change) return 1;
    return at>=obstacle+tail-3. ? -1 : 0;
}

TruckPose QueueResponse::shifted(TruckPose p,double at) const noexcept {
    const auto side=offset(at);
    p.x-=side*std::sin(p.yaw);
    p.y+=side*std::cos(p.yaw);
    const auto slope=(offset(at+.01)-offset(at-.01))/.02;
    p.yaw+=std::atan(slope);
    return p;
}

void TrafficStream::plan_queue(std::vector<RoadCar>& cars,std::uint32_t tick,
                                const RoadUser* users,std::size_t count,const Fences* walls) {
    for (std::size_t i=0;i<cars.size();++i) {
        auto& car=cars[i];
        if (!car.live() || !car.route || car.departure || car.patrol || car.recovery.active() || car.pass.active()) continue;
        if (!car.queue.active() && work_limit(car.cab)<1e9) continue;
        auto& q=car.queue;
        if (q.active()) {
            if (car.station>=q.obstacle+tail+change) {
                ++jam_.returns;
                q={};
                continue;
            }
            if (car.station>q.from) continue;
            // Keep checking the opening during the half-second signal.
            // If it closes, withdraw before moving, with no second horn.
            const auto travel=q.obstacle-q.from+tail+change;
            bool present=false,unsafe=false;
            for (std::size_t j=0;j<count;++j) {
                const auto sight=traffic_sight(car.cab,users[j].cab);
                if (sight.lead && std::abs(sight.forward+car.station-q.obstacle)<.5 &&
                    std::abs(sight.lateral)<=.65 && std::abs(users[j].speed)<.1) present=true;
                else unsafe|=occupied(car.cab,users[j].cab,users[j].speed,travel);
            }
            for (const auto& other:cars) if (&other!=&car && other.physical())
                unsafe|=occupied(car.cab,other.cab,other.speed,travel);
            if (present && !unsafe) continue;
            ++jam_.cancelled;
            q.starts=0;
            continue;
        }
        // A red light, a hold for a crossing, or a distant parking stand
        // alone is no reason to sound the horn or drive round someone.
        const auto* signal=approach(map_->signals,map_->links[car.route->link].room,car.cab);
        if (car.speed>.1 || car.waiting || !car.local || (signal && !clock_.allows(signal->code))) {
            q.waited=0;
            continue;
        }
        double gap=30.;
        const RoadUser* blocker=nullptr;
        bool queued=false;
        for (std::size_t j=0;j<count;++j) if (std::abs(users[j].speed)<.1) {
            const auto s=traffic_sight(car.cab,users[j].cab);
            if (!s.lead || s.forward>=gap) continue;
            gap=s.forward;
            blocker=&users[j];
            queued=true;
        }
        for (const auto& other:cars) if (&other!=&car && other.physical() && other.speed<.1) {
            const auto s=traffic_sight(car.cab,other.cab);
            if (!s.lead || s.forward>=gap) continue;
            gap=s.forward;
            blocker=nullptr;
            queued=!other.waiting && !other.parked();
        }
        if (!queued) {
            q.waited=0;
            continue;
        }
        q.waited+=12;
        if (q.waited==QueueResponse::alert_after) ++jam_.horns;
        if (q.waited<QueueResponse::alert_after || !blocker || gap<19. ||
            std::abs(traffic_sight(car.cab,blocker->cab).lateral)>.65) continue;
        const auto distance=gap+tail+change;
        if (paths_[i].pass_zone(*map_,car.station,distance,5.,walls)!=PassBlock::clear) continue;
        // Reserve the entire manoeuvre, not just the gap beside the cab.
        bool blocked=false;
        for (std::size_t j=0;j<count;++j) if (&users[j]!=blocker)
            blocked|=occupied(car.cab,users[j].cab,users[j].speed,distance);
        for (const auto& other:cars) if (&other!=&car && other.physical())
            blocked|=occupied(car.cab,other.cab,other.speed,distance);
        if (!blocked) {
            q.from=car.station;
            q.obstacle=car.station+gap;
            q.starts=tick+hz/2;
            ++jam_.detours;
        }
    }
}

bool TrafficStream::place(std::vector<RoadCar>& cars,std::uint32_t variant,std::uint32_t link,
                          double along,std::uint32_t goal,double speed,const Fences& fences) {
    for (const auto& group:fleet_)
        for (const auto& car:group) if (car.variant==variant)
            return place_as(cars,car,link,along,goal,speed,fences);
    return false;
}

bool TrafficStream::place_as(std::vector<RoadCar>& cars,const RoadCar& spec,std::uint32_t link,
                             double along,std::uint32_t goal,double speed,const Fences& fences) {
    if (started_ || tick_ || !map_ || cars.size()>slots || counts_.created>=density_ ||
        !(speed>=0. && speed<=28.)) return false;
    const auto slot=std::find_if(cars.begin(),cars.end(),[](const auto& c){ return !c.departure && !c.patrol && !c.live(); });
    if (slot==cars.end()) return false;
    TrafficPath path;
    if (!path.start(*map_,link,along,goal) || path.length()<30.) return false;
    path.prepare_lane(*map_,0.);
    const auto cab=path.cab(0.);
    if (!fences.clear(cab,2.1) || !work_clear(cab,2.1)) return false;
    for (const auto& other:cars) if (other.live() && std::abs(cab.z-other.cab.z)<3. &&
        std::hypot(cab.x-other.cab.x,cab.y-other.cab.y)<12.) return false;
    const auto i=static_cast<std::size_t>(slot-cars.begin());
    *slot=spec;
    slot->revision=++counts_.created;
    ++counts_.classes[static_cast<std::size_t>(slot->kind)];
    counts_.peak=counts_.created;
    slot->rooms=1;
    counts_.longest=std::max(counts_.longest,1u);
    slot->cab=cab;
    slot->route=path.position(0.);
    match_road(*slot);
    slot->exit=path.length();
    slot->speed=speed;
    paths_[i]=std::move(path);
    yield_at_[i]=1e9;
    return true;
}

} // namespace reht2::sim
