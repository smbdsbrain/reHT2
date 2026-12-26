#include <reht2/sim/fuel.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

double Equipment::cab_damage(double dv) const noexcept {
    const auto x=body_impulse(dv)-2.;
    if (!(x>0 && std::isfinite(x))) return 0.;
    const auto distance=(x-10.)*.04;
    const auto weight=1.-.96*std::exp(-distance*distance);
    return x*(1.+15.*x/(x+5.))*weight;
}

HornCue Equipment::horn(double mass,bool held,bool external,bool disabled) const noexcept {
    if (!held || disabled) return {};
    const auto sound=has(Part::horn) ? Horn::enhanced : mass>=4000 ? Horn::heavy : Horn::light;
    return {sound,external ? 15. : 0.,external ? 1. : .5};
}

unsigned Equipment::signal(double fraction) const noexcept {
    if (!has(Part::detector) || !(fraction>0)) return 0;
    return 1+static_cast<unsigned>(3.*std::min(1.,fraction));
}

namespace {
constexpr auto full=Condition::full;
std::uint32_t fraction(double value) noexcept {
    return static_cast<std::uint32_t>(std::llround(std::clamp(value,0.,1.)*full));
}
}

std::uint32_t VehicleUse::wear(const Condition& c,unsigned i) noexcept {
    if (i==brake_job) return full-c.brakes_ppb;
    if (i==tyre_job) return full-c.tyres_ppb;
    if (i==engine_job) return std::max(c.damage_ppb[i],full-c.engine_ppb);
    return i<tyre_job ? c.damage_ppb[i-(i>brake_job)] : 0;
}

unsigned VehicleUse::repair_price(const Condition& c,unsigned i) noexcept {
    const auto d=wear(c,i);
    return d<full/100 ? 0 : static_cast<unsigned>(d*5000ull/full);
}

DevicePanel VehicleUse::devices() const noexcept {
    const auto c=condition();
    DevicePanel p;
    p.installed=p.lit=options_.buttons();
    if (c.engine_ppb<full/2) p.lit&=~button(Part::engine);
    if (c.brakes_ppb<full/2) p.lit&=~button(Part::ventilation);
    if (c.tyres_ppb<full/2) p.lit&=~(button(Part::road_tyres)|button(Part::dirt_tyres));
    p.engine_warning=c.engine_ppb<990000000;
    p.brake_warning=c.brakes_ppb<full/2;
    p.charges=charges();
    p.fire=fire_;
    p.engine_ppb=c.engine_ppb;
    const auto bar=[](std::uint32_t v) { return static_cast<unsigned>(76ull*v/full); };
    p.bars={bar(c.tyres_ppb),bar(c.brakes_ppb),bar(c.engine_ppb),bar(full-wear(c,cab_job))};
    for (unsigned i=0;i<p.repair_cost.size();++i) p.repair_cost[i]=repair_price(c,i);
    return p;
}

bool VehicleUse::hit(double strength,double forward,double side) noexcept {
    if (!(strength>=2 && std::isfinite(strength) && forward>0 && std::isfinite(forward))) return false;
    side=std::abs(side);
    if (!(side<1.75*forward)) return false;
    const double excess=strength-1.;
    auto& nose=damage_ppb_[engine_job];
    auto& cab=damage_ppb_[cab_job];
    const auto old=nose/static_cast<double>(full);
    double body;
    if (side<.36*forward) {
        // A single frontal impact may pass at most one deformation boundary.
        // One third rounds down in the integer save format. Keep the same
        // milestone on either side of a save/load boundary.
        const auto stage=static_cast<unsigned>((3ull*nose+1)/full);
        const auto limit=std::min(3u,stage+1)/3.;
        const auto next=old+excess/60.;
        const auto updated=std::min(1.,next>limit ? limit*1.0001 : next);
        nose=fraction(updated);
        const auto gate=static_cast<unsigned>((3ull*nose+1)/full);
        if (gate>stage && gate>=2) engine_=std::max(0.,engine_-(gate==2 ? .5 : .8));
        body=updated;
    } else {
        const auto lateral=.5*excess;
        nose=fraction(old+lateral/60.);
        body=lateral*lateral;
    }
    cab=fraction(cab/static_cast<double>(full)+body/90.);
    return true;
}

bool VehicleUse::shot(double power,unsigned roll) noexcept {
    if (!(power>0 && std::isfinite(power)) || roll>32767) return false;
    return roll/32767.>1.-options_.glass_factor()*power*.03/(power+.3) && ignite();
}

bool VehicleUse::bullet(double power,unsigned roll) noexcept {
    if (!(power>0 && power<=1.) || roll>32767 || burnt()) return false;
    auto& cab=damage_ppb_[cab_job];
    cab=fraction(cab/static_cast<double>(full)+options_.glass_factor()*power*.03/(power+.3));
    return shot(power,roll);
}

bool VehicleUse::ignite(bool flash) noexcept {
    if (fire_!=Fire::clear) return false;
    fire_=flash ? Fire::burning : Fire::heating;
    exposed_=fire_ticks_=0;
    return true;
}

bool VehicleUse::near_fire(double squared) noexcept {
    if (fire_!=Fire::clear || !(squared>=0 && squared<10)) {
        exposed_=0;
        return false;
    }
    return ++exposed_>5*hz && ignite(false);
}

bool VehicleUse::extinguish(bool consume) noexcept {
    if (!burning() || (consume && !charges())) return false;
    if (consume && ++charges_used_==4) {
        options_.extras&=~button(Part::suppression);
        charges_used_=0;
    }
    fire_=Fire::cooling;
    fire_ticks_=0;
    return true;
}

void VehicleUse::fire_tick() noexcept {
    if (fire_==Fire::cooling) {
        if (++fire_ticks_>5*hz) {
            fire_=Fire::clear;
            fire_ticks_=0;
        }
    } else if (burning()) {
        if (++fire_ticks_>60*hz) {
            fire_=Fire::burnt;
            engine_=0.;
            fire_ticks_=0;
            return;
        }
        engine_=std::max(0.,engine_-1./(60*hz));
        fuel_=std::max(0.,fuel_-.2/(60*hz));
        if (fire_ticks_>5*hz) extinguish();
    }
}

void VehicleUse::restore_engine() noexcept {
    engine_=1.;
    fire_=Fire::clear;
    exposed_=fire_ticks_=0;
}

} // namespace reht2::sim
