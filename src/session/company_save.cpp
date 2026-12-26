#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/detail/haulage_save.hpp>

#include <reht2/sim/hitch.hpp>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace reht2::session {
namespace {
// Signature, version, byte length, four identities, clock and account count.
// Each account has 56 fixed bytes and a variable list of licence deadlines.
constexpr std::size_t header=56, fixed=56;
constexpr std::uint32_t legacy=1, with_garage=2, with_market=3, with_condition=4, with_streak=5, with_service=6, with_damage=7, with_freight=8, with_champion=9, with_economy=10, with_haulage=11, with_cabs=12, with_contacts=13, with_sales=14, with_population=15, with_combinations=16, with_rears=17, with_history=18;
struct RearState { double angle; std::uint64_t ignition; };
using RearStates=std::map<sim::DriverId,RearState>;
constexpr std::uint32_t max_accounts=4096, max_deadlines=4096;
constexpr std::size_t condition_bytes=36;
using sim::Money;
base::Diagnostic invalid(const char* reason) { return {"company",0,"RHTC",reason}; }

// Convert a two's-complement disk value without an out-of-range signed cast.
Money amount(std::uint64_t raw) {
    if (raw<=static_cast<std::uint64_t>(std::numeric_limits<Money>::max()))
        return static_cast<Money>(raw);
    return -1-static_cast<Money>(~raw);
}
// RHTC 18 prefixes an intact populated world with its purchase policy,
// the most recent invoice and employment change, and a bounded roster delta.
constexpr std::size_t history_fixed=96;
void write_history(detail::Writer& w,const sim::BusinessHistory& h) {
    w.u32(h.buyers);
    w.u64(h.victory);
    w.u32(h.sales);
    const auto& b=h.last;
    w.u64(b.at);
    for (auto v:{b.buyer,b.node,b.before,b.after,b.contenders}) w.u32(v);
    w.u64(static_cast<std::uint64_t>(b.paid));
    const auto& s=h.staff;
    w.u32(s.carrier);
    w.u32(s.account);
    w.u32(s.company);
    w.u32(s.dismissed);
    w.u64(s.left);
    w.u64(s.joined);
    w.u64(static_cast<std::uint64_t>(s.fee));
    w.u32(static_cast<unsigned>(h.replacements.size()));
    for (auto [id,variant]:h.replacements) { w.u32(id); w.u32(variant); }
}

bool read_history(base::Reader& r,sim::BusinessHistory& h) {
    if (r.remaining()<history_fixed) return false;
    const auto mode=*r.u32_le();
    if (mode>1) return false;
    h.buyers=mode!=0;
    h.victory=*r.u64_le();
    h.sales=*r.u32_le();
    auto& b=h.last;
    b.at=*r.u64_le();
    b.buyer=*r.u32_le();
    b.node=*r.u32_le();
    b.before=*r.u32_le();
    b.after=*r.u32_le();
    b.contenders=*r.u32_le();
    b.paid=amount(*r.u64_le());
    auto& s=h.staff;
    s.carrier=*r.u32_le();
    s.account=*r.u32_le();
    s.company=*r.u32_le();
    const auto dismissed=*r.u32_le();
    s.dismissed=dismissed!=0;
    s.left=*r.u64_le();
    s.joined=*r.u64_le();
    s.fee=amount(*r.u64_le());
    const auto count=*r.u32_le();
    if (!h.saved() || count>sim::regular_drivers || count>h.sales || r.remaining()<8*count || dismissed>1)
        return false;
    sim::DriverId last=1;
    for (unsigned i=0;i<count;++i) {
        const auto id=*r.u32_le(),v=*r.u32_le();
        if (id<=last || id>sim::regular_drivers+1 || v>=sim::Market::limit) return false;
        h.replacements.emplace(id,v);
        last=id;
    }
    if (h.sales) {
        const auto i=h.replacements.find(b.buyer);
        if (!b.contenders || b.contenders>sim::regular_drivers || i==h.replacements.end() ||
            i->second!=b.after || b.before==b.after) return false;
    } else if (b.at || b.buyer || b.node || b.before || b.after || b.contenders || b.paid) return false;
    if (!s.carrier) return !s.account && !s.company && !s.left && !s.joined && !s.fee && !s.dismissed;
    if (s.carrier<=1 || s.carrier>sim::regular_drivers+1 || s.account<=1) return false;
    return s.company ? s.company>1 && s.company!=s.carrier && s.company<=sim::regular_drivers+1 &&
                       s.joined>=s.left && s.fee>0 : !s.joined && !s.fee;
}

bool valid_history(const Employment& game,const sim::Market::Fleet& variants) {
    if (!game.competition() || !game.market()) return false;
    const auto& ai=*game.competition();
    const auto& h=ai.history;
    const auto& b=h.last;
    const auto& s=h.staff;
    if (b.at>game.now() || s.left>game.now() || s.joined>game.now() ||
        h.victory>game.now() || (h.victory && !game.champion())) return false;
    if (s.carrier && (!ai.firms.find(s.carrier) || !game.roster().find(s.account) ||
        (s.company && !ai.firms.find(s.company)))) return false;
    if (!h.sales) return true;
    const auto& sites=game.market()->sites();
    if (b.before>=variants.size() || b.after>=variants.size() ||
        !model::driveable(variants[b.before]) || variants[b.before].kind==model::VehicleKind::tractor ||
        !(variants[b.after].capacity.kg>variants[b.before].capacity.kg) ||
        b.paid!=sim::appraise(variants[b.after],{}).total()-sim::appraise(variants[b.before],{}).total() ||
        std::none_of(sites.begin(),sites.end(),[&](const auto& p){
            return p.node==b.node && p.enabled && p.kind==model::SiteKind::market;
        })) return false;
    return true;
}

// Version 10 keeps the pre-existing body intact. Optional records are
// bounded and parsed only after establishing the edition and the roster.
bool write_economy(detail::Writer& w,const Employment& game) {
    const auto& debt=game.debt();
    const auto& people=game.roster().accounts();
    if (!debt.valid(game.now(),people.at(Employment::player).cash)) return false;
    w.u32(debt.bankrupt ? 1u : 0u);
    w.u32(static_cast<std::uint32_t>(debt.checks.size()));
    for (auto tick:debt.checks) w.u64(tick);
    std::uint32_t n=0;
    for (const auto& pair:people) if (pair.second.terms.indexed) ++n;
    w.u32(n);
    for (const auto& pair:people) if (pair.second.terms.indexed) {
        w.u32(pair.first);
        w.u64(pair.second.credit);
    }
    const auto& world=game.competition();
    if (!world) { w.u32(0); return true; }
    const auto& firms=world->firms.accounts();
    if (!game.garage() || firms.empty() || firms.size()>sim::regular_drivers) return false;
    w.u32(static_cast<std::uint32_t>(firms.size()));
    w.u64(world->next);
    w.u32(world->seed);
    w.u32(world->threshold);
    for (const auto& pair:firms) {
        const auto& a=pair.second;
        if (a.licences.count()>max_deadlines || w.bytes.size()+52+8*a.licences.count()>company_limit) return false;
        w.u32(pair.first);
        const auto& c=game.control();
        w.u32(c && c->crew.count(pair.first) ? c->crew.at(pair.first).original : a.terms.vehicle.id);
        w.u32(a.employer);
        w.u32(a.logo);
        w.u64(static_cast<std::uint64_t>(a.cash));
        w.u64(static_cast<std::uint64_t>(a.terms.fee));
        w.u64(a.credit);
        w.u32(a.used_mm);
        w.u32(world->wins.count(pair.first) ? world->wins.at(pair.first) : 0u);
        w.u32(static_cast<std::uint32_t>(a.licences.count()));
        for (auto deadline:a.licences.deadlines()) w.u64(deadline);
    }
    return true;
}

bool prepaid(const sim::Account& a) {
    constexpr auto period=sim::Companies::period_mm;
    const auto fee=static_cast<std::uint64_t>(a.terms.fee);
    if (!fee || fee>std::numeric_limits<std::uint64_t>::max()/period) return false;
    if (!a.employer) return !a.credit && !a.used_mm;
    return a.credit<=fee*period && a.used_mm==period-a.credit/fee;
}

bool read_economy(base::Reader r,std::uint64_t now,const sim::Market::Fleet& variants,
                  std::map<sim::DriverId,sim::Account>& accounts,sim::Debt& debt,
                  std::optional<sim::Competition>& world,bool seats,const sim::BusinessHistory& history) {
    if (r.remaining()<16) return false;
    const auto failed=*r.u32_le(), checks=*r.u32_le();
    if (failed>1 || checks>sim::Debt::delay+1 || r.remaining()<8+8*checks) return false;
    debt.bankrupt=failed!=0;
    for (unsigned i=0;i<checks;++i) debt.checks.push_back(*r.u64_le());
    if (!debt.valid(now,accounts.at(1).cash)) return false;
    const auto n=*r.u32_le();
    if (n>=accounts.size() || r.remaining()<4+12*n) return false;
    sim::DriverId prior=1;
    for (unsigned i=0;i<n;++i) {
        const auto id=*r.u32_le();
        if (id<=prior || !accounts.count(id)) return false;
        auto& a=accounts.at(id);
        a.terms.indexed=true;
        a.credit=*r.u64_le();
        if (!prepaid(a)) return false;
        prior=id;
    }
    const auto count=*r.u32_le();
    if (!count) return !r.remaining() && (n || failed || checks);
    if (r.remaining()<16 || count>sim::regular_drivers) return false;
    const auto pool=sim::drivers(variants);
    if (count!=pool.size()) return false;
    auto& ai=world.emplace();
    ai.history=history;
    if (!history.replacements.empty() && history.replacements.rbegin()->first>pool.size()+1) return false;
    ai.next=*r.u64_le();
    ai.seed=*r.u32_le();
    ai.threshold=*r.u32_le();
    if (!ai.threshold || ai.threshold>7 || ai.next<now || ai.next-now>=sim::Competition::interval)
        return false;
    std::map<sim::DriverId,sim::Account> firms;
    for (const auto& c:pool) {
        auto variant=c.variant;
        const auto replacement=history.replacements.find(c.id);
        if (replacement!=history.replacements.end()) {
            variant=replacement->second;
            if (variant>=variants.size() || variants[variant].id!=variant ||
                variants[c.variant].kind==model::VehicleKind::tractor ||
                variants[variant].kind!=model::VehicleKind::lorry || !model::driveable(variants[variant]) ||
                !(variants[variant].capacity.kg>variants[c.variant].capacity.kg)) return false;
        }
        if (r.remaining()<52 || *r.u32_le()!=c.id || *r.u32_le()!=variant) return false;
        auto& a=firms[c.id];
        a.employer=*r.u32_le();
        a.logo=*r.u32_le();
        a.cash=amount(*r.u64_le());
        a.terms={variants[variant],amount(*r.u64_le()),0,0,true};
        a.credit=*r.u64_le();
        a.used_mm=*r.u32_le();
        const auto wins=*r.u32_le(), deadlines=*r.u32_le();
        if (!prepaid(a) || wins>sim::win_limit || deadlines>max_deadlines || r.remaining()<8*deadlines)
            return false;
        if (wins) ai.wins[c.id]=wins;
        auto previous=now;
        for (unsigned k=0;k<deadlines;++k) {
            const auto deadline=*r.u64_le();
            if (deadline<previous || !a.licences.grant(0,deadline)) return false;
            previous=deadline;
        }
    }
    if (r.remaining() || !ai.firms.restore_competition(std::move(firms))) return false;
    if (accounts.at(1).logo>8 || (ai.logos() & (1u<<accounts.at(1).logo))) return false;
    for (const auto& p:accounts)
        if (!seats && p.second.employer && ai.owns(p.second.terms.vehicle.id)) return false;
    return true;
}
} // namespace

std::vector<std::uint8_t> Employment::save(CompanyInputs inputs) const {
    const auto& accounts=roster_.accounts();
    if (accounts.empty() || accounts.size()>max_accounts) return {};
    detail::Writer w;
    w.bytes={'R','H','T','C'};
    const auto layout=market_ ? with_market : garage_ ? with_garage : legacy;
    // RHTC 5..7 place the win count before the garage's vehicle state.
    // Freight careers also work without a garage or simulated wear.
    const bool wrapped=wins_ && (!condition_ || !garage_);
    if (wins_>sim::win_limit) return {};
    const bool service=condition_ && condition_->extended();
    const bool damage=condition_ && condition_->has_damage_state();
    const auto payload=damage ? with_damage : service ? with_service :
                       wins_ && !wrapped ? with_streak : condition_ ? with_condition : layout;
    const auto body=wrapped ? with_freight : payload;
    // A fresh negative balance in v1..9 implies a new check on load.
    // Once time advances its remaining duration must be explicit.
    const bool implicit=accounts.at(player).cash<0 && debt_.checks.size()==1 &&
        debt_.checks.front()>=now_ && debt_.checks.front()-now_==sim::Debt::delay;
    const bool extended=competition_ || debt_.bankrupt || (!implicit && !debt_.checks.empty()) ||
        std::any_of(accounts.begin(),accounts.end(),[](const auto& p){return p.second.terms.indexed;});
    const bool jobs=control_ || !haulers_.empty() || supply_;
    if (jobs && !competition_) return {};
    if (contacts_.count && !control_) return {};
    const auto core=contacts_.count ? with_contacts : control_ ? with_cabs : jobs ? with_haulage :
                    extended ? with_economy : champion_ ? with_champion : body;
    const bool sales=title_.bits() || collection_ || !employee_titles_.empty();
    const auto outer=sales ? with_sales : core;
    const auto changed=population_ ? population_->exceptions : 0;
    // Only rigs with non-default state require the v17 envelope. The
    // worker's body follows the active hauler, not the employee account.
    RearStates rears;
    if (driving() && control_->order->ignition) rears.emplace(player,RearState{0.,control_->order->ignition});
    for (const auto& pair:haulers_) if (const auto& job=pair.second.run) {
        if (job->rear_angle || job->ignition) rears.emplace(pair.first,RearState{job->rear_angle,job->ignition});
    }
    const auto& hit=contacts_.last.hit;
    const auto parts=population_ && contacts_.count ? unsigned(hit.rear_a)+2u*unsigned(hit.rear_b) : 0u;
    const auto flags=parts | (rolling() ? 8u : 0u);
    if (rolling() && (!control_ || driving() || !control_->human.parked)) return {};
    const bool articulated=flags || !rears.empty();
    if (articulated && !population_) return {};
    const auto version=articulated ? with_rears : changed ? with_combinations : population_ ? with_population : outer;
    const bool history=competition_ && competition_->history.saved();
    w.u32(history ? with_history : version);
    w.u32(0);
    if (history) {
        if (!population_) return {};
        w.u32(version);
        write_history(w,competition_->history);
    }
    if (population_) {
        if (!market_ || !competition_ || !valid_combinations()) return {};
        w.u32(outer);
        w.u32(population_->seed);
        if (changed || articulated) {
            w.u64(changed);
            std::uint64_t bits;
            const double yaw=(driving() || rolling()) && player_trailer() ? articulation() : 0.;
            static_assert(sizeof(bits)==sizeof(yaw) && std::numeric_limits<double>::is_iec559);
            std::memcpy(&bits,&yaw,sizeof(bits));
            w.u64(bits);
        }
        if (articulated) {
            w.u32(flags);
            w.u32(static_cast<unsigned>(rears.size()));
            for (const auto& pair:rears) {
                const auto& rear=pair.second;
                if (!(std::abs(rear.angle)<=sim::HitchLimits::yaw) || rear.ignition>now_) return {};
                w.u32(pair.first);
                std::uint64_t bits;
                std::memcpy(&bits,&rear.angle,sizeof(bits));
                w.u64(bits);
                w.u64(rear.ignition);
            }
        }
    }
    if (sales) {
        if (!valid_sales() || employee_titles_.size()>max_accounts) return {};
        w.u32(core);
        w.u32(title_.bits());
        w.u32(collection_ ? 1u+collection_->title.bits() : 0u);
        w.u32(collection_ ? collection_->node : 0u);
        w.u64(collection_ ? collection_->issued : 0u);
        w.u32(static_cast<std::uint32_t>(employee_titles_.size()));
        for (const auto& [id,title]:employee_titles_) {
            w.u32(id);
            w.u32(title.bits());
        }
    }
    if (extended || champion_) {
        if (champion_ && (!garage_ || champion_>sim::regular_drivers+1)) return {};
        w.u32(body);
        w.u32(champion_);
        if (extended) {
            detail::Writer aux;
            if (!write_economy(aux,*this)) return {};
            w.u32(static_cast<std::uint32_t>(aux.bytes.size()));
            w.bytes.insert(w.bytes.end(),aux.bytes.begin(),aux.bytes.end());
            if (jobs) {
                detail::Writer extra;
                if (!detail::write_haulage(extra,haulers_,supply_,now_) ||
                    w.bytes.size()+extra.bytes.size()+header+4>company_limit) return {};
                w.u32(static_cast<std::uint32_t>(extra.bytes.size()));
                w.bytes.insert(w.bytes.end(),extra.bytes.begin(),extra.bytes.end());
                if (control_) {
                    detail::Writer cabs;
                    if (!detail::write_cabs(cabs,*control_,*competition_,now_,contacts_) ||
                        w.bytes.size()+cabs.bytes.size()+header+4>company_limit) return {};
                    w.u32(static_cast<unsigned>(cabs.bytes.size()));
                    w.bytes.insert(w.bytes.end(),cabs.bytes.begin(),cabs.bytes.end());
                }
            }
        }
    }
    w.u64(inputs.dataset);
    w.u64(inputs.edition);
    w.u64(inputs.vehicles);
    w.u64(inputs.goods);
    w.u64(now_);
    w.u32(static_cast<std::uint32_t>(accounts.size()));
    for (const auto& pair:accounts) {
        const auto& a=pair.second;
        if (pair.first!=player && (a.terms.fee<=0 || a.terms.equipment<0 || a.terms.cargo<0))
            return {};
        if (a.licences.count()>max_deadlines ||
            w.bytes.size()+fixed+8*a.licences.count()+4>company_limit) return {};
        w.u32(pair.first);
        w.u32(a.employer);
        w.u32(a.logo);
        w.u32(a.used_mm);
        w.u64(static_cast<std::uint64_t>(a.cash));
        w.u32(a.terms.vehicle.id);
        w.u64(static_cast<std::uint64_t>(a.terms.fee));
        w.u64(static_cast<std::uint64_t>(a.terms.equipment));
        w.u64(static_cast<std::uint64_t>(a.terms.cargo));
        w.u32(static_cast<std::uint32_t>(a.licences.count()));
        for (auto end:a.licences.deadlines()) w.u64(end);
    }
    if (wrapped) {
        if (w.bytes.size()+12>company_limit) return {};
        w.u32(wins_);
        w.u32(payload);
    }
    if (condition_) {
        if (w.bytes.size()+condition_bytes+(damage ? 48 : service ? 32 : wins_ ? 8 : 4)>company_limit || !condition_->valid()) return {};
        if (!wrapped && (wins_ || service)) w.u32(wins_);
        if (damage) {
            w.u32(condition_->engine_ppb);
            w.u32(condition_->charges_used);
            w.u32(static_cast<std::uint32_t>(condition_->fire));
            w.u32(condition_->fire_ticks);
        }
        if (service) {
            w.u32(condition_->equipment.extras);
            for (auto v:condition_->damage_ppb) w.u32(v);
        }
        w.u32(layout);
        w.u32(condition_->slot);
        w.u32(condition_->equipment.flags());
        w.u32(condition_->fuel_ppb);
        w.u32(condition_->tyres_ppb);
        w.u32(condition_->brakes_ppb);
        w.u32(condition_->heat_ppb);
        w.u64(condition_->odometer_mm);
    }
    if (garage_) {
        if (w.bytes.size()+20>company_limit) return {};
        w.u32(garage_->owned.id);
        w.u32(garage_->reserved ? garage_->reserved->id+1 : 0);
        w.u64(static_cast<std::uint64_t>(garage_->paid_fee));
    }
    if (market_) {
        const auto& rows=market_->stands();
        if (rows.size()>sim::Market::limit || w.bytes.size()+12+24*rows.size()>company_limit) return {};
        w.u32(market_->seed());
        w.u32(static_cast<std::uint32_t>(rows.size()));
        for (const auto& offer:rows) {
            w.u32(offer.site.node);
            w.u32(offer.variant);
            w.u64(offer.hire_until);
            w.u64(offer.refresh);
        }
    }
    const auto size=w.bytes.size()+4;
    for (unsigned i=0;i<4;++i) w.bytes[8+i]=static_cast<std::uint8_t>(size>>(8*i));
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

bool valid_company_file(base::ByteView bytes) {
    if (!bytes.data || bytes.size<header+fixed+4 || bytes.size>company_limit) return false;
    base::Reader r(bytes);
    if (std::memcmp(r.bytes(4)->data,"RHTC",4)) return false;
    auto version=*r.u32_le();
    if (r.u32_le()!=bytes.size) return false;
    auto size=bytes.size;
    if (version==with_history) {
        if (size<header+fixed+history_fixed+8) return false;
        version=*r.u32_le();
        sim::BusinessHistory h;
        if (version<with_population || version>with_rears || !read_history(r,h)) return false;
        const auto extra=4+history_fixed+8*h.replacements.size();
        if (size<header+fixed+4+extra) return false;
        size-=extra;
    }
    const bool articulated=version==with_rears;
    const bool combinations=articulated || version==with_combinations;
    if (combinations || version==with_population) {
        if (size<header+fixed+(combinations ? 28 : 12)) return false;
        version=*r.u32_le();
        if (version<with_economy || version>with_sales) return false;
        (void)r.u32_le();
        size-=8;
        if (combinations) {
            const auto mask=*r.u64_le();
            const auto yaw=*r.f64_le();
            if ((!mask && !articulated) || (mask>>(sim::regular_drivers+1)) || !(std::abs(yaw)<=sim::HitchLimits::yaw) ||
                (!(mask&1) && yaw!=0)) return false;
            size-=16;
        }
        if (articulated) {
            if (size<header+fixed+12) return false;
            const auto flags=*r.u32_le(),count=*r.u32_le();
            if ((flags&~11u) || (!flags && !count) || count>sim::regular_drivers+1 ||
                size<header+fixed+12+20*count) return false;
            size-=8+20*count;
            sim::DriverId last=0;
            for (unsigned i=0;i<count;++i) {
                const auto id=*r.u32_le();
                const auto a=*r.f64_le();
                const auto fire=*r.u64_le();
                if (id<=last || id>sim::regular_drivers+1 || !(std::abs(a)<=sim::HitchLimits::yaw) ||
                    (!a && !fire) || (id==1 && a)) return false;
                last=id;
            }
        }
    }
    if (version==with_sales) {
        version=*r.u32_le();
        const auto owner=*r.u32_le(),ticket=*r.u32_le(),node=*r.u32_le();
        const auto issued=*r.u64_le();
        const auto count=*r.u32_le();
        if (version<with_garage || version>with_contacts || owner>3 || ticket>4 ||
            (!ticket && (node || issued)) || (!owner && !ticket && !count) ||
            count>max_accounts || size<header+fixed+4+28+8*count) return false;
        size-=28+8*count;
        std::uint32_t last=0;
        for (std::uint32_t i=0;i<count;++i) {
            const auto id=*r.u32_le(),flags=*r.u32_le();
            if (id<=last || flags<1 || flags>3) return false;
            last=id;
        }
    }
    const auto seats=version==with_cabs || version==with_contacts;
    const auto jobs=version==with_haulage || seats;
    if (version==with_champion || version==with_economy || jobs) {
        const auto extended=version==with_economy || jobs;
        version=*r.u32_le();
        const auto winner=*r.u32_le();
        if ((!extended && !winner) || (winner && version<with_garage) || winner>sim::regular_drivers+1) return false;
        size-=8;
        if (extended) {
            const auto length=*r.u32_le();
            if (length<16 || length>size-4) return false;
            size-=4+length;
            if (jobs) {
                if (size<4 || !r.bytes(length)) return false;
                const auto n=r.u32_le();
                if (!n || *n<12 || *n>size-4) return false;
                size-=4+*n;
                if (seats) {
                    if (size<4 || !r.bytes(*n)) return false;
                    const auto m=r.u32_le();
                    if (!m || *m<40 || *m>size-4) return false;
                    size-=4+*m;
                }
            }
        }
        if (size<header+fixed+4) return false;
    }
    if (version<legacy || version>with_freight ||
        (version>=with_garage && version!=with_freight && size<header+fixed+20) ||
        (version==with_market && size<header+fixed+28) ||
        (version==with_freight && size<header+fixed+12) ||
        (version>=with_condition && version!=with_freight && size<header+fixed+condition_bytes+4) ||
        (version==with_streak && size<header+fixed+condition_bytes+24) ||
        (version==with_service && size<header+fixed+condition_bytes+32) ||
        (version==with_damage && size<header+fixed+condition_bytes+48)) return false;
    base::Reader trailer({bytes.data+bytes.size-4,4});
    return trailer.u32_le()==detail::checksum({bytes.data,bytes.size-4});
}

base::Result<Employment> Employment::load(base::ByteView bytes,CompanyInputs inputs,
                                           const std::vector<model::Variant>& variants,
                                           const model::ParkingSites& sites) {
    if (!valid_company_file(bytes)) return invalid("invalid_company_file");
    base::Reader r({bytes.data+4,bytes.size-8});
    auto version=*r.u32_le();
    (void)r.u32_le(); // already checked by valid_company_file
    Employment game;
    sim::BusinessHistory history;
    if (version==with_history) {
        version=*r.u32_le();
        if (!read_history(r,history)) return invalid("business_history");
    }
    std::optional<std::uint32_t> seed_plan;
    std::uint64_t changed=0;
    double angle=0;
    RearStates rears;
    unsigned rear_flags=0;
    const bool articulated=version==with_rears;
    if (version==with_population || version==with_combinations || articulated) {
        const bool extra=version==with_combinations || articulated;
        version=*r.u32_le();
        seed_plan=r.u32_le();
        if (extra) { changed=*r.u64_le(); angle=*r.f64_le(); }
        if (articulated) {
            rear_flags=*r.u32_le();
            const auto count=*r.u32_le();
            for (unsigned i=0;i<count;++i) {
                const auto id=*r.u32_le();
                rears.emplace(id,RearState{*r.f64_le(),*r.u64_le()});
            }
        }
    }
    if (version==with_sales) {
        version=*r.u32_le();
        game.title_=sim::Title::from(*r.u32_le());
        const auto ticket=*r.u32_le(),node=*r.u32_le();
        const auto issued=*r.u64_le();
        if (ticket) game.collection_=sim::Collection{node,issued,sim::Title::from(ticket-1)};
        const auto count=*r.u32_le();
        for (std::uint32_t i=0;i<count;++i) {
            const auto id=*r.u32_le();
            game.employee_titles_.emplace(id,sim::Title::from(*r.u32_le()));
        }
    }
    std::optional<base::Reader> auxiliary,routes,cabs;
    const bool contacts=version==with_contacts;
    const bool seats=version==with_cabs || contacts;
    const bool jobs=version==with_haulage || seats;
    if (version==with_champion || version==with_economy || jobs) {
        const auto extended=version==with_economy || jobs;
        version=*r.u32_le();
        game.champion_=*r.u32_le();
        if (extended) auxiliary=r.subreader(*r.u32_le());
        if (jobs) routes=r.subreader(*r.u32_le());
        if (seats) cabs=r.subreader(*r.u32_le());
    }
    if (r.u64_le()!=inputs.dataset || r.u64_le()!=inputs.edition ||
        r.u64_le()!=inputs.vehicles || r.u64_le()!=inputs.goods)
        return invalid("company_dataset");
    game.now_=*r.u64_le();
    const auto n=*r.u32_le();
    if ((!game.now_ && (version==legacy || version>=with_condition)) || !n || n>max_accounts || n>r.remaining()/fixed) return invalid("company_count");
    std::map<sim::DriverId,sim::Account> accounts;
    sim::DriverId previous=0;
    for (std::uint32_t i=0;i<n;++i) {
        if (r.remaining()<fixed) return invalid("account_truncated");
        const auto id=*r.u32_le();
        if (id<=previous) return invalid("invalid_driver_id");
        previous=id;
        sim::Account a;
        a.employer=*r.u32_le();
        a.logo=*r.u32_le();
        a.used_mm=*r.u32_le();
        a.cash=amount(*r.u64_le());
        const auto variant=*r.u32_le();
        a.terms.fee=amount(*r.u64_le());
        a.terms.equipment=amount(*r.u64_le());
        a.terms.cargo=amount(*r.u64_le());
        if (id==player) {
            if (variant || a.terms.fee || a.terms.equipment || a.terms.cargo) return invalid("owner_terms");
        } else {
            if (variant>=variants.size() || variants[variant].id!=variant ||
                a.terms.fee<=0 || a.terms.equipment<0 || a.terms.cargo<0) return invalid("driver_terms");
            a.terms.vehicle=variants[variant];
        }
        const auto count=*r.u32_le();
        if (count>max_deadlines || count>r.remaining()/8) return invalid("licence_count");
        auto last=game.now_;
        for (std::uint32_t k=0;k<count;++k) {
            const auto deadline=*r.u64_le();
            if (deadline<last) return invalid("invalid_licence");
            a.licences.grant(0,deadline);
            last=deadline;
        }
        accounts.emplace(id,std::move(a));
    }
    const bool wrapped=version==with_freight;
    auto payload=version;
    if (version>=with_streak) {
        if (r.remaining()<(wrapped ? 8u : 4u)) return invalid("wins_size");
        game.wins_=*r.u32_le();
        if ((!game.wins_ && (wrapped || version==with_streak)) || game.wins_>sim::win_limit) return invalid("wins_count");
        if (wrapped) {
            payload=*r.u32_le();
            if (payload<legacy || payload==with_streak || payload>with_damage) return invalid("wins_layout");
        }
    }
    auto layout=payload;
    if (payload>=with_condition) {
        sim::Condition c;
        std::uint32_t extras=0;
        if (payload==with_damage) {
            if (r.remaining()<16) return invalid("damage_size");
            c.engine_ppb=*r.u32_le();
            c.charges_used=*r.u32_le();
            c.fire=static_cast<model::Fire>(*r.u32_le());
            c.fire_ticks=*r.u32_le();
            if (!c.has_damage_state()) return invalid("empty_damage");
        }
        if (payload>=with_service) {
            if (r.remaining()<24) return invalid("service_size");
            extras=*r.u32_le();
            for (auto& v:c.damage_ppb) v=*r.u32_le();
        }
        if (r.remaining()<condition_bytes) return invalid("condition_size");
        layout=*r.u32_le();
        c.slot=*r.u32_le();
        const auto flags=*r.u32_le();
        c.equipment={(flags&1)!=0,(flags&2)!=0,(flags&4)!=0,(flags&8)!=0,extras};
        if (payload==with_service && !c.extended()) return invalid("empty_service");
        c.fuel_ppb=*r.u32_le();
        c.tyres_ppb=*r.u32_le();
        c.brakes_ppb=*r.u32_le();
        c.heat_ppb=*r.u32_le();
        c.odometer_mm=*r.u64_le();
        const auto available=[&](const auto& v) {
            return v.slot==c.slot && v.kind!=model::VehicleKind::semitrailer;
        };
        if ((game.wins_ && wrapped!=(layout==legacy)) || layout<legacy || layout>with_market || flags!=c.equipment.flags() || !c.valid() ||
            std::none_of(variants.begin(),variants.end(),available)) return invalid("condition_state");
        game.condition_=c;
    }
    if (layout>=with_garage) {
        if (r.remaining()<16) return invalid("garage_size");
        const auto owned=*r.u32_le(), pending=*r.u32_le();
        const auto fee=amount(*r.u64_le());
        const auto known=[&](std::uint32_t id) {
            return id<variants.size() && variants[id].id==id && model::driveable(variants[id]);
        };
        if (!known(owned) || (!pending && fee) ||
            (pending && (fee<=0 || pending-1==owned || !known(pending-1))))
            return invalid("garage_state");
        if (game.condition_ && game.condition_->slot!=variants[owned].slot)
            return invalid("condition_owner");
        game.garage_=sim::Garage{variants[owned],{},fee};
        if (pending) game.garage_->reserved=variants[pending-1];
    }
    if (layout==with_market) {
        if (r.remaining()<8) return invalid("market_size");
        const auto seed=*r.u32_le(), count=*r.u32_le();
        if (count>sim::Market::limit || r.remaining()!=24*count) return invalid("market_count");
        std::vector<sim::Placement> initial;
        std::vector<std::uint64_t> refresh;
        for (std::uint32_t i=0;i<count;++i) {
            initial.push_back({*r.u32_le(),*r.u32_le(),*r.u64_le()});
            refresh.push_back(*r.u64_le());
        }
        game.market_=sim::Market::restore(sites,variants,seed,initial,refresh,
            game.collection_ ? std::optional<std::uint32_t>{game.collection_->node} : std::nullopt);
        if (!game.market_) return invalid("market_state");
    }
    if (!accounts.count(player)) return invalid("no_player");
    if (auxiliary) {
        if (!read_economy(*auxiliary,game.now_,variants,accounts,game.debt_,game.competition_,seats,history) ||
            (game.competition_ && !game.garage_)) return invalid("economy");
    } else if (accounts.at(player).cash<0 && !game.debt_.schedule(game.now_)) return invalid("debt");
    if (r.remaining() || !game.roster_.restore(player,std::move(accounts)))
        return invalid("inconsistent_firm");
    if (seats && (!cabs || !game.competition_ ||
        !detail::read_cabs(*cabs,game.control_.emplace(),*game.competition_,game.roster_,variants,game.now_,contacts ? &game.contacts_ : nullptr)))
        return invalid("company_cab");
    if (seed_plan) {
        if (!game.bind_population(variants,*seed_plan)) return invalid("population");
        game.population_->exceptions=changed;
        game.population_->rolling=(rear_flags&8)!=0;
        if (game.rolling() && (!game.control_ || game.driving() || !game.control_->human.parked)) return invalid("rolling_cab");
        if (angle && !game.driving() && !game.rolling()) return invalid("combination_angle");
        game.population_->angle=angle;
        if (!game.valid_combinations()) return invalid("combination_owner");
    }
    if (jobs && (!routes || !game.competition_ ||
        !detail::read_haulage(*routes,game.haulers_,game.supply_,game.now_,game.carriers(variants),seats)))
        return invalid("carrier_route");
    const auto parts=rear_flags&3u;
    if (parts && !game.contacts_.count) return invalid("contact_parts");
    game.contacts_.last.hit.rear_a=(parts&1)!=0;
    game.contacts_.last.hit.rear_b=(parts&2)!=0;
    for (const auto& pair:rears) {
        const auto id=pair.first;
        const auto& rear=pair.second;
        const auto h=game.haulers_.find(id);
        const auto* actor=game.competition_ ? game.competition_->firms.find(id) : nullptr;
        const auto* trailer=id==player ? game.player_trailer() :
            actor ? game.coupled(id,actor->terms.vehicle.id) : nullptr;
        auto* job=id==player ? (game.driving() ? &*game.control_->order : nullptr) :
            h!=game.haulers_.end() && h->second.run ? &*h->second.run : nullptr;
        if (!trailer || !job || (rear.ignition && !trailer->tanker) || rear.ignition>game.now_)
            return invalid("rear_owner");
        job->rear_angle=rear.angle;
        job->ignition=rear.ignition;
    }
    for (const auto& pair:game.haulers_) {
        const auto& job=pair.second;
        const auto* actor=game.competition_->firms.find(pair.first);
        const auto* rear=actor ? game.coupled(pair.first,actor->terms.vehicle.id) : nullptr;
        if (job.town<model::freight_towns) {
            if ((job.run || job.transfer) && actor && game.trailer(actor->terms.vehicle.id) &&
                (!rear || rear->tanker)) return invalid("combination_load");
            continue;
        }
        if (!rear || !rear->tanker || !job.run || !model::oil_gate(job.run->code))
            return invalid("bulk_carrier");
    }
    if (game.control_) {
        for (const auto& c:game.carriers(variants)) if (c.account) {
            const auto* actor=game.competition_->firms.find(c.id);
            if (actor && (actor->employer || actor->logo)) return invalid("carrier_employer");
        }
        const auto active=[&](sim::DriverId id) {
            if (id==player) return game.rolling() || (game.driving() && game.control_->order->motion.local());
            const auto h=game.haulers_.find(id);
            return h!=game.haulers_.end() && h->second.run && h->second.run->motion.local();
        };
        for (const auto& pair:game.contacts_.touching)
            if (!active(pair.a) || !active(pair.b)) return invalid("contact_owner");
        if (game.driving() && game.control_->order->ticket && !game.supply_) return invalid("cab_supply");
        if (game.driving() && game.population_) {
            const auto* t=game.player_trailer();
            if (model::oil_gate(game.control_->order->code)!=bool(t && t->tanker) ||
                (!t && game.trailer(game.garage_->owned.id))) return invalid("combination_order");
        }
        for (const auto& pair:game.haulers_) {
            if (pair.second.run || pair.second.ready) continue;
            const auto seat=game.control_->crew.find(pair.first);
            if (seat==game.control_->crew.end() || !seat->second.cab.parked || seat->second.cab.speed)
                return invalid("missing_parked_cab");
        }
        for (const auto& pair:game.control_->crew) {
            const auto h=game.haulers_.find(pair.first);
            if (h!=game.haulers_.end() && (h->second.run || h->second.transfer) && pair.second.cab.parked)
                return invalid("duplicate_pose");
        }
    }
    if (game.champion_) {
        if (!game.garage_) return invalid("champion_garage");
        if (game.champion_>1 && game.champion_>sim::drivers(variants).size()+1)
            return invalid("champion_driver");
    }
    if (history.saved() && !valid_history(game,variants)) return invalid("business_history");
    if (!game.valid_sales()) return invalid("sales_state");
    return game;
}
} // namespace reht2::session
