#include <reht2/sim/traffic.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
using namespace model;
namespace {
double distance_sq(const Location& a,const Location& b) {
    const double x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z;
}

bool route_to_store(const TrafficNetwork& map,const ParkingSite& site,TrafficPath& path) {
    const auto& parking=*map.parking;
    const auto at=std::find_if(parking.stands.begin(),parking.stands.end(),
        [&](const auto& entry){ return entry.node==site.node; });
    if (at==parking.stands.end()) return false;
    // The local freight market is selected by proximity. Order availability
    // and the original draw among its loading doors remain unobserved.
    const TrafficGoal* best=nullptr;
    for (const auto& goal:parking.stores) {
        if (!(goal.store%100) || at->vertex>=goal.next.size() || !(goal.next[at->vertex].cost>0)) continue;
        if (!best || distance_sq(goal.point,site.position)<distance_sq(best->point,site.position))
            best=&goal;
    }
    return best && path.depart(map,at->vertex,site.position,*best);
}

// A parked truck must allow the rear of a crossing vehicle to pass.
// Sample its projected occupied strip, including an approach from behind.
bool obstructs(const TruckPose& p,const TruckPose& other,double speed,double seconds) {
    if (std::abs(p.z-other.z)>3.) return false;
    const auto dx=p.x-other.x,dy=p.y-other.y;
    const auto c=std::cos(other.yaw),s=std::sin(other.yaw);
    const auto along=dx*c+dy*s,side=dy*c-dx*s;
    if (std::abs(side)>3.2) return false;
    const auto projected=speed*seconds;
    return along>=std::min(0.,projected)-8. && along<=std::max(0.,projected)+2.;
}
} // namespace

bool TrafficStream::park(std::vector<RoadCar>& cars,const Market& market,std::uint64_t now,
                         const std::vector<VehicleSpec>& specs,const std::vector<Variant>& variants) {
    if (!map_ || !map_->parking || started_ || parking_clock_ || tick_ || cars.size()>capacity ||
        now>std::numeric_limits<std::uint64_t>::max()-std::numeric_limits<std::uint32_t>::max()) return false;
    const auto base=cars.size();
    std::vector<RoadCar> additions;
    for (const auto& s:market.stands()) {
        if (!s.hire_until) continue;
        if (s.variant>=variants.size() || additions.size()>=stand_limit) return false;
        const auto& v=variants[s.variant];
        if (v.id!=s.variant || !driveable(v)) return false;
        auto vehicle=describe(v,specs);
        if (!vehicle) return false;
        auto& car=*vehicle;
        const auto index=base+additions.size();
        car.revision=0x80000000u+static_cast<std::uint32_t>(index);
        auto& d=car.departure.emplace();
        d.node=s.site.node;
        d.expires=s.hire_until;
        d.phase=now<d.expires ? Departure::Phase::offer : Departure::Phase::preparing;
        auto& path=paths_[index];
        if (route_to_store(*map_,s.site,path)) {
            path.prepare_lane(*map_,0.);
            car.route=path.position(0.);
            car.exit=path.length();
            car.cab=path.cab(0.);
            car.rooms=1;
            match_road(car);
            final_[index]=true;
            yield_at_[index]=1e9;
        } else {
            // No permitted outgoing segment. Keep the reservation without
            // inventing a heading or moving the truck to another road.
            d.phase=Departure::Phase::unreachable;
            car.cab={s.site.position[0],s.site.position[1],s.site.position[2],0.};
        }
        additions.push_back(car);
    }
    cars.insert(cars.end(),additions.begin(),additions.end());
    parking_clock_=now;
    return true;
}

bool TrafficStream::can_leave(const RoadCar& car,const TrafficPath& path,const std::vector<RoadCar>& cars,
                              const RoadUser* users,std::size_t count,const Fences* walls) const {
    const double end=std::min(14.,path.length());
    for (double d=0.;;d=std::min(d+1.,end)) {
        const auto p=path.cab(d);
        if (walls && !walls->clear(p,hull_radius(car.body))) return false;
        const auto horizon=std::min(4.,1.+.25*d);
        for (std::size_t j=0;j<count;++j)
            if (obstructs(p,users[j].cab,users[j].speed,horizon)) return false;
        for (const auto& other:cars) {
            if (&other==&car || !other.physical()) continue;
            if (obstructs(p,other.cab,other.speed,horizon)) return false;
        }
        if (d>=end) return true;
    }
}
} // namespace reht2::sim
