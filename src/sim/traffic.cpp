#include <reht2/sim/traffic.hpp>
#include <reht2/sim/rockfall.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/rival_motion.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double interval=5.;
constexpr double pi=3.141592653589793;
std::size_t sample_at(double s) { return static_cast<std::size_t>(s/interval); }

double separation(const TruckPose& p,const TruckPose& q) {
    const auto x=p.x-q.x,y=p.y-q.y,z=p.z-q.z;
    return x*x+y*y+z*z;
}

// A slow turning cab can stop across another driver's path. Once it
// occupies that strip, the approaching driver must wait for the tail.
// Check the current footprint even when a time-of-arrival prediction
// based on the cab's speed alone would skip it.
std::optional<double> across_lane(const TruckPose& eye,const RoadCar& car) {
    if (car.speed>=6. || std::abs(eye.z-car.cab.z)>2.5) return {};
    const auto turn=car.cab.yaw-eye.yaw;
    const auto along=std::cos(turn),side=std::sin(turn);
    if (std::abs(side)<.5 || along>.5) return {};
    const auto view=traffic_sight(eye,car.cab);
    const auto rear=car.body==Body::car ? 2.5 : 6.4;
    const auto part=std::clamp(view.lateral/side,0.,rear);
    const auto gap=view.forward-part*along;
    if (gap<=0. || gap>35. || std::abs(view.lateral-part*side)>3.2) return {};
    return gap;
}

// The player and nearby rivals can be off the current link. Forecast the
// truck's occupied length in physical space. A stationary cab still blocks
// a lane, and a crossing truck can leave its tail in the way after turning.
std::optional<double> occupied_lane(const RoadCar& car,const TrafficPath& path,const RoadUser& other) {
    const auto& cab=other.cab;
    const auto speed=std::max(5.,car.speed);
    const auto reach=std::min({5.*speed,car.exit-car.station,16.+speed+speed*speed/8.});
    const auto sight=traffic_sight(car.cab,cab);
    if (sight.forward< -8. || sight.forward>reach+8.+std::abs(other.speed)*5. ||
        std::abs(sight.lateral)>reach*.35+12.+std::abs(other.speed)*5.) return {};
    if (sight.lead && std::cos(cab.yaw-car.cab.yaw)>.95 && other.speed>car.speed*.7) return {};

    if (other.speed>=0. && other.delivery_m && across_lane(cab,car)) return {};
    const auto turn=std::clamp(cab.yaw_rate,-.6,.6);
    for (double d=1.;d<=reach;d+=2.) {
        const double t=d/speed;
        const auto p=car.shifted(path.cab(car.station+d),car.station+d);
        if (std::abs(p.z-cab.z)>3.) continue;
        // Hold the measured yaw rate for at most a second. Extrapolate
        // along the resulting tangent, not around an endless circle.
        const auto dt=std::min(t,1.);
        const auto mean=cab.yaw+turn*dt*.5;
        const auto heading=cab.yaw+turn*dt;
        const auto c=std::cos(heading),s=std::sin(heading);
        const auto x=cab.x+other.speed*(dt*std::cos(mean)+(t-dt)*c);
        const auto y=cab.y+other.speed*(dt*std::sin(mean)+(t-dt)*s);
        const auto dx=p.x-x,dy=p.y-y;
        const auto back=std::clamp(-dx*c-dy*s,0.,6.4);
        const auto u=dx+c*back,v=dy+s*back;
        // A vehicle arriving from the opposite direction may be about
        // to cross the lane. Leave room for it to clear at a shallow angle.
        if (u*u+v*v<3.2*3.2) return car.station+d-(sight.facing ? 19. : (sight.lead && std::abs(other.speed)<.1 ? 14. : 9.));
    }
    return {};
}

std::optional<double> signal_stop(const TrafficNetwork& map,const TrafficPath& path,
                                 const RoadCar& car,const SignalClock& clock) {
    if (map.signals.rooms.empty()) return {};
    const auto horizon=std::min(car.exit-car.station,24.+car.speed*car.speed/8.);
    for (double d=0.;d<horizon;d+=5.) {
        const auto& room=map.links[path.position(car.station+d).link].room;
        if (!map.signals.rooms.count(room)) continue;
        const auto p=d==0. ? car.cab : path.cab(car.station+d);
        const auto* arm=approach(map.signals,room,p);
        if (!arm) continue;
        const auto gap=d-arm->distance.side(p);
        if (clock.stop(arm->code,gap,car.speed)) return car.station+gap-3.;
        break;
    }
    return {};
}

double rounded(double v) { return std::round(v*1e6)*1e-6; }
} // namespace

TrafficSight traffic_sight(const TruckPose& eye,const TruckPose& other) noexcept {
    const double dx=other.x-eye.x,dy=other.y-eye.y,c=std::cos(eye.yaw),s=std::sin(eye.yaw);
    const double distance=dx*c+dy*s, side=dy*c-dx*s, heading=std::cos(eye.yaw-other.yaw);
    return {distance,side,heading<0,heading>.7 && distance>0 && distance<=55. &&
            std::abs(side)<3.3 && std::abs(eye.z-other.z)<=3.};
}

std::optional<double> rear_gap(const TruckPose& eye,const RoadUser& other) noexcept {
    if (!other.rear) return {};
    const auto& p=other.rear.from;
    if (std::abs(eye.z-other.cab.z-p.z)>3.) return {};
    const auto dx=other.cab.x+p.x-eye.x,dy=other.cab.y+p.y-eye.y;
    const auto c=std::cos(eye.yaw),s=std::sin(eye.yaw);
    const auto along=dx*c+dy*s,side=dy*c-dx*s;
    // Clip the line segment in the observer's frame. A trailer can
    // straddle the lane with both ends outside it.
    const auto step=std::sin(p.yaw-eye.yaw);
    double begin=0.,end=other.rear.span;
    if (std::abs(step)<1.e-9) {
        if (std::abs(side)>3.2) return {};
    } else {
        const auto a=(side-3.2)/step,b=(side+3.2)/step;
        begin=std::max(begin,std::min(a,b));
        end=std::min(end,std::max(a,b));
        if (end<begin) return {};
    }
    const auto forward=std::cos(p.yaw-eye.yaw);
    const auto a=along-begin*forward,b=along-end*forward;
    if (std::max(a,b)<=0. || std::min(a,b)>55.) return {};
    return std::max(0.,std::min(a,b));
}

double trailer_limit(const TruckPose& eye,double speed,const RoadUser& other) noexcept {
    const auto gap=rear_gap(eye,other);
    if (!gap) return 1.e9;
    const auto along=std::cos(other.rear.from.yaw-eye.yaw);
    // Headway is normally measured to a cab with 6.4 m of truck behind
    // it. Here the reference point is already the rearmost occupied axle.
    if (*gap<=3.) return 0.;
    if (along<.7) return stopping_limit(*gap,4.,5.);
    return following_limit(std::max(0.,along*other.speed),*gap,speed,8.);
}

double following_limit(double ahead,double gap,double speed,double clearance) noexcept {
    return std::max(0.,ahead+.65*(gap-clearance-.55*speed));
}

double stopping_limit(double gap,double deceleration,double margin) noexcept {
    return std::sqrt(2.*std::max(0.,deceleration)*std::max(0.,gap-margin));
}

double queue_limit(double ahead,double gap,double speed) noexcept {
    // At a red light both drivers may have to brake to rest. Let the truck
    // in front use its available braking distance, reserving room for both
    // bodies even at the bottom of the speed range.
    const auto leader=std::max(0.,ahead);
    const auto braking=std::sqrt(leader*leader+3.4*std::max(0.,gap-16.));
    return std::min(braking,following_limit(leader,gap,speed,15.));
}

bool traffic_candidate(const Variant& v) noexcept {
    if (v.police || v.mafia || v.kind==VehicleKind::semitrailer) return false;
    return v.kind==VehicleKind::car ? v.traffic : v.trucker;
}

TruckPose road_lane(const Itinerary& route,double metres,double offset) {
    const auto mm=static_cast<std::uint32_t>(std::max(0.,metres)*1000+.5);
    auto p=locate(route,mm);
    const auto a=locate(route,mm<3000 ? 0 : mm-3000);
    const auto b=locate(route,mm+3000);
    const double yaw=std::atan2(b[1]-a[1],b[0]-a[0]);
    const double left=route.length()*.001-metres;
    const auto blend=std::clamp((35-left)/25.,0.,1.);
    const auto& area=*route.receiver;
    const auto& end=route.marks.back().xyz;
    p[0]+=(area.centre[0]-end[0])*.5*blend-offset*(1-blend)*std::sin(yaw);
    p[1]+=(area.centre[1]-end[1])*.5*blend+offset*(1-blend)*std::cos(yaw);
    return {p[0],p[1],p[2],yaw};
}

std::optional<RoadCar> TrafficStream::describe(const Variant& v,const std::vector<VehicleSpec>& specs) {
    if (v.slot>=specs.size()) return {};
    const auto& tech=specs[v.slot];
    if (tech.slot!=v.slot || !std::isfinite(tech.mass_kg) || tech.mass_kg<100 ||
        tech.mass_kg>100000 || (tech.body==Body::none && v.kind!=VehicleKind::tractor)) return {};
    RoadCar car;
    car.slot=v.slot;
    car.variant=v.id;
    car.mass=tech.mass_kg;
    car.kind=v.kind;
    // TECH's Body is a cargo compatibility flag. A tractor without
    // a cargo bed still collides as a truck.
    car.body=v.kind==VehicleKind::tractor ? Body::truck : tech.body;
    // Working free-flow profile. Specific power affects both cruising
    // and acceleration. No speeds are read from later observations.
    const auto power=735.5*v.horsepower/car.mass;
    car.acceleration=std::clamp(power*.048,.65,2.9);
    car.cruise=v.kind==VehicleKind::car ? std::clamp(16.+power*.12,18.,27.) :
                                           std::clamp(10.+power*.25,13.,22.);
    return car;
}

bool TrafficStream::prepare(const Itinerary& road,const Fences& fences,const std::vector<VehicleSpec>& specs,
                            const std::vector<Variant>& variants,std::uint32_t seed,unsigned density) {
    if (map_ || !spans_.empty() || !road.receiver || road.marks.size()<2 || road.length()<100000 ||
        road.length()>100000000 || density>capacity) return false;
    decltype(fleet_) fleet;
    for (const auto& v:variants) if (traffic_candidate(v)) {
        auto car=describe(v,specs);
        if (!car) return false;
        fleet[static_cast<std::size_t>(v.kind)].push_back(*car);
    }
    if (density && fleet[0].empty() && fleet[1].empty() && fleet[2].empty()) return false;
    fleet_=std::move(fleet);
    seed_=seed^0x416d6249u;
    patrol_seed_=seed^0x706f6c35u;
    decision_=seed^0x67616e67u;
    pursuit_.random=seed^0x61697231u;
    density_=density;
    const auto n=road.length()/5000+2;
    spans_.resize(n);
    auto mark=road.marks.begin()+1;
    double end=25.;
    for (unsigned i=0;i<n;++i) {
        auto& span=spans_[i];
        const auto mm=std::min(i*5000,road.length());
        while (mark+1!=road.marks.end() && mark->mm<mm) ++mark;
        const auto width=mark->width_m>0 ? mark->width_m : 14.;
        const auto s=mm*.001;
        // The middle of each half of a two-way carriageway. Allow room
        // for the tail of a lorry when its cab cuts across a bend.
        span.offset=std::clamp(width*.25,0.,3.2);
        while (span.offset>0. && !fences.clear(road_lane(road,s,-span.offset),2.1))
            span.offset=std::max(0.,span.offset-.5);
        span.two_way=!(mark->flags&0x5cu) && span.offset>=2.6 &&
                     fences.clear(road_lane(road,s,span.offset),2.1);
        // Keep a reverse car out of a one-way or obstructed span even at
        // the end of its journey. Trace the boundary in the travel direction.
        if (!span.two_way) end=s+12.;
        span.reverse_end=end;
        if (!(mark->flags&0x50u) && span.offset>=1.8) {
            const double rate=mark->road_class==2 ? .5 : mark->road_class==3 ? .25 : 1.;
            span.weight=static_cast<unsigned>(1000*rate*std::min(1.,std::sqrt(width/14.)));
        }
        if (i && i+1<n) {
            const auto a=locate(road,mm-5000), b=locate(road,mm), c=locate(road,mm+5000);
            const double x=b[0]-a[0],y=b[1]-a[1],u=c[0]-b[0],v=c[1]-b[1];
            const double bend=std::abs(std::atan2(x*v-y*u,x*u+y*v));
            if (bend>.001) span.limit=span.opposite=std::clamp(std::sqrt(3.*interval/bend),5.,28.);
        }
    }
    for (auto i=n-1;i>0;--i) {
        auto& a=spans_[i-1];
        const auto& b=spans_[i];
        a.offset=std::min(a.offset,b.offset+.5);
        a.limit=std::min(a.limit,std::sqrt(b.limit*b.limit+5.*interval));
    }
    for (unsigned i=1;i<n;++i) {
        auto& b=spans_[i];
        const auto& a=spans_[i-1];
        b.offset=std::min(b.offset,a.offset+.5);
        b.opposite=std::min(b.opposite,std::sqrt(a.opposite*a.opposite+5.*interval));
    }
    return true;
}

unsigned TrafficStream::draw(unsigned bound) noexcept {
    seed_=seed_*1664525u+1013904223u;
    return static_cast<unsigned>((std::uint64_t{seed_}*bound)>>32);
}

double TrafficStream::right(double s) const noexcept {
    if (spans_.size()<2 || !(s>=0 && s<interval*static_cast<double>(spans_.size()-1))) return 0;
    const auto i=sample_at(s);
    const auto a=spans_[i].offset,b=spans_[i+1].offset;
    return -(a+(b-a)*(s/interval-static_cast<double>(i)));
}

double TrafficStream::right(const Itinerary& route,double metres) const {
    const auto offset=right(metres);
    const auto* site=worksite();
    if (!site || site->kind!=Hazard::lane) return offset;
    if (!site->lanes.empty()) {
        double from=0.;
        for (const auto& leg:route.legs) {
            if (metres<=leg.end_mm*.001) {
                if (const auto* guide=site->guide(leg.link,leg.forward))
                    return guide->offset(leg.forward ? metres-from : leg.end_mm*.001-metres,offset);
                break;
            }
            from=leg.end_mm*.001;
        }
        return offset;
    }
    const auto p=road_lane(route,metres,offset);
    return offset+WorkLane::project(*site,p).adjust(*site);
}

bool TrafficStream::work_clear(const TruckPose& p,double radius) const noexcept {
    return works_.clear(p,radius) && (!map_ || !map_->events || slide_clear(*map_->events,p,radius));
}

Contact TrafficStream::resolve_walls(Motion& move,const Fences& fences) const noexcept {
    const auto fixed=fences.resolve(move);
    const auto dynamic=works_.resolve(move);
    const auto best=fixed.impulse>=dynamic.impulse ? fixed : dynamic;
    if (!map_ || !map_->events) return best;
    const auto terrain=resolve_slide(*map_->events,move);
    return terrain.impulse>best.impulse ? terrain : best;
}

std::optional<double> TrafficStream::crossing(const Itinerary& route,const RoadUser& user,
                                               const RoadCar& car,std::size_t index) const {
    if (!user.delivery_m || !car.route || index>=paths_.size() ||
        separation(user.cab,car.cab)>135.*135.) return {};
    if (const auto occupied=across_lane(user.cab,car)) return occupied;
    if (car.speed<1.) return {};
    const auto view=traffic_sight(user.cab,car.cab);
    if (view.forward<=0 || std::cos(user.cab.yaw-car.cab.yaw)>.5) return {};
    // When turning across oncoming traffic, look along both lanes. Include
    // the time taken by the rear of a lorry to clear the conflict point.
    const auto speed=std::max(4.,user.speed);
    const auto here=*user.delivery_m;
    const auto reach=std::min(speed*4.,route.length()*.001-here);
    for (double d=2.;d<=reach;d+=2.) {
        const auto own=road_lane(route,here+d,right(route,here+d));
        const auto side=(own.y-user.cab.y)*std::cos(user.cab.yaw)-(own.x-user.cab.x)*std::sin(user.cab.yaw);
        if (view.facing && side<1. && view.lateral>=1.) continue;
        const double eta=d/speed;
        const auto from=std::max(0.,eta-1.);
        const auto to=std::min(eta+1.+6./speed,5.);
        for (auto t=from;t<=to;t+=.15) {
            const auto s=car.station+t*car.speed;
            if (s>car.exit) break;
            const auto other=car.shifted(paths_[index].cab(s),s);
            if (separation(own,other)<4.*4. && std::abs(own.z-other.z)<=3.) return d;
        }
    }
    return {};
}

TruckPose TrafficStream::pose(const Itinerary& route,double s,bool reverse) const {
    auto p=road_lane(route,s,reverse ? -right(s) : right(s));
    if (reverse) p.yaw=std::remainder(p.yaw+pi,2*pi);
    return p;
}

void TrafficStream::assign(RoadCar& car,std::uint32_t tick) {
    const auto roll=draw(100);
    unsigned kind=roll<65 ? 0 : roll<77 ? 1 : 2;
    while (fleet_[kind].empty()) kind=(kind+1)%3;
    const auto& group=fleet_[kind];
    car=group[draw(static_cast<unsigned>(group.size()))];
    car.revision=++counts_.created;
    ++counts_.classes[kind];
    car.born=tick;
    car.cruise*=.86+draw(26)*.01;
}

bool TrafficStream::connect(const Itinerary& road,TrafficNetwork map) {
    // An isolated parking simulation needs no player itinerary.
    const bool isolated=map.parking && road.legs.empty() && road.marks.empty();
    if (map_ || started_ || (spans_.empty() && !isolated) || map.dataset!=road.dataset || map.closed!=road.closed ||
        map.links.empty() || map.goals.empty() || map.goals.size()>64) return false;
    std::vector<Site> sites;
    std::vector<Common> common(map.links.size());
    double from=0.;
    for (const auto& leg:road.legs) {
        if (!leg.joint) {
            if (leg.link>=common.size() || map.links[leg.link].room!=leg.room) return false;
            common[leg.link]={from,leg.forward};
        }
        from=leg.end_mm*.001;
    }
    for (std::size_t i=0;i<map.links.size();++i) {
        const auto& link=map.links[i];
        if (link.marks.size()<2 || !(link.length()>0 && link.length()<=100000.)) return false;
        if ((link.flags&0x50u) || link.width<5. || (!link.legal(true) && !link.legal(false))) continue;
        // A random point per roughly 20 m of road, weighted by the actual
        // length of the last piece. Short links do not get extra traffic.
        const auto n=static_cast<unsigned>(std::ceil(link.length()/20.));
        const double spacing=link.length()/n;
        const double rate=link.road_class==2 ? .5 : link.road_class==3 ? .25 : 1.;
        const auto weight=static_cast<unsigned>(50.*spacing*rate*std::min(1.,std::sqrt(link.width/14.)));
        if (!weight) continue;
        if (sites.size()+n>1000000) return false;
        for (unsigned j=0;j<n;++j) {
            const auto s=(j+.5)*spacing;
            sites.push_back({static_cast<std::uint32_t>(i),s,TrafficPath::point(link,s),weight});
        }
    }
    if (sites.empty() && density_) return false;
    if (map.events && !works_.prepare(map,seed_)) return false;
    common_=std::move(common);
    sites_=std::move(sites);
    map_=std::move(map);
    return true;
}

bool TrafficStream::populate(std::vector<RoadCar>& cars,std::uint32_t tick,
                             const RoadUser* users,std::size_t count,const Fences* walls) {
    const auto it=std::find_if(cars.begin(),cars.end(),[](const auto& car){ return !car.departure && !car.patrol && !car.live(); });
    if (it==cars.end()) return false;
    const auto id=static_cast<std::size_t>(it-cars.begin());
    const auto& player=users[0].cab;
    std::vector<std::pair<unsigned,const Site*>> nearby;
    unsigned total=0;
    for (const auto& site:sites_) {
        const auto& p=site.point;
        const double dx=p[0]-player.x,dy=p[1]-player.y,dz=p[2]-player.z;
        const auto d=dx*dx+dy*dy+dz*dz;
        if (d>=160.*160. && d<=320.*320.) {
            total+=site.weight;
            nearby.emplace_back(total,&site);
        }
    }
    if (!total) return false;
    for (unsigned attempt=0;attempt<8;++attempt) {
        const auto roll=draw(total);
        const auto& site=*std::upper_bound(nearby.begin(),nearby.end(),roll,
            [](unsigned x,const auto& item){ return x<item.first; })->second;
        // A sparse or narrow road may contribute no new driver this period.
        const auto& link=map_->links[site.link];
        const double rate=link.road_class==2 ? .5 : link.road_class==3 ? .25 : 1.;
        // One-way carriageways occur as two separate RSEG records.
        // Each admits only one of the two traffic directions.
        const auto directions=(link.legal(true) && link.legal(false)) ? 1. : .5;
        if (started_ && draw(1000)>=1000.*directions*rate*std::min(1.,std::sqrt(link.width/14.))) return false;
        const auto goal=draw(static_cast<unsigned>(map_->goals.size()));
        auto& path=paths_[id];
        if (!path.start(*map_,site.link,site.along,goal) || path.length()<30.) continue;
        path.prepare_lane(*map_,0.);
        const auto p=path.cab(0.);
        if (separation(p,player)<160.*160. || (walls && !walls->clear(p,2.1)) ||
            !work_clear(p,2.1) || work_limit(p)<1.) continue;
        bool occupied=false;
        for (std::size_t i=0;i<count;++i) if (separation(p,users[i].cab)<28.*28.) occupied=true;
        for (const auto& other:cars) if (other.live()) {
            if (separation(p,other.cab)<28.*28.) occupied=true;
            if (other.pass.active()) {
                const auto sight=traffic_sight(other.cab,p);
                const auto left=other.pass.end-other.station;
                if (sight.forward> -40. && sight.forward<left*3.+30. &&
                    std::abs(sight.lateral)<15.+.08*std::abs(sight.forward) &&
                    std::abs(other.cab.z-p.z)<3.+.12*std::abs(sight.forward)) occupied=true;
            }
        }
        if (occupied) continue;
        assign(*it,tick);
        it->route=path.position(0.);
        match_road(*it);
        it->last_near=tick;
        it->rooms=1;
        counts_.longest=std::max(counts_.longest,1u);
        it->exit=path.length();
        it->cab=p;
        it->reverse=traffic_sight(player,p).facing;
        it->speed=std::min(it->cruise,path.limit(0.));
        // Enter the active area at a speed consistent with the red light.
        // On a very short approach the car may already be stopped.
        if (const auto stop=signal_stop(*map_,path,*it,clock_))
            it->speed=std::min(it->speed,stopping_limit(*stop,4.,0.));
        final_[id]=false;
        yield_at_[id]=1e9;
        if (it->reverse) ++counts_.oncoming;
        return true;
    }
    return false;
}

bool TrafficStream::continue_from(const TrafficStream& old,std::vector<RoadCar>& cars) {
    if (&old==this || !old.map_ || !map_ || started_ || tick_ || old.density_!=density_ ||
        map_->dataset!=old.map_->dataset || map_->closed!=old.map_->closed ||
        old.map_->links.size()!=map_->links.size() || cars.size()>slots) return false;
    for (const auto& car:cars) if (car.route && car.route->link>=common_.size()) return false;
    auto lanes=std::move(spans_);
    auto links=std::move(common_);
    *this=old;
    spans_=std::move(lanes);
    common_=std::move(links);
    // Opponent indices are scoped to one delivery. Escort and protection
    // concern the player and keep their original expiration times.
    street_.held=street_.held_until=0;
    for (auto& car:cars) if (car.route) match_road(car);
    return true;
}

void TrafficStream::match_road(RoadCar& car) const noexcept {
    const auto& p=*car.route;
    const auto& span=common_[p.link];
    car.shared=span.start>=0.;
    car.delivery_m.reset();
    if (car.shared && p.forward==span.forward)
        car.delivery_m=span.start+(p.forward ? p.along : map_->links[p.link].length()-p.along);
}

void TrafficStream::advance(RoadCar& car,const TrafficPath& path) {
    const auto p=path.position(car.station);
    const auto& old=*car.route;
    if (car.patrol) {
        if (p.goal!=old.goal) ++patrols_.renewed;
        if (p.link!=old.link && map_->links[p.link].room!=map_->links[old.link].room) ++car.rooms;
    } else if (!car.departure && p.link!=old.link) {
        if (map_->links[p.link].room!=map_->links[old.link].room) ++car.rooms;
        counts_.longest=std::max(counts_.longest,car.rooms);
        if (car.shared && common_[p.link].start<0) ++counts_.departures;
        if (!car.shared && common_[p.link].start>=0) ++counts_.joins;
        ++counts_.turns;
    }
    if (!car.patrol && p.goal!=old.goal) ++counts_.renewed;
    car.route=p;
    match_road(car);
}

bool TrafficStream::spawn(const Itinerary& road,std::vector<RoadCar>& cars,std::uint32_t tick,
                          double player_m,const RoadUser* users,std::size_t count) {
    auto it=std::find_if(cars.begin(),cars.end(),[](const auto& car){ return !car.live(); });
    if (it==cars.end()) return false;
    const auto max=road.length()*.001-45.;
    for (unsigned attempt=0;attempt<8;++attempt) {
        const auto direction=draw(4);
        const auto s=player_m+(direction==0 ? -1. : 1.)*(160.+draw(161));
        if (s<35. || s>=max) continue;
        const auto& span=spans_[sample_at(s)];
        const bool reverse=direction>=2;
        const auto exit=reverse ? span.reverse_end : max;
        if ((reverse && !span.two_way) || (reverse ? s-exit : exit-s)<85. || draw(1000)>=span.weight)
            continue;
        const auto p=pose(road,s,reverse);
        if (separation(p,users[0].cab)<160.*160.) continue;
        bool occupied=false;
        for (std::size_t i=0;i<count;++i) if (separation(p,users[i].cab)<28.*28.) occupied=true;
        for (const auto& other:cars)
            if (other.live() && separation(p,other.cab)<28.*28.) occupied=true;
        if (occupied) continue;
        assign(*it,tick);
        it->station=s;
        it->reverse=reverse;
        it->exit=exit;
        it->cab=p;
        it->speed=std::min(it->cruise,reverse ? span.opposite : span.limit);
        if (reverse) ++counts_.oncoming;
        return true;
    }
    return false;
}

double TrafficStream::signal_limit(const Itinerary& route,const RoadUser& user,std::uint32_t tick) const noexcept {
    const auto* grid=lights();
    if (!grid || !user.delivery_m) return 1e9;
    const auto start=*user.delivery_m;
    const auto clock=signal_clock(tick,grid->offset);
    const auto limit=[&](const SignalArm& arm,const TruckPose& p,double d) {
        const auto gap=d-arm.distance.side(p);
        return clock.stop(arm.code,gap,user.speed) ? stopping_limit(gap,2.,5.) : 1e9;
    };
    if (const auto* arm=approach(*grid,route,start,user.cab)) return limit(*arm,user.cab,0.);
    // The clipping box can be shorter than the braking distance. Check
    // the intended path before the cab reaches the room, including bends.
    const auto end=start+std::min(165.,22.+user.speed*user.speed/4.);
    auto leg=std::upper_bound(route.legs.begin(),route.legs.end(),start*1000.,
        [](double d,const RoadLeg& l){ return d<l.end_mm; });
    for (auto s=start;leg!=route.legs.end() && s<end;++leg) {
        const auto next=leg->end_mm*.001;
        if (grid->rooms.count(leg->room)) {
            for (double at=s;at<next && at<end;at+=5.) {
                const auto mm=static_cast<std::uint32_t>(std::max(0.,at*1000.));
                const auto a=locate(route,mm),b=locate(route,mm+1000);
                const TruckPose p{a[0],a[1],a[2],std::atan2(b[1]-a[1],b[0]-a[0])};
                if (const auto* arm=approach(*grid,leg->room,p)) return limit(*arm,p,at-start);
            }
        }
        s=next;
    }
    return 1e9;
}

void TrafficStream::observe_signals(const Itinerary& route,double metres,const Motion& move,
                                    SignalUser who,bool& waiting,const std::vector<RoadCar>* observers) {
    if (const auto* grid=lights()) {
        const auto* arm=approach(*grid,route,metres,move.from);
        auto& log=signals_[static_cast<unsigned>(who)];
        const auto before=log.crossed;
        log.observe(arm,clock_,move.from,move.to,move.speed,waiting);
        if (who!=SignalUser::player || !arm) return;
        // The two actions share a single B3D split. JunctionReader checks
        // the inside arm (40 or 41) against the approach before folding it.
        law_.cross(arm->code,clock_.allows(arm->code),false);
        if (log.crossed!=before &&
            law_.cross(40+arm->code%10,true,observers && seen(*observers,move.to))) patrols_.report();
    }
}

void TrafficStream::update(const Itinerary& road,std::vector<RoadCar>& cars,std::uint32_t tick,
                           std::optional<double> player_m,const RoadUser* users,std::size_t count,Moves& moves,
                           const Fences* walls) {
    moves={};
    if (const auto* grid=lights()) clock_=signal_clock(tick,grid->offset);
    if (cars.size()>slots || (spans_.empty() && !parking_clock_)) return;
    tick_=tick;
    bool patrol_change=false;
    if (map_) {
        if (map_->events) {
            const auto p=player_m && count ? users[0].cab : TruckPose{};
            const Location observer{p.x,p.y,p.z};
            works_.update(*map_,map_->events->clock+tick,player_m && count ? &observer : nullptr);
            if (selected_site_!=map_->events->active) {
                selected_site_=map_->events->active;
                patrol_change=true;
                for (std::size_t i=0;i<cars.size();++i) if (cars[i].live() && cars[i].route) {
                    auto& car=cars[i];
                    if (paths_[i].divert(*map_,car.station)) {
                        ++detours_;
                        car.exit=paths_[i].length();
                        final_[i]=false;
                    }
                    paths_[i].prepare_lane(*map_,car.station);
                }
            }
        }
        for (auto& car:cars) if (car.live()) {
            const auto radius=car.local ? RivalMotion::leave_m : RivalMotion::enter_m;
            const bool local=player_m && count && separation(car.cab,users[0].cab)<=radius*radius;
            if (car.patrol) {
                // Start following the lane and its leaders before switching
                // on rigid contacts. A fast car can otherwise materialise
                // inside the back of a queue on a bend.
                car.patrol->approaching=!local && player_m && count &&
                    separation(car.cab,users[0].cab)<=300.*300.;
                if (!local) car.recovery={};
            }
            if (car.patrol && car.local!=local) {
                if (local) ++patrols_.approaches;
                patrol_change=true;
                car.waiting=false;
            }
            car.local=local;
        }
        if (patrols_.deployed || gang_started_) watch(cars,player_m && count ? users : nullptr);
        const bool air=patrols_.restricted() || pursuit_.air.flying() || pursuit_.shot.gun!=Gun::none;
        if (patrols_.deployed || air) {
            if (respond(cars,player_m && count ? users : nullptr)) patrol_change=true;
            for (std::size_t i=0;i<cars.size();++i)
                if (cars[i].patrol && cars[i].live()) advance_patrol(cars[i],paths_[i],i);
        }
        if (patrols_.deployed || gang_started_ || air)
            pursuit_.step(tick_,patrols_,street_,player_m && count ? users : nullptr,cars,walls);
        if (tick && tick%Congestion::period==0) jam_.sample(users,count,cars);
    }
    if (player_m && count) {
        for (auto& car:cars) if (!car.departure && !car.patrol && car.live()) {
            const auto d=separation(car.cab,users[0].cab);
            if (car.route && d<=100.*100.) car.last_near=tick;
            const bool expired=car.route ? tick-car.last_near>=72*hz : (d>330.*330. && tick-car.born>=72*hz);
            if (d>700.*700. || (expired && !(car.local && jam_.active())) ||
                (jam_.active() && !car.local && !car.queue.active())) {
                remove(car);
            }
        }
        if (!started_ || tick%((map_ ? 5 : 3)*hz)==0) {
            auto live=counts_.created-counts_.removed;
            if (live<density_ && jam_.active()) ++jam_.suppressed;
            for (unsigned n=started_ ? 1 : 3;n && live<density_ && !jam_.active();--n) {
                const auto added=map_ ? populate(cars,tick,users,count,walls) :
                                      spawn(road,cars,tick,*player_m,users,count);
                if (!added) break;
                ++live;
            }
            started_=true;
            counts_.peak=std::max(counts_.peak,live);
        }
    }
    const bool poll=tick%12==0 || tick==1;
    if (map_ && (poll || patrol_change)) {
        // Use the previous state for both members of every pair. Keep
        // braking for the selected stop line between decisions (100 ms).
        yield_at_.fill(1e9);
        if (poll) plan_queue(cars,tick,users,count,walls);
        for (std::size_t i=0;i<cars.size();++i) {
            const auto& a=cars[i];
            if (!a.physical() || !a.route || a.parked()) continue;
            if (!a.priority()) {
                if (const auto stop=signal_stop(*map_,paths_[i],a,clock_)) yield_at_[i]=*stop;
            }
            for (std::size_t j=0;j<count;++j) {
                if (const auto point=occupied_lane(a,paths_[i],users[j]))
                    yield_at_[i]=std::min(yield_at_[i],*point);
            }
            for (std::size_t j=0;j<i;++j) {
                const auto& b=cars[j];
                if (!b.physical() || !b.route || b.parked() || separation(a.cab,b.cab)>150.*150.) continue;
                // A connector from the yard crosses the main carriageway
                // before merging into the far lane. Give through traffic
                // priority while both vehicles can still stop.
                const bool minor=(map_->links[a.route->link].flags&16u)!=0;
                const bool other=(map_->links[b.route->link].flags&16u)!=0;
                auto priority=minor==other ? std::nullopt : std::optional<bool>{!minor};
                // Priority changes a negotiable conflict, never an occupied crossing.
                const bool special=a.priority()!=b.priority();
                if (special) priority=a.priority();
                // A driveway can cut across the opposite lane well before
                // the shared WAY vertex. Stop for that intersection first.
                std::optional<Crossing> c;
                if (!a.pass.active() && !b.pass.active() && (std::cos(a.cab.yaw-b.cab.yaw)<0. ||
                    (!paths_[i].headway(a.station,*b.route) && !paths_[j].headway(b.station,*a.route))))
                    c=paths_[i].overlap(a.station,a.speed,paths_[j],b.station,b.speed,a.revision<b.revision,priority);
                if (!c) c=paths_[i].crossing(a.station,a.speed,paths_[j],b.station,b.speed,
                                             a.revision<b.revision,priority);
                if (!c) c=paths_[i].merge(a.station,a.speed,paths_[j],b.station,b.speed,
                                          a.revision<b.revision,priority);
                if (c) {
                    const auto id=c->first_goes ? j : i;
                    if (special && c->first_goes==a.priority()) ++patrols_.yielded;
                    const auto here=c->first_goes ? b.station+c->second : a.station+c->first;
                    yield_at_[id]=std::min(yield_at_[id],here-c->clearance);
                }
            }
        }
        if (poll) plan_passes(cars,tick,users,count,walls);
    }
    for (std::size_t i=0;i<cars.size();++i) {
        auto& car=cars[i];
        const bool approaching=car.patrol && car.patrol->approaching;
        if (!car.live() || (!approaching && !car.physical())) continue;
        auto& path=paths_[i];
        bool distant=false;
        if (auto& d=car.departure) {
            const auto now=*parking_clock_+tick;
            const auto radius=d->near_player ? RivalMotion::leave_m : RivalMotion::enter_m;
            d->near_player=player_m && count && separation(car.cab,users[0].cab)<=radius*radius;
            distant=!d->near_player;
            if (car.parked()) {
                d->phase=now<d->expires ? Departure::Phase::offer : Departure::Phase::preparing;
                if (!d->ready(now) || !can_leave(car,path,cars,users,count,walls)) {
                    if (d->ready(now)) {
                        d->phase=Departure::Phase::blocked;
                        ++d->blocked_ticks;
                    }
                    proposed_[i]=0.;
                    requested_[i]=car.cab;
                    moves[i]={car.cab,car.cab,car.mass,0.,car.body};
                    continue;
                }
            }
        }
        double limit;
        if (car.route) {
            if (!car.patrol && !final_[i] && car.exit-car.station<28.) {
                // Pick the next destination before reaching the junction.
                // Keep the old goal in the observable state up to the crossing.
                const auto n=static_cast<unsigned>(map_->goals.size());
                const auto pick=draw(n);
                final_[i]=true;
                for (unsigned j=0;j<n;++j) if (path.extend(*map_,(pick+j)%n)) {
                    car.exit=path.length();
                    final_[i]=false;
                    break;
                }
            }
            path.prepare_lane(*map_,car.station);
            limit=path.limit(car.station);
        } else {
            const auto& span=spans_[sample_at(car.station)];
            limit=car.reverse ? span.opposite : span.limit;
        }
        const double free=distant ? 50./3.6 : std::min(car.cruise,limit);
        const bool slide=car.route && worksite() && worksite()->fall;
        double target=std::min(free,slide ? path.closure_limit(*map_,car.station) : work_limit(car.cab));
        if (count && player_m && ((car.gang && street_.challenger==car.revision) ||
            (car.patrol && !car.priority() && car.revision==street_.guard && tick<street_.escorted_until))) {
            const auto view=traffic_sight(car.cab,users[0].cab);
            const bool ambush=car.gang && street_.threat==Intervention::Threat::pursuing;
            const auto gap=car.gang ? (ambush && view.forward<0 ? 14. : 8.) : 17.;
            if (std::abs(view.forward)<100. && std::abs(view.lateral)<12.)
                target=std::min(target,std::max(0.,users[0].speed+.6*(view.forward+(ambush && view.forward<0 ? gap : -gap))));
        }
        if (car.patrol) {
            if (car.revision==street_.guard && tick<street_.escorted_until) car.patrol->post_kmh=0;
            if (car.patrol->post_kmh || car.patrol->response.brake) target=0.;
            else if (approaching) {
                target=std::min(target,Patrol::pace(patrol_pace_));
                if (const auto stop=signal_stop(*map_,path,car,clock_))
                    target=std::min(target,stopping_limit(*stop-car.station,4.,0.));
            }
            else if (!car.priority()) target=std::min(target,20.);
        }
        if (car.queue.active()) target=tick<car.queue.starts ? 0. : std::min(target,5.);
        if (!approaching && car.route && yield_at_[i]<1e9) {
            target=std::min(target,stopping_limit(yield_at_[i]-car.station,4.,0.));
            if (!car.departure) ++counts_.yielding;
        }
        for (const auto& ahead:cars) if (&ahead!=&car && ahead.physical()) {
            if (car.route && ahead.route) {
                if (std::abs(car.cab.x-ahead.cab.x)>100. || std::abs(car.cab.y-ahead.cab.y)>100.) continue;
                if (car.pass.aborting && car.pass.leader==ahead.revision &&
                    traffic_sight(car.cab,ahead.cab).forward>0.)
                    target=std::min(target,std::max(2.,ahead.speed-3.));
                if (std::abs(car.offset()-ahead.offset())>=3.3) continue;
                if (const auto gap=path.headway(car.station,*ahead.route)) {
                    // Immediately after joining a bend the other cab can
                    // already be gaining speed while its trailer still cuts
                    // across this approach. Wait for the rear to clear.
                    if (*gap<10. && car.route->link==ahead.route->link)
                        target=std::min(target,std::max(0.,*gap-9.));
                    const auto safe=std::sqrt(ahead.speed*ahead.speed+9.*std::max(0.,*gap-12.));
                    target=std::min({target,safe,following_limit(ahead.speed,*gap,car.speed,12.)});
                } else {
                    const auto sight=traffic_sight(car.cab,ahead.cab);
                    if (sight.lead) target=std::min(target,following_limit(ahead.speed,sight.forward,car.speed,12.));
                }
            } else if (car.reverse==ahead.reverse) {
                const auto gap=car.reverse ? car.station-ahead.station : ahead.station-car.station;
                if (gap>0 && gap<95.) target=std::min(target,following_limit(ahead.speed,gap,car.speed,12.));
            }
        }
        for (std::size_t j=0;j<count;++j) {
            // The lane reservation already checks the stationary body along
            // the offset path. A centreline-only headway would stop the cab
            // halfway through the lane change.
            if (users[j].rear) target=std::min(target,trailer_limit(car.cab,car.speed,users[j]));
            if (car.queue.active() && std::abs(users[j].speed)<.1) continue;
            if (car.delivery_m && users[j].delivery_m && car.offset()<3.3) {
                const auto gap=*users[j].delivery_m-*car.delivery_m;
                if (gap>0 && gap<95.) {
                    target=std::min(target,following_limit(users[j].speed,gap,car.speed,15.));
                    if (!j && player_m && car.route) target=std::min(target,stopping_limit(gap,5.,12.));
                }
            }
            const auto sight=traffic_sight(car.cab,users[j].cab);
            if (sight.lead) target=std::min(target,following_limit(users[j].speed,sight.forward,car.speed,15.));
        }
        // Leave the brakes applied instead of creeping asymptotically
        // towards a stopped vehicle. A moving lead opens the gap again.
        if (target<(car.speed==0 ? .8 : .4)) target=0;
        if (!car.departure && !approaching) {
            if (target<free) ++counts_.following;
            if (target<car.speed) ++counts_.braking;
            if (car.speed<.1) ++counts_.stopped;
        }
        const auto speed=rounded(car.recovery.active() ? recover(car,target,cars,users,count,walls,path) :
            distant ? target : car.speed+std::clamp(target-car.speed,-5.5/hz,car.acceleration/hz));
        const auto s=(!car.route && car.reverse) ? std::max(car.exit,car.station-speed/hz) :
                                   std::min(car.exit,car.station+speed/hz);
        proposed_[i]=s;
        requested_[i]=car.route ? path.cab(s) : pose(road,s,car.reverse);
        if (car.queue.active()) requested_[i]=car.queue.shifted(requested_[i],s);
        if (car.gang) pursuit_.steer(car,street_,player_m && count ? users : nullptr,requested_[i],speed,walls);
        moves[i]={car.cab,requested_[i],car.mass,speed,car.body};
    }
    // Apply the lateral move only after all following decisions have seen
    // the same offsets. The swept collision phase then uses the actual yaw.
    for (std::size_t i=0;i<cars.size();++i) {
        auto& car=cars[i];
        if (car.live() && car.patrol && car.patrol->approaching) {
            car.station=proposed_[i];
            car.cab=requested_[i];
            car.speed=moves[i].speed;
            moves[i]={};
            advance(car,paths_[i]);
            if (!car.live()) remove(car);
            continue;
        }
        if (!car.live() || !car.pass.active()) continue;
        const auto side=car.pass.offset();
        update_pass(car,tick);
        auto p=car.pass.shifted(requested_[i]);
        const auto ds=proposed_[i]-car.station;
        if (ds>.00001) p.yaw+=std::atan2(car.pass.offset()-side,ds);
        moves[i].to=requested_[i]=p;
    }
}

void TrafficStream::commit(std::vector<RoadCar>& cars,Moves& moves,const Fences& fences,
                           const std::vector<PairHit>* pairs) {
    if (cars.size()>slots || (spans_.empty() && !parking_clock_)) return;
    decltype(touching_) touching{};
    for (std::size_t i=0;i<cars.size();++i) if (occupant_[i]!=cars[i].revision) {
        last_hit_[i].fill(0);
        for (auto& row:last_hit_) row[i]=0;
    }
    const auto record=[&](std::size_t i,std::size_t j) {
        const auto mask=std::uint64_t{1}<<j;
        touching[i]|=mask;
        ++counts_.contact_ticks;
        const bool begin=!(touching_[i]&mask) || occupant_[i]!=cars[i].revision || occupant_[j]!=cars[j].revision;
        if (begin) ++counts_.contacts;
        return begin;
    };
    const auto incident=[&](std::size_t j,std::size_t i,const Contact& hit) {
        if (record(i,j)) ++incidents_.pairs;
        auto& last=last_hit_[i][j];
        impact(cars[j],cars[i],hit,!last || tick_-last>hz/2);
        last=tick_;
    };
    if (pairs) {
        for (const auto& pair:*pairs)
            if (pair.earlier<pair.later && pair.later<cars.size() && pair.hit)
                incident(pair.earlier,pair.later,pair.hit);
    } else for (std::size_t i=0;i<cars.size();++i) if (moves[i].mass) {
        auto& m=moves[i];
        for (std::size_t j=0;j<i;++j) {
            auto& ahead=moves[j];
            if (ahead.mass && std::abs(ahead.from.x-m.from.x)<20. &&
                std::abs(ahead.from.y-m.from.y)<20.) {
                if (const auto hit=collide(ahead,m)) {
                    incident(j,i,hit);
                }
            }
        }
    }
    for (std::size_t i=0;i<cars.size();++i) if (moves[i].mass) {
        auto& car=cars[i];
        auto& m=moves[i];
        if (car.parked() && proposed_[i]==0.) {
            // The stand is anchored until a real outward displacement.
            occupant_[i]=car.revision;
            continue;
        }
        // Distant freight follows WAY. Room hit lines may close a bridge
        // ramp across the full width of a legal link. Only a local cab
        // sweeps the scene. The clearance check at the stand applies to both.
        if ((!car.departure || car.departure->near_player) && resolve_walls(m,fences) && record(i,i))
            ++incidents_.barriers;
        if (car.route && lights()) {
            const auto* arm=approach(map_->signals,map_->links[car.route->link].room,m.from);
            if (car.priority()) {
                if (arm && !clock_.allows(arm->code) && arm->line.side(m.to)>=0.) ++patrols_.crossed_red;
            } else signals_[static_cast<unsigned>(SignalUser::traffic)].observe(arm,clock_,m.from,m.to,m.speed,car.waiting);
        }
        const bool backing=car.route && proposed_[i]<car.station;
        car.speed=rounded(backing ? std::min(0.,m.speed) : std::max(0.,m.speed));
        // A metre along the centreline is shorter on the inside of a bend.
        // Detect a constrained move against the proposal, not the tangent.
        const auto displacement=(m.to.x-m.from.x)*std::cos(m.from.yaw)+(m.to.y-m.from.y)*std::sin(m.from.yaw);
        const auto ds=std::abs(proposed_[i]-car.station);
        const auto& request=requested_[i];
        const bool reached=m.to.x==request.x && m.to.y==request.y && m.to.z==request.z;
        if (reached && std::abs(car.speed)/hz+.000001>=ds)
            car.station=proposed_[i]==car.exit ? car.exit : rounded(proposed_[i]);
        else {
            const auto limit=car.recovery.active() ? std::abs(car.speed)/hz : std::min(ds,std::abs(car.speed)/hz);
            const auto travel=std::clamp(backing ? -displacement : displacement,0.,limit);
            const auto next=car.station+(backing || (!car.route && car.reverse) ? -travel : travel);
            car.station=car.route ? std::clamp(rounded(next),0.,car.exit) : rounded(next);
        }
        if (car.parked()) {
            auto& d=*car.departure;
            if (car.station<=0.) {
                car.speed=0.;
                d.phase=Departure::Phase::blocked;
                ++d.blocked_ticks;
                continue;
            }
            d.released=tick_;
            d.phase=Departure::Phase::driving;
        }
        car.cab=m.to;
        if (car.route) {
            advance(car,paths_[i]);
            if (car.local && !car.departure && !map_->water.rooms.empty() &&
                map_->water.submerged(map_->links[car.route->link].room,car.cab)) {
                ++incidents_.submerged;
                car.recovery={};
                car.speed=0.;
                remove(car);
                occupant_[i]=car.revision;
                continue;
            }
        }
        if (!car.live()) {
            if (car.departure) {
                car.departure->phase=Departure::Phase::arrived;
                car.speed=0.;
            } else remove(car);
        }
        occupant_[i]=car.revision;
    }
    touching_=touching;
}
} // namespace reht2::sim
