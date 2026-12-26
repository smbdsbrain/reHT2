#include <reht2/sim/economy.hpp>
#include <reht2/sim/draws.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
namespace {
constexpr auto last=std::numeric_limits<std::uint64_t>::max();
}

bool Debt::schedule(std::uint64_t now) {
    if (bankrupt || now>=last-delay || (!checks.empty() && checks.back()>now+delay)) return false;
    if (checks.empty() || checks.back()!=now+delay) checks.push_back(now+delay);
    return true;
}

bool Debt::run(std::uint64_t now,Money balance) {
    if (bankrupt || checks.empty() || now<=checks.front()) return false;
    if (balance<0) {
        checks.clear();
        bankrupt=true;
        return true;
    }
    checks.erase(checks.begin(),std::lower_bound(checks.begin(),checks.end(),now));
    return false;
}

bool Debt::valid(std::uint64_t now,Money balance) const {
    if (bankrupt) return balance<0 && checks.empty();
    if (checks.empty()) return balance>=0;
    return checks.front()>=now && checks.back()<last && checks.back()-now<=delay &&
        std::adjacent_find(checks.begin(),checks.end(),std::greater_equal<std::uint64_t>{})==checks.end();
}

std::optional<Money> operating_cost(double factor,double metres,bool employed) noexcept {
    if (!(factor>=0 && metres>=0)) return {};
    const auto value=metres*factor*(employed ? 20. : 2000.);
    if (!(value>=0 && value<static_cast<double>(std::numeric_limits<Money>::max()))) return {};
    return std::llround(value);
}

bool Competition::open(const Market::Fleet& fleet,std::uint64_t now,std::uint32_t initial) {
    if (!firms.accounts().empty() || now>=last-interval) return false;
    const auto pool=drivers(fleet);
    if (pool.empty()) return false;
    Companies created;
    for (const auto& c:pool) {
        const auto& v=fleet[c.variant];
        if (!v.price || !created.add(c.id,starting_cash,{v,1,0,0,true})) return false;
    }
    firms=std::move(created);
    next=now;
    seed=initial;
    return true;
}

bool Competition::owns(std::uint32_t variant) const noexcept {
    for (const auto& p:firms.accounts())
        if (p.second.terms.vehicle.id==variant) return p.second.employer || p.second.logo;
    return false;
}

unsigned Competition::logos() const noexcept {
    unsigned used=0;
    for (const auto& p:firms.accounts()) if (p.second.logo) used|=1u<<p.second.logo;
    return used;
}

void Competition::assign(Carriers& pool) const {
    for (auto& c:pool) if (!c.account) {
        if (const auto* a=firms.find(c.id)) {
            c.employer=a->employer;
            c.logo=a->logo;
        }
    }
}

bool Competition::post_leg(const CareerLeg& leg,const Standings& table) {
    const auto* a=firms.find(leg.driver);
    if (!a || (!leg.completed && leg.prize_until) || (leg.prize_until && leg.prize_until<=leg.at))
        return false;
    const auto& vehicle=a->terms.vehicle;
    const auto cost=operating_cost(vehicle.ai_cost_factor,leg.metres,a->employer!=0);
    const auto prior_cost=operating_cost(vehicle.ai_cost_factor,leg.previous_metres,a->employer!=0);
    if (!cost || !prior_cost || leg.metres>=1e12 || leg.metres<leg.previous_metres) return false;
    const auto charge=*cost-*prior_cost;
    // A single debit is already transactional. Avoid copying all 50
    // accounts on every live tick of an independent driver's route.
    if (!a->employer && !leg.completed && !leg.receipt) return firms.post(leg.driver,-charge);
    auto next_firms=firms;
    auto owner=leg.driver;
    if (a->employer) {
        const auto rate=table.advance(vehicle);
        if (!rate) return false;
        const auto result=next_firms.travel(leg.driver,static_cast<std::uint64_t>(std::llround(leg.metres*1000)-std::llround(leg.previous_metres*1000)),
                                            *rate,charge);
        if (result.status==WorkStatus::overflow || result.status==WorkStatus::inactive) return false;
        if (result.status==WorkStatus::active) owner=a->employer;
    } else if (!next_firms.post(leg.driver,-charge)) return false;
    if (!next_firms.post(owner,leg.receipt)) return false;
    if (leg.completed) {
        const auto found=wins.find(leg.driver);
        const auto prior=found==wins.end() ? 0u : found->second;
        if (leg.prize_until && prior==win_limit) return false;
        const auto streak=leg.prize_until ? prior+1 : 0u;
        const auto cash=next_firms.find(leg.driver)->cash;
        if (!next_firms.receive(leg.driver,cash,cash,leg.at,leg.prize_until,victory_grants(streak))) return false;
        if (streak) wins[leg.driver]=streak;
        else wins.erase(leg.driver);
    }
    firms=std::move(next_firms);
    return true;
}

unsigned Competition::allowance(std::uint64_t at) const noexcept {
    const auto total=firms.accounts().size();
    if (total<=20) return 0;
    return static_cast<unsigned>((total-20)*std::min(at,growth)/growth);
}

bool Competition::recruit(std::uint64_t now,const Carriers& pool,const Standings& table,unsigned player_logo) {
    const auto& accounts=firms.accounts();
    unsigned active=0,leaders=0;
    std::vector<DriverId> free;
    for (const auto& c:pool) {
        const auto* a=firms.find(c.id);
        if (!a) continue;
        if (a->logo) ++leaders;
        if (a->employer || a->logo || c.account) ++active;
        else if (!c.occupied) free.push_back(c.id);
    }
    const bool grow=leaders>=threshold;
    if (active<allowance(now)) {
        DriverId best=0;
        Money cash=0;
        for (const auto& c:pool) {
            const auto* a=firms.find(c.id);
            if (!a || a->employer || c.account || c.occupied || !a->licences.count() ||
                static_cast<bool>(a->logo)!=grow || a->cash<=cash) continue;
            best=c.id;
            cash=a->cash;
        }
        if (best && !free.empty()) {
            WorldDraws draws(seed);
            seed=draws.next();
            const auto pick=free[seed%free.size()];
            if (offer(best,pick,now,pool,table,player_logo)==HireStatus::hired) {
                free.erase(std::remove(free.begin(),free.end(),pick),free.end());
                free.erase(std::remove(free.begin(),free.end(),best),free.end());
            }
        }
    }
    if (free.size()>1) return true;
    // Restore the pool by disbanding the least capitalised AI company.
    DriverId weakest=0;
    Money lowest=std::numeric_limits<Money>::max();
    for (const auto& p:accounts) if (p.second.logo) {
        Money capital=p.second.cash;
        for (const auto& q:accounts) if (q.second.employer==p.first) {
            const Money asset=static_cast<Money>(q.second.terms.vehicle.price)*1000000;
            if (capital>std::numeric_limits<Money>::max()-asset) {
                capital=std::numeric_limits<Money>::max();
                break;
            }
            capital+=asset;
        }
        if (!weakest || capital<lowest) { weakest=p.first; lowest=capital; }
    }
    if (weakest) {
        // This special redistribution preserves the leader's previous balance.
        auto released=firms;
        for (const auto& q:accounts) if (q.second.employer==weakest) {
            const auto move=released.release(weakest,q.first);
            if (move.status!=ReleaseStatus::released || move.returned==std::numeric_limits<Money>::min() ||
                !released.post(weakest,-move.returned)) return false;
        }
        firms=std::move(released);
        if (threshold>1) --threshold;
    }
    return true;
}

bool Competition::advance(std::uint64_t until,const Carriers& pool,const Standings& table,unsigned player_logo) {
    if (player_logo>8 || !threshold || threshold>7 || until>=last-interval) return false;
    while (next<until) {
        const auto at=next+1;
        firms.expire(at);
        if (!recruit(at,pool,table,player_logo)) return false;
        next+=interval;
        // Once the pool is stable and all licences are gone, skip empty
        // periods without advancing the RNG.
        if (next<until && std::none_of(firms.accounts().begin(),firms.accounts().end(),[](const auto& p) {
                return p.second.licences.count()!=0;
            })) {
            const auto free=std::count_if(pool.begin(),pool.end(),[&](const Carrier& c) {
                const auto* a=firms.find(c.id);
                return a && !c.occupied && !c.account && !a->employer && !a->logo;
            });
            if (free>1 || !logos()) next+=((until-next-1)/interval+1)*interval;
        }
    }
    firms.expire(until);
    return true;
}
} // namespace reht2::sim
