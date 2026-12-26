#include <reht2/session/road_fleet.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/freight_world.hpp>
#include <algorithm>
#include <reht2/sim/drive.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/sim/roadside.hpp>

#include <cmath>
#include <limits>

namespace reht2::session {
using namespace model;

namespace {
bool commercial_failure(const Delivery& d) {
    if (d.state().phase!=Phase::failed || d.events().empty()) return false;
    const auto& why=d.events().back().name;
    return why=="forfeited" || why=="expired" || why=="lost" || why=="seized" || why=="robbed" || why=="submerged";
}
}

TripInput yard_command(const TripState& t,const DepotSite* gate) noexcept {
    TripInput keys{};
    auto& p=keys.pedals;
    p.brake=1000;
    if (!gate || !gate->has_way || gate->action!=17 || !gate->code || gate->code%100>4 ||
        !(gate->code%100) || gate->code/100>=freight_towns) return keys;
    const auto& c=gate->area.centre;
    const auto lateral_error=(c[1]-t.y)*gate->area.c-(c[0]-t.x)*gate->area.s;
    // The trigger centre can lie under the loading dock. Stay on the
    // entry aisle, with clearance inside the oriented event rectangle.
    const auto edge=std::max(0.,gate->area.half_y-1.25);
    const auto offset=std::clamp(lateral_error,-edge,edge);
    const auto dx=c[0]-t.x+offset*gate->area.s,dy=c[1]-t.y-offset*gate->area.c;
    const auto distance=std::hypot(dx,dy);
    if (!(distance>2. && distance<140. && std::abs(t.z-c[2])<5.)) return keys;
    const auto co=std::cos(t.yaw),si=std::sin(t.yaw);
    const auto along=dx*co+dy*si,side=dy*co-dx*si;
    const double sign=along<0 ? -1. : 1.;
    const auto speed=t.drive.speed_m_s*sign;
    if (speed<-.01) return keys;
    p.selector=sign<0 ? Selector::reverse : Selector::drive;
    // Aim along the actual loading aisle. A short lookahead also corrects
    // a slanted entry before the nose reaches the building.
    const auto across=dy*gate->area.c-dx*gate->area.s;
    const auto ahead=dx*gate->area.c+dy*gate->area.s;
    const auto target=std::clamp(ahead,-7.,7.);
    const auto lateral=(gate->area.c*co+gate->area.s*si)*across+
                       (gate->area.s*co-gate->area.c*si)*target;
    const bool aisle=std::abs(across)<8. && std::abs(along)>.5*distance;
    const auto steer=std::atan2(4*half_base*(aisle ? lateral : side),
                                aisle ? target*target+across*across : distance*distance);
    keys.steer=static_cast<int>(std::clamp(std::round(steer*1000/.48),-1000.,1000.));
    const auto aim=std::min(sign<0 ? 3. : 5.,std::sqrt((distance-2.)*2.4));
    p.brake=speed>aim ? unsigned(std::min(1000.,(speed-aim)*450)) : 0;
    if (speed<aim) p.throttle=unsigned(std::clamp(180.+(aim-speed)*320.,0.,1000.));
    return keys;
}

TripInput parking_command(const TripState& t,Location target) noexcept {
    TripInput keys{};
    auto& p=keys.pedals;
    p.brake=1000;
    const auto dx=target[0]-t.x,dy=target[1]-t.y;
    const auto distance=std::hypot(dx,dy);
    if (!(distance>9. && distance<=200. && std::abs(t.z-target[2])<6.) ||
        !std::isfinite(t.yaw) || !std::isfinite(t.drive.speed_m_s)) return keys;
    const auto c=std::cos(t.yaw),s=std::sin(t.yaw);
    const auto along=dx*c+dy*s,side=dy*c-dx*s;
    // Back up for a stand behind us. A nearly lateral stand is easier to
    // approach going forward, even if the engine is still braking.
    const bool reverse=along<-.15*distance;
    const auto speed=reverse ? -t.drive.speed_m_s : t.drive.speed_m_s;
    if (speed<-.01) return keys;
    p.selector=reverse ? Selector::reverse : Selector::drive;
    const auto angle=std::atan2(4*half_base*side,distance*std::min(distance,14.));
    keys.steer=int(std::clamp(std::round(angle*1000/.48),-1000.,1000.));
    const auto limit=std::min(reverse ? 3. : 5.,std::sqrt(2.4*(distance-9.)));
    p.brake=speed>limit ? unsigned(std::min(1000.,(speed-limit)*450)) : 0;
    if (speed<limit) p.throttle=unsigned(std::clamp(180.+(limit-speed)*320.,0.,1000.));
    return keys;
}

namespace {
std::optional<sim::YardTransfer> yard_route(const sim::FreightDesk& desk,const RoadWindow& area,
        const Location& from,unsigned town,const VehicleSpec& spec,const sim::Motion* parked) {
    const auto& map=desk.map;
    const auto now=desk.board.now();
    std::optional<sim::YardTransfer> route;
    for (const auto& gate:map.sites) {
        if (gate.action!=17 || !gate.has_way || gate.code/100!=town || !(gate.code%100)) continue;
        const auto& a=gate.area;
        auto p=a.centre;
        const auto side=(from[1]-p[1])*a.c-(from[0]-p[0])*a.s;
        const auto edge=std::max(0.,a.half_y-1.5);
        const auto drift=std::clamp(side,-edge,edge);
        p[0]-=a.s*drift; p[1]+=a.c*drift;
        const sim::YardTransfer path{gate.code,now,from,p};
        if (!path.valid(town,now) || (route && route->duration()<=path.duration()) ||
            !desk.board.preview(map,spec,gate.code)) continue;
        // Do not join offers on opposite sides of a warehouse wall.
        TripState last{};
        bool clear=true;
        for (unsigned i=0;i<=path.duration()+12;i+=12) {
            const auto cab=path.at(now+i);
            auto step=last;
            step.x=cab.x; step.y=cab.y; step.z=cab.z+1.; step.yaw=cab.yaw;
            if (sim::contact(area,i ? last : step,step,false)) { clear=false; break; }
            if (parked && i) {
                // Test copies so the planning sweep cannot move either vehicle.
                auto obstacle=*parked;
                sim::Motion moving{path.at(now+i-12),cab,1.,1.,spec.body};
                if (sim::collide(moving,obstacle)) { clear=false; break; }
            }
            last=step;
        }
        if (clear) route=path;
    }
    return route;
}
}

sim::HireStatus Employment::recruit(const Location& location,const sim::Market::Fleet& fleet,
                                    const DepotMap& map,unsigned seed,const sim::FreightDesk* desk,
                                    const RoadWindow* area,const sim::Motion* parked) {
    using Status=sim::HireStatus;
    if (!competition_ || !market_ || driving() || debt_.bankrupt) return Status::busy;
    const auto* stand=market_->nearest(location,now_);
    if (!stand || !stand->hire_until || stand->variant>=fleet.size()) return Status::unknown;
    auto ranks=table(fleet);
    if (!ranks) return Status::unknown;
    auto cost=ranks->advance(fleet[stand->variant]);
    if (!cost) return Status::ineligible;
    unsigned town=freight_towns;
    double best=1.e9;
    for (const auto& site:map.sites) {
        if (site.action!=17 || !site.has_way || site.code%100 || site.code/100>=freight_towns) continue;
        const auto& p=site.area.centre;
        const auto range=std::hypot(location[0]-p[0],location[1]-p[1],location[2]-p[2]);
        if (range<best) { best=range; town=site.code/100; }
    }
    if (town==freight_towns) return Status::unknown;
    auto next=*this;
    const auto result=next.hire_here(location,fleet,*cost,true);
    if (result!=Status::hired) return result;
    const auto account=next.roster_.accounts().rbegin()->first;
    if (!next.send(account,town,fleet,seed)) return Status::busy;
    if (desk && area) {
        const auto slot=fleet.at(stand->variant).slot;
        const auto& from=stand->site.position;
        if (desk->board.now()!=now_ || slot>=desk->specs.size()) return Status::busy;
        const auto spec=desk->vehicle(fleet[stand->variant],trailer(stand->variant));
        if (!spec) return Status::busy;
        const auto route=yard_route(*desk,*area,from,town,*spec,parked);
        const auto seat=std::find_if(next.control_->crew.begin(),next.control_->crew.end(),
            [&](const auto& pair){return pair.second.account==account;});
        if (seat==next.control_->crew.end()) return Status::busy;
        if (route) {
            auto& h=next.haulers_.at(seat->first);
            h.transfer=route;
            h.ready=route->finish();
            next.supply_=desk->board.profile();
        } else if (population_) {
            // No bay available yet. The driver and the rig stay at the
            // signing location until an order or a cab exchange releases it.
            seat->second.cab={TruckPose{from[0],from[1],from[2],0.},1,0.};
        }
    }
    next.update_standings(fleet);
    *this=std::move(next);
    return result;
}

bool RoadFleet::give_order(const Delivery& d,Employment& owner,const sim::DepotCard& card,bool same_driver) const {
    auto& control=*owner.control_;
    const auto& cab=*control.human.parked;
    auto run=sim::Haul::load(card,d.route_,card.accepted);
    if (!run) return false;
    RoadPosition pos{};
    if (!sim::nearest_station(run->road,cab,pos)) return false;
    run->progress=std::uint64_t(pos.mm)*sim::Haul::units;
    // A transfer starts a new driver's paid distance at zero. A save
    // resumes the same driver's segment, including the distance before it.
    if (same_driver && d.initial_condition_) {
        const auto before=d.initial_condition_->odometer_mm;
        const auto end=d.usage_->condition().odometer_mm;
        if (end<before || end-before>(std::numeric_limits<std::uint64_t>::max()-travel_)/sim::Haul::units) return false;
        run->travel=travel_+(end-before)*sim::Haul::units;
    }
    run->speed=d.state_.drive.speed_m_s;
    run->cab=cab;
    run->integrity=d.integrity_;
    if (d.train_ && owner.population_) owner.population_->angle=d.train_->angle();
    run->due=start_+d.deadline();
    run->motion.observe(0,d.state_.tick);
    if (!run->valid(owner.now_)) return false;
    control.human.parked.reset();
    control.human.speed=0;
    control.order=std::move(run);
    return true;
}

bool RoadFleet::take_order(Handover& out,const sim::FreightDesk& desk,const std::vector<Product>& goods) {
    auto& active=*out.owner.control_;
    out.seat=active.human;
    const auto now=out.owner.now_;
    const auto spec=desk.vehicle(out.owner.garage_->owned,out.owner.player_trailer());
    if (!spec) return false;
    if (active.order) {
        const auto& run=*active.order;
        if (!run.ticket || !run.valid(now) || run.cargo>=goods.size() ||
            run.due-now>std::uint64_t(max_seconds)*hz) return false;
        const auto& product=goods.at(run.cargo);
        sim::Posting post{run.code,run.target,product.body,product,0,run.due,run.ticket};
        const auto quote=sim::depot_quote(desk.map,*spec,post);
        if (!quote || std::abs(quote->lot.rate-run.rate)>.000001 ||
            std::abs(quote->lot.full_value-run.value)>.000001 ||
            std::abs(quote->lot.quantity-run.quantity)>.000001) return false;
        const auto span=static_cast<std::uint64_t>(std::ceil(quote->seconds*hz));
        if (run.due-now>span) return false;
        const auto accepted=run.due>span ? run.due-span : 0;
        out.load=sim::DepotCard{post,*quote,product.id,accepted,run.integrity};
        out.seat.parked=run.cab;
        out.seat.speed=run.speed;
        out.due=run.due;
        out.travel=run.travel;
        out.ignition=run.ignition;
        active.order.reset();
    }
    return true;
}

std::optional<Handover> RoadFleet::reopen(const Employment& game,const sim::FreightDesk& desk,
                                           const std::vector<Product>& goods) {
    if ((!game.driving() && !game.rolling()) || !game.garage_ || !game.competition_ || game.debt_.bankrupt ||
        !game.supply_ || game.supply_!=desk.board.profile() || desk.board.now()!=game.now_ ||
        !desk.board.cargo().empty()) return {};
    if (game.rolling()) {
        Handover free{game,desk.board,game.control_->human,0,{},0};
        free.from_file=true;
        return free;
    }
    Handover out{game,desk.board,{},game.control_->order->code/100,{},0};
    if (!take_order(out,desk,goods)) return {};
    out.owner.control_->human={};
    out.from_file=true;
    return out;
}

std::optional<Employment> RoadFleet::working_copy(const Delivery& d) const {
    if (!individual_ || !joined_ || failed_ || committed_ || &d!=run_ || !desk_ || !current_.control_ ||
        !d.usage_ || !d.race_ || !away_.empty() || d.state_.phase!=Phase::driving || !ticket_ ||
        current_.now_!=start_+d.state_.tick || desk_->board.cargo().size()!=1 ||
        (d.train_ && (!d.train_->attached() || d.train_->fire().lit)) ||
        (d.stations_ && d.stations_->visit().open())) return {};
    auto next=current_;
    const auto diff=d.balance_micro()-d.opening_micro();
    if (diff && !next.post(diff)) return {};
    next.condition_=d.usage_->condition();
    auto cab=d.state_.cab;
    cab.yaw=std::remainder(cab.yaw,6.283185307179586);
    next.control_->human={cab,d.state_.drive.gear,d.state_.drive.speed_m_s};
    if (!give_order(d,next,desk_->board.cargo().front(),true)) return {};
    next.update_standings(fleet_);
    return next;
}

std::optional<Handover> RoadFleet::exchange(const Delivery& d,sim::DriverId account,const RoadWindow& area) const {
    if (!joined_ || failed_ || committed_ || &d!=run_ || !desk_ || !current_.control_ ||
        current_.now_!=start_+d.state_.tick || desk_->board.now()!=current_.now_ ||
        d.state_.phase!=Phase::driving || !d.usage_ || !d.race_ ||
        (d.stations_ && d.stations_->visit().open())) return {};
    const auto* outgoing=current_.player_trailer();
    if (d.roadside_ || bool(outgoing)!=bool(d.train_) || (d.train_ &&
        (!d.train_->attached() || d.train_->fire().lit || d.train_->trailer().slot!=outgoing->slot))) return {};
    const auto& crew=current_.control_->crew;
    const auto entry=std::find_if(crew.begin(),crew.end(),[&](const auto& pair){return pair.second.account==account;});
    if (entry==crew.end()) return {};
    const auto driver=entry->first;
    const auto hauler=current_.haulers_.find(driver);
    if (hauler==current_.haulers_.end() || hauler->second.transfer) return {};
    Handover out{current_,desk_->board,{},hauler->second.town,{},0};
    out.away=away_;
    out.trailers=trailers_;
    if (auto t=out.trailers.find(driver); t!=out.trailers.end()) {
        if (t->second.fire().lit) return {};
        out.incoming=t->second;
        if (!out.incoming->transfer(Employment::player)) return {};
        out.trailers.erase(t);
    }
    if (d.train_ && !out.trailers.emplace(driver,*d.train_).first->second.transfer(driver)) return {};
    if (auto match=out.away.find(driver); match!=out.away.end()) {
        out.returning=std::move(match->second);
        out.away.erase(match);
    }
    auto& owner=out.owner;
    if (!d.withdrawals_.empty()) {
        auto reserved=pool_;
        if (!withdrawals(d,owner,reserved)) return {};
    }
    const auto delta=d.balance_micro()-d.opening_micro();
    if (delta && !owner.post(delta)) return {};
    if (owner.roster_.find(Employment::player)->cash<0) return {};
    owner.condition_=d.usage_->condition();
    auto& control=*owner.control_;
    auto cab=d.state_.cab;
    cab.yaw=std::remainder(cab.yaw,6.283185307179586);
    control.human={cab,d.state_.drive.gear,d.state_.drive.speed_m_s};
    if (!d.empty_run_) {
        if (out.board.cargo().size()!=1 || d.state_.tick>=d.deadline()) return {};
        const auto card=out.board.cargo().front();
        if (card.post.ticket!=ticket_ || !out.board.finish_one(ticket_)) return {};
        if (!give_order(d,owner,card,false)) return {};
        // Keep the entire field, including future starts and already paid
        // finishers, on the original truck. Do not book a partial leg here.
        if (!d.race_->drivers().empty()) {
            for (const auto& r:d.race_->drivers())
                if (r.carrier==driver && !r.finish && !r.retired) return {};
            out.away.emplace(driver,CompanyRace{d.race_->detached(),d.route_,card.post.ticket,
                start_+d.deadline(),card.post.goods.id,d.order_.seed,d.loaded_.slot,
                d.radio_seed_,d.help_seed_,d.ahead_});
        }
    }
    if (!owner.exchange(account,fleet_)) return {};
    auto& active=*owner.control_;
    const auto slot=owner.garage_->owned.slot;
    if (slot>=specs_.size()) return {};
    const auto* rear=owner.player_trailer();
    const auto spec=desk_->vehicle(owner.garage_->owned,rear);
    if (!spec || (out.incoming && (!rear || out.incoming->trailer().slot!=rear->slot))) return {};
    if (!take_order(out,*desk_,goods_)) return {};
    if (!out.seat.parked) return {};
    // The incoming truck lives in Delivery again. Only employee cabs remain
    // in the ledger. Do not copy a driver's old cargo into the new contract.
    active.human={};
    owner.contacts_.remove(Employment::player);
    if (d.empty_run_) {
        auto& h=owner.haulers_.at(driver);
        const auto& p=*out.seat.parked;
        const sim::Motion other{p,p,1.,0.,spec->body};
        const auto departing=d.train_ ? d.train_->combined() : specs_[d.loaded_.slot];
        // An empty truck can be handed back far from the colleague's old
        // origin. Select a loading bay from the departing cab's actual yard.
        for (unsigned town=0;town<freight_towns;++town) {
            const auto route=yard_route(*desk_,area,d.position(),town,departing,&other);
            if (route && (!h.transfer || route->duration()<h.transfer->duration())) {
                h.town=town;
                h.transfer=route;
                h.ready=route->finish();
            }
        }
        if (h.transfer) active.crew.at(driver).cab={};
        else {
            // No safe local path. Leave the cab here until it is reclaimed
            // or explicitly dispatched, never at the incoming job's origin.
            h.ready=0;
            auto& empty=active.crew.at(driver).cab;
            empty.speed=0;
            empty.gear=1;
            double best=1.e9;
            for (const auto& gate:desk_->map.sites) {
                if (!gate.has_way || gate.action!=17 || gate.code/100>=freight_towns) continue;
                const auto& centre=gate.area.centre;
                const auto gap=std::hypot(centre[0]-cab.x,centre[1]-cab.y,centre[2]-cab.z);
                if (gap<best) { best=gap; h.town=gate.code/100; }
            }
        }
    }
    owner.update_standings(fleet_);
    return out;
}

bool RoadFleet::join(Delivery& d,Trip& trip,const Delivery* prior,std::uint64_t ticket,const Handover* change,const RoadFleet* continuing,const Find* pickup) {
    std::optional<DriveState> resumed;
    const auto& t=trip.state();
    if (failed_ || committed_ || joined_ || !desk_ || &d!=run_ || !d.race_ || !d.usage_ ||
        d.shared_road_ || d.state_.tick || d.state_.phase!=Phase::offered || d.manifest_ || (d.empty_run_ && ticket) ||
        d.weather_ || !trip.road_.world || !t.free_drive || !t.contacts || !trip.road_.world->find(t.region) ||
        trip.spec_.slot!=d.loaded_.slot || (!ticket && !d.race_->drivers().empty()) ||
        !desk_->board.cargo().empty() || desk_->board.now()!=current_.now_) return false;
    if (change && (!change->seat.parked || change->from_file==bool(prior) ||
        (prior && (!prior->joined_ || !prior->race_ || prior->state_.phase!=Phase::driving)) ||
        (!prior && ((!ticket && !current_.rolling()) || change->returning || !change->away.empty())) ||
        !d.race_->drivers().empty() || change->owner.now()!=current_.now_ ||
        change->load.has_value()!=(ticket!=0))) return false;
    if (!change && prior && (!prior->joined_ || !prior->race_ || (!prior->finished() && !prior->empty_run_) ||
        (prior->finished() && !prior->success() && !commercial_failure(*prior)) ||
        (prior->stations_ && prior->stations_->visit().open()) ||
        std::hypot(prior->state_.cab.x-t.x,prior->state_.cab.y-t.y)>.001)) return false;
    TruckPose cab{t.x,t.y,t.z-trip.spec_.wheel_radius_m-ride,t.yaw,t.steering};
    RoadPosition at{};
    if (!sim::nearest_station(d.route_,cab,at)) return false;
    const auto vehicle=d.train_ ? d.train_->combined() : trip.spec_;
    const auto* rear=current_.player_trailer();
    const bool parked=rear && prior && !change && !ticket && prior->train_ && !prior->train_->attached();
    if ((change && !rear && d.train_) || (rear && !parked &&
        (!d.train_ || d.train_->trailer().slot!=rear->slot || d.train_->tanker()!=rear->tanker))) return false;
    if (d.train_ && (d.train_->tractor().slot!=trip.spec_.slot || !d.train_->attached())) return false;
    std::optional<sim::Train> prepared;
    if (d.train_ && rear && (change || !prior)) {
        prepared=d.train_;
        const auto angle=change && (change->from_file || !change->incoming)
            ? std::optional<double>(current_.articulation()) : std::nullopt;
        if (change && change->ignition) prepared->restore_fire(change->ignition,current_.now_,true);
        if (!prepared->seat(cab,change ? change->seat.speed : t.drive.speed_m_s,angle)) return false;
    } else if (d.train_ && sim::hitch_check(d.train_->link(),cab,d.train_->pose())!=sim::HitchResult::ready) return false;
    if (pickup && (change || !ticket || ticket!=sim::Roadside::ticket(*pickup) ||
        !d.race_->drivers().empty() || (pickup->trailer() && !d.train_))) return false;
    auto board=desk_->board;
    const auto cash=current_.roster_.find(Employment::player)->cash;
    if (change) {
        const auto& seat=change->seat;
        const auto& p=*seat.parked;
        if (cash<0 || std::hypot(p.x-t.x,p.y-t.y)>.001 || std::abs(p.z-cab.z)>2.5 ||
            std::abs(std::remainder(p.yaw-t.yaw,6.283185307179586))>.001 ||
            !(std::abs(p.wheel)<=.6 && std::abs(p.yaw_rate)<=2.)) return false;
        resumed=sim::resume_drive(trip.spec_,seat.gear,seat.speed);
        if (!resumed) return false;
        cab.wheel=p.wheel;
        cab.yaw_rate=p.yaw_rate;
        if (change->load) {
            const auto& card=*change->load;
            if (change->due!=card.post.due || change->due<=current_.now_ || change->due-current_.now_>std::uint64_t(max_seconds)*hz ||
                ticket!=card.post.ticket || d.order_.from!=sim::depot_code(card.post.code) ||
                d.order_.to!=sim::depot_code(card.post.target*100) ||
                d.order_.bill->product->id!=card.post.goods.id || std::abs(card.terms.lot.rate-d.rate())>.001 ||
                std::round(card.terms.lot.kg)!=d.order_.kilograms ||
                !board.inherit(desk_->map,vehicle,card)) return false;
        }
    } else if (ticket) {
        if (cash<0) return false;
        const auto& order=d.order();
        const Location here{cab.x,cab.y,cab.z};
        const auto* site=sim::depot_at(desk_->map,here);
        if (pickup) {
            if (!d.route_.pricing || !board.collect(*pickup,here,vehicle,*d.route_.pricing)) return false;
        } else if (!site || sim::depot_code(site->code)!=order.from ||
                   !board.take_at(desk_->map,here,vehicle,site->code,ticket).card) return false;
        if (!order.bill || !order.bill->product || board.cargo().size()!=1) return false;
        const auto& card=board.cargo().front();
        if (sim::depot_code(card.post.code)!=order.from) return false;
        if (sim::depot_code(card.post.target*100)!=order.to || card.post.goods.id!=order.bill->product->id ||
            card.post.goods.key!=order.bill->product->key || card.post.goods.label()!=order.bill->cargo ||
            std::abs(card.terms.lot.rate-d.rate())>.001 ||
            std::abs(card.terms.seconds-d.duration())>.001 ||
            std::round(card.terms.lot.kg)!=order.kilograms) return false;
    }
    // Reserve all entrants before publishing anything. The carrier index
    // must not assign another job to a driver still in an earlier race.
    if (continuing && (change || continuing->run_!=prior || continuing->current_.now_!=current_.now_)) return false;
    const auto& fields=change ? change->away : continuing ? continuing->away_ : away_;
    auto reserved=pool_;
    for (const auto& entry:fields) {
        const auto h=current_.haulers_.find(entry.first);
        const auto& race=entry.second;
        if (h==current_.haulers_.end() || !h->second.run || h->second.run->ticket!=race.ticket ||
            h->second.run->due!=race.due || h->second.run->cargo!=race.cargo || race.due<=current_.now_ ||
            race.field.tick()>current_.now_ || !occupy(reserved,race.field)) return false;
    }
    if (change && change->returning) {
        const auto& original=*change->returning;
        if (!change->load || original.ticket!=ticket || original.due!=change->due ||
            original.slot!=trip.spec_.slot || original.cargo!=change->load->post.goods.id ||
            original.route.from!=d.route_.from || original.route.to!=d.route_.to ||
            original.route.length()!=d.route_.length() || !occupy(reserved,original.field)) return false;
    }
    if (prior) {
        auto race=*d.race_;
        if (!race.continue_from(*prior->race_)) return false;
        if (change && change->returning && !race.recover(change->returning->field,
                static_cast<unsigned>(change->due-current_.now_))) return false;
        d.race_=std::move(race);
    }
    pool_=std::move(reserved);
    if (&fields!=&away_) away_=fields;
    if (current_.rolling()) {
        if (!change) current_.contacts_.remove(Employment::player);
        current_.control_->human={};
        current_.population_->rolling=false;
        current_.population_->angle=0;
    }
    if (change) trailers_=change->trailers;
    else if (continuing) trailers_=continuing->trailers_;
    if (parked) d.train_=prior->train_;
    else if (prepared) d.train_=std::move(prepared);
    if (d.race_->stream() && d.race_->stream()->patrols().deployed)
        d.race_->wanted(current_.title_.stolen ? current_.garage_->owned.price : 0u);
    d.prior_police_=d.police_spent_micro();
    d.prior_theft_=d.stolen_micro();
    if (const auto& traffic=d.race_->stream()) d.prior_robberies_=traffic->street().robberies;
    d.state_.road=at;
    d.state_.cab=cab;
    // Keep position, steering, drivetrain and suspension. Only the contract
    // counter starts over. The company and the traffic clocks never do.
    if (change) {
        trip.current_.drive=*resumed;
        trip.current_.steering=cab.wheel;
        trip.previous_=trip.current_;
        if (change->load) {
            travel_=change->travel;
            individual_=!change->returning;
            d.deadline_=static_cast<unsigned>(change->due-current_.now_);
            d.state_.cargo=d.order_.kilograms;
            d.integrity_=change->load->integrity;
            if (change->returning) {
                d.order_.seed=change->returning->seed;
                d.radio_seed_=change->returning->radio_seed;
                d.help_seed_=change->returning->help_seed;
                d.race_elapsed_=d.race_->tick();
                d.ahead_=change->returning->ahead || d.race_->first_delivery().has_value();
            } else {
                // A regular employee assignment has no race for the premium.
                d.ahead_=true;
            }
            d.change(Phase::driving,"exchange");
        }
    }
    trip.current_.drive.tick=0;
    d.state_.drive=trip.current_.drive;
    if (!ticket) {
        d.empty_run_=true;
        d.order_.kilograms=0;
        d.loaded_=vehicle;
        d.lot_={};
        d.field_.reset();
        d.reset_pedals();
        d.change(Phase::driving,"empty");
    }
    if (pickup) {
        d.roadside_=true;
        d.ahead_=true; // no warehouse competition for a found consignment
    }
    d.shared_road_=d.in_world_=d.joined_=true;
    d.company_balance_=cash;
    desk_->board=std::move(board);
    ticket_=ticket;
    joined_=true;
    return true;
}

bool RoadFleet::drive(Delivery& d,Trip& trip,TripInput keys,DepotAction action,double wet) {
    if (!joined_ || failed_ || current_.debt_.bankrupt || &d!=run_ || d.finished() || current_.now_-start_!=d.state().tick) return false;
    if (!before_step(d)) return false;
    const auto before=d.state().tick;
    if (!d.advance_world(trip,keys,action,wet,this)) {
        failed_=true;
        return false;
    }
    const auto& s=d.state();
    if (s.tick==before) return true;
    const auto fail=[this] { failed_=true; return false; };
    if (s.phase==Phase::failed) {
        if (!commercial_failure(d)) return fail();
        // Declining or timing out is a tick without player motion. Keep
        // all of the other clocks moving through this boundary.
        if (current_.now_==start_+before) {
            sim::Motion still{s.cab,s.cab,d.loaded_.mass_kg,0,d.loaded_.body};
            if (!move(d,still,s.road.mm)) return fail();
            d.race_->settle(false,d.order_.seed);
        }
    }
    if (!accounts(d) || !desk_->board.advance(current_.now_) ||
        (d.finished() && !d.empty_run_ && !desk_->board.finish_one(ticket_))) return fail();
    if (current_.market_ && current_.now_%hz==0) current_.market_->visit(current_.now_,d.position());
    return true;
}

std::optional<Employment> RoadFleet::checkpoint(const Delivery& d,bool remember_cab) const {
    // A snapshot is an absolute ledger, never an amount to post twice.
    if (!joined_ || failed_ || &d!=run_ || current_.now_-start_!=d.state().tick ||
        (d.stations_ && d.stations_->visit().open()) || !desk_->board.cargo().empty()) return {};
    auto next=current_;
    if (d.success()) {
        if (!next.settle(d,&fleet_,nullptr,true)) return {};
    } else {
        const bool loss=commercial_failure(d);
        if (!loss && (!d.empty_run_ || d.finished())) return {};
        if (loss && !d.empty_run_ && !d.roadside_) next.wins_=0;
        const auto change=d.balance_micro()-d.opening_micro();
        if (change && !next.post(change)) return {};
        next.condition_=d.vehicle_use()->condition();
    }
    next.park(d.state().cab);
    // Only an explicit save can resume an unladen truck mid-road.
    // A trade, a new ticket or a visit to a stall has a different origin.
    const auto& state=d.state();
    const bool moving=state.drive.speed_m_s!=0 || state.drive.position_m!=0 || !next.contacts_.touching.empty();
    if (remember_cab && moving && next.populated() && d.empty_run_ && !d.finished() &&
        !d.roadside_ && (!d.train_ || (d.train_->attached() && !d.train_->fire().lit))) {
        if (!next.control_) next.control_.emplace();
        next.park(state.cab);
        next.control_->human.gear=state.drive.gear;
        next.control_->human.speed=state.drive.speed_m_s;
        next.population_->rolling=true;
        if (d.train_) next.population_->angle=d.train_->angle();
    } else next.contacts_.remove(Employment::player);
    if (next.market_) next.market_->visit(next.now_,d.position());
    next.update_standings(fleet_);
    return next;
}
} // namespace reht2::session
