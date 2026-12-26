#include <reht2/session/road_fleet.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::session {
using namespace sim;
using namespace model;
namespace {
const Carrier* employee_row(const Carriers& pool,DriverId employee) {
    if (!employee) return nullptr;
    for (const auto& c:pool) if (c.account==employee && c.employer==Employment::player) return &c;
    return nullptr;
}

void transfer(Cab& parked,const Haul& job) {
    parked.parked=job.cab;
    parked.speed=job.speed;
}
}

void Employment::park(TruckPose pose) {
    if (population_) population_->rolling=false;
    if (!control_ && competition_ && roster_.employees(player)) control_.emplace();
    if (std::abs(pose.yaw)>4.) pose.yaw=std::remainder(pose.yaw,6.283185307179586);
    if (control_) control_->human={pose,1,0};
}

bool Employment::expire_order(std::uint64_t at) {
    if (!driving() || control_->order->due>at) return false;
    if (population_) population_->angle=0;
    transfer(control_->human,*control_->order);
    control_->order.reset();
    return true;
}

std::vector<FleetMarker> Employment::markers(const Market::Fleet& fleet) const {
    std::vector<FleetMarker> out;
    if (!garage_) return out;
    const auto logo=roster_.find(player)->logo;
    const auto add=[&](DriverId id,DriverId carrier,unsigned variant,const Cab* parked,const Haul* run) {
        FleetMarker row{id,carrier,variant,logo,id==player,{},0,{},0};
        if (run) {
            row.pose=run->cab;
            row.speed=run->speed;
            row.cargo=run->cargo;
            row.due=run->due;
        } else if (parked) {
            row.pose=parked->parked;
            row.speed=parked->speed;
        }
        out.push_back(row);
    };
    add(player,player,garage_->owned.id,control_ ? &control_->human : nullptr,
        driving() ? &*control_->order : nullptr);
    for (const auto& c:carriers(fleet)) if (c.account) {
        const auto h=haulers_.find(c.id);
        const auto* cab=control_ && control_->crew.count(c.id) ? &control_->crew.at(c.id).cab : nullptr;
        if (h!=haulers_.end() && h->second.transfer) {
            const auto& tr=*h->second.transfer;
            Cab moving{tr.at(now_),2,tr.speed(now_)};
            add(c.account,c.id,c.variant,&moving,nullptr);
        } else add(c.account,c.id,c.variant,cab,h!=haulers_.end() && h->second.run ? &*h->second.run : nullptr);
    }
    return out;
}

// Route assignment uses the employee's contract number. A parked truck can
// be sent out again after handing its previous order to the player.
bool Employment::send(DriverId id,unsigned town,const Market::Fleet& fleet,std::uint32_t seed) {
    if (!competition_ || debt_.bankrupt || town>=freight_towns) return false;
    const auto pool=carriers(fleet);
    const auto* c=employee_row(pool,id);
    if (!c || c->occupied || !competition_->firms.find(c->id)) return false;
    if (!control_) control_.emplace();
    auto& seat=control_->crew.try_emplace(c->id).first->second;
    if (!seat.account) seat.original=c->variant;
    seat.account=id;
    auto& h=haulers_[c->id];
    h.town=town;
    h.seed=seed;
    h.ready=now_+1;
    return true;
}

bool Employment::exchange(DriverId id,const Market::Fleet& fleet) {
    if (!competition_ || !garage_ || debt_.bankrupt) return false;
    const auto pool=carriers(fleet);
    const auto* c=employee_row(pool,id);
    if (!c || c->variant>=fleet.size() || garage_->owned.id>=fleet.size() ||
        !driveable(fleet[c->variant]) || (garage_->reserved && garage_->reserved->id==c->variant)) return false;
    const auto who=c->id;
    const auto h0=haulers_.find(who);
    if ((driving() && control_->order->burning(now_)) ||
        (h0!=haulers_.end() && (h0->second.transfer || (h0->second.run && h0->second.run->burning(now_)))))
        return false;
    const auto old_angle=articulation();
    if (who<=player || who>regular_drivers+1) return false;
    const bool take_rear=coupled(who,c->variant)!=nullptr;
    const bool give_bare=trailer(garage_->owned.id) && !player_trailer();
    const auto* current=competition_->firms.find(who);
    if (!current || current->employer || current->logo || current->terms.vehicle.id!=c->variant) return false;
    auto staff=roster_.accounts();
    auto& terms=staff.at(id).terms;
    if (terms.vehicle.id!=c->variant) return false;
    const auto incoming=terms.vehicle;
    terms.vehicle=garage_->owned;
    const auto tools=terms.equipment,security=terms.cargo;
    terms.equipment=control_ ? control_->equipment : 0;
    terms.cargo=control_ ? control_->cargo : 0;
    if (!terms.cost()) return false;
    auto world=competition_->firms.accounts();
    world.at(who).terms.vehicle=garage_->owned;
    Companies updated;
    if (!updated.restore_competition(std::move(world)) || !roster_.restore(player,std::move(staff))) return false;

    competition_->firms=std::move(updated);
    if (population_) {
        population_->angle=0;
        population_->rolling=false;
        auto& mask=population_->exceptions;
        const auto bit=std::uint64_t{1}<<(who-1);
        mask=(mask & ~(bit|1u)) | (take_rear ? 1u : 0u) | (give_bare ? bit : 0u);
    }
    garage_->owned=incoming;
    if (!control_) control_.emplace();
    auto& active=*control_;
    active.equipment=tools;
    active.cargo=security;
    auto entry=active.crew.try_emplace(who);
    auto& other=entry.first->second;
    if (entry.second) other.original=c->variant;
    other.account=id;
    std::swap(other.condition,condition_);
    std::swap(employee_titles_[who],title_);
    if (!employee_titles_.at(who).bits()) employee_titles_.erase(who);
    std::swap(other.cab,active.human);
    contacts_.exchange(player,who);

    // Hands change, each order stays with its truck. Keep the driver's
    // accounting history, including paid distance, on the same contract.
    if (active.order || haulers_.count(who)) {
        auto& h=haulers_[who];
        std::swap(h.run,active.order);
        if (population_) {
            if (h.run) h.run->rear_angle=old_angle;
            if (active.order) {
                population_->angle=active.order->rear_angle;
                active.order->rear_angle=0.;
            }
        }
        if (h.run) {
            h.town=h.run->code/100;
            h.ready=0;
        } else {
            if (h.town>=freight_towns) h.town=h.seed%freight_towns;
            h.ready=now_+1;
        }
    }
    return true;
}

bool Employment::collect(unsigned code,FreightDesk& desk) {
    if (!competition_ || debt_.bankrupt || !garage_ || driving() || !desk.plan ||
        !desk.board.profile() || (supply_ && desk.board.profile()!=supply_) ||
        garage_->owned.slot>=desk.specs.size()) return false;
    auto board=desk.board;
    if (!board.advance(now_)) return false;
    const auto v=desk.vehicle(garage_->owned,player_trailer());
    if (!v) return false;
    const auto card=board.preview(desk.map,*v,code);
    if (!card || !card->post.left(now_)) return false;
    const auto route=desk.plan(code,card->post.target);
    if (!route) return false;
    auto job=Haul::load(*card,*route,now_);
    if (!job) return false;
    if (!control_) control_.emplace();
    control_->human={};
    if (population_) population_->rolling=false;
    contacts_.remove(player);
    control_->order=std::move(job);
    supply_=board.profile();
    desk.board=std::move(board);
    return true;
}

// The same signed drivetrain and steering step used by Delivery. Only
// vertical contact follows the route. An input segment is transactional.
bool Employment::drive(CabInput input,unsigned ticks,const Market::Fleet& fleet,
                       const std::vector<VehicleSpec>& specs,const std::vector<Product>& goods,
                       const std::vector<WheelRig>* rigs) {
    if (!garage_ || !driving() || debt_.bankrupt || !ticks || ticks>100000 ||
        !input.pedals.valid() || input.wheel>Turn::right || garage_->owned.slot>=specs.size()) return false;
    const auto& job=*control_->order;
    const auto product=std::find_if(goods.begin(),goods.end(),[&](const auto& p){return p.id==job.cargo;});
    if (product==goods.end() || !(product->resistance>=0 && product->resistance<=1)) return false;
    const auto payload=std::round(product->unit_kg*job.quantity);
    if (!(payload>=0 && payload<=1.e6)) return false;
    auto v=specs[garage_->owned.slot];
    if (v.slot!=garage_->owned.slot) return false;
    std::optional<Train> train;
    if (const auto* rear=player_trailer()) {
        if (rear->slot>=specs.size() || specs[rear->slot].slot!=rear->slot ||
            !specs[rear->slot].trailer_type_raw || rear->tanker!=product->fuel) return false;
        if (!rigs || v.slot>=rigs->size() || rear->slot>=rigs->size()) return false;
        train=Train::make(v,specs[rear->slot],rigs->at(v.slot),rigs->at(rear->slot));
        if (!train || !train->park(train->aligned(job.cab)) ||
            train->connect(player,job.cab,job.speed)!=HitchResult::connected ||
            !train->seat(job.cab,job.speed,articulation())) return false;
        v=train->combined();
    }
    v.mass_kg+=static_cast<float>(payload);
    auto pool=carriers(fleet);
    auto ranks=table(fleet);
    if (!ranks) return false;
    auto next=*this;
    auto& cab=next.control_->human;
    auto& bill=*next.control_->order;
    std::map<DriverId,Train> trailers;
    if (train) train->restore_fire(bill.ignition,next.now_);
    for (unsigned i=0;i<ticks;++i) {
        auto use=VehicleUse::resume(v,next.condition_.value_or(Condition{v.slot,{}}));
        if (!use) return false;
        DriveState drive;
        drive.gear=cab.gear;
        drive.speed_m_s=bill.speed;
        auto pedals=input.pedals;
        if (use->empty() || use->fire()==Fire::burnt) {
            pedals.selector=Selector::neutral;
            pedals.throttle=0;
        }
        const auto before=bill.cab;
        RoadPosition tracked{static_cast<unsigned>(bill.progress/Haul::units)};
        if (!project(bill.road,before,tracked) ||
            !step_loaded(v,{},pedals,use->load(tracked.grade),drive)) return false;
        const auto ds=drive.position_m;
        if (!steer(bill.cab,input.wheel,ds/std::hypot(1.,tracked.grade)) ||
            !project(bill.road,bill.cab,tracked)) return false;
        bill.cab.z=tracked.height;
        cab.gear=drive.gear;
        bill.speed=drive.speed_m_s;
        bill.progress=std::min(bill.arrival_mm*Haul::units-1,tracked.mm*Haul::units);
        bill.motion.observe(0,bill.motion.ticks+1);
        const Location observer{bill.cab.x,bill.cab.y,bill.cab.z};
        Motion motion{before,bill.cab,v.mass_kg,bill.speed,v.body};
        if (train) motion.rear=train->sweep(motion);
        FleetStep frame{specs,goods,motion,{},{}};
        frame.trailers=&trailers;
        frame.rigs=rigs;
        if (!next.advance_jobs(next.now_,next.now_+1,pool,*ranks,fleet,nullptr,&observer,&frame)) return false;
        ++next.now_;
        next.roster_.expire(next.now_);
        auto moved=ds;
        if (motion.to.x!=bill.cab.x || motion.to.y!=bill.cab.y || motion.speed!=bill.speed) {
            if (!FleetStep::correct(bill,motion)) return false;
            drive.speed_m_s=bill.speed;
            drive.rpm=tachometer(v,drive,pedals);
            moved=(bill.cab.x-before.x)*std::cos(before.yaw)+(bill.cab.y-before.y)*std::sin(before.yaw);
        }
        if (frame.peak) {
            if (frame.peak.rear_a && train) {
                if (train->strike(static_cast<unsigned>(next.now_),frame.peak.impulse/motion.mass))
                    bill.ignition=next.now_;
            } else FleetStep::strike(*use,motion,frame.peak);
            const auto dv=use->equipment().cargo_impulse(frame.peak.impulse/motion.mass);
            bill.integrity=after_impact(bill.integrity,product->resistance,dv);
        }
        if (train) {
            if (!train->step(bill.cab,bill.speed,static_cast<unsigned>(next.now_),payload) || !train->attached()) return false;
            use->near_fire(train->fire().lit ? train->heat_distance2(bill.cab) : 10.);
        }
        if (!use->step(drive,pedals,moved)) return false;
        next.condition_=use->condition();
        bill.motion.advance(std::abs(moved));
        bill.travel+=static_cast<std::uint64_t>(std::llround(std::abs(moved)*1000.*Haul::units));
        const auto lost=cargo_lost(bill.integrity);
        bill.arrived=!lost && crosses(*bill.road.receiver,before,bill.cab);
        const auto done=lost || bill.arrived || next.now_>=bill.due;
        if (done) {
            if (!next.roster_.post(player,bill.payment())) return false;
            if (lost) ++next.contacts_.lost;
            next.contacts_.remove(player);
            transfer(cab,bill);
            next.control_->order.reset();
        }
        const auto cash=next.roster_.find(player)->cash;
        next.debt_.run(next.now_,cash);
        if (cash<0 && !next.debt_.bankrupt && next.debt_.checks.empty() && !next.debt_.schedule(next.now_)) return false;
        if (done || next.debt_.bankrupt) break;
    }
    if (next.driving() && !next.control_->order->valid(next.now_)) return false;
    if (!roster_.restore(player,next.roster_.accounts())) return false;
    if (population_) population_->angle=train && next.driving() ? train->angle() : 0.;
    now_=next.now_;
    champion_=next.champion_;
    debt_=std::move(next.debt_);
    competition_=std::move(next.competition_);
    control_=std::move(next.control_);
    haulers_=std::move(next.haulers_);
    if (population_) market_=std::move(next.market_);
    contacts_=std::move(next.contacts_);
    condition_=std::move(next.condition_);
    return true;
}
} // namespace reht2::session
