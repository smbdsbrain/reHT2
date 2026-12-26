#include <reht2/sim/traffic.hpp>

#include <algorithm>

#include <cmath>

namespace reht2::sim {

bool StreetOffer::same(const StreetOffer& other) const noexcept {
    return station.same(other.station) && request==other.request &&
           price_micro==other.price_micro && rival==other.rival && debt_micro==other.debt_micro;
}

std::int64_t illicit_cost(const model::Product& product) noexcept {
    const auto factor=product.illicit_factor;
    if (!product.disguised() || !(factor>0 && factor<=100)) return 0;
    return std::llround(factor*15000000000.);
}

std::int64_t street_price(RadioKey request,std::int64_t debt,double pay,double margin) noexcept {
    if (debt<0 || !(pay>=0 && pay<=1.e10 && margin>=0 && margin<=1.e10)) return 0;
    double raw=0.;
    switch (request) {
    case RadioKey::waive:
        if (!debt) return 0;
        raw=static_cast<double>(debt)/1.e6+pay-200.;
        break;
    case RadioKey::escort: raw=pay-500.; break;
    case RadioKey::detain: raw=margin-500.; break;
    case RadioKey::truce: raw=pay*.7; break;
    case RadioKey::attack: raw=margin*.7; break;
    default: return 0;
    }
    if (!(raw>=1. && raw<=1.e11)) return 0;
    const auto units=static_cast<std::int64_t>(raw);
    const auto step=units<20 ? 1 : units<200 ? 10 : 100;
    return (units+step-1)/step*step*1000000;
}

bool Intervention::eligible(RadioKey key,unsigned now) const noexcept {
    switch (key) {
    case RadioKey::waive: return true;
    case RadioKey::escort: return now>=escorted_until;
    case RadioKey::truce: return now>=truce_until;
    case RadioKey::attack:
    case RadioKey::detain: return now>=held_until;
    default: return false;
    }
}

Reception Intervention::resolve(TrafficLaw& law,const StreetOffer& deal,unsigned now,bool willing,unsigned roll) noexcept {
    if (!eligible(deal.request,now) || !now || now>model::hz*model::max_seconds || roll>=1000000 ||
        deal.price_micro<=0 || !deal.station.id) return Reception::unavailable;
    const auto key=deal.request;
    const bool target=key==RadioKey::detain || key==RadioKey::attack;
    const bool gang=key==RadioKey::truce || key==RadioKey::attack;
    if (deal.station.channel!=(gang ? Channel::mafia : Channel::police) ||
        target!=(deal.rival!=0) || (key==RadioKey::waive && !law.pending().amount())) return Reception::unavailable;
    if (!gang && !willing) {
        const auto mask=target ? 4u : key==RadioKey::escort ? 2u : 1u;
        if (!law.refusal(mask)) return Reception::unavailable;
        ++refused;
        return Reception::refused;
    }
    if (gang && roll>=700000) {
        ++cheated;
        return Reception::refused;
    }
    if (target) {
        held=deal.rival;
        held_until=now+hold;
    } else if (key==RadioKey::waive) {
        exempt=law.pending().illicit || law.pending().stolen;
        law.forgive();
    } else {
        if (gang) truce_until=now+term;
        else {
            guard=deal.station.revision;
            escorted_until=now+term;
        }
        release();
    }
    ++accepted;
    return Reception::ok;
}

void Intervention::release() noexcept {
    if (challenger) {
        ++escaped;
        threat=Threat::escaped;
    }
    challenger=0;
    demand=0;
}

bool Intervention::follow(unsigned now,unsigned revision,double distance,double speed,double value,
                          bool protected_now) noexcept {
    if (threat==Threat::robbed) return false;
    if (!now || !revision || !(distance>=0 && distance<=200 && std::abs(speed)<=200 && value>0 && value<=1.e10)
        || protected_now || covered(now)) {
        release();
        return false;
    }
    if (challenger!=revision) {
        release();
        if (distance>Radio::range) return false;
        challenger=revision;
        since=now;
        threat=Threat::demand;
        ++demands;
        demand=street_price(RadioKey::truce,0,value,0.);
        return false;
    }
    if (now<since || now-since<grace) return false;
    threat=Threat::pursuing;
    if (distance>12. || std::abs(speed)>=1.) return false;
    const bool surrender=value*1.e6>static_cast<double>(demand);
    if (!surrender) taken+=demand;
    confiscated=surrender;
    threat=Threat::robbed;
    ++robberies;
    challenger=0;
    demand=0;
    return surrender;
}

unsigned TrafficStream::chance() noexcept {
    decision_=1664525u*decision_+1013904223u;
    return static_cast<unsigned>((static_cast<std::uint64_t>(decision_)*1000000u)>>32);
}

bool TrafficStream::gang(std::vector<RoadCar>& cars,const Fences& fences,
                         const std::vector<model::VehicleSpec>& specs,const std::vector<model::Variant>& variants,
                         const model::Itinerary& route,std::optional<PatrolStart> at) {
    if (!map_ || gang_started_ || started_ || !density_) return false;
    const auto chosen=std::find_if(variants.begin(),variants.end(),[](const auto& v){
        return v.mafia && !v.police && v.kind==model::VehicleKind::car;
    });
    if (chosen==variants.end()) return false;
    auto car=describe(*chosen,specs);
    if (!car || car->body!=model::Body::car) return false;
    car->gang=true;
    const auto place_at=[&](const PatrolStart& site) {
        return place_as(cars,*car,site.link,site.along,site.goal,site.speed,fences);
    };
    if (at) {
        gang_started_=place_at(*at);
        return gang_started_;
    }
    for (const auto& leg:route.legs) {
        if (leg.joint || leg.link>=map_->links.size()) continue;
        const auto length=map_->links[leg.link].length();
        for (const double gap:{55.,30.,90.}) if (length>gap) {
            for (unsigned g=0;g<map_->goals.size();++g) {
                TrafficPath path;
                const auto along=leg.forward ? gap : length-gap;
                if (!path.start(*map_,leg.link,along,g) || path.position(0).forward!=leg.forward) continue;
                if (place_at({leg.link,g,along,5.})) {
                    gang_started_=true;
                    return true;
                }
            }
        }
        if (leg.end_mm>200000) break;
    }
    return false;
}

void TrafficStream::consignment(std::int64_t illicit,double value) noexcept {
    if (illicit!=illicit_) {
        new_load_=true;
        street_.exempt=false;
    }
    illicit_=illicit;
    load_value_=value;
}

void TrafficStream::watch(std::vector<RoadCar>& cars,const RoadUser* driver) {
    if (!driver) { street_.release(); return; }
    double closest=1.e9;
    unsigned gang=0;
    for (auto& car:cars) if (car.live() && (car.gang || car.patrol)) {
        const auto d=std::hypot(car.cab.x-driver->cab.x,car.cab.y-driver->cab.y,car.cab.z-driver->cab.z);
        if (car.gang) {
            if (d<closest) { closest=d; gang=car.revision; }
            continue;
        }
        auto& cop=*car.patrol;
        if (new_load_ || d>100.) cop.checked=false;
        if (d>=50. || cop.checked || cop.condition<=.3 || (!illicit_ && !wanted_) || street_.exempt) continue;
        cop.checked=true;
        ++street_.checks;
        const auto goods_roll=chance();
        const auto car_roll=chance();
        if (law_.inspect(illicit_,wanted_,goods_roll,car_roll)) patrols_.report();
    }
    new_load_=false;
    if (gang_started_) street_.follow(tick_,gang,closest,driver->speed,load_value_);
}

Reception TrafficStream::intervene(const StreetOffer& deal,bool willing) {
    const auto result=street_.resolve(law_,deal,tick_,willing,
                                      deal.station.channel==Channel::mafia ? chance() : 0);
    if (result==Reception::ok && deal.request==RadioKey::waive) clear_violation();
    if (result==Reception::refused && deal.station.channel==Channel::police) patrols_.report();
    return result;
}
} // namespace reht2::sim
