#include <reht2/sim/station.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
namespace {
using namespace model;
using Cash=StationVisit::Cash;
constexpr Cash unit=1000000;
constexpr unsigned jobs_count=7;
constexpr unsigned other(unsigned i) { return i<StationVisit::brake_job ? i : i-1; }

}

unsigned pump_rate(const model::Location& p) noexcept {
    const auto distance=[&](double x,double y,double z) {
        return std::hypot(static_cast<float>(p[0])-x,static_cast<float>(p[1])-y,static_cast<float>(p[2])-z);
    };
    const auto d=std::min(distance(-1720,3950,3),distance(-3000,-4715,20));
    if (!(d<=1e6)) return 0;
    return static_cast<unsigned>((1.+.00025*d)*20.);
}

bool in_station(const model::Station& site,const model::Location& p) noexcept {
    const double x=p[0]-site.centre[0],y=p[1]-site.centre[1];
    return std::abs(site.c*x+site.s*y)<=site.half_x &&
           std::abs(site.c*y-site.s*x)<=site.half_y && std::abs(p[2]-site.centre[2])<=4.;
}

void StationVisit::reset() noexcept {
    level_=options_=repairs_=initial_=duration_=elapsed_=0;
    jobs_.fill(0);
    quote_=0;
    start_l_=capacity_=requested_=dispensed_=0;
    phase_=site_ ? ShopPhase::nearby : ShopPhase::outside;
}

ShopResult StationVisit::observe(const model::Stations& data,const model::Location& p,double speed,
                                 ShopMode mode,VehicleUse& use,Cash balance) {
    std::optional<std::size_t> here;
    for (std::size_t i=0;i<data.sites.size();++i)
        if (in_station(data.sites[i],p)) { here=i; break; }
    stopped_=std::abs(speed)<.5;
    const auto previous=site_;
    site_=here;
    if (here!=previous) {
        reset();
        rate_=0;
        if (here) {
            station_=data.sites[*here];
            table_=data.table;
        }
    }
    if (!here) return previous ? ShopResult::cancelled : ShopResult::unavailable;
    if (phase_!=ShopPhase::nearby) return ShopResult::unchanged;
    if (station_.pump) rate_=mode==ShopMode::arcade ? 20u : pump_rate(p);
    if (mode==ShopMode::arcade) {
        phase_=ShopPhase::completed;
        return automatic(use,balance);
    }
    return ShopResult::ok;
}

ShopResult StationVisit::charge(Cash balance) {
    if ((quote_<0 && (balance>std::numeric_limits<Cash>::max()+quote_ ||
                      spent_<std::numeric_limits<Cash>::min()-quote_)) ||
        (quote_>0 && (balance<std::numeric_limits<Cash>::min()+quote_ ||
                      spent_>std::numeric_limits<Cash>::max()-quote_))) return ShopResult::funds;
    spent_+=quote_;
    ++receipts_;
    phase_=ShopPhase::completed;
    return ShopResult::paid;
}

ShopResult StationVisit::automatic(VehicleUse& u,Cash balance) {
    if (station_.pump) {
        capacity_=u.capacity_;
        start_l_=u.fuel_*capacity_;
        const auto missing=capacity_-start_l_;
        if (missing<=5.) return ShopResult::unchanged;
        if (balance<=unit) return ShopResult::funds;
        const auto amount=static_cast<Cash>(missing*2.);
        const bool full=amount<=balance/unit;
        requested_=full ? missing : static_cast<double>(balance)/(2.*unit);
        quote_=std::min(amount,balance/unit)*unit;
        if (charge(balance)!=ShopResult::paid) return ShopResult::funds;
        dispensed_=requested_;
        u.fuel_=full ? 1. : (start_l_+requested_)/capacity_;
    } else {
        const auto c=u.condition();
        std::uint64_t total=0;
        for (unsigned i=0;i<jobs_count;++i) total+=VehicleUse::wear(c,i);
        // Until per-assembly weights are measured, keep relative damage
        // when a partial repair covers only part of the aggregate.
        total=std::min<std::uint64_t>(total,Condition::full);
        if (total<=Condition::full/100) return ShopResult::unchanged;
        if (balance<unit) return ShopResult::funds;
        const auto amount=static_cast<Cash>(total*5000/Condition::full);
        quote_=std::min(amount,balance/unit)*unit;
        if (charge(balance)!=ShopResult::paid) return ShopResult::funds;
        const double left=quote_==amount*unit ? 0. : 1.-static_cast<double>(balance)/(5.*static_cast<double>(total));
        for (auto& d:u.damage_ppb_) d=static_cast<std::uint32_t>(std::llround(d*left));
        u.brakes_=1.-left*(1.-u.brakes_);
        u.tyres_=1.-left*(1.-u.tyres_);
        if (!left) { u.heat_=0; u.restore_engine(); }
        else u.engine_=1.-left*(1.-u.engine_);
    }
    return ShopResult::paid;
}

void StationVisit::price() noexcept {
    if (station_.pump) {
        requested_=std::max(0.,capacity_*level_/100.-start_l_);
        quote_=std::llround(requested_*rate_*100000.);
        return;
    }
    quote_=0;
    for (unsigned i=0;i<jobs_count;++i) if (repairs_&(1u<<i)) quote_+=jobs_[i]*unit;
    for (unsigned i=0;i<table_.prices.size();++i) if ((options_^initial_)&(1u<<i)) {
        // Replacing a fitted tyre can clear its disabled button. That
        // button carries the unavailable price (-1), not the retail price.
        const auto cost=station_.available&(1u<<i) ? table_.prices[i]*unit : -unit;
        quote_+=options_&(1u<<i) ? cost : -cost;
    }
}

ShopResult StationVisit::payment(VehicleUse& u,Cash balance) {
    if (station_.pump) {
        if (requested_<=0) return ShopResult::unchanged;
        // The manual quantity guard assumes 2 units/L even where the
        // final debit uses a different distance-dependent rate.
        const auto money=static_cast<double>(balance)/unit;
        if (requested_*2.>money) requested_=std::max(0.,money*.5-1.);
        quote_=std::llround(requested_*rate_*100000.);
        if (requested_<=0) return ShopResult::funds;
        duration_=std::max(1u,static_cast<unsigned>(std::ceil(requested_*(hz/10.)-1e-8)));
        phase_=ShopPhase::pumping;
        return ShopResult::ok;
    }
    if (!repairs_ && options_==initial_) return ShopResult::unchanged;
    const auto equipment=Equipment::from_buttons(options_);
    if (!equipment) return ShopResult::unavailable;
    if (quote_>balance || charge(balance)!=ShopResult::paid) return ShopResult::funds;
    if (equipment->extra_tank!=u.options_.extra_tank) {
        const double scale=equipment->extra_tank ? 2. : .5;
        u.capacity_*=scale;
        u.full_load_s_*=scale;
        u.fuel_=std::min(1.,u.fuel_/scale);
    }
    if (u.options_.has(Part::suppression)!=equipment->has(Part::suppression)) u.charges_used_=0;
    u.options_=*equipment;
    for (unsigned i=0;i<jobs_count;++i) if (repairs_&(1u<<i)) {
        if (i==brake_job) { u.brakes_=1.; u.heat_=0; }
        else if (i==tyre_job) u.tyres_=1.;
        else {
            u.damage_ppb_[other(i)]=0;
            if (i==VehicleUse::engine_job) u.restore_engine();
        }
    }
    return ShopResult::paid;
}

ShopResult StationVisit::pump(std::uint32_t ticks,VehicleUse& u,Cash balance) {
    elapsed_+=std::min(ticks,remaining());
    dispensed_=std::min(requested_,elapsed_*(10./hz));
    if (remaining()) return ShopResult::ok;
    if (charge(balance)!=ShopResult::paid) return ShopResult::funds;
    dispensed_=requested_;
    u.fuel_=std::min(1.,(start_l_+requested_)/capacity_);
    return ShopResult::paid;
}

ShopResult StationVisit::press(ShopKey key,VehicleUse& u,Cash balance) {
    using A=ShopAction;
    if (!site_) return ShopResult::unavailable;
    if (key.action==A::open) {
        if (phase_!=ShopPhase::nearby) return ShopResult::unavailable;
        if (!stopped_) return ShopResult::moving;
        phase_=ShopPhase::order;
        if (station_.pump) {
            capacity_=u.capacity_;
            start_l_=capacity_*u.fuel_;
            level_=static_cast<unsigned>(u.fuel_*100.);
        } else {
            const auto c=u.condition();
            initial_=options_=c.equipment.buttons();
            for (unsigned i=0;i<jobs_count;++i) {
                jobs_[i]=static_cast<int>(VehicleUse::repair_price(c,i));
            }
        }
        return ShopResult::ok;
    }
    if (!open()) return ShopResult::unavailable;
    if (key.action==A::cancel) { reset(); return ShopResult::cancelled; }
    if (phase_==ShopPhase::pumping)
        return key.action==A::wait && key.value ? pump(key.value,u,balance) : ShopResult::unavailable;
    if (key.action==A::pay) return payment(u,balance);
    if (station_.pump) {
        if (key.action!=A::target || key.value>100) return ShopResult::unavailable;
        level_=key.value;
    } else if (key.action==A::repair) {
        if (key.value>=jobs_count || !jobs_[key.value]) return ShopResult::unavailable;
        repairs_^=1u<<key.value;
    } else if (key.action==A::all_repairs) {
        for (unsigned i=0;i<jobs_count;++i) if (jobs_[i]) repairs_|=1u<<i;
    } else if (key.action==A::option || key.action==A::all_options) {
        const auto available=[&](unsigned i) { return i<table_.prices.size() &&
            (station_.available&(1u<<i)) && table_.prices[i]; };
        const auto select=[&](unsigned i) {
            const unsigned bit=1u<<i;
            if (bit&tyre_pair) options_&=~tyre_pair;
            options_|=bit;
        };
        if (key.action==A::option) {
            if (!available(key.value)) return ShopResult::unavailable;
            if (options_&(1u<<key.value)) options_&=~(1u<<key.value);
            else select(key.value);
        } else {
            for (unsigned i=0;i<table_.prices.size();++i)
                if (i!=10 && available(i)) select(i);
        }
    } else return ShopResult::unavailable;
    price();
    return ShopResult::ok;
}
} // namespace reht2::sim
