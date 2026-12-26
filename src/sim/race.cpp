#include <reht2/sim/race.hpp>
#include <reht2/sim/encounter.hpp>
#include <reht2/sim/draws.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace reht2::sim {
using namespace model;
namespace {
constexpr unsigned max_rivals=12;
constexpr double spacing=RivalMotion::spacing_mm*.001;
std::uint32_t sample(std::uint32_t& seed) {
    seed=1664525u*seed+1013904223u;
    return seed;
}

bool outside_depot(const Location& origin,const TruckPose& p) {
    const auto x=origin[0]-p.x,y=origin[1]-p.y,z=origin[2]-p.z;
    return x*x+y*y+z*z>Dispatch::visibility*Dispatch::visibility;
}
// Six seconds to change lanes twice, including a 20 m lead for the merge.
double pass_distance(double cruise,double queue,double gain) noexcept {
    return std::max(200.,cruise*(6.+(queue+20.)/gain));
}

double grid(double v) { return std::round(v*1e6)*1e-6; }
std::uint32_t station(double metres) {
    return static_cast<std::uint32_t>(std::max(0.,metres)*1000+.5);
}

// A recorded entrant contributes one initial position. Search in XYZ to
// distinguish nearby roads at different heights. Never use a later pose.
std::optional<double> project_start(const Itinerary& route,const Location& point) {
    double best=12*12;
    std::optional<double> result;
    for (std::size_t i=1;i<route.marks.size();++i) {
        const auto& a=route.marks[i-1];
        const auto& b=route.marks[i];
        double dot=0, len=0;
        for (unsigned j=0;j<3;++j) {
            const double d=b.xyz[j]-a.xyz[j];
            dot+=(point[j]-a.xyz[j])*d;
            len+=d*d;
        }
        if (len<1e-12) continue;
        const double t=std::clamp(dot/len,0.,1.);
        double gap=0;
        for (unsigned j=0;j<3;++j) {
            const double d=point[j]-a.xyz[j]-t*(b.xyz[j]-a.xyz[j]);
            gap+=d*d;
        }
        if (gap<best) {
            best=gap;
            result=(a.mm+t*(b.mm-a.mm))*.001;
        }
    }
    return result;
}

} // namespace

std::vector<double> RivalMotion::limits(const Itinerary& route) {
    // Limit lateral acceleration on bends, then propagate a braking
    // envelope backwards. This table has no elapsed times or finish cues.
    const auto n=route.length()/5000+2;
    std::vector<double> speeds(n,28.);
    for (std::uint32_t i=1;i+1<n;++i) {
        const auto a=locate(route,(i-1)*5000);
        const auto b=locate(route,i*5000);
        const auto c=locate(route,(i+1)*5000);
        const double x=b[0]-a[0],y=b[1]-a[1],u=c[0]-b[0],v=c[1]-b[1];
        const double bend=std::abs(std::atan2(x*v-y*u,x*u+y*v));
        if (bend>.001) speeds[i]=std::clamp(std::sqrt(3.2*spacing/bend),5.,28.);
    }
    speeds.back()=5.;
    for (auto i=n-1;i>0;--i)
        speeds[i-1]=std::min(speeds[i-1],std::sqrt(speeds[i]*speeds[i]+2*2.6*spacing));
    return speeds;
}

namespace {
bool fits(const Fences& fences,const Itinerary& route,double s,double offset) {
    const auto pose=road_lane(route,s,offset);
    if (!fences.clear(pose,2.1)) return false;
    for (double back:{-2.,2.,4.,6.,8.}) {
        auto p=pose;
        p.x-=back*std::cos(pose.yaw);
        p.y-=back*std::sin(pose.yaw);
        if (!fences.clear(p,2.1)) return false;
    }
    return true;
}

// Keep to the centre of a separate road unless the truck or its trailer
// would clip a wall. Spread a lateral correction over the approach to it.
std::vector<double> approach_lane(const Itinerary& road,const Fences& walls,double merge) {
    const auto n=static_cast<std::size_t>(std::min(road.length()*.001,merge)/spacing)+2;
    std::vector<double> offsets(n);
    if (!walls.size()) return offsets;
    for (std::size_t i=0;i<n;++i) {
        const auto s=static_cast<double>(i)*spacing;
        if (fits(walls,road,s,0.)) continue;
        for (double step=.5;step<=3.;step+=.5) {
            const auto right=fits(walls,road,s,-step);
            if (!right && !fits(walls,road,s,step)) continue;
            offsets[i]=right ? -step : step;
            break;
        }
    }
    const auto extend=[](double from,double& to) {
        if (std::abs(from)>std::abs(to)+.5)
            to=std::copysign(std::abs(from)-.5,from);
    };
    for (auto i=n-1;i>0;--i) extend(offsets[i],offsets[i-1]);
    for (std::size_t i=1;i<n;++i) extend(offsets[i-1],offsets[i]);
    return offsets;
}

double lateral(const std::vector<double>& offsets,double metres) {
    const auto i=static_cast<std::size_t>(metres/spacing);
    const auto u=metres/spacing-static_cast<double>(i);
    return offsets[i]*(1-u)+offsets[i+1]*u;
}

// Find the common suffix by XYZ, not by room or the first intersection.
// A parallel lane or a bridge before the join must remain independent.
std::optional<Approach> plan_approach(const Itinerary& main,Reentry entry,const Fences& walls) {
    auto& branch=entry.road;
    if (branch.dataset!=main.dataset || branch.to!=main.to || branch.closed!=main.closed ||
        branch.marks.size()<2 || branch.marks.front().mm!=0 || branch.length()<15000 ||
        branch.length()>100000000 || branch.marks.back().xyz!=main.marks.back().xyz) return {};
    for (std::size_t i=0;i<branch.marks.size();++i) {
        if (i && branch.marks[i].mm<=branch.marks[i-1].mm) return {};
        for (auto v:branch.marks[i].xyz) if (!(std::abs(v)<1e7)) return {};
    }
    branch.receiver=main.receiver;
    auto i=main.marks.size()-1,j=branch.marks.size()-1;
    while (i && j) {
        const auto& a=main.marks[i-1].xyz;
        const auto& b=branch.marks[j-1].xyz;
        if (std::abs(a[0]-b[0])>.001 || std::abs(a[1]-b[1])>.001 || std::abs(a[2]-b[2])>.001) break;
        --i;
        --j;
    }
    const double bias=(static_cast<double>(main.length())-branch.length())*.001;
    // Allow room to blend from the new road to the through lane. A road
    // ending at the warehouse itself can reach its bay without merging.
    const auto merge=branch.marks[j].mm*.001+40.;
    if (merge+bias<0) return {};
    auto limits=RivalMotion::limits(branch);
    auto offsets=approach_lane(branch,walls,merge);
    return Approach{std::move(entry),std::move(limits),std::move(offsets),bias,merge};
}

void apply_damage(Rival& r, double dv, std::uint32_t tick) {
    if (!r.last_hit || tick>r.last_hit+1)
        r.integrity=after_impact(r.integrity,r.lot.resistance,dv);
    r.last_hit=tick;
    if (cargo_lost(r.integrity)) r.retired=tick;
}
bool near(const Motion& a,const Motion& b) {
    const auto range=a.reach()+b.reach()+4.;
    return std::abs(a.from.x-b.from.x)<range && std::abs(a.from.y-b.from.y)<range;
}
} // namespace

std::optional<std::pair<TruckPose,RoadPosition>> Race::recovery(const Itinerary& route,std::uint32_t mm) const {
    // Look behind the current station. A tow must never jump ahead or
    // trigger a warehouse crossing. Reserve space for the cab and the rear.
    if (!route.receiver || route.marks.size()<2 || mm>route.length()) return {};
    for (unsigned back=0;back<=48000 && back<=mm;back+=2000) {
        const auto station_mm=mm-back;
        const auto mark=std::lower_bound(route.marks.begin(),route.marks.end(),station_mm,
            [](const RoadMark& a,auto b){ return a.mm<b; });
        const auto width=station_mm && mark!=route.marks.end() ? mark->width_m : 0.;
        const auto offset=std::clamp((width-4.)*.23,0.,3.2);
        // Keep a truck facing into its lane. A start on the median with the
        // wheels at rest can cause the first steering command to overshoot.
        for (const double lateral:{-offset,0.}) {
            const auto p=road_lane(route,station_mm*.001,lateral);
            const auto clear=[&](const TruckPose& other) {
                return std::abs(p.z-other.z)>3 || std::hypot(p.x-other.x,p.y-other.y)>10;
            };
            if (inside(*route.receiver,p) ||
                std::any_of(drivers_.begin(),drivers_.end(),[&](const Rival& r) {
                    return r.running(tick_) && !clear(r.cab);
                }) || std::any_of(flow_.begin(),flow_.end(),[&](const RoadCar& t) {
                    return t.live() && !clear(t.cab);
                })) continue;
            bool free=true;
            for (double delta:{-8.,-6.,-4.,-2.,0.,2.,4.,6.,8.}) {
                auto centre=p;
                centre.x+=delta*std::cos(p.yaw);
                centre.y+=delta*std::sin(p.yaw);
                if (!fences_.clear(centre,2.1)) { free=false; break; }
            }
            RoadPosition road{station_mm};
            if (free && project(route,p,road) && road.mm<=mm) return std::make_pair(p,road);
        }
    }
    return {};
}

std::int64_t rival_price(double rate,bool premium,RivalRequest request) noexcept {
    // Half the difference between first and ordinary pay. Use the player's
    // undamaged rate, never the remaining value of the other truck's freight.
    if (!(rate>0 && rate<=1e9)) return 0;
    const auto price=premium ? rate*.25 : 0.;
    if (request==RivalRequest::yield) return std::llround((premium ? price : 600.)*1e6);
    if (request!=RivalRequest::dump) return 0;
    // Drop the fraction before rounding up. Switching at a whole multiple
    // gives the same price throughout [20,21) and [200,201).
    const auto units=static_cast<std::int64_t>(price);
    const auto step=units<20 ? 1 : units<200 ? 10 : 100;
    return ((units+step-1)/step)*step*1000000;
}

void RivalReplies::draw(std::uint32_t& seed) noexcept {
    // Provisional interpretation of the two answers, fixed for one call.
    yield=sample(seed)<0x80000000u;
    dump=sample(seed)<0x80000000u;
}

double yard_speed(double remaining_m,YardControl control) noexcept {
    // At 2.5 m/s², v² - v₀² = 5d. Keep creeping until the cab actually
    // crosses the bay, even when the endpoint is on its boundary.
    constexpr double yard=42.,entry=5.,margin=8.,crawl=2.,deceleration=2.5;
    const auto final_speed=std::max(crawl,
        std::sqrt(2*deceleration*std::max(0.,remaining_m-margin))-2.5);
    if (control==YardControl::keyboard)
        return remaining_m<yard ? std::min(final_speed,entry) : final_speed;
    const auto brake_from=std::sqrt(entry*entry+2*deceleration*std::max(0.,remaining_m-yard));
    return std::min(final_speed,brake_from);
}

double pursuit_speed(double power_w_kg,double pace_m_s,double deficit_m) noexcept {
    // At 1 m/s², 4 W/kg of power reserve corresponds to 4 m/s of cruise speed.
    // Recover at most that reserve, allowing the same margin above the
    // convoy speed as the truck normally leaves below it.
    constexpr double convoy=20.,reserve=4.;
    const auto cruise=std::clamp(power_w_kg-reserve,10.,convoy);
    if (deficit_m<=0) return cruise;
    const auto limit=cruise+std::min(reserve,2*(convoy-cruise));
    const auto request=pace_m_s*(1.+.4*std::min(1.,deficit_m/300.));
    return std::clamp(request,cruise,limit);
}

double Rival::target_speed(double bend_limit,double pace,double deficit) const noexcept {
    if (conceded) return std::min(bend_limit,std::clamp(pace,50./3.6,20.));
    if (deficit>=0.) {
        const auto chase=pursuit_speed(power_w_kg,pace,deficit);
        // Model the extra pace of distant high-powered vehicles. The
        // relaxation fades out before reaching the player's surroundings.
        const auto extra=std::clamp((cruise-20.)/10.,0.,.4);
        const auto distance=std::clamp((deficit-Dispatch::visibility)/300.,0.,1.);
        const auto bend=bend_limit*(1.+extra*distance);
        return std::min(bend,std::max(cruise,chase));
    }
    // Ease off over a 30 s horizon if the group pulls too far ahead.
    // Keep moving even when the player parks.
    const auto follow=pace+(4*Dispatch::visibility+deficit)/30.;
    const auto available=std::min(power_w_kg,std::max(cruise,pace+2.));
    return std::min({bend_limit,available,std::max(10.,follow)});
}

std::vector<std::uint32_t> select_rivals(const std::vector<VehicleSpec>& fleet,
                                        std::uint32_t player,const Product& goods,
                                        FreightDistances distance,std::uint32_t seed) {
    std::vector<std::uint32_t> pool, selected;
    // The automatic dispatcher ignores fuel contracts altogether. The
    // player's tractor may compete for other goods, but AI trade partners
    // for a truck order are independent lorries.
    if (goods.fuel) return {};
    for (const auto& v:fleet) {
        if (v.slot==player || v.attached!=TrailerBody::none || !offer(v,goods,distance.load_m) || !initial_drive(v,{},0)) continue;
        pool.push_back(v.slot);
    }
    while (!pool.empty() && selected.size()<Dispatch::capacity) {
        auto& next=pool[sample(seed)%pool.size()];
        selected.push_back(next);
        next=pool.back();
        pool.pop_back();
    }
    return selected;
}

namespace {
bool eligible(const std::vector<VehicleSpec>& fleet,const Variant& option,
              const Product& goods,FreightDistances distance) {
    if (!option.trucker || option.slot>=fleet.size()) return false;
    const auto& v=fleet[option.slot];
    const auto role=goods.body==Body::truck ? VehicleKind::lorry : VehicleKind::car;
    return option.kind==role && v.slot==option.slot && v.attached==TrailerBody::none &&
           offer(v,goods,distance.load_m) && initial_drive(v,{},0);
}
} // namespace

std::vector<Entrant> select_carriers(const std::vector<VehicleSpec>& fleet,const Market::Fleet& catalog,
                                     const Carriers& pool,const Product& goods,
                                     FreightDistances distance,std::uint32_t seed) {
    std::vector<Entrant> result;
    if (goods.fuel) return result;
    std::vector<const Carrier*> available,employees;
    for (const auto& c:pool) {
        if (c.id==1 || c.occupied || c.variant>=catalog.size()) continue;
        const auto& v=catalog[c.variant];
        if (v.id!=c.variant || !eligible(fleet,v,goods,distance)) continue;
        (c.employer==1 ? employees : available).push_back(&c);
    }
    WorldDraws draws(seed);
    for (auto list:{&available,&employees}) {
        while (!list->empty() && result.size()<Dispatch::capacity) {
            const auto pos=list->begin()+static_cast<std::ptrdiff_t>(draws.next()%list->size());
            const auto& driver=**pos;
            Entrant entry{fleet[catalog[driver.variant].slot]};
            entry.variant=driver.variant;
            entry.carrier=driver.id;
            result.push_back(std::move(entry));
            list->erase(pos);
        }
    }
    return result;
}

std::vector<Entrant> select_drivers(const std::vector<VehicleSpec>& fleet,const std::vector<Variant>& catalog,
                                    std::uint32_t player,std::optional<std::uint32_t> owned,
                                    const Product& goods,FreightDistances distance,std::uint32_t seed) {
    Carriers available;
    for (const auto& option:catalog) {
        if (option.id>=catalog.size() || &catalog[option.id]!=&option ||
            (owned ? option.id==*owned : option.slot==player)) continue;
        available.push_back({0,option.id});
    }
    return select_carriers(fleet,catalog,available,goods,distance,seed);
}

TruckPose Race::path(const Itinerary& route,double metres,double shift) const {
    if (stream_) return road_lane(route,metres,stream_->right(route,metres));
    return road_lane(route,metres,lateral(offsets_,metres)-shift);
}

TruckPose Race::lane_target(const Itinerary& route,const Rival& r,double metres) const {
    if (!r.on_branch()) return path(route,metres,r.shift_m);
    const auto& branch=*r.approach;
    const auto& road=branch.entry.road;
    const auto join=branch.merge;
    auto to=road_lane(road,metres,lateral(branch.offsets,std::min(metres,join)));
    if (join<=road.length()*.001 && metres>join-35.) {
        const auto common=path(route,std::clamp(metres+branch.bias,0.,route.length()*.001));
        const auto u=std::clamp(1.+(metres-join)/35.,0.,1.);
        const auto blend=u*u*(3.-2.*u);
        to.x+=(common.x-to.x)*blend;
        to.y+=(common.y-to.y)*blend;
        to.z+=(common.z-to.z)*blend;
        const auto angle=common.yaw-to.yaw;
        to.yaw=std::remainder(to.yaw+blend*std::atan2(std::sin(angle),std::cos(angle)),6.283185307179586);
    }
    return to;
}

bool Race::prepare(const Itinerary& route,const Product& goods,const Shipment& lead,
                   std::vector<Fence> walls,std::vector<Entrant> grid_entries,
                   const std::array<TrafficCar,3>& traffic,std::uint32_t deadline,
                   std::optional<Dispatch> dispatch,unsigned previous_wins) {
    if (previous_wins>=win_limit || (goods.fuel && !grid_entries.empty())) return false;
    previous_wins_=previous_wins;
    if (dispatch && grid_entries.size()>Dispatch::capacity) return false;
    if (!limits_.empty() || !route.receiver || route.marks.size()<2 || route.length()<100000 || route.length()>100000000 ||
        grid_entries.size()>max_rivals || !fences_.build(std::move(walls))) return false;
    deadline_=deadline;
    lead_rate_=lead.rate;
    rival_hits_.resize(grid_entries.size());
    limits_=RivalMotion::limits(route);
    const double length=route.length()*.001;
    // Inspect B3D clearance before choosing the passing lane. Shift toward
    // the right ahead of a divider and return gradually past its end.
    offsets_.assign(limits_.size(),3.);
    for (std::size_t i=0;i<offsets_.size();++i) {
        const double s=static_cast<double>(i)*spacing;
        for (double offset=3.;offset>=-3.;offset-=.5) {
            // The median may leave a clear lane on the opposite carriageway.
            if (offset>0 && !fences_.clear(road_lane(route,s,0),2.)) continue;
            if (!fits(fences_,route,s,offset)) continue;
            offsets_[i]=offset;
            break;
        }
    }
    for (auto i=offsets_.size()-1;i>0;--i)
        offsets_[i-1]=std::min(offsets_[i-1],offsets_[i]+.5);
    for (std::size_t i=1;i<offsets_.size();++i)
        offsets_[i]=std::min(offsets_[i],offsets_[i-1]+.5);
    passing_room_.resize(offsets_.size());
    for (auto i=offsets_.size()-1;i>0;--i) {
        const auto s=static_cast<double>(i-1)*spacing;
        const auto offset=offsets_[i-1];
        if (s+40>=length || offset<2. || limits_[i-1]<12.) continue;
        if (fences_.clear(road_lane(route,s,offset-2.),2.2) && fences_.clear(road_lane(route,s,offset-4.),2.2))
            passing_room_[i-1]=passing_room_[i]+spacing;
    }
    double first_clear=0;
    if (dispatch) {
        next_dispatch_=Dispatch::period-static_cast<std::uint32_t>(dispatch->elapsed_ticks%Dispatch::period);
        // Follow the road out of sight, including bends near the loading depot.
        // On a short leg keep the first grid clear of the receiver instead.
        while (first_clear<1600 && first_clear<length-15. &&
               !outside_depot(route.marks.front().xyz,path(route,first_clear)))
            first_clear+=4.;
    }
    for (auto& entry:grid_entries) {
        auto lot=competitor(entry.vehicle,goods,lead);
        if (!lot || lot->rate>5e12 || !entry.start || entry.start>=deadline) return false;
        entry.vehicle.mass_kg+=static_cast<float>(std::round(lot->kg));
        auto initial=initial_drive(entry.vehicle,{},0);
        if (!initial) return false;
        const auto index=static_cast<double>(drivers_.size()+1);
        std::optional<double> start=index*std::min(125.,length/static_cast<double>(grid_entries.size()+2));
        std::optional<Approach> approach;
        if (entry.reentry) {
            if (dispatch || entry.point) return false;
            approach=plan_approach(route,std::move(*entry.reentry),fences_);
            if (!approach) return false;
            start=0.;
        } else if (dispatch) {
            if (entry.start!=1 || entry.point) return false;
            if (index<=Dispatch::initial) {
                const double gap=std::min(Dispatch::visibility,length/6.);
                const double jitter=gap*(sample(dispatch->seed)%1000)/3000.;
                const double head=std::min(first_clear,length/3.);
                start=head+(index-1)*gap+jitter;
            } else {
                // A reserve has no position on the road until it accepts the job.
                start=0;
                entry.start=0;
            }
        } else if (entry.point) start=project_start(route,*entry.point);
        if (!start || *start<0 || *start>=length-15.) return false;
        const auto pose=approach ? road_lane(approach->entry.road,0.,approach->offsets.front()) : path(route,*start);
        if (inside(*route.receiver,pose)) return false;
        for (const auto& other:drivers_) {
            if (!entry.start || other.start!=entry.start) continue;
            if (approach || other.on_branch()) {
                if (std::abs(other.cab.z-pose.z)<3. && std::hypot(other.cab.x-pose.x,other.cab.y-pose.y)<10.)
                    return false;
            } else if (std::abs(other.initial_m-*start)<10) return false;
        }
        initial->position_m=grid(*start);
        if (entry.carrier && (!entry.variant || entry.carrier==1)) return false;
        if (entry.variant && std::any_of(drivers_.begin(),drivers_.end(),[&](const auto& other) {
                if (entry.carrier && other.carrier) return entry.carrier==other.carrier;
                return other.variant==entry.variant;
            })) return false;
        Rival rival{std::move(entry.vehicle),*lot,*initial,pose};
        rival.variant=entry.variant;
        rival.carrier=entry.carrier;
        // Approximate free-road speed from loaded specific power. Above
        // convoy speed a nominal 18 kN drawbar load limits extra headroom.
        const auto watts=6.28318530718*rival.vehicle.peak_rev_s*rival.vehicle.max_torque_nm;
        rival.power_w_kg=watts/rival.vehicle.mass_kg;
        rival.cruise=std::clamp(rival.power_w_kg-4.,10.,std::clamp(watts/18000.,20.,24.));
        rival.start=entry.start;
        rival.approach=std::move(approach);
        rival.initial_m=rival.station_m();
        drivers_.push_back(std::move(rival));
    }
    for (std::size_t i=0;i<flow_.size();++i) {
        const auto& car=traffic[i];
        flow_[i]={car.start_mm*.001,car.mm_s*.001,car.mm_s*.001,car.exit_mm*.001,
                  road_lane(route,car.start_mm*.001,-1.9)};
    }
    return true;
}

bool Race::enable_traffic(const Itinerary& route,const std::vector<VehicleSpec>& fleet,
                          const std::vector<Variant>& variants,std::uint32_t seed,unsigned density,
                          std::optional<TrafficNetwork> map) {
    if (tick_ || stream_ || limits_.empty() || route.length()/5000+2!=limits_.size()) return false;
    TrafficStream model;
    if (!model.prepare(route,fences_,fleet,variants,seed,density)) return false;
    if (map && !model.connect(route,std::move(*map))) return false;
    stream_=std::move(model);
    flow_.assign(TrafficStream::capacity,RoadCar{});
    for (auto& r:drivers_) if (!r.on_branch()) r.cab=path(route,r.drive.position_m);
    return true;
}

Race Race::detached() const {
    Race saved=*this;
    saved.stream_.reset();
    saved.access_={};
    saved.post_={};
    saved.guard_={};
    saved.flow_.clear();
    saved.traffic_hits_={};
    saved.player_waiting_=false;
    return saved;
}

bool Race::recover(const Race& field,unsigned remaining) {
    if (tick_ || !drivers_.empty() || field.stream_ || field.drivers_.empty() ||
        field.tick_>offset_ || field.player_paid_ || field.settled_!=field.tick_ ||
        field.tick_>=field.deadline_ || field.deadline_-field.tick_!=remaining ||
        field.limits_.size()!=limits_.size()) return false;
    auto restored=field;
    restored.offset_=offset_-field.tick_;
    restored.stream_=std::move(stream_);
    restored.access_=access_;
    restored.post_=post_;
    restored.guard_=guard_;
    restored.flow_=std::move(flow_);
    restored.previous_wins_=previous_wins_;
    *this=std::move(restored);
    return true;
}

bool Race::continue_from(const Race& old) {
    if (&old==this || tick_ || offset_ || limits_.empty() || old.limits_.empty() ||
        stream_.has_value()!=old.stream_.has_value()) return false;
    if (!stream_) {
        // Keep road time across changes of cab even with traffic disabled.
        if (old.tick_>std::numeric_limits<unsigned>::max()-old.offset_) return false;
        offset_=old.road_tick(old.tick_);
        access_=old.access_;
        post_=old.post_;
        guard_=old.guard_;
        return true;
    }
    auto cars=old.flow_;
    if (!stream_->continue_from(*old.stream_,cars)) return false;
    flow_=std::move(cars);
    offset_=stream_->elapsed();
    access_=old.access_;
    player_waiting_=old.player_waiting_;
    return true;
}

bool Race::enable_parking(const Market& market,std::uint64_t now,const std::vector<VehicleSpec>& fleet,
                          const std::vector<Variant>& variants) {
    return !tick_ && stream_ && stream_->park(flow_,market,now,fleet,variants);
}

void Race::admit(const Itinerary& route,const TruckPose& player) {
    next_dispatch_+=Dispatch::period;
    if (tick_>=deadline_ || !outside_depot(route.marks.front().xyz,player)) return;
    for (const auto& r:drivers_)
        if (r.running(tick_) && !r.on_branch() && r.drive.position_m<18) return;
    for (const auto& car:flow_) if (car.live()) {
        if (car.route) {
            const auto& gate=route.marks.front().xyz;
            if (std::abs(gate[2]-car.cab.z)<3. && std::hypot(gate[0]-car.cab.x,gate[1]-car.cab.y)<18.) return;
        } else if (car.station<18) return;
    }
    for (auto& r:drivers_) if (!r.start) {
        r.start=tick_;
        return;
    }
}

std::optional<RivalOffer> Race::quote(unsigned driver,RivalRequest request) const noexcept {
    if (!driver || driver>drivers_.size() || tick_>=deadline_) return std::nullopt;
    const auto& r=drivers_[driver-1];
    if (!r.running(tick_) || !(r.lot.quantity>0) ||
        (request==RivalRequest::yield && r.conceded)) return std::nullopt;
    const auto price=rival_price(lead_rate_,!first_,request);
    if (price<=0) return std::nullopt;
    return RivalOffer{driver,request,price,!first_};
}

bool Race::accept(const RivalOffer& offer) noexcept {
    const auto current=quote(offer.driver,offer.request);
    if (!current || current->price_micro!=offer.price_micro || current->premium!=offer.premium)
        return false;
    auto& r=drivers_[offer.driver-1];
    if (offer.request==RivalRequest::yield) {
        r.conceded=tick_;
    } else {
        r.retired=tick_;
        r.discarded=r.lot;
        r.lot={};
        r.transaction_micro=-std::llround(r.discarded->full_value*1e6);
    }
    return true;
}

unsigned Race::field() const noexcept {
    unsigned count=1;
    for (const auto& r:drivers_) if (r.start && r.start<=tick_ && !r.discarded) ++count;
    return count;
}

unsigned Race::finishers(std::uint32_t before) const noexcept {
    unsigned n=0;
    for (const auto& r:drivers_) if (r.finish && r.finish<before) ++n;
    return n;
}

unsigned Race::place(std::uint32_t tick,std::uint32_t progress,bool paid) const noexcept {
    if (paid) return 1+finishers(tick);
    unsigned rank=1;
    for (const auto& r:drivers_) {
        if (r.finish || (r.running(tick) && station(r.station_m())>progress)) ++rank;
    }
    return rank;
}

bool Race::complete() const noexcept {
    for (const auto& r:drivers_) if (r.start && !r.finish && !r.retired) return false;
    return true;
}

void Race::settle(bool player_paid, std::uint32_t seed) {
    if (settled_==tick_) return;
    settled_=tick_;
    if (licences_.count()) licences_.expire(tick_);

    const auto arrive=[&](unsigned driver) {
        if (first_) return;
        first_=FirstDelivery{driver,tick_,0};
        if (field()>1) {
            first_->streak=driver ? 1u : previous_wins_+1;
            first_->grants=victory_grants(first_->streak);
            first_->licence_until=std::uint64_t{tick_}+delivery_term(seed);
            for (unsigned j=0;j<first_->grants;++j) licences_.grant(tick_,first_->licence_until);
        }
    };
    // Same-tick tie break follows place(): player, then stable grid order.
    if (player_paid && !player_paid_) {
        arrive(0);
        player_paid_=true;
        for (const auto& r:drivers_)
            if (r.carrier && r.running(tick_)) handoff_.push_back(r);
    }
    for (unsigned i=0;i<drivers_.size();++i) {
        auto& r=drivers_[i];
        if (r.finish!=tick_) continue;
        arrive(i+1);
        const auto payment=forecast(r.lot,r.integrity,first_->driver!=i+1);
        r.transaction_micro=std::llround(payment.net()*1e6);
    }
}

bool Race::clear_lane(double rear,double start,double need,const Motion* player,std::uint32_t player_mm) const {
    if (passing_room_[static_cast<std::size_t>(start/spacing)]<need) return false;
    const auto occupied=[&](double p) { return p>rear && p<start+need+25.; };
    if (player && occupied(player_mm*.001)) return false;
    for (const auto& car:flow_)
        if (car.patrol ? car.physical() && car.delivery_m && occupied(*car.delivery_m) :
            car.live() && occupied(car.station)) return false;
    return true;
}

// The forward vehicles share the right lane until the overtaker has cleared
// them. Reserve the entire manoeuvre or leave everyone in the original lane.
void Race::request_pass(unsigned index,const Motion* player,std::uint32_t player_mm) {
    auto& back=drivers_[index];
    if (back.on_branch() || !back.running(tick_) || back.shift_m || back.yield_to || back.passing ||
        back.drive.speed_m_s<3.) return;

    const auto s=back.drive.position_m;
    std::array<Rival*,max_rivals> line{};
    unsigned count=0;
    for (auto& r:drivers_) {
        if (&r==&back || r.on_branch() || !r.running(tick_)) continue;
        const auto gap=r.drive.position_m-s;
        if (gap<=-90. || gap>120.) continue;
        if (gap<12. || r.shift_m || r.yield_to || r.passing || r.drive.speed_m_s<3.) return;
        // Order by distance on the road, independently of registration order.
        unsigned k=count++;
        while (k && line[k-1]->drive.position_m>r.drive.position_m) {
            line[k]=line[k-1];
            --k;
        }
        line[k]=&r;
    }
    if (!count) return;
    double prior=s;
    for (unsigned k=0;k<count;++k) {
        const double gap=line[k]->drive.position_m-prior;
        if (gap<12. || gap>=55.) return;
        prior=line[k]->drive.position_m;
    }
    const auto& first=*line[0];
    const auto diff=back.cruise-first.cruise;
    if (diff<1.5 || back.drive.speed_m_s<first.drive.speed_m_s-1.) return;

    // Avoid relying on the full speed difference through a longer queue.
    const auto gain=count>1 ? std::min(diff,4.) : diff;
    const auto need=pass_distance(back.cruise,prior-s,gain);
    if (!clear_lane(s-90.,s,need,player,player_mm)) return;
    for (const auto& r:drivers_)
        if (!r.on_branch() && r.running(tick_) && r.drive.position_m>prior && r.drive.position_m<s+need+25.) return;
    for (unsigned k=0;k<count;++k) line[k]->yield_to=index+1;
    back.group_pass=count>1;
}

// A truck in the queue may merge behind the overtaker to pass a slower
// vehicle still on the right. Only the original overtaker can open a gap.
// Keep checking the lane beyond its initial reservation.
void Race::follow_pass(unsigned index,const Motion* player,std::uint32_t player_mm) {
    auto& next=drivers_[index];
    const auto id=next.yield_to;
    if (!id || !next.running(tick_) || next.shift_m<3.3 || next.conceded ||
        next.drive.speed_m_s<3. || next.passing) return;
    const auto& leader=drivers_[id-1];
    const auto s=next.drive.position_m;
    const auto gap=leader.drive.position_m-s;
    if (!leader.group_pass || leader.pass_leader || !leader.running(tick_) || leader.conceded ||
        gap<20. || gap>55. || leader.cruise<next.cruise ||
        leader.drive.speed_m_s<next.drive.speed_m_s-1.) return;

    double head=s,gain=4.;
    for (const auto& other:drivers_) {
        if (other.yield_to!=id || !other.running(tick_) || other.drive.position_m<=s) continue;
        head=std::max(head,other.drive.position_m);
        gain=std::min(gain,next.cruise-other.cruise);
    }
    if (gain<1.5 || head==s) return;
    const auto need=pass_distance(next.cruise,head-s,gain);
    if (!clear_lane(s-20.,s,need,player,player_mm)) return;
    for (const auto& r:drivers_) {
        const auto pos=r.drive.position_m;
        if (&r==&next || &r==&leader || r.on_branch() || !r.running(tick_)) continue;
        if (pos>s-20. && pos<s+need+25. && (r.yield_to!=id || pos<=s)) return;
    }
    for (auto& r:drivers_) if (r.yield_to==id && r.drive.position_m>s) r.yield_to=index+1;
    next.yield_to=0;
    next.pass_leader=id;
    next.group_pass=true;
}

void Race::plan_passes(const Motion* player,std::uint32_t player_mm) {
    constexpr double width=4., shift_per_tick=1.5/hz;
    for (unsigned i=0;i<drivers_.size();++i) follow_pass(i,player,player_mm);
    std::array<bool,max_rivals> active{};
    for (auto& front:drivers_) if (front.yield_to) {
        const auto& back=drivers_[front.yield_to-1];
        const auto s=front.drive.position_m;
        const auto gap=s-back.drive.position_m;
        const auto room=passing_room_[static_cast<std::size_t>(s/spacing)];
        if (!front.running(tick_) || !back.running(tick_) ||
            gap>(back.group_pass ? 135. : 65.) || gap<-20. || (room<90 && std::abs(gap)>16))
            front.yield_to=0;
        else active[front.yield_to-1]=true;
    }
    // Only the truck leading this manoeuvre needs to keep its speed up.
    for (unsigned i=0;i<drivers_.size();++i) {
        auto& next=drivers_[i];
        if (!next.pass_leader) continue;
        const auto& leader=drivers_[next.pass_leader-1];
        const auto gap=leader.drive.position_m-next.drive.position_m;
        if (active[i] && leader.running(tick_) && gap>0 && gap<55.)
            active[next.pass_leader-1]=true;
        else next.pass_leader=0;
    }
    for (unsigned i=0;i<drivers_.size();++i) if (!active[i]) {
        drivers_[i].group_pass=false;
        if (tick_%(hz/4)==0) request_pass(i,player,player_mm);
    }
    for (auto& r:drivers_) if (r.running(tick_))
        r.shift_m=std::clamp(r.shift_m+(r.yield_to ? shift_per_tick : -shift_per_tick),0.,width);
}

bool Race::record(ContactKind kind,const Contact& hit,double mass,Touch& previous) {
    const bool sustained=previous.tick && tick_<=previous.tick+1 &&
                         previous.nx*hit.nx+previous.ny*hit.ny>.9;
    previous={tick_,hit.nx,hit.ny};
    if (sustained) return false;
    ++collisions_;
    const auto dv=hit.impulse/mass;
    if (dv>damage_speed_) { damage_speed_=dv; peak_=hit; }
    if (impacts_.size()<256 && (dv>.1 || impacts_.empty()))
        impacts_.push_back({tick_,kind,hit,dv});
    return true;
}

bool Race::share(const Itinerary& route,std::uint32_t mm,RoadFrame& frame,Motion* rivals,
                 TrafficStream::Moves& cars,std::vector<TrafficStream::PairHit>& pairs) {
    auto& trucks=frame.trucks;
    const auto n=trucks.size();
    constexpr auto grid_id=RoadContacts::racers, car_id=RoadContacts::traffic;
    static_assert(car_id-grid_id==max_rivals);
    auto& road=frame.road;
    const auto wall=[&](Motion& m) {
        return stream_ ? stream_->resolve_walls(m,fences_) : fences_.resolve(m);
    };
    // Employees use the same local barriers as the human. Keep their wall
    // events separate from persistent pairs of world drivers.
    std::array<Contact,grid_id> walls{};
    for (std::size_t i=1;i<n;++i) walls[trucks[i].id]=wall(trucks[i].motion);
    for (unsigned i=0;i<drivers_.size();++i) if (rivals[i].mass) {
        if (auto h=wall(rivals[i])) apply_damage(drivers_[i],h.impulse/rivals[i].mass,tick_);
        trucks.push_back({grid_id+i,rivals[i]});
    }
    for (unsigned i=0;i<flow_.size();++i) if (cars[i].mass) {
        road.occupant(i,flow_[i].revision);
        trucks.push_back({car_id+i,cars[i]});
    }
    if (!resolve_road(frame)) return false;
    for (const auto& event:frame.hits) {
        const auto& a=trucks[event.a];
        const auto& b=trucks[event.b];
        const auto& h=event.hit;
        if (a.id>=car_id) {
            pairs.push_back({a.id-car_id,b.id-car_id,h});
            continue;
        }
        if (a.id==1) {
            bool reported=event.begin;
            if (b.id>=car_id) reported=record(ContactKind::traffic,h,a.motion.mass,traffic_hits_[b.id-car_id]);
            else if (b.id>=grid_id) reported=record(ContactKind::rival,h,a.motion.mass,rival_hits_[b.id-grid_id]);
            if (reported && stream_ && !(b.id>=car_id && flow_[b.id-car_id].gang)) {
                auto human=a.motion,other=b.motion;
                human.speed=event.before_a;
                other.speed=event.before_b;
                stream_->accident(flow_,route,mm,human,other,h,b.id>=car_id && flow_[b.id-car_id].patrol);
            }
        }
        for (const auto* body:{&a,&b}) if (body->id>=grid_id && body->id<car_id)
            apply_damage(drivers_[body->id-grid_id],h.impulse/body->motion.mass,tick_);
        if (stream_ && event.begin && a.id>1 && a.id<grid_id && b.id>=car_id)
            stream_->freight_impact(flow_[b.id-car_id],h);
    }
    for (std::size_t i=n;i<trucks.size();++i) {
        const auto& moving=trucks[i];
        if (moving.id>=car_id) cars[moving.id-car_id]=moving.motion;
        else rivals[moving.id-grid_id]=moving.motion;
    }
    trucks.resize(n);
    for (std::size_t i=1;i<n;++i) {
        auto& truck=trucks[i];
        auto h=walls[truck.id];
        if (const auto second=wall(truck.motion);second.impulse>h.impulse) h=second;
        if (!h) continue;
        auto& last=road.wall_tick[truck.id];
        if (!last || frame.tick-last>1) {
            ++road.walls_hit;
            if (h.rear_a) ++road.rears;
            if (h.impulse>truck.peak.impulse) { truck.peak=h; truck.street_peak=true; truck.rear_peak=h.rear_a; }
        }
        last=frame.tick;
    }
    return true;
}


bool Race::step(const Itinerary& route,std::uint32_t tick,Motion* player,std::uint32_t player_mm,bool continue_world,
                RoadFrame* freight,const Motion* distant_leader) {
    if (freight && (!player || freight->trucks.empty() || freight->trucks.front().id!=1 ||
        freight->trucks.size()>regular_drivers+1 || !freight->tick)) return false;
    if (freight) {
        DriverId last=0;
        for (const auto& t:freight->trucks) {
            if (t.id<=last || t.id>=RoadContacts::racers) return false;
            last=t.id;
        }
    }
    if (limits_.empty() || tick!=tick_+1 || (tick>deadline_ && !(continue_world && complete())) || !route.receiver ||
        route.marks.size()<2 || route.length()/5000+2!=limits_.size()) return false;
    tick_=tick;
    const auto* leader=player ? player : distant_leader;
    if (tick==next_dispatch_) {
        if (leader) admit(route,leader->from);
        else next_dispatch_+=Dispatch::period;
    }
    // Average transient throttle and brake changes over roughly thirty seconds.
    if (leader) pace_+=(std::max(0.,leader->speed)-pace_)/(hz*30.);
    damage_speed_=0;
    peak_={};
    if (!stream_) {
        plan_passes(player,player_mm);
        if (post_.restricted() || guard_.air.flying() || guard_.shot.gun!=Gun::none) {
            RoadUser cab{};
            if (player) cab={player->from,player->speed,player_mm*.001};
            const auto now=road_tick(tick);
            guard_.air.step(now,post_,player ? &cab : nullptr,guard_.shelter);
            guard_.step(now,post_,{},player ? &cab : nullptr,flow_,&fences_);
        }
    }
    std::array<Motion,max_rivals> moves{};
    std::array<DriveState,max_rivals> next{};
    TrafficStream::Moves passing{};
    if (stream_) {
        std::array<RoadUser,max_rivals+1+regular_drivers> users{};
        std::size_t n=0;
        std::optional<double> here;
        if (player) {
            here=player_mm*.001;
            users[n++]={player->from,player->speed,here,true,player->rear};
        }
        for (const auto& r:drivers_) if (r.running(tick)) {
            users[n]={r.cab,r.drive.speed_m_s,{},r.motion.local()};
            if (!r.on_branch()) users[n].delivery_m=r.drive.position_m;
            ++n;
        }
        if (freight) for (const auto& truck:freight->trucks) if (truck.id!=1)
            users[n++]={truck.motion.from,truck.motion.speed,{},true,truck.motion.rear};
        stream_->update(route,flow_,road_tick(tick),here,users.data(),n,passing,&fences_);
        for (std::size_t i=0;i<flow_.size();++i)
            if (flow_[i].born==road_tick(tick)) traffic_hits_[i]={};
    } else for (std::size_t i=0;i<flow_.size();++i) {
        auto& car=flow_[i];
        if (!car.live()) continue;
        car.speed+=std::clamp(car.cruise-car.speed,-3./hz,1.5/hz);
        passing[i]={car.cab,road_lane(route,car.station+car.speed/hz,-1.9),1500,car.speed,Body::car};
    }
    for (std::size_t i=0;i<drivers_.size();++i) {
        auto& r=drivers_[i];
        if (!r.running(tick)) continue;
        const auto& road=r.course(route);
        const auto length=road.length()*.001;
        const auto* branch=r.on_branch() ? &*r.approach : nullptr;
        const auto& limits=branch ? branch->limits : limits_;
        const double s=r.drive.position_m;
        // The lane position remains available at every distance. A stale
        // physical body from the previous visit must not wake the truck.
        double range=RivalMotion::leave_m;
        if (player) {
            const auto centre=locate(road,station(s));
            const auto dx=centre[0]-player->from.x,dy=centre[1]-player->from.y,dz=centre[2]-player->from.z;
            range=std::sqrt(dx*dx+dy*dy+dz*dz);
        }
        r.motion.observe(range,tick);
        if (r.motion.last_change==tick && switches_.size()<256)
            switches_.push_back({tick,static_cast<unsigned>(i)+1,r.motion.local(),player ? range : -1.});
        const auto index=static_cast<std::size_t>(s/spacing);
        if (index>=limits.size()) return false;
        const auto cruise=r.cruise;
        double target=(leader || r.conceded) ? r.target_speed(limits[index],pace_,player_mm*.001-r.station_m())
                             : std::min(limits[index],cruise);
        // Keep enough speed to clear the whole queue before resuming the
        // normal pace relative to the player. Corner limits still apply.
        if (r.group_pass && !r.conceded) target=std::min(limits_[index],cruise);
        if (yard_braking_) target=std::min(target,yard_speed(length-s,YardControl::lane));
        if (stream_) target=std::min({target,stream_->signal_limit(road,{r.cab,r.drive.speed_m_s,s},road_tick(tick)),
                                     stream_->work_limit(r.cab)});
        // Headway is based on the previous tick for every participant.
        if (player && player->rear)
            target=std::min(target,trailer_limit(r.cab,r.drive.speed_m_s,{player->from,player->speed,{},true,player->rear}));
        if (freight) for (const auto& truck:freight->trucks) if (truck.id!=1) {
            if (truck.motion.rear)
                target=std::min(target,trailer_limit(r.cab,r.drive.speed_m_s,
                    {truck.motion.from,truck.motion.speed,{},true,truck.motion.rear}));
            const auto view=traffic_sight(r.cab,truck.motion.from);
            if (view.lead) target=std::min(target,following_limit(truck.motion.speed,view.forward,r.drive.speed_m_s,14.));
        }
        for (const auto& other:drivers_) {
            if (&other==&r || !other.running(tick)) continue;
            if (branch || other.on_branch()) {
                // Different local station origins. Use cab-space headway
                // until both trucks are established on the shared road.
                const auto dx=other.cab.x-r.cab.x,dy=other.cab.y-r.cab.y;
                if (std::abs(dx)>80. || std::abs(dy)>80. || std::abs(other.cab.z-r.cab.z)>3. ||
                    std::cos(other.cab.yaw-r.cab.yaw)<.8) continue;
                const auto c=std::cos(r.cab.yaw),sn=std::sin(r.cab.yaw);
                const auto gap=dx*c+dy*sn;
                if (gap>0 && gap<80 && std::abs(dy*c-dx*sn)<3.3)
                    target=std::min(target,following_limit(other.drive.speed_m_s,gap,r.drive.speed_m_s));
                continue;
            }
            const auto gap=other.drive.position_m-s;
            if (std::abs(other.shift_m-r.shift_m)>3.3) continue;
            if (gap>0 && gap<80) {
                const auto safe=stream_ && stream_->lights() ?
                    queue_limit(other.drive.speed_m_s,gap,r.drive.speed_m_s) :
                    following_limit(other.drive.speed_m_s,gap,r.drive.speed_m_s);
                target=std::min(target,safe);
            }
        }
        // If a barrier squeezes the two lanes together, maintain a gap
        // behind through traffic before entering the narrow section.
        for (const auto& car:flow_) {
            if (car.route) {
                if (car.physical()) {
                    if (!branch && car.delivery_m && car.offset()<3.3) {
                        const auto gap=*car.delivery_m-s;
                        if (gap>0 && gap<85.) target=std::min(target,following_limit(car.speed,gap,r.drive.speed_m_s,14.));
                    }
                    const auto sight=traffic_sight(r.cab,car.cab);
                    if (sight.lead) target=std::min(target,following_limit(car.speed,sight.forward,r.drive.speed_m_s,14.));
                }
                continue;
            }
            if (branch) continue;
            const auto gap=car.station-s;
            if (!car.live() || car.reverse || gap<=0 || gap>75) continue;
            if (stream_) {
                target=std::min(target,following_limit(car.speed,gap,r.drive.speed_m_s,14.));
                continue;
            }
            const auto edge=std::min(index+15,offsets_.size()-1);
            for (auto j=index;j<=edge;++j) if (offsets_[j]<1.) {
                target=std::min(target,following_limit(car.speed,gap,r.drive.speed_m_s));
                break;
            }
        }
        // A faster driver must wait when merging back across an occupied lane.
        if (player && stream_) {
            if (!branch) {
                const auto gap=player_mm*.001-s;
                if (gap>0 && gap<140.) {
                    target=std::min(target,following_limit(player->speed,gap,r.drive.speed_m_s,16.));
                    // A service call may stop the player's truck immediately.
                    // Leave room for a loaded vehicle to brake to rest.
                    if (stream_->lights())
                        target=std::min(target,queue_limit(player->speed,gap,r.drive.speed_m_s));
                    target=std::min(target,stopping_limit(gap,3.,12.));
                }
            }
            const auto view=traffic_sight(r.cab,player->from);
            if (view.lead) target=std::min(target,following_limit(player->speed,view.forward,r.drive.speed_m_s,15.));
        } else if (player) {
            if (std::abs(player->from.x-r.cab.x)<65 && std::abs(player->from.y-r.cab.y)<65) {
                const auto dx=player->from.x-r.cab.x, dy=player->from.y-r.cab.y;
                const auto c=std::cos(r.cab.yaw), sn=std::sin(r.cab.yaw);
                const auto gap=dx*c+dy*sn;
                auto separation=std::abs(dy*c-dx*sn);
                // On a bend the other lane can be directly in front of this
                // cab in its current frame. Evaluate the intended path at
                // the player's station, keeping the near-field body check.
                // Rely on this prediction for a pass only when we can clear
                // the other truck within a six-second manoeuvre horizon.
                if (r.motion.local() && !branch && gap>12 && gap<55 && player_mm<=route.length() &&
                    6.*(r.drive.speed_m_s-player->speed)>gap+12. &&
                    std::abs(player_mm*.001-s-gap)<8.) {
                    const auto beside=path(route,player_mm*.001,r.shift_m);
                    const auto across=(player->from.y-beside.y)*std::cos(beside.yaw)-
                                      (player->from.x-beside.x)*std::sin(beside.yaw);
                    if (std::abs(across)<10 && std::cos(player->from.yaw-beside.yaw)>.85)
                        separation=std::abs(across);
                }
                if (gap>(r.passing ? -12. : 0.) && gap<55 && std::abs(player->from.z-r.cab.z)<8) {
                    // Allow room to clear both bodies before the next bend.
                    // Once alongside, keep the passing lane until a merge.
                    // Do not initiate while falling back. Once level, keep the
                    // manoeuvre active until the rear of the truck is clear.
                    bool pass=!branch && separation>=3.6 && (r.passing || r.drive.speed_m_s>=player->speed-1.);
                    // A brief lift or brake tap is not a lasting speed advantage.
                    // Reserve enough road for the player's recent pace as well
                    // as for closing the current gap at the measured speed.
                    const auto lead=std::max(pace_,player->speed);
                    const auto gain=std::max(1.,r.drive.speed_m_s-player->speed);
                    const auto close=std::min(400.,r.drive.speed_m_s*(gap+12.)/gain);
                    const auto need=pass_distance(cruise,gap,std::max(1.,cruise-lead));
                    const auto metres=r.passing ? 30. : std::max(close,need);
                    if (!r.passing && cruise<lead+1.5) pass=false;
                    const auto end=index+static_cast<std::size_t>(metres/spacing);
                    for (auto j=index;pass && j<limits_.size() && j<=end;++j)
                        if (offsets_[j]<2 || (!r.passing && std::min(cruise,limits_[j])<lead+1.5))
                            pass=false;
                    r.passing=pass;
                    if (!pass && gap>0 && (!branch || (separation<3.6 && std::cos(r.cab.yaw-player->from.yaw)>.8)))
                        target=std::min(target,following_limit(player->speed,gap,r.drive.speed_m_s,15.));
                } else r.passing=false;
            } else r.passing=false;
        }
        if (stream_ && stream_->street().delayed(road_tick(tick),static_cast<unsigned>(i)+1)) target=0.;
        auto& drive=next[i];
        drive=r.drive;
        const auto v=drive.speed_m_s;
        const auto gas=static_cast<unsigned>(std::clamp(150.+(target-v)*800.,0.,1000.));
        const auto brake=static_cast<unsigned>(std::clamp((v-target)*700.,0.,1000.));
        if (!step_drive(r.vehicle,{},DriverInput{Selector::drive,brake ? 0u : gas,brake},drive))
            return false;
        drive.position_m=std::min(length,grid(drive.position_m));
        drive.speed_m_s=grid(drive.speed_m_s);
        TruckPose to;
        const auto travel=std::max(0.,drive.position_m-s);
        if (r.motion.local()) {
            to=r.cab;
            const auto look=std::min(length,s+5.+.55*v);
            RoadPosition under{station(s)};
            if (!project(road,r.cab,under)) return false;
            const auto horizontal=travel/std::sqrt(1.+under.grade*under.grade);
            if (!RivalMotion::drive(to,lane_target(route,r,look),horizontal)) return false;
            to.z=under.height+horizontal*under.grade;
        } else {
            to=lane_target(route,r,drive.position_m);
            if (r.motion.mode==RivalMotion::Mode::aligning)
                to=r.motion.align(r.cab,lane_target(route,r,s),to,travel);
        }
        moves[i]={r.cab,to,r.vehicle.mass_kg,drive.speed_m_s,r.vehicle.body};
    }

    const auto resolve=[&](Motion& motion) {
        return stream_ ? stream_->resolve_walls(motion,fences_) : fences_.resolve(motion);
    };
    // Resolve the player's path against the map before testing the receiving area.
    bool pushed=false;
    std::vector<TrafficStream::PairHit> pairs;
    if (player) if (auto h=resolve(*player)) record(ContactKind::fence,h,player->mass,wall_);
    const bool sharing=freight && freight->trucks.size()>1;
    if (sharing) {
        freight->trucks.front().motion=*player;
        if (!share(route,player_mm,*freight,moves.data(),passing,pairs)) return false;
        *player=freight->trucks.front().motion;
        pushed=true;
    } else if (player) {
        for (std::size_t i=0;i<flow_.size();++i) {
            auto& car=passing[i];
            if (!car.mass || !near(*player,car)) continue;
            const auto before=*player,other=car;
            if (auto h=collide(*player,car)) {
                pushed=true;
                if (record(ContactKind::traffic,h,player->mass,traffic_hits_[i]) && stream_ && !flow_[i].gang)
                    stream_->accident(flow_,route,player_mm,before,other,h,flow_[i].patrol.has_value());
            }
        }
    }
    if (!sharing) for (std::size_t i=0;i<drivers_.size();++i) {
        auto& mover=moves[i];
        if (!mover.mass) continue;
        auto& r=drivers_[i];
        if (auto h=resolve(mover)) apply_damage(r,h.impulse/mover.mass,tick);
        if (player && near(*player,mover)) {
            const auto before=*player,other=mover;
            if (auto h=collide(*player,mover)) {
                pushed=true;
                if (record(ContactKind::rival,h,player->mass,rival_hits_[i]) && stream_)
                    stream_->accident(flow_,route,player_mm,before,other,h,false);
                apply_damage(r,h.impulse/mover.mass,tick);
            }
        }
        for (std::size_t j=0;j<i;++j) if (moves[j].mass && near(mover,moves[j])) {
            if (auto h=collide(mover,moves[j])) {
                apply_damage(r,h.impulse/mover.mass,tick);
                apply_damage(drivers_[j],h.impulse/moves[j].mass,tick);
            }
        }
        for (auto& car:passing) if (car.mass && near(mover,car))
            if (auto h=collide(mover,car)) apply_damage(r,h.impulse/mover.mass,tick);
    }

    // A hit from behind can push a stationary cab into an obstacle.
    // Recheck the new displacement before testing any warehouse crossing.
    if (pushed) {
        if (auto h=resolve(*player)) record(ContactKind::fence,h,player->mass,wall_);
    }
    if (freight) {
        freight->trucks.front().motion=*player;
        if (!sharing) {
            freight->permanent.touching.clear();
            freight->road.mixed.touching.clear();
        }
    }
    if (stream_) {
        if (player) stream_->observe_signals(route,player_mm*.001,*player,SignalUser::player,player_waiting_,&flow_);
        stream_->commit(flow_,passing,fences_,sharing ? &pairs : nullptr);
    }
    else for (std::size_t i=0;i<flow_.size();++i) if (passing[i].mass) {
        auto& car=flow_[i];
        fences_.resolve(passing[i]);
        car.speed=std::max(0.,passing[i].speed);
        car.station=std::min(car.exit,car.station+car.speed/hz);
        car.cab=passing[i].to;
    }
    for (std::size_t i=0;i<drivers_.size();++i) {
        auto& r=drivers_[i];
        auto& m=moves[i];
        if (!m.mass || r.retired) continue;
        auto& d=next[i];
        // A stopped truck cannot accumulate invisible distance along the route.
        if (m.speed!=d.speed_m_s) {
            if (auto h=resolve(m)) apply_damage(r,h.impulse/m.mass,tick);
            const double advance=(m.to.x-m.from.x)*std::cos(m.from.yaw)+
                                 (m.to.y-m.from.y)*std::sin(m.from.yaw);
            d.position_m=std::clamp(grid(r.drive.position_m+advance),0.,r.course(route).length()*.001);
            d.speed_m_s=grid(std::max(0.,m.speed));
        }
        if (stream_) stream_->observe_signals(r.course(route),r.drive.position_m,m,SignalUser::rival,r.waiting_at_signal);
        r.motion.advance(d.position_m-r.drive.position_m);
        if (r.motion.local()) {
            // Resolve contacts in physical space first. Projection updates
            // the navigator and elevation, not the cab's free XY or yaw.
            RoadPosition tracked{station(r.drive.position_m)};
            if (!project(r.course(route),m.to,tracked)) return false;
            d.position_m=.001*tracked.mm;
            m.to.z=tracked.height;
        }
        if (r.on_branch() && d.position_m>=r.approach->merge) {
            d.position_m=grid(d.position_m+r.approach->bias);
            r.approach->joined=tick;
        }
        if (r.carrier && !player_paid_) {
            const double x=m.to.x-r.cab.x,y=m.to.y-r.cab.y,z=m.to.z-r.cab.z;
            r.career_metres+=std::sqrt(x*x+y*y+z*z);
        }
        if (crosses(*route.receiver,r.cab,m.to)) r.finish=tick;
        r.cab=m.to;
        r.drive=d;
        if (!r.finish && tick==deadline_) r.retired=tick;
    }
    return true;
}
} // namespace reht2::sim
