#include <reht2/session/road_fleet.hpp>

#include <algorithm>
#include <limits>

namespace reht2::session {
using namespace sim;

RoadFleet::RoadFleet(const Employment& origin,const Delivery& run)
    :current_(origin),run_(&run),opening_(origin.save({})),start_(origin.now()) {}

std::optional<RoadFleet> RoadFleet::begin(const Employment& game,Delivery& run,const Market::Fleet& fleet,
        const std::vector<model::VehicleSpec>& specs,const std::vector<model::Product>& goods,
        const FreightDesk* desk,const std::vector<model::WheelRig>& rigs) {
    // The disk-format waybill has an unsigned opening balance. An empty
    // truck can keep moving in the grace period. join() uses the signed
    // account for spending and forbids taking a ticket while in debt.
    const auto* account=game.roster_.find(Employment::player);
    if (!account || !game.competition_ || !game.garage_ || game.debt_.bankrupt || game.driving() ||
        run.shared_road_ || run.state().tick || run.state().phase!=model::Phase::offered ||
        !run.race() || !run.order().bill || !run.order().bill->product ||
        run.order().bill->slot!=game.garage_->owned.slot || run.race()->previous_wins()!=game.wins_ ||
        run.opening_micro()!=std::max<Money>(0,account->cash) ||
        (account->cash<0 && (!desk || !run.race()->drivers().empty())) ||
        (game.condition_ && !(game.condition_==run.initial_condition())) ||
        game.now_>=std::numeric_limits<std::uint64_t>::max()-run.deadline()-Competition::interval) return {};
    if (desk && (!desk->board.profile() || desk->board.now()>game.now_ ||
                 (game.supply_ && desk->board.profile()!=game.supply_))) return {};
    auto ranks=game.table(fleet);
    if (!ranks) return {};
    RoadFleet road(game,run);
    if (road.opening_.empty()) return {};
    road.ranks_=std::move(*ranks);
    road.pool_=game.carriers(fleet);
    // Reserve the entire grid before a competing firm can hire an entrant.
    if (!occupy(road.pool_,*run.race())) return {};
    for (const auto& entry:game.haulers_) if (entry.second.run) {
        const auto* actor=game.competition_->firms.find(entry.first);
        const auto& job=*entry.second.run;
        if (!actor || actor->terms.vehicle.slot>=specs.size() ||
            specs[actor->terms.vehicle.slot].slot!=actor->terms.vehicle.slot ||
            std::none_of(goods.begin(),goods.end(),[&](const auto& p){return p.id==job.cargo;})) return {};
    }
    road.fleet_=fleet;
    road.specs_=specs;
    road.rigs_=rigs;
    road.goods_=goods;
    if (desk) {
        road.desk_.emplace(*desk);
        road.current_.supply_=desk->board.profile();
    }
    return road;
}

bool RoadFleet::move(Delivery& delivery,Motion& player,std::uint32_t mm) {
    const auto tick=delivery.state().tick;
    if (!tick || current_.now_!=start_+tick-1) return false;
    const model::Location observer{player.to.x,player.to.y,player.to.z};
    FleetStep frame{specs_,goods_,player,{},{}};
    frame.race=&*delivery.race_;
    frame.route=&delivery.route_;
    frame.road=&contacts_;
    frame.company=this;
    frame.race_tick=delivery.race_tick();
    frame.player_mm=mm;
    frame.keep_running=delivery.empty_run_ || delivery.manifest_.has_value() || delivery.finished();
    frame.trailers=&trailers_;
    if (!rigs_.empty()) frame.rigs=&rigs_;
    if (!current_.advance_jobs(current_.now_,start_+tick,pool_,ranks_,fleet_,desk_ ? &*desk_ : nullptr,&observer,&frame))
        return false;
    peak_=frame.peak;
    ++current_.now_;
    move_trailers();
    current_.roster_.expire(current_.now_);
    return settle_fields();
}

// A handover puts the articulated truck on the same clock as its bill.
// A newly assigned remote job can start in a different yard. Retire the
// old joint there instead of dragging the semi across the map.
void RoadFleet::move_trailers() {
    for (auto it=trailers_.begin();it!=trailers_.end();) {
        const auto h=current_.haulers_.find(it->first);
        const auto advance=[&] {
            if (h==current_.haulers_.end()) return false;
            const auto& job=h->second;
            if (!job.run && !job.transfer) {
                if (!current_.control_) return false;
                const auto seat=current_.control_->crew.find(it->first);
                if (seat==current_.control_->crew.end() || !seat->second.cab.parked) return false;
                auto p=*seat->second.cab.parked;
                auto v=0.;
                return it->second.step(p,v,static_cast<unsigned>(current_.now_),0.) && it->second.attached();
            }
            auto& train=it->second;
            if (job.run && job.run->motion.local()) return true; // advanced before settlement
            auto p=job.run ? job.run->cab : job.transfer->at(current_.now_);
            auto speed=job.run ? job.run->speed : job.transfer->speed(current_.now_);
            return train.step(p,speed,static_cast<unsigned>(current_.now_),0.) && train.attached();
        };
        if (advance()) ++it;
        else it=trailers_.erase(it);
    }
}

bool RoadFleet::occupy(Carriers& pool,const Race& race) {
    for (const auto& r:race.drivers()) if (r.carrier && !r.finish && !r.retired) {
        const auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& p){return p.id==r.carrier;});
        if (c==pool.end() || c->occupied || !r.variant || c->variant!=*r.variant) return false;
        c->occupied=true;
    }
    return true;
}

bool RoadFleet::reserve(Carriers& pool) const {
    for (const auto& pair:away_) if (!occupy(pool,pair.second.field)) return false;
    return true;
}

bool RoadFleet::advance_fields(FleetStep& frame,std::uint64_t now) {
    for (auto& pair:away_) {
        auto& course=pair.second;
        const auto h=current_.haulers_.find(pair.first);
        if (h==current_.haulers_.end() || !h->second.run || course.due<now) return false;
        const auto& job=*h->second.run;
        if (job.ticket!=course.ticket || job.due!=course.due || job.cargo!=course.cargo) return false;
        // The employee has already moved in the common contact pass. Use
        // that result as a pace reference without stepping his body twice.
        const Motion pace{job.cab,job.cab,1.,job.speed};
        const auto mm=static_cast<unsigned>(job.progress/Haul::units);
        auto& race=course.field;
        if (!race.step(course.route,race.tick()+1,nullptr,mm,false,nullptr,&pace)) return false;
        race.settle(job.arrived,course.seed);
        const auto& winner=race.first_delivery();
        frame.won.at(pair.first)=job.arrived && !course.ahead && winner && !winner->driver;
    }
    return true;
}

bool RoadFleet::settle_fields() {
    for (auto i=away_.begin();i!=away_.end();) {
        const auto& course=i->second;
        const auto h=current_.haulers_.find(i->first);
        const auto closing=h==current_.haulers_.end() || !h->second.run;
        const Employment::RaceBill bill{course.route,course.due,course.seed,course.cargo};
        if (!results(course.field,bill,closing)) return false;
        if (closing) i=away_.erase(i);
        else ++i;
    }
    return true;
}

bool RoadFleet::results(const Race& race,Employment::RaceBill bill,bool closing) {
    const auto tick=race.tick();
    if (tick>current_.now_) return false;
    const auto start=current_.now_-tick;
    const auto& first=race.first_delivery();
    unsigned slot=0;
    for (const auto& r:race.drivers()) {
        ++slot;
        if (!r.carrier) continue;
        if (!r.start || r.start>tick) {
            if (closing) for (auto& c:pool_) if (c.id==r.carrier) c.occupied=false;
            continue;
        }
        const bool finished=r.finish==tick;
        const bool retired=r.retired==tick;
        const bool carry=closing && r.running(tick);
        if (!finished && !retired && !carry) continue;
        const auto prize=finished && first && first->driver==slot ? first->licence_until : 0;
        if (prize>std::numeric_limits<std::uint64_t>::max()-start) return false;
        const CareerLeg leg{r.carrier,current_.now_,r.career_metres,carry ? 0 : r.transaction_micro,
                            finished,prize ? start+prize : 0};
        if (!current_.post_racer(bill,fleet_,leg,carry ? &r : nullptr,pool_,ranks_)) return false;
    }
    return true;
}

// A confirmed radio command comes after settlement of the current tick.
// Flush the rival's contract once before motion, or to the staged ledger
// if control changes before the next tick.
bool RoadFleet::withdrawals(const Delivery& d,Employment& game,Carriers& pool) const {
    const Employment::RaceBill bill{d.route(),start_+d.deadline(),d.order().seed,d.order().bill->product->id};
    for (const auto grid:d.withdrawals_) {
        const auto& r=d.race()->drivers().at(grid-1);
        if (!r.carrier || !r.discarded || r.retired!=d.race_tick()) return false;
        const CareerLeg leg{r.carrier,game.now_,r.career_metres,r.transaction_micro,false,0};
        if (!game.post_racer(bill,fleet_,leg,nullptr,pool,ranks_)) return false;
    }
    return true;
}

bool RoadFleet::before_step(Delivery& d) {
    if (d.withdrawals_.empty()) return true;
    if (!withdrawals(d,current_,pool_)) {
        failed_=true;
        return false;
    }
    d.withdrawals_.clear();
    return true;
}

bool RoadFleet::settle_tick() {
    const auto& race=*run_->race();
    const Employment::RaceBill bill{run_->route(),start_+run_->deadline(),run_->order().seed,
                                    run_->order().bill->product->id};
    const bool closing=run_->success() || (joined_ && run_->finished() && current_.now_<bill.due);
    if (!results(race,bill,closing)) return false;
    const auto cash=current_.roster_.find(Employment::player)->cash;
    auto& debt=current_.debt_;
    if (debt.run(current_.now_,cash)) return joined_ && run_->empty_run();
    return cash>=0 || !debt.checks.empty() || debt.schedule(current_.now_);
}

bool RoadFleet::step(Delivery& run,model::DepotAction action,std::optional<DriveKey> command,model::Turn turn) {
    if (joined_ || failed_ || committed_ || &run!=run_ || run.finished() || current_.now_-start_!=run.state().tick ||
        (!run.state().tick && current_.roster_.find(Employment::player)->cash<0))
        return false;
    if (!before_step(run)) return false;
    const auto previous=run.state().tick;
    run.step_with(action,command,turn,this);
    if (run.state().tick==previous) return true;
    if (run.state().phase==model::Phase::failed) {
        failed_=true;
        return true;
    }
    return accounts(run);
}

bool RoadFleet::accounts(Delivery& run) {
    const auto cash_before=run.opening_micro();
    if (current_.now_!=start_+run.state().tick || !settle_tick() ||
        run.balance_micro()<std::numeric_limits<Money>::min()+cash_before) {
        failed_=true;
        return false;
    }
    const auto delta=run.balance_micro()-cash_before;
    const auto company=current_.roster_.find(Employment::player)->cash;
    if ((delta>0 && company>std::numeric_limits<Money>::max()-delta) ||
        (delta<0 && company<std::numeric_limits<Money>::min()-delta)) {
        failed_=true;
        return false;
    }
    run.company_balance_=company+delta;
    return true;
}

bool RoadFleet::commit(Employment& game,const Delivery& run) {
    // Reject a receipt submitted to a changed career, even with the same
    // opening cash and truck. In particular no second trip can run the
    // background jobs again between start and end.
    if (joined_ || &run!=run_ || failed_ || committed_ || !run.success() || !run.shared_road_ ||
        current_.now_-start_!=run.state().tick || game.save({})!=opening_) return false;
    auto settled=current_;
    if (!settled.settle(run,&fleet_,nullptr,true)) return false;
    settled.contacts_.remove(Employment::player);
    settled.park(run.state().cab);
    // Preserve references to personnel accounts held by the panel.
    if (!game.roster_.restore(Employment::player,settled.roster_.accounts())) return false;
    game.now_=settled.now_;
    game.wins_=settled.wins_;
    game.champion_=settled.champion_;
    game.debt_=std::move(settled.debt_);
    game.competition_=std::move(settled.competition_);
    game.haulers_=std::move(settled.haulers_);
    game.control_=std::move(settled.control_);
    game.contacts_=std::move(settled.contacts_);
    game.supply_=settled.supply_;
    game.market_=std::move(settled.market_);
    game.condition_=std::move(settled.condition_);
    committed_=true;
    return true;
}
} // namespace reht2::session
