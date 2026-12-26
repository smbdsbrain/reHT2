#include <reht2/session/employment.hpp>
#include <reht2/session/circuit.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace reht2::session {

std::optional<Employment> Employment::start(const model::Variant& vehicle,sim::Money cash) {
    if (!model::driveable(vehicle)) return {};
    Employment game;
    game.roster_.add(player,cash);
    if (!game.check_balance()) return {};
    game.garage_=sim::Garage{vehicle,{},0};
    return game;
}

bool Employment::populate(const model::ParkingSites& sites,const sim::Market::Fleet& fleet,
                           std::uint32_t seed,sim::Population counts) {
    if (!garage_ || market_ || debt_.bankrupt) return false;
    std::vector<std::uint32_t> employed;
    for (const auto& pair:roster_.accounts())
        if (pair.second.employer) employed.push_back(pair.second.terms.vehicle.id);
    if (competition_) for (const auto& pair:competition_->firms.accounts())
        if (pair.second.employer || pair.second.logo) employed.push_back(pair.second.terms.vehicle.id);
    for (const auto& h:haulers_) if (h.second.run && competition_) {
        if (const auto* a=competition_->firms.find(h.first)) employed.push_back(a->terms.vehicle.id);
    }
    market_=sim::Market::create(sites,fleet,seed,now_,counts,employed);
    return market_.has_value();
}

std::optional<sim::Standings> Employment::table(const sim::Market::Fleet& fleet) const {
    if (!garage_) return {};
    auto field=carriers(fleet);
    field.insert(field.begin(),sim::Carrier{player,garage_->owned.id,0,player,false,roster_.find(player)->logo});
    return sim::standings(fleet,field);
}

sim::DriverId Employment::update_standings(const sim::Market::Fleet& fleet) {
    if (champion_ || debt_.bankrupt) return 0;
    const auto current=table(fleet);
    if (!current || !current->winner) return 0;
    champion_=current->winner;
    if (competition_ && population_) competition_->history.victory=now_;
    return champion_;
}

const sim::Stand* Employment::approach(const model::Location& position) {
    if (!market_) return nullptr;
    market_->visit(now_,position);
    return market_->nearest(position,now_);
}

// Use only current listings, available licences and the balance at this
// instant. Prefer an affordable winning contract, then payload per cost.
std::optional<HirePlan> Employment::next_hire(const sim::Market::Fleet& fleet) const {
    if (!market_ || !competition_ || !garage_ || debt_.bankrupt || driving() || champion_) return {};
    const auto* me=roster_.find(player);
    if (!me->logo && (competition_->logos()&0x1feu)==0x1feu) return {};
    if (!me->licences.last() || *me->licences.last()<now_ || me->cash<=0) return {};
    const auto ranks=table(fleet);
    if (!ranks || !ranks->total || ranks->winner) return {};
    const auto pool=carriers(fleet);
    const auto current=ranks->leaders.front().grams;
    std::optional<HirePlan> best;
    for (const auto& stand:market_->stands()) {
        if (!stand.hire_until || !stand.available(now_) || stand.variant>=fleet.size() || busy(stand.variant))
            continue;
        const auto* near=market_->nearest(stand.site.position,now_);
        if (near!=&stand) continue;
        const auto actor=std::find_if(pool.begin(),pool.end(),[&](const auto& a) {
            return a.variant==stand.variant && !a.account && !a.employer && !a.logo;
        });
        if (actor==pool.end() || !competition_->firms.find(actor->id)) continue;
        const auto& v=fleet[stand.variant];
        const auto fee=ranks->advance(v);
        if (!fee || !(*fee>0) || !(v.capacity.kg>0)) continue;
        const auto cost=sim::Candidate{v,*fee,0,0,true}.cost();
        if (!cost || me->cash<=*cost) continue;
        const auto after=current+static_cast<std::uint64_t>(std::llround(v.capacity.kg*1000.));
        HirePlan plan{stand.site.node,stand.variant,*fee,*cost,ranks->total,after,stand.hire_until};
        if (best) {
            if (best->wins() && !plan.wins()) continue;
            if (best->wins()==plan.wins()) {
                const double a=plan.wins() ? 0. : double(plan.after-current)/double(plan.cost);
                const double b=best->wins() ? 0. : double(best->after-current)/double(best->cost);
                if (a<b || (a==b && (plan.cost>best->cost ||
                    (plan.cost==best->cost && plan.node>best->node)))) continue;
            }
        }
        best=plan;
    }
    return best;
}

sim::HireStatus Employment::hire_here(const model::Location& position,const sim::Market::Fleet& fleet,
                                      sim::Money fee,bool indexed) {
    if (debt_.bankrupt) return sim::HireStatus::busy;
    const auto* offer=approach(position);
    if (!offer || !offer->hire_until || offer->variant>=fleet.size()) return sim::HireStatus::unknown;
    const auto last=roster_.accounts().rbegin()->first;
    if (last==std::numeric_limits<sim::DriverId>::max()) return sim::HireStatus::overflow;
    auto next=roster_;
    const auto id=last+1;
    if (busy(offer->variant)) return sim::HireStatus::busy;
    if (!next.add(id,0,{fleet[offer->variant],fee,0,0,indexed})) return sim::HireStatus::unknown;
    const auto result=next.hire(player,id,now_,true,competition_ ? competition_->logos() : 0);
    if (result==sim::HireStatus::hired) {
        if (!roster_.restore(player,next.accounts())) return sim::HireStatus::busy;
        market_->remove(offer->site.node);
    }
    return result;
}

std::optional<Employment> Employment::after(const Delivery& delivery,std::uint64_t elapsed_ticks) {
    if (!delivery.success() || !delivery.race()) return {};
    Employment next;
    next.now_=elapsed_ticks;
    next.roster_.add(player,delivery.opening_micro());
    if (!next.receive(delivery)) return {};
    return next;
}

bool Employment::receive(const CircuitGame& game,const sim::Market::Fleet* fleet,sim::FreightDesk* desk) {
    if (driving() || player_trailer() || debt_.bankrupt || !game.ended() || !game.entry() || !game.use() || !garage_) return false;
    const auto& start=*game.entry();
    const auto slot=garage_->owned.slot;
    const auto& reward=game.prize();
    const auto cash=roster_.find(player)->cash;
    if (now_!=start.time || cash!=start.cash || wins_!=start.streak || slot!=start.vehicle.slot ||
        !(condition_.value_or(sim::Condition{slot,{}})==start.vehicle) ||
        cash>std::numeric_limits<sim::Money>::max()-reward.amount_micro) return false;
    const auto later=reward.licences.last().value_or(0);
    if (now_>std::numeric_limits<std::uint64_t>::max()-std::max<std::uint64_t>(later,game.tick())) return false;
    // The grid snapshot protects against duplicate prizes. Settle the
    // intervening work on a copy: an employee can deliver, renew, leave or
    // incur costs while the owner races. The prize goes on the new balance.
    if (desk && (!competition_ || !desk->board.profile() ||
        (supply_ && desk->board.profile()!=supply_) || desk->board.now()>now_)) return false;
    auto next=*this;
    std::optional<sim::FreightDesk> offers;
    if (desk) offers.emplace(*desk);
    const auto finish=now_+game.tick();
    if (competition_) {
        if (!fleet) return false;
        auto ranks=table(*fleet);
        auto pool=carriers(*fleet);
        if (!ranks || !next.advance_jobs(now_,finish,pool,*ranks,*fleet,offers ? &*offers : nullptr)) return false;
    }
    const auto balance=next.roster_.find(player)->cash;
    if (balance>std::numeric_limits<sim::Money>::max()-reward.amount_micro ||
        !next.roster_.receive(player,balance,balance+reward.amount_micro,finish,later ? now_+later : 0,
                              static_cast<unsigned>(reward.licences.count()))) return false;
    next.now_=finish;
    if (!next.check_balance() || (offers && !offers->board.advance(finish)) ||
        !roster_.restore(player,next.roster_.accounts())) return false;
    if (offers) {
        supply_=offers->board.profile();
        desk->board=std::move(offers->board);
    }
    champion_=next.champion_;
    debt_=std::move(next.debt_);
    competition_=std::move(next.competition_);
    haulers_=std::move(next.haulers_);
    contacts_=std::move(next.contacts_);
    market_=std::move(next.market_);
    control_=std::move(next.control_);
    condition_=game.use()->condition();
    now_=finish;
    wins_=reward.streak;
    const auto& p=game.cars()[0].cab;
    park(p);
    if (market_) market_->visit(now_,{p.x,p.y,p.z});
    return true;
}

bool Employment::receive(const Delivery& delivery,const sim::Market::Fleet* fleet,const sim::FreightDesk* desk) {
    auto next=*this;
    if (driving() || delivery.shared_road_) return false;
    std::optional<sim::FreightDesk> offers;
    if (desk) {
        if (!fleet || !garage_ || !desk->board.profile() ||
            (supply_ && desk->board.profile()!=supply_) || desk->board.now()>now_) return false;
        offers.emplace(*desk);
    }
    if (!next.settle(delivery,fleet,offers ? &*offers : nullptr) || !roster_.restore(player,next.roster_.accounts())) return false;
    champion_=next.champion_;
    wins_=next.wins_;
    now_=next.now_;
    debt_=std::move(next.debt_);
    competition_=std::move(next.competition_);
    haulers_=std::move(next.haulers_);
    contacts_=std::move(next.contacts_);
    if (desk && competition_) supply_=desk->board.profile();
    condition_=std::move(next.condition_);
    market_=std::move(next.market_);
    control_=std::move(next.control_);
    park(delivery.state().cab);
    return true;
}

bool Employment::settle(const Delivery& delivery,const sim::Market::Fleet* fleet,sim::FreightDesk* desk,bool live) {
    if (debt_.bankrupt || (competition_ && !fleet)) return false;
    if (!delivery.success() || !delivery.race()) return false;
    if (garage_ && (!delivery.order().bill || delivery.order().bill->slot!=garage_->owned.slot))
        return false;
    // Reject receipts calculated from a different vehicle state, including
    // attempts to turn off consumption or to open the next order with a full tank.
    if (condition_ && !(condition_==delivery.initial_condition())) return false;
    const auto& race=*delivery.race();
    if (race.previous_wins()!=wins_) return false;
    const auto& first=race.first_delivery();
    const auto won=first && !first->driver && first->grants;
    const auto elapsed=delivery.race_tick()-delivery.state().tick;
    if (won && first->licence_until<elapsed) return false;
    const auto end=won ? first->licence_until-elapsed : 0;
    const auto ticks=delivery.state().tick;
    if (live && now_<ticks) return false;
    const auto start=live ? now_-ticks : now_;
    if (start>std::numeric_limits<std::uint64_t>::max()-std::max<std::uint64_t>(end,ticks)) return false;
    // A live road has already accounted for employees' travel and receipts.
    // Only the player's change in balance remains to be posted.
    auto opening=delivery.opening_micro(),balance=delivery.balance_micro();
    if (live) {
        if (opening<0 || balance<std::numeric_limits<sim::Money>::min()+opening ||
            !roster_.post(player,balance-opening)) return false;
        opening=balance=roster_.find(player)->cash;
    }
    if (!roster_.receive(player,opening,balance,start+ticks,end>ticks ? start+end : 0,
                         won ? first->grants : 0)) return false;
    if (!live || !delivery.roadside()) wins_=won ? first->streak : 0;
    if (delivery.vehicle_use()) condition_=delivery.vehicle_use()->condition();
    now_=start+ticks;
    if (!live && fleet && garage_ && !record_race(delivery,*fleet,start,desk)) return false;
    if (!check_balance()) return false;
    if (market_) {
        // The AI may have continued driving after the player's receipt.
        // Settle only releases that happened during the paid career time.
        const auto& stream=delivery.race()->stream();
        if (stream && stream->parking_clock()==now_-ticks) {
            for (const auto& car:delivery.race()->flow()) {
                const auto& d=car.departure;
                if (!d || !d->released || d->released>ticks) continue;
                market_->release({d->node,car.variant,d->expires},now_);
            }
        }
        market_->visit(now_,delivery.position());
    }
    return true;
}

bool Employment::invite(sim::DriverId driver,sim::Candidate terms,sim::Money cash) {
    return !debt_.bankrupt && roster_.add(driver,cash,std::move(terms));
}

sim::HireStatus Employment::hire(sim::DriverId driver,bool confirm) {
    const auto* worker=roster_.find(driver);
    if (debt_.bankrupt || (worker && busy(worker->terms.vehicle.id)))
        return sim::HireStatus::busy;
    const auto status=roster_.hire(player,driver,now_,confirm,competition_ ? competition_->logos() : 0);
    if (status==sim::HireStatus::hired && market_) {
        const auto id=roster_.find(driver)->terms.vehicle.id;
        const auto& stands=market_->stands();
        const auto it=std::find_if(stands.begin(),stands.end(),[&](const auto& s) {
            return s.variant==id && s.hire_until && s.available(now_);
        });
        if (it!=stands.end()) market_->remove(it->site.node);
    }
    return status;
}

std::optional<WorkReport> Employment::work(sim::DriverId driver,Delivery& job,
                                           std::vector<WorkerPosition>* track,const sim::Market::Fleet* fleet,
                                           std::optional<std::uint32_t> player_slot) {
    if (debt_.bankrupt || driving()) return {};
    const auto* account=roster_.find(driver);
    const auto& order=job.order();
    if (!account || account->employer!=player || job.state().phase!=model::Phase::offered ||
        !order.bill || !order.bill->product || order.bill->slot!=account->terms.vehicle.slot ||
        order.bill->opening_micro || !job.race() || !job.race()->drivers().empty() ||
        now_>std::numeric_limits<std::uint64_t>::max()-job.deadline()-1) return {};

    const bool indexed=account->terms.indexed;
    auto current=(indexed || competition_) && fleet ? table(*fleet) : std::nullopt;
    if (competition_ && !current) return {};
    if (competition_) for (const auto& c:carriers(*fleet)) if (c.account==driver && c.occupied) return {};
    if (!current && indexed && fleet && player_slot) {
        const auto player_vehicle=std::find_if(fleet->begin(),fleet->end(),[&](const auto& v) {
            return v.slot==*player_slot && model::driveable(v);
        });
        if (player_vehicle!=fleet->end()) {
            auto field=carriers(*fleet);
            field.push_back({player,player_vehicle->id});
            current=sim::standings(*fleet,field);
        }
    }
    const auto rate=current ? current->advance(account->terms.vehicle) : std::nullopt;
    if (indexed && !rate) return {};
    WorkReport report;
    double travelled=0;
    const auto observe=[&] {
        const auto& state=job.state();
        if (track && (track->empty() || track->back().tick!=state.tick))
            track->push_back({state.tick,{state.cab.x,state.cab.y,state.cab.z}});
    };
    if (track) track->clear();
    job.step(model::DepotAction::load);
    observe();
    while (!job.finished()) {
        const auto before=std::llround(job.state().drive.position_m*1000);
        const auto prior=job.state().cab;
        job.step();
        if (debt_.run(now_+job.state().tick,roster_.find(player)->cash)) break;
        if (track && job.state().tick%(2*model::hz)==0) observe();
        const auto after=std::llround(job.state().drive.position_m*1000);
        auto distance=static_cast<std::uint64_t>(std::abs(after-before));
        sim::Money expense=0;
        if (indexed) {
            const auto& p=job.state().cab;
            const auto x=p.x-prior.x,y=p.y-prior.y,z=p.z-prior.z;
            travelled+=std::sqrt(x*x+y*y+z*z);
            const auto total=sim::operating_cost(account->terms.vehicle.ai_cost_factor,travelled,true);
            if (!total) return {};
            expense=*total-report.expenses;
            distance=static_cast<std::uint64_t>(std::llround(travelled*1000))-report.distance_mm;
        }
        const auto r=roster_.travel(driver,distance,rate.value_or(0),expense);
        report.expenses+=r.expense;
        if (r.status==sim::WorkStatus::overflow || r.status==sim::WorkStatus::inactive) return {};
        report.distance_mm+=distance;
        report.renewals+=r.renewals;
        report.wages+=r.paid;
        if (r.status==sim::WorkStatus::left) {
            report.left=true;
            report.returned=r.returned;
            break;
        }
    }
    observe();
    report.ticks=job.state().tick;
    if (competition_) {
        auto pool=carriers(*fleet,driver);
        if (!advance_jobs(now_,now_+report.ticks,pool,*current,*fleet)) return {};
    }
    now_+=report.ticks;
    roster_.expire(now_);
    if (!report.left && !debt_.bankrupt) {
        report.delivered=job.success();
        report.transaction=job.transaction_micro();
        if (!roster_.settle_order(driver,report.transaction)) return {};
    }
    if (!check_balance()) return {};
    return report;
}
} // namespace reht2::session
