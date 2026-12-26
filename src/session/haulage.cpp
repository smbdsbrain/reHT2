#include <reht2/session/road_fleet.hpp>
#include <reht2/sim/hitch.hpp>
#include <reht2/sim/draws.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace reht2::session {
using namespace sim;
namespace {
struct Event {
    std::uint64_t at;
    DriverId id;
    double prior;
    bool operator<(const Event& b) const noexcept {
        return at!=b.at ? at>b.at : id>b.id;
    }
};
}

bool Employment::bind_population(const Market::Fleet& fleet,std::uint32_t seed) {
    if (!competition_ || !market_ || !garage_ || population_) return false;
    PopulationState plan{seed,{}};
    WorldDraws draws(seed);
    for (const auto& v:fleet) if (v.kind==model::VehicleKind::tractor && model::driveable(v)) {
        if (v.trailers.empty()) return false;
        for (auto id:v.trailers)
            if (id>=fleet.size() || fleet[id].id!=id || !offered_together(v,fleet[id])) return false;
        const auto i=static_cast<std::size_t>((std::uint64_t{draws.next()}*v.trailers.size())>>32);
        plan.trailers.emplace(v.id,fleet[v.trailers[i]]);
    }
    population_=std::move(plan);
    return true;
}

const model::Variant* Employment::trailer(std::uint32_t variant) const noexcept {
    if (!population_) return nullptr;
    const auto i=population_->trailers.find(variant);
    return i==population_->trailers.end() ? nullptr : &i->second;
}

const model::Variant* Employment::coupled(DriverId id,std::uint32_t variant) const noexcept {
    static_assert(regular_drivers+1<64);
    if (!population_ || !id || id>regular_drivers+1) return nullptr;
    const bool changed=(population_->exceptions>>(id-1))&1u;
    return changed==(id==player) ? trailer(variant) : nullptr;
}

// Every original tractor in the crew brings exactly one semi. Bought
// tractors start bare, even when their model matches one of these trucks.
bool Employment::valid_combinations() const {
    if (!population_ || !control_) return !population_ || !population_->exceptions;
    if (!garage_ || !competition_) return false;
    auto unused=population_->exceptions;
    std::map<std::uint32_t,int> count;
    if (player_trailer()) {
        unused&=~std::uint64_t{1};
        ++count[garage_->owned.id];
    }
    for (const auto& pair:control_->crew) {
        const auto id=pair.first;
        const auto* actor=competition_->firms.find(id);
        if (!actor || id<=player || id>regular_drivers+1) return false;
        const auto car=actor->terms.vehicle.id;
        if (trailer(pair.second.original)) --count[pair.second.original];
        if (trailer(car)) unused&=~(std::uint64_t{1}<<(id-1));
        if (coupled(id,car)) ++count[car];
    }
    return !unused && std::all_of(count.begin(),count.end(),[](const auto& p){return !p.second;});
}

void Employment::enlist(const Carrier& c,std::uint64_t now,unsigned town) {
    const auto key=population_->seed^(c.id*2654435761u);
    haulers_.try_emplace(c.id,Hauler{town,now+1,key,0,0,{}});
}

std::vector<DriverId> Employment::protected_cabs() const {
    // A seat can retain the original vehicle, its title and its wear
    // after a swap, even when the last employment contract has ended.
    std::vector<DriverId> ids;
    if (control_) for (const auto& pair:control_->crew) ids.push_back(pair.first);
    return ids;
}

bool Employment::buyers(const model::Location& here,const Market::Fleet& fleet,const RoadFleet* road) {
    if (!population_ || !market_ || !competition_ || debt_.bankrupt) return false;
    const auto* stand=market_->nearest(here,now_);
    if (!stand) return false;
    auto pool=carriers(fleet);
    if (road && !road->reserve(pool)) return false;
    if (!competition_->shop(*market_,fleet,pool,now_,protected_cabs(),stand->site.node)) return false;
    update_standings(fleet);
    return true;
}

void Employment::departure(const Carrier& c,std::uint64_t at,bool dismissed) {
    if (!population_ || !competition_ || !c.account || !competition_->firms.find(c.id)) return;
    competition_->history.staff={c.id,c.account,0,at,0,0,dismissed};
}

bool Employment::launch(const Market::Fleet& fleet,std::uint32_t seed,bool buyers) {
    if (debt_.bankrupt || !haulers_.empty() || now_>=std::numeric_limits<std::uint64_t>::max()-Competition::interval ||
        !bind_population(fleet,seed)) return false;
    competition_->history.buyers=buyers;
    auto next=seed%model::freight_towns;
    for (const auto& c:carriers(fleet)) if (!c.occupied && !c.account && competition_->firms.find(c.id)) {
        enlist(c,now_,next);
        next=(next+1)%model::freight_towns;
    }
    return true;
}

bool Employment::busy(std::uint32_t variant) const noexcept {
    if (!competition_) return false;
    if (competition_->owns(variant)) return true;
    for (const auto& pair:haulers_) if (pair.second.run || pair.second.transfer) {
        const auto* a=competition_->firms.find(pair.first);
        if (a && a->terms.vehicle.id==variant) return true;
    }
    return false;
}

bool Employment::dispatch(DriverId id,unsigned town,const Market::Fleet& fleet,std::uint32_t seed) {
    if (!competition_ || debt_.bankrupt || town>=model::freight_towns || haulers_.count(id) ||
        !competition_->firms.find(id)) return false;
    const auto pool=carriers(fleet);
    const auto c=std::find_if(pool.begin(),pool.end(),[&](const Carrier& v){return v.id==id;});
    if (c==pool.end() || c->occupied || c->account) return false;
    haulers_.emplace(id,Hauler{town,now_+1,seed,0,0,{}});
    return true;
}

// Advance each independent course until its next event, then settle the
// earliest event across the entire field. A split wait keeps all fractions
// of distance and never changes the order of simultaneous receipts.
bool Employment::advance_jobs(std::uint64_t from,std::uint64_t until,Carriers& pool,
                               Standings& ranks,const Market::Fleet& fleet,FreightDesk* desk,const model::Location* observer,
                               FleetStep* frame) {
    if (frame && until-from!=1) return false;
    if (!competition_ || until<from || until>=std::numeric_limits<std::uint64_t>::max()-Competition::interval)
        return false;
    const auto mileage=[&](DriverId id,const model::Variant& car,std::uint64_t mm) {
        if (!mm || !control_) return true;
        const auto i=control_->crew.find(id);
        if (i==control_->crew.end()) return true;
        auto& state=i->second.condition;
        if (!state) state=Condition{car.slot,{}};
        if (state->slot!=car.slot || mm>Condition::max_mm-state->odometer_mm) return false;
        // Count complete millimetres, including the fractional tread wear
        // carried through arbitrary wait/save boundaries. 30/60 km per set.
        const auto wear=[&](std::uint64_t at) {
            return (at*(state->equipment.durable_tyres ? 50u : 100u)+1)/3;
        };
        const auto used=wear(state->odometer_mm+mm)-wear(state->odometer_mm);
        state->tyres_ppb-=static_cast<std::uint32_t>(std::min<std::uint64_t>(used,state->tyres_ppb));
        state->odometer_mm+=mm;
        return true;
    };
    const auto refresh=[&](std::uint64_t tick) {
        competition_->assign(pool);
        auto active=pool;
        active.insert(active.begin(),Carrier{player,garage_->owned.id,0,player,false,roster_.find(player)->logo});
        auto next=standings(fleet,active);
        if (!next) return false;
        ranks=std::move(*next);
        if (!champion_ && ranks.winner && !debt_.bankrupt) {
            champion_=ranks.winner;
            competition_->history.victory=tick;
        }
        return true;
    };
    const auto advance=[&](auto tick){
        const auto due=competition_->next;
        if (!competition_->advance(tick,pool,ranks,roster_.find(player)->logo)) return false;
        return !population_ || tick<=due || refresh(due+1);
    };
    if (until>from && (!frame || haulers_.empty())) contacts_.touching.clear();
    if (until==from || (!frame && haulers_.empty() && !population_)) return advance(until);
    if (population_ && until>std::uint64_t{0xffffffff}*model::hz) return false;
    std::priority_queue<Event> events;
    const auto schedule=[&](DriverId id,Hauler& h,std::uint64_t at) {
        if (at>=until) return true;
        if (!h.run) {
            if (h.transfer) {
                if (at<h.ready || desk)
                    events.push({std::min(until,std::max(at+1,h.ready)),id,h.transfer->metres(at)});
                return true;
            }
            if (desk && h.ready && h.ready<=until) events.push({std::max(at+1,h.ready),id,0});
            return true;
        }
        auto& run=*h.run;
        if (run.due<=at) return false;
        if (frame) frame->remember(id,run);
        const auto prior=run.metres();
        const auto used=run.advance(std::min(until,run.due)-at,observer,frame ? frame->limit(run) : 1e9);
        if (!used || !*used) return false;
        events.push({at+*used,id,prior});
        return true;
    };
    const auto rotation=[&](std::uint64_t at) {
        const auto next=at+Competition::interval-at%Competition::interval;
        if (population_ && next<=until) events.push({next,0,0});
    };
    rotation(from);
    if (frame && !frame->prepare(*this,pool,from)) return false;
    for (auto& pair:haulers_)
        if (!schedule(pair.first,pair.second,from)) return false;
    // Every moving body's sweep is now known. Resolve the common frame
    // before treating any provisional receiver crossing as a payment.
    if (frame && !frame->resolve(*this,pool,until)) return false;
    if (frame && frame->company && !frame->company->advance_fields(*frame,until)) return false;
    while (!events.empty()) {
        const auto e=events.top();
        events.pop();
        if (!e.id) {
            if (!advance(e.at)) return false;
            competition_->assign(pool);
            std::vector<Placement> leaving;
            std::vector<std::uint32_t> idle;
            for (const auto& s:market_->stands()) if (!s.available(e.at))
                leaving.push_back({s.site.node,s.variant,s.hire_until});
            // Only a free cab can replace a departing candidate. Keep
            // racers, employees and the driver leaving this stand out.
            for (const auto& entry:pool) {
                if (entry.occupied || entry.account || entry.employer || entry.logo) continue;
                const auto i=haulers_.find(entry.id);
                if (i==haulers_.end() || i->second.ready) idle.push_back(entry.variant);
            }
            for (const auto& spot:leaving) {
                if (!market_->release(spot,e.at)) return false;
                for (auto& row:pool) if (row.variant==spot.variant && row.occupied && !row.account) {
                    row.occupied=false;
                    break;
                }
            }
            market_->replenish(e.at,std::move(idle));
            for (const auto& s:market_->stands()) if (s.hire_until)
                for (auto& row:pool) if (row.variant==s.variant && !row.account) { row.occupied=true; break; }
            // Complete a public sale after restocking. Replenishment of
            // this newly vacant bay belongs to the next rotation.
            if (competition_->history.buyers && competition_->shop(*market_,fleet,pool,e.at,protected_cabs())
                && !refresh(e.at)) return false;
            for (const auto& row:pool) {
                if (row.occupied || row.account || haulers_.count(row.id) || !competition_->firms.find(row.id)) continue;
                enlist(row,e.at,(row.id+population_->seed)%model::freight_towns);
                if (!schedule(row.id,haulers_.at(row.id),e.at)) return false;
            }
            rotation(e.at);
            continue;
        }
        auto& h=haulers_.at(e.id);
        auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& b){return b.id==e.id;});
        if (c==pool.end() || !advance(e.at)) return false;
        if (!h.run) {
            const auto* a=competition_->firms.find(e.id);
            if (h.transfer) {
                if (!a || !c->account || !c->occupied) return false;
                const auto& car=a->terms.vehicle;
                const auto total=h.transfer->metres(e.at);
                const auto mm=std::llround(total*1000)-std::llround(e.prior*1000);
                const auto fee=ranks.advance(car);
                const auto cost=operating_cost(car.ai_cost_factor,total,true);
                const auto prior=operating_cost(car.ai_cost_factor,e.prior,true);
                if (!fee || !cost || !prior || mm<0) return false;
                if (mm || *cost!=*prior) {
                    const auto status=roster_.travel(c->account,static_cast<std::uint64_t>(mm),*fee,*cost-*prior).status;
                    if (status==WorkStatus::left) {
                        departure(*c,e.at);
                        c->account=c->employer=0;
                        if (population_ && !refresh(e.at)) return false;
                        c->occupied=false;
                        h.transfer.reset();
                        h.ready=e.at+1;
                        if (!schedule(e.id,h,e.at)) return false;
                        continue;
                    }
                    if (status!=WorkStatus::active) return false;
                }
                if (e.at<h.ready || !desk) continue;
                if (!desk->board.advance(e.at)) return false;
                h.run=h.transfer->collect(*desk,car,e.at,coupled(e.id,car.id));
                if (h.run) {
                    if (!mileage(e.id,car,static_cast<std::uint64_t>(std::llround(total*1000)))) return false;
                    h.transfer.reset();
                }
            } else {
                if (!desk || !desk->board.advance(e.at)) return false;
                if (!c->occupied && a) {
                    const auto& car=a->terms.vehicle;
                    const auto* rear=coupled(e.id,car.id);
                    const bool bulk=rear && rear->tanker;
                    unsigned start=h.town;
                    if (bulk) start=model::freight_towns+(h.seed>>16)%model::oil_terminals;
                    else if (start>=model::freight_towns) start=h.seed%model::freight_towns;
                    unsigned active=0;
                    std::array<unsigned,model::first_buyer> blocked{};
                    if (population_ && observer) {
                        const auto* site=depot_at(desk->map,*observer);
                        if (site && site->action==17 && site->code/100<blocked.size() && site->code%100<=4)
                            blocked[site->code/100]|=1u<<(site->code%100);
                    }
                    if (population_) for (const auto& other:haulers_) if (const auto& j=other.second.run) {
                        ++active;
                        const auto* post=desk->board.lookup(j->code,model::Body::truck);
                        const auto* small=desk->board.lookup(j->code,model::Body::car);
                        if ((post && post->ticket==j->ticket) || (small && small->ticket==j->ticket))
                            blocked[j->code/100]|=1u<<(j->code%100);
                    }
                    // Leave a small, usable grid for a later order. Reserving
                    // just the last three IDs strands only tractors in the yard.
                    constexpr unsigned reserve=3;
                    constexpr unsigned limit=regular_drivers-Population{}.drivers-reserve;
                    bool available=true;
                    if (population_ && !c->account && !c->employer && !rear) {
                        unsigned cars=0,lorries=0;
                        for (const auto& other:pool) {
                            if (other.occupied || other.account || other.employer || other.id==e.id) continue;
                            const auto* free=competition_->firms.find(other.id);
                            if (!free) continue;
                            if (free->terms.vehicle.kind==model::VehicleKind::car) ++cars;
                            if (free->terms.vehicle.kind==model::VehicleKind::lorry) ++lorries;
                        }
                        const auto grid=frame && frame->race ?
                            static_cast<unsigned>(frame->race->drivers().size()) : 0u;
                        available=grid>=reserve || (cars+lorries>=reserve-grid &&
                            (car.kind==model::VehicleKind::car ? cars>0 : lorries>0));
                    }
                    if (!population_ || c->account || (available && active<limit)) {
                        const auto choices=bulk ? model::oil_terminals : 1u;
                        for (unsigned i=0;i<choices && !h.run;++i) {
                            const auto town=bulk ? model::freight_towns+(start-model::freight_towns+i)%choices : start;
                            h.run=desk->choose(car,town,e.at,h.seed,rear,blocked[town]);
                            if (h.run) h.town=town;
                        }
                    }
                }
            }
            if (h.run) {
                c->occupied=true;
                h.ready=0;
                if (control_ && control_->crew.count(e.id)) control_->crew.at(e.id).cab={};
            } else h.ready=e.at+DepotBoard::period;
        } else {
            const auto& job=*h.run;
            const auto receipt=job.payment(frame && frame->won.at(e.id));
            if (c->account) {
                const auto* worker=roster_.find(c->account);
                if (!worker || !worker->employer) return false;
                const auto& car=worker->terms.vehicle;
                const auto fee=ranks.advance(car);
                const auto cost=operating_cost(car.ai_cost_factor,job.metres(),true);
                const auto prior=operating_cost(car.ai_cost_factor,e.prior,true);
                if (!fee || !cost || !prior) return false;
                const auto mm=static_cast<std::uint64_t>(std::llround(job.metres()*1000)-std::llround(e.prior*1000));
                if (!mileage(e.id,car,mm)) return false;
                const auto result=roster_.travel(c->account,mm,*fee,*cost-*prior);
                if (result.status==WorkStatus::overflow || result.status==WorkStatus::inactive) return false;
                if (result.status==WorkStatus::active) {
                    if (!roster_.settle_order(c->account,receipt)) return false;
                } else {
                    departure(*c,e.at);
                    c->account=0;
                    c->employer=0;
                    if (population_ && !refresh(e.at)) return false;
                    if (!competition_->firms.post(e.id,receipt)) return false;
                }
            } else {
                std::uint64_t prize=0;
                if (job.ticket && job.arrived) {
                    const auto term=delivery_term(h.seed);
                    if (e.at>std::numeric_limits<std::uint64_t>::max()-term) return false;
                    prize=e.at+term;
                }
                if (!competition_->post_leg({e.id,e.at,job.metres(),receipt,job.arrived,prize,e.prior},ranks))
                    return false;
            }
            if (job.arrived || cargo_lost(job.integrity) || e.at>=job.due) {
                contacts_.remove(e.id);
                if (job.arrived) {
                    h.town=model::fuel_target(job.target) ? (h.seed>>16)%model::freight_towns : job.target;
                    ++h.delivered;
                } else if (cargo_lost(job.integrity)) {
                    if (frame && frame->road && frame->street_loss[e.id]) ++frame->road->lost;
                    else ++contacts_.lost;
                }
                else ++h.expired;
                if (control_ && control_->crew.count(e.id))
                    control_->crew.at(e.id).cab={job.cab,1,job.speed};
                if (h.town>=model::freight_towns) h.town=h.seed%model::freight_towns;
                h.run.reset();
                c->occupied=false;
                h.ready=e.at+1;
            }
        }
        if (!schedule(e.id,h,e.at)) return false;
    }
    return advance(until);
}

bool Employment::wait(std::uint64_t ticks,const Market::Fleet& fleet,FreightDesk* desk,
                       const model::Location* observer) {
    if (debt_.bankrupt || ticks>std::numeric_limits<std::uint64_t>::max()-now_) return false;
    if (desk && (!competition_ || !desk->board.profile() ||
        (supply_ && desk->board.profile()!=supply_) || desk->board.now()>now_)) return false;
    if (observer) for (double x:*observer) if (!(std::abs(x)<=1.e6)) return false;
    auto end=now_+ticks;
    const auto* owner=roster_.find(player);
    if (owner->cash<0 && !debt_.checks.empty() && end>debt_.checks.front())
        end=debt_.checks.front()+1;
    if (competition_) {
        auto ranks=table(fleet);
        auto pool=carriers(fleet);
        auto next=*this;
        // A bad route or invoice cannot leave the live ledger half posted.
        std::optional<FreightDesk> copy;
        if (desk) copy.emplace(*desk);
        if (!ranks || !next.advance_jobs(now_,end,pool,*ranks,fleet,copy ? &*copy : nullptr,observer) ||
            !roster_.restore(player,next.roster_.accounts())) return false;
        if (copy) {
            supply_=copy->board.profile();
            desk->board=std::move(copy->board);
        }
        champion_=next.champion_;
        competition_=std::move(next.competition_);
        haulers_=std::move(next.haulers_);
        if (population_) market_=std::move(next.market_);
        contacts_=std::move(next.contacts_);
        control_=std::move(next.control_);
    }
    expire_order(end);
    now_=end;
    roster_.expire(now_);
    debt_.run(now_,owner->cash);
    return debt_.bankrupt || owner->cash>=0 || !debt_.checks.empty() || debt_.schedule(now_);
}
} // namespace reht2::session
