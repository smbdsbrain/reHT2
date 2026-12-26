#include <reht2/session/road_fleet.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::session {
using namespace sim;
using namespace model;

void FleetStep::remember(DriverId id,const Haul& job) {
    // At 120 Hz a distant truck cannot enter the player's physical zone
    // and hit a local vehicle from outside this broad phase in one tick.
    if (!job.motion.local() && (std::abs(job.cab.x-human.from.x)>200 ||
                                std::abs(job.cab.y-human.from.y)>200)) return;
    origins.push_back({id,job.cab,job.travel,job.motion.total_um,job.motion.local_um});
}

bool FleetStep::correct(Haul& job,const Motion& motion) {
    if (!(std::abs(motion.speed)<=200) || !job.arrival_mm || !job.road.receiver) return false;
    RoadPosition tracked{static_cast<unsigned>(job.progress/Haul::units)};
    if (!project(job.road,motion.to,tracked)) return false;
    job.cab=motion.to;
    job.cab.z=tracked.height;
    job.speed=motion.speed;
    job.progress=std::min(job.arrival_mm*Haul::units-1,tracked.mm*Haul::units);
    job.arrived=crosses(*job.road.receiver,motion.from,job.cab);
    return true;
}

void FleetStep::strike(VehicleUse& use,const Motion& m,const Contact& hit) {
    const auto dv=hit.impulse/m.mass;
    const auto x=hit.x-m.from.x,y=hit.y-m.from.y;
    const auto c=std::cos(m.from.yaw),s=std::sin(m.from.yaw);
    const auto& eq=use.equipment();
    use.hit(eq.cab_damage(dv),x*c+y*s,y*c-x*s);
    if (eq.body_impulse(dv)>35.) use.ignite();
}

bool FleetStep::prepare(const Employment& game,const Carriers& pool,std::uint64_t now) {
    // All following limits observe one clock. Newly visible rigs enter
    // using the active driver's own cab, irrespective of entry order.
    for (const auto& entry:game.haulers_) {
        const auto id=entry.first;
        if (!entry.second.run) continue;
        const auto& job=*entry.second.run;
        const auto nearby=TrafficLaw::in_range(human.from,job.cab);
        if (!nearby && !job.motion.local()) continue;
        RoadUser view{job.cab,job.speed};
        if (game.populated() && trailers) {
            const auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& v){return v.id==id;});
            if (c==pool.end()) return false;
            const auto* rear=game.coupled(id,c->variant);
            if (rear) {
                const auto* actor=game.competition_->firms.find(id);
                if (!actor) return false;
                const auto slot=actor->terms.vehicle.slot,other=rear->slot;
                auto it=trailers->find(id);
                if (it!=trailers->end() && (it->second.tractor().slot!=slot ||
                    it->second.trailer().slot!=other)) return false;
                if (it==trailers->end() && rigs) {
                    if (slot>=specs.size() || other>=specs.size() ||
                        slot>=rigs->size() || other>=rigs->size()) return false;
                    auto t=Train::make(specs[slot],specs[other],rigs->at(slot),rigs->at(other));
                    if (!t || !t->park(t->aligned(job.cab)) ||
                        t->connect(id,job.cab,job.speed)!=HitchResult::connected ||
                        !t->seat(job.cab,job.speed,job.rear_angle)) return false;
                    it=trailers->emplace(id,std::move(*t)).first;
                }
                if (it!=trailers->end()) {
                    auto& train=it->second;
                    train.restore_fire(job.ignition,now);
                    view.rear=train.sweep({job.cab,job.cab,1.,job.speed});
                }
            }
        }
        if (race && nearby) neighbours.push_back(view);
    }
    return true;
}

double FleetStep::limit(const Haul& job) const {
    if (!race || !TrafficLaw::in_range(human.from,job.cab)) return 1e9;
    double target=1e9;
    const auto ahead=[&](const TruckPose& p,double speed) {
        const auto sight=traffic_sight(job.cab,p);
        if (sight.lead) target=std::min(target,following_limit(speed,sight.forward,job.speed,14.));
    };
    ahead(human.from,human.speed);
    if (human.rear) target=std::min(target,trailer_limit(job.cab,job.speed,
        {human.from,human.speed,{},true,human.rear}));
    for (const auto& n:neighbours) {
        ahead(n.cab,n.speed);
        if (n.rear && (n.cab.x!=job.cab.x || n.cab.y!=job.cab.y))
            target=std::min(target,trailer_limit(job.cab,job.speed,n));
    }
    for (const auto& r:race->drivers()) if (r.running(race_tick)) ahead(r.cab,r.drive.speed_m_s);
    for (const auto& car:race->flow()) if (car.physical()) ahead(car.cab,car.speed);
    if (const auto& stream=race->stream()) {
        const RoadUser view{job.cab,job.speed,static_cast<double>(job.progress)/Haul::units*.001};
        target=std::min({target,stream->signal_limit(job.road,view,race->road_tick(race_tick)),stream->work_limit(job.cab)});
    }
    return target;
}

bool FleetStep::resolve(Employment& game,const Carriers& pool,std::uint64_t tick) {
    if (origins.empty()) {
        game.contacts_.touching.clear();
        if (road) road->mixed.touching.clear();
        return !race || race->step(*route,race_tick,&human,player_mm,keep_running);
    }
    struct Load {
        const Origin* initial;
        Haul* job;
        const Carrier* driver;
        const VehicleSpec* spec;
        double resistance;
        Train* train=nullptr;
    };
    std::vector<Load> loads;
    std::vector<MovingTruck> trucks;
    trucks.push_back({Employment::player,human});
    for (const auto& origin:origins) {
        auto& job=*game.haulers_.at(origin.id).run;
        if (!job.motion.local()) continue;
        const auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& v){return v.id==origin.id;});
        const auto* actor=game.competition_->firms.find(origin.id);
        const auto product=std::find_if(goods.begin(),goods.end(),[&](const auto& p){return p.id==job.cargo;});
        if (!actor || c==pool.end() || actor->terms.vehicle.id!=c->variant ||
            actor->terms.vehicle.slot>=specs.size() || product==goods.end() ||
            !(product->resistance>=0 && product->resistance<=1)) return false;
        const auto& spec=specs[actor->terms.vehicle.slot];
        const auto payload=std::round(product->unit_kg*job.quantity);
        if (spec.slot!=actor->terms.vehicle.slot || !(payload>=0 && payload<=1.e6 && spec.mass_kg>0)) return false;
        loads.push_back({&origin,&job,&*c,&spec,product->resistance});
        const auto* rear=game.coupled(c->id,c->variant);
        if (rear && (rear->slot>=specs.size() || !specs[rear->slot].trailer_type_raw)) return false;
        const auto extra=rear ? specs[rear->slot].mass_kg : 0.;
        trucks.push_back({origin.id,{origin.before,job.cab,spec.mass_kg+extra+payload,job.speed,
                                     rear ? Body::truck : spec.body}});
        if (rear && trailers) {
            const auto it=trailers->find(origin.id);
            if (it!=trailers->end()) {
                auto& m=trucks.back().motion;
                loads.back().train=&it->second;
                m.rear=it->second.sweep(m);
            }
        }
    }
    if (race) {
        RoadFrame shared{trucks,game.contacts_,tick,*road};
        if (!race->step(*route,race_tick,&human,player_mm,keep_running,&shared)) return false;
    } else if (!resolve_fleet(trucks,game.contacts_,tick)) return false;
    human=trucks.front().motion;
    peak=trucks.front().peak;
    if (game.contacts_.count && !game.control_) game.control_.emplace();
    for (std::size_t i=0;i<loads.size();++i) {
        const auto& load=loads[i];
        const auto& truck=trucks[i+1];
        const auto& m=truck.motion;
        auto& job=*load.job;
        if (m.to.x!=job.cab.x || m.to.y!=job.cab.y || m.speed!=job.speed) {
            if (!correct(job,m)) return false;
            const auto distance=std::hypot(job.cab.x-m.from.x,job.cab.y-m.from.y,job.cab.z-m.from.z);
            job.motion.total_um=load.initial->total_um;
            job.motion.local_um=load.initial->local_um;
            job.motion.advance(distance);
            job.travel=load.initial->travel+static_cast<std::uint64_t>(std::llround(distance*1000.*Haul::units));
        }
        if (auto* train=load.train) {
            const auto clock=static_cast<unsigned>(tick);
            if (truck.rear_peak && train->strike(clock,truck.strength())) {
                job.ignition=tick;
                if (road) ++road->tanks;
            }
            if (!train->step(job.cab,job.speed,clock,0.)) return false;
            if (train->attached()) job.rear_angle=std::round(train->angle()*1.e9)*1.e-9;
            else {
                job.rear_angle=0;
                trailers->erase(truck.id);
            }
        }
        if (!truck.peak) continue;
        Equipment eq{};
        if (load.driver->account) {
            if (!game.control_) game.control_.emplace();
            auto& seat=game.control_->crew[truck.id];
            if (!seat.account) seat.original=load.driver->variant;
            seat.account=load.driver->account;
            auto vehicle=VehicleUse::resume(*load.spec,seat.condition.value_or(Condition{load.spec->slot,{}}));
            if (!vehicle) return false;
            if (!truck.rear_peak) strike(*vehicle,m,truck.peak);
            seat.condition=vehicle->condition();
            eq=seat.condition->equipment;
        }
        job.integrity=after_impact(job.integrity,load.resistance,eq.cargo_impulse(truck.strength()));
        if (cargo_lost(job.integrity)) {
            job.arrived=false;
            street_loss[truck.id]=truck.street_peak;
        }
    }
    return true;
}
} // namespace reht2::session
