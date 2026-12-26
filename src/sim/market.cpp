#include <reht2/sim/market.hpp>
#include <reht2/sim/standings.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace reht2::sim {
namespace {
using Kind=model::SiteKind;
constexpr std::uint64_t maximum=std::numeric_limits<std::uint64_t>::max();

double distance_sq(const model::Location& a,const model::Location& b) noexcept {
    const auto x=a[0]-b[0], y=a[1]-b[1], z=a[2]-b[2];
    return x*x+y*y+z*z;
}
} // namespace

std::uint32_t Market::pick(std::size_t n) {
    seed_=seed_*1664525u+1013904223u;
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(seed_)*n)>>32);
}
std::uint64_t Market::next(std::uint64_t now) {
    const auto delay=(900u+pick(101))*model::hz;
    return now>maximum-delay ? maximum : now+delay;
}

std::optional<Market> Market::place(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,const std::vector<Placement>& initial,std::uint64_t now) {
    if (sites.size()>limit || fleet.size()>limit || initial.size()>sites.size()) return {};
    Market market;
    market.seed_=seed;
    market.sites_=sites;
    for (const auto& v:fleet) {
        if (v.id>=fleet.size() || &fleet[v.id]!=&v) return {};
        market.prices_.push_back(v.price);
        if (model::driveable(v)) market.stock_.push_back(v.id);
    }
    std::map<std::uint32_t,const model::ParkingSite*> index;
    for (const auto& p:sites) {
        if (p.district>99 || !index.emplace(p.node,&p).second ||
            !std::isfinite(distance_sq(p.position,{}))) return {};
    }
    for (const auto& a:initial) {
        const auto it=index.find(a.node);
        if (it==index.end() || !it->second->enabled || a.variant>=fleet.size() ||
            !model::driveable(fleet[a.variant]) ||
            (a.hire_until && it->second->kind!=Kind::market)) return {};
        market.stands_.push_back({*it->second,a.variant,a.hire_until,a.hire_until ? 0 : market.next(now)});
        index.erase(it);
    }
    return market;
}

std::optional<Market> Market::restore(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,const std::vector<Placement>& initial,const std::vector<std::uint64_t>& refresh,
        std::optional<std::uint32_t> delivery) {
    if (refresh.size()!=initial.size()) return {};
    auto available=sites;
    if (delivery) {
        auto slot=std::find_if(available.begin(),available.end(),[&](const auto& s){return s.node==*delivery;});
        if (slot==available.end() || slot->kind!=Kind::market || slot->enabled) return {};
        slot->enabled=true;
    }
    auto m=place(available,fleet,seed,initial);
    if (!m) return {};
    for (std::size_t i=0;i<initial.size();++i) {
        if ((refresh[i]!=0)==(initial[i].hire_until!=0)) return {};
        m->stands_[i].refresh=refresh[i];
    }
    if (delivery) {
        const auto i=std::find_if(m->stands_.begin(),m->stands_.end(),[&](const auto& s){return s.site.node==*delivery;});
        if (i==m->stands_.end() || i->hire_until || i->refresh!=maximum) return {};
        i->ordered=true;
        i->site.enabled=false;
        m->sites_=sites;
    }
    m->seed_=seed;
    return m;
}

std::optional<Market> Market::create(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,std::uint64_t now,Population counts,const std::vector<std::uint32_t>& employed) {
    auto m=place(sites,fleet,seed,{},now);
    if (!m || m->stock_.empty() || now>maximum-2700*model::hz) return {};
    std::array<unsigned,100> used{};
    std::set<std::uint32_t> occupied;
    std::vector<std::uint32_t> drivers;
    for (const auto& candidate:sim::drivers(fleet))
        if (std::find(employed.begin(),employed.end(),candidate.variant)==employed.end())
            drivers.push_back(candidate.variant);
    const auto fill=[&](Kind kind,unsigned count,bool hire) {
        const auto& choices=hire ? drivers : m->stock_;
        if ((count && choices.empty()) || (hire && count>drivers.size())) return false;
        for (unsigned i=0;i<count;++i) {
            unsigned least=std::numeric_limits<unsigned>::max();
            std::vector<const model::ParkingSite*> candidates;
            for (const auto& p:sites) {
                if (!p.enabled || occupied.count(p.node)) continue;
                if (kind!=p.kind && !(kind==Kind::hidden && p.kind==Kind::stolen)) continue;
                const auto load=kind==Kind::market ? used[p.district] : 0u;
                if (load>least) continue;
                if (load<least) candidates.clear();
                least=load;
                candidates.push_back(&p);
            }
            if (candidates.empty()) return false;
            const auto& site=*candidates[m->pick(candidates.size())];
            const auto index=m->pick(choices.size());
            const auto variant=choices[index];
            if (hire) drivers.erase(drivers.begin()+index);
            const auto until=hire ? now+(1200+m->pick(1500))*model::hz : 0;
            m->stands_.push_back({site,variant,until,hire ? 0 : m->next(now)});
            occupied.insert(site.node);
            if (kind==Kind::market) ++used[site.district];
        }
        return true;
    };
    if (!fill(Kind::market,counts.regular,false) || !fill(Kind::used,counts.used,false) ||
        !fill(Kind::hidden,counts.rare,false) || !fill(Kind::market,counts.drivers,true)) return {};
    return m;
}

const Stand* Market::nearest(const model::Location& position,std::uint64_t now,double radius) const noexcept {
    if (!(radius>=0) || !std::isfinite(radius)) return nullptr;
    auto best=radius*radius;
    const Stand* result=nullptr;
    for (const auto& s:stands_) {
        if (!s.available(now)) continue;
        const auto d=distance_sq(s.site.position,position);
        if (d<best || (d==best && (!result || s.site.node<result->site.node))) {
            best=d;
            result=&s;
        }
    }
    return result;
}

bool Market::release(Placement driver,std::uint64_t now) {
    if (!driver.hire_until || now<driver.hire_until) return false;
    const auto at=std::find_if(stands_.begin(),stands_.end(),[&](const Stand& s) {
        return s.site.node==driver.node && s.variant==driver.variant && s.hire_until==driver.hire_until;
    });
    if (at==stands_.end()) return false;
    stands_.erase(at);
    return true;
}

void Market::replenish(std::uint64_t now,std::vector<std::uint32_t> idle,Population counts) {
    if (now>maximum-2700*model::hz || stock_.empty()) return;
    std::array<unsigned,100> used{};
    std::set<std::uint32_t> taken,waiting;
    std::array<unsigned,4> n{};
    const auto group=[](Kind kind) { return kind==Kind::market ? 0u : kind==Kind::used ? 1u : 2u; };
    for (const auto& s:stands_) {
        taken.insert(s.site.node);
        if (s.ordered) continue;
        if (s.site.kind==Kind::market) ++used[s.site.district];
        ++n[s.hire_until ? 3u : group(s.site.kind)];
        if (s.hire_until) waiting.insert(s.variant);
    }
    const auto fill=[&](unsigned type,unsigned target) {
        while (n[type]<target && stands_.size()<sites_.size()) {
            const bool hire=type==3;
            if (hire && idle.empty()) break;
            unsigned least=std::numeric_limits<unsigned>::max();
            std::vector<const model::ParkingSite*> places;
            for (const auto& p:sites_) {
                if (!p.enabled || group(p.kind)!=(hire ? 0u : type) || taken.count(p.node)) continue;
                const auto load=p.kind==Kind::market ? used[p.district] : 0u;
                if (load>least) continue;
                if (load<least) places.clear();
                least=load;
                places.push_back(&p);
            }
            if (places.empty()) break;
            unsigned variant=0;
            if (hire) {
                const auto i=pick(idle.size());
                variant=idle[i];
                idle.erase(idle.begin()+i);
                if (std::find(stock_.begin(),stock_.end(),variant)==stock_.end() ||
                    !waiting.insert(variant).second) continue;
            } else variant=stock_[pick(stock_.size())];
            const auto& site=*places[pick(places.size())];
            const auto until=hire ? now+(1200+pick(1500))*model::hz : 0;
            stands_.push_back({site,variant,until,hire ? 0 : next(now)});
            ++n[type];
            taken.insert(site.node);
            if (site.kind==Kind::market) ++used[site.district];
        }
    };
    fill(0,counts.regular);
    fill(1,counts.used);
    fill(2,counts.rare);
    fill(3,counts.drivers);
}

bool Market::deliver(std::uint32_t node,std::uint32_t variant) {
    if (stands_.size()>=limit || std::find(stock_.begin(),stock_.end(),variant)==stock_.end() ||
        std::any_of(stands_.begin(),stands_.end(),[&](const auto& s){return s.site.node==node || s.ordered;})) return false;
    const auto p=std::find_if(sites_.begin(),sites_.end(),[&](const auto& s){return s.node==node;});
    if (p==sites_.end() || p->enabled || p->kind!=Kind::market) return false;
    stands_.push_back({*p,variant,0,maximum,true});
    return true;
}

bool Market::remove(std::uint32_t node) {
    const auto p=std::find_if(stands_.begin(),stands_.end(),[node](const auto& s){return s.site.node==node;});
    if (p==stands_.end()) return false;
    stands_.erase(p);
    return true;
}

void Market::visit(std::uint64_t local,const model::Location& player) {
    if (stock_.size()<2 || !std::isfinite(distance_sq(player,{}))) return;
    for (auto& s:stands_) {
        if (s.hire_until || local<s.refresh || s.refresh==maximum ||
            distance_sq(player,s.site.position)<=2000.0*2000.0) continue;
        const auto i=pick(stock_.size()-1);
        s.variant=stock_[i]==s.variant ? stock_.back() : stock_[i];
        s.refresh=next(local);
    }
}
} // namespace reht2::sim
