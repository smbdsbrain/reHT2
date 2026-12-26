#include <reht2/sim/traffic.hpp>
#include <reht2/sim/freight.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

double Patrol::pace(double filtered_speed) noexcept {
    // Background advance is independent of the warning lights.
    return 1.3*std::max(50./3.6,filtered_speed);
}

bool Patrol::detects(double distance,double speed) const noexcept {
    return post_kmh && condition>.3 && distance<50. && speed>post_kmh/3.6;
}

PatrolResponse PatrolResponse::decide(unsigned warning,double condition,double distance,
                                       double forward,double speed,double player_speed) noexcept {
    if (!(condition>.3)) return {false,true,false,true};
    if (!warning || warning>=20 || !(distance<100.)) return {};
    const bool target_still=player_speed<1.;
    const bool brake=distance<40. && (target_still || (forward>0. && distance>20.));
    return {true,brake,brake && target_still && speed<1.,false};
}

void PatrolLog::report() noexcept {
    if (!warning) {
        ++alerts;
        warning=1;
    }
}

void PatrolLog::update(std::uint32_t tick,bool heard,bool stopped,double player_speed) noexcept {
    if (!heard || !warning || restricted()) return;
    if (warning==1) {
        ++calls;
        warning=2;
        since=tick;
    } else if (player_speed>1.) {
        if (warning==2 && tick-since>30*hz) {
            ++repeats;
            warning=3;
            since=tick;
        } else if (warning==3 && tick-since>20*hz) {
            ++ignored;
            warning=4;
            since=tick;
        }
    }
    if (stopped) {
        ++complied;
        warning=0;
    }
}

unsigned TrafficStream::patrol_draw(unsigned bound) noexcept {
    patrol_seed_=1664525u*patrol_seed_+1013904223u;
    return static_cast<unsigned>((std::uint64_t{patrol_seed_}*bound)>>32);
}

bool TrafficStream::deploy(std::vector<RoadCar>& cars,const Fences& fences,
                           const std::vector<VehicleSpec>& specs,const std::vector<Variant>& variants,
                           const std::vector<PatrolStart>& grid) {
    if (!map_ || spans_.empty() || tick_ || started_ || patrols_.deployed ||
        cars.size()>capacity+stand_limit || grid.size()>patrol_limit) return false;
    const auto selected=std::find_if(variants.begin(),variants.end(),[](const auto& v){
        return v.police && !v.mafia && v.kind==VehicleKind::car;
    });
    if (selected==variants.end()) return false;
    const auto prototype=describe(*selected,specs);
    if (!prototype || prototype->body!=Body::car || (grid.empty() && sites_.empty())) return false;
    const auto initial=patrol_seed_;
    std::vector<RoadCar> additions;
    std::vector<TrafficPath> paths;
    const auto add=[&](const PatrolStart& site) {
        if (!(site.speed>=0. && site.speed<=70. && site.condition>=0. && site.condition<=1.) ||
            (site.post_kmh && (site.post_kmh<=5 || site.post_kmh>360 || site.speed!=0.))) return false;
        TrafficPath lane;
        if (!lane.start(*map_,site.link,site.along,site.goal) || lane.length()<30.) return false;
        lane.prepare_lane(*map_,0.);
        const auto cab=lane.cab(0.);
        const auto close=[&](const RoadCar& other){
            return other.live() && std::abs(cab.z-other.cab.z)<3. &&
                   std::hypot(cab.x-other.cab.x,cab.y-other.cab.y)<12.;
        };
        if (!fences.clear(cab,2.1) || !works_.clear(cab,2.1) || std::any_of(cars.begin(),cars.end(),close) ||
            std::any_of(additions.begin(),additions.end(),close)) return false;
        auto unit=*prototype;
        unit.cab=cab;
        unit.revision=0x40000000u+static_cast<unsigned>(additions.size());
        unit.speed=site.speed;
        unit.rooms=1;
        unit.route=lane.position(0.);
        unit.exit=lane.length();
        unit.patrol=Patrol{site.post_kmh,site.condition,{}};
        unit.patrol->accepts=grid.empty() ? ((patrol_seed_^unit.revision)&1u)!=0 : site.accepts;
        match_road(unit);
        additions.push_back(std::move(unit));
        paths.push_back(std::move(lane));
        return true;
    };
    if (grid.empty()) {
        for (unsigned attempt=0;attempt<patrol_limit*24 && paths.size()<patrol_limit;++attempt) {
            const auto& site=sites_[patrol_draw(static_cast<unsigned>(sites_.size()))];
            const auto goal=patrol_draw(static_cast<unsigned>(map_->goals.size()));
            add({site.link,goal,site.along,Patrol::pace(0.)});
        }
        if (paths.size()!=patrol_limit) {
            patrol_seed_=initial;
            return false;
        }
    } else {
        for (const auto& site:grid) if (!add(site)) return false;
    }
    for (std::size_t j=0;j<paths.size();++j) {
        const auto i=cars.size()+j;
        paths_[i]=std::move(paths[j]);
        yield_at_[i]=1e9;
    }
    cars.insert(cars.end(),additions.begin(),additions.end());
    patrols_.deployed=static_cast<unsigned>(additions.size());
    return true;
}

bool TrafficStream::seen(const std::vector<RoadCar>& cars,const model::TruckPose& p) noexcept {
    return std::any_of(cars.begin(),cars.end(),[&](const auto& car) {
        return car.patrol && car.live() && TrafficLaw::in_range(car.cab,p);
    });
}

void TrafficStream::accident(const std::vector<RoadCar>& cars,const model::Itinerary& route,
                             std::uint32_t mm,const Motion& human,const Motion& other,
                             const Contact& hit,bool police) {
    if (!hit || !patrols_.deployed || (!police && !seen(cars,human.from))) return;
    const auto c=std::cos(human.from.yaw),s=std::sin(human.from.yaw);
    const auto x=human.speed*c-other.speed*std::cos(other.from.yaw);
    const auto y=human.speed*s-other.speed*std::sin(other.from.yaw);
    if (!severity(std::hypot(x,y),human.mass)) return;
    const auto yaw=road_lane(route,mm*.001,0.).yaw;
    const auto angle=human.from.yaw-yaw;
    // WAY supplies a road tangent, but no verified continuous marking.
    // Avoid assigning a full-line offence just from lateral displacement.
    const bool closing=human.speed*(c*hit.nx+s*hit.ny)<0;
    const auto why=fault({human.speed,std::cos(angle),human.speed*std::sin(angle),false,false,closing});
    // Working estimate of the other body's damage, independent of cargo fragility.
    const auto damage=1.-after_impact(1.,0.,hit.impulse/other.mass);
    if (law_.crash(tick_,why,damage,police,true)) patrols_.report();
}

bool TrafficStream::respond(std::vector<RoadCar>& cars,const RoadUser* player) {
    // A report is a property of the player. All cars must see the same
    // warning before any driver can acknowledge or clear it.
    if (law_.expire(tick_) && !law_.pending().amount() && !independent_alert_) clear_violation();
    detector_fraction_=0;
    if (!player) clear_violation();
    else {
        patrol_pace_+=(std::max(0.,player->speed)-patrol_pace_)/(30.*hz);
        for (auto& car:cars) if (car.patrol && car.physical() && car.patrol->post_kmh) {
            const auto d=std::hypot(car.cab.x-player->cab.x,car.cab.y-player->cab.y,car.cab.z-player->cab.z);
            if (d<100 && car.patrol->condition>.3)
                detector_fraction_=std::max(detector_fraction_,d/100.);
            if (!stealth_ && car.patrol->detects(d,player->speed)) {
                law_.speeding(player->speed,car.patrol->post_kmh);
                car.patrol->post_kmh=0;
                ++patrols_.detected;
                report_violation();
            }
        }
    }
    bool changed=false,heard=false,stopped=false;
    for (auto& car:cars) if (car.patrol && car.live()) {
        auto& p=*car.patrol;
        const auto before=p.response.priority;
        const auto distance=player && car.local ?
            std::hypot(car.cab.x-player->cab.x,car.cab.y-player->cab.y,car.cab.z-player->cab.z) : 1e9;
        const auto ahead=player ? traffic_sight(player->cab,car.cab).forward : 0.;
        p.response=PatrolResponse::decide(patrols_.warning,p.condition,distance,ahead,
                                          car.speed,player ? player->speed : 0.);
        if (car.priority()!=before) {
            changed=true;
            if (before) ++patrols_.releases;
            else {
                ++patrols_.activations;
                p.post_kmh=0;
                car.waiting=false;
            }
        }
        if (car.priority()) {
            heard=true;
            ++patrols_.active_ticks;
            if (p.response.brake) ++patrols_.braking;
            if (p.response.stopped) stopped=true;
        }
    }
    auto& air=pursuit_.air;
    air.step(tick_,patrols_,player,pursuit_.shelter);
    if (player && air.sight) {
        heard=true;
        if (std::abs(player->speed)<1.) stopped=true;
        if (tick_-air.contact>=AirPatrol::warning && patrols_.warning==2) {
            ++patrols_.repeats;
            patrols_.warning=3;
            patrols_.since=tick_;
        }
    }
    const auto complied=patrols_.complied;
    patrols_.update(tick_,heard,stopped,player ? player->speed : 0.);
    if (patrols_.complied!=complied) {
        if (law_.collect() && law_.receipt().stolen) wanted_=0;
        independent_alert_=false;
    }
    return changed;
}

void TrafficStream::advance_patrol(RoadCar& car,TrafficPath& path,std::size_t index) {
    if (!final_[index] && car.exit-car.station<100.) {
        const auto n=static_cast<unsigned>(map_->goals.size());
        const auto pick=patrol_draw(n);
        final_[index]=true;
        for (unsigned j=0;j<n;++j) if (path.extend(*map_,(pick+j)%n,true)) {
            car.exit=path.length();
            final_[index]=false;
            break;
        }
    }
    if (car.local || car.patrol->approaching) return;
    path.prepare_lane(*map_,car.station);
    // Keep an independent WAY position even outside the player's physics
    // area. A patrol does not expire or consume a random traffic slot.
    car.speed=car.patrol->post_kmh || car.patrol->response.disabled ? 0. : Patrol::pace(patrol_pace_);
    car.station=std::min(car.exit,car.station+car.speed/hz);
    car.cab=path.cab(car.station);
    advance(car,path);
    if (!car.live()) remove(car);
}
} // namespace reht2::sim
