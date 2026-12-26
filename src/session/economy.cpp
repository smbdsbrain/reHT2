#include <reht2/session/employment.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::session {
using namespace sim;

bool Employment::check_balance() {
    const auto cash=roster_.find(player)->cash;
    debt_.run(now_,cash);
    return debt_.bankrupt || cash>=0 || debt_.schedule(now_);
}

bool Employment::post(Money amount) {
    if (debt_.bankrupt) return false;
    auto next=roster_;
    if (!next.post(player,amount)) return false;
    if (next.find(player)->cash<0 && !debt_.schedule(now_)) return false;
    return roster_.restore(player,next.accounts());
}

Release Employment::dismiss(DriverId driver,bool confirm) {
    if (debt_.bankrupt) return {ReleaseStatus::inactive};
    bool bound=false;
    if (control_) for (const auto& row:control_->crew) if (row.second.account==driver) {
        bound=true;
        const auto h=haulers_.find(row.first);
        if (h!=haulers_.end() && (h->second.run || h->second.transfer)) return {ReleaseStatus::declined};
    }
    if (const auto* a=roster_.find(driver); !bound && a && a->employer && busy(a->terms.vehicle.id))
        return {ReleaseStatus::declined};
    auto next=roster_;
    const auto answer=next.release(player,driver,confirm);
    if (answer.status!=ReleaseStatus::released) return answer;
    if (next.find(player)->cash<0 && !debt_.schedule(now_)) return {ReleaseStatus::overflow};
    if (!roster_.restore(player,next.accounts())) return {ReleaseStatus::inactive};
    if (control_) for (const auto& pair:control_->crew)
        if (pair.second.account==driver) departure({pair.first,0,player,driver},now_,true);
    return answer;
}

Carriers Employment::carriers(const Market::Fleet& fleet,DriverId working) const {
    auto field=sim::drivers(fleet);
    if (competition_ && !competition_->history.replacements.empty())
        for (auto& row:field) if (const auto* a=competition_->firms.find(row.id))
            row.variant=a->terms.vehicle.id;
    if (control_ && competition_) for (auto& c:field) {
        const auto seated=control_->crew.find(c.id);
        if (seated==control_->crew.end()) continue;
        const auto* vehicle=competition_->firms.find(c.id);
        if (vehicle) c.variant=vehicle->terms.vehicle.id;
        const auto* worker=roster_.find(seated->second.account);
        if (worker && worker->employer==player && worker->terms.vehicle.id==c.variant) {
            c.account=seated->second.account;
            c.employer=player;
        }
    }
    assign_contracts(field,&roster_,market_ ? &*market_ : nullptr,working);
    if (competition_) competition_->assign(field);
    for (auto& c:field) {
        const auto h=haulers_.find(c.id);
        if (h!=haulers_.end() && (h->second.run || h->second.transfer)) c.occupied=true;
    }
    return field;
}

bool Employment::open_competition(const Market::Fleet& fleet,std::uint32_t seed) {
    if (competition_ || !garage_ || debt_.bankrupt) return false;
    Competition rivals;
    if (!rivals.open(fleet,now_,seed)) return false;
    competition_=std::move(rivals);
    return true;
}

bool Employment::record_race(const Delivery& delivery,const Market::Fleet& fleet,std::uint64_t start,FreightDesk* desk) {
    const auto& race=*delivery.race();
    const auto& first=race.first_delivery();
    std::vector<CareerLeg> legs;
    unsigned slot=0;
    for (const auto& r:race.drivers()) {
        ++slot;
        if (!r.carrier || !r.start || r.start>now_-start) continue;
        const auto paid=r.finish && r.finish<=now_-start;
        const auto stopped=r.retired && r.retired<=now_-start;
        const auto when=paid ? start+r.finish : stopped ? start+r.retired : now_;
        const auto until=paid && first && first->driver==slot && first->licence_until ?
                         start+first->licence_until : 0;
        legs.push_back({r.carrier,when,r.career_metres,paid || stopped ? r.transaction_micro : 0,paid,until});
    }
    if (legs.empty() && !competition_) return true;
    if (!competition_) {
        Competition fresh;
        if (!fresh.open(fleet,start,delivery.order().seed)) return false;
        competition_=std::move(fresh);
    }
    std::stable_sort(legs.begin(),legs.end(),[](const auto& a,const auto& b){return a.at<b.at;});
    auto pool=carriers(fleet);
    for (const auto& r:race.drivers()) if (r.carrier) {
        const auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& row){return row.id==r.carrier;});
        if (c==pool.end() || !r.variant || c->variant!=*r.variant || c->occupied) return false;
    }
    auto ranks=table(fleet);
    if (!ranks) return false;
    for (auto& c:pool) for (const auto& leg:legs) if (leg.driver==c.id) c.occupied=true;
    auto cursor=start;
    for (const auto& leg:legs) {
        if (!advance_jobs(cursor,leg.at,pool,*ranks,fleet,desk)) return false;
        cursor=leg.at;
        const auto pending=std::find_if(race.handoff().begin(),race.handoff().end(),
            [&](const Rival& r){return r.carrier==leg.driver;});
        const auto* carry=leg.at==now_ && pending!=race.handoff().end() ? &*pending : nullptr;
        if (!delivery.order().bill || !delivery.order().bill->product ||
            start>std::numeric_limits<std::uint64_t>::max()-delivery.deadline()) return false;
        const RaceBill bill{delivery.route(),start+delivery.deadline(),delivery.order().seed,delivery.order().bill->product->id};
        if (!post_racer(bill,fleet,leg,carry,pool,*ranks)) return false;
    }
    return advance_jobs(cursor,now_,pool,*ranks,fleet,desk);
}

bool Employment::post_racer(RaceBill bill,const Market::Fleet& fleet,
                            const CareerLeg& leg,const Rival* pending,Carriers& pool,const Standings& ranks) {
    auto found=std::find_if(pool.begin(),pool.end(),[&](const Carrier& c){return c.id==leg.driver;});
    if (found==pool.end()) return false;
    if (found->account) {
        const auto& car=fleet[found->variant];
        const auto wage=ranks.advance(car);
        const auto expense=operating_cost(car.ai_cost_factor,leg.metres,true);
        if (!expense || !wage || leg.metres>=1e12) return false;
        const auto paid=roster_.travel(found->account,
            static_cast<std::uint64_t>(std::llround(leg.metres*1000)),*wage,*expense);
        if (paid.status==WorkStatus::overflow || paid.status==WorkStatus::inactive) return false;
        if (paid.status==WorkStatus::active) {
            if (!roster_.settle_order(found->account,leg.receipt)) return false;
        } else {
            departure(*found,leg.at);
            found->account=found->employer=0;
            if (!competition_->firms.post(found->id,leg.receipt)) return false;
        }
    } else if (!competition_->post_leg(leg,ranks)) return false;
    found->occupied=false;
    const auto& route=bill.route;
    if (!leg.completed && pending) {
        auto run=Haul::resume(route,*pending,bill.cargo,bill.due);
        if (!run || !run->valid(now_)) return false;
        auto& h=haulers_[leg.driver];
        h.town=run->code/100;
        h.seed=bill.seed^leg.driver;
        h.ready=0;
        h.run=std::move(run);
        found->occupied=true;
        if (control_ && control_->crew.count(leg.driver))
            control_->crew.at(leg.driver).cab={};
    } else if (leg.completed && route.receiver && route.receiver->store%100==0 &&
               route.receiver->store/100<model::freight_towns) {
        auto& h=haulers_[leg.driver];
        h.town=route.receiver->store/100;
        h.seed=bill.seed^leg.driver;
        h.ready=leg.at+1;
        ++h.delivered;
        if (control_ && control_->crew.count(leg.driver)) {
            const auto& p=route.receiver->centre;
            control_->crew.at(leg.driver).cab={model::TruckPose{p[0],p[1],p[2]},1,0};
        }
    }
    return true;
}
} // namespace reht2::session
