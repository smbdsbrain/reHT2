#include <reht2/sim/freight.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
namespace {
using namespace model;

bool regular(const Product& goods,bool tank=false) noexcept {
    return (goods.body == Body::truck || goods.body == Body::car) && goods.fuel==tank &&
           (!tank || (goods.body==Body::truck && !goods.illegal)) &&
           (goods.illegal ? goods.disguised() : goods.declared.empty()) &&
           goods.unit_kg > 0 && goods.unit_kg <= 100000 && goods.unit_m3 > 0 && goods.unit_m3 <= 10000 &&
           goods.unit_value > 0 && goods.unit_value <= 1e9 && goods.pricing >= 0 && goods.pricing <= 1 &&
           goods.resistance >= 0 && goods.resistance <= 1;
}

std::optional<Shipment> pack(const VehicleSpec& v, const Product& goods,
                             Capacity occupied, double fill) noexcept {
    if (!regular(goods,v.attached==TrailerBody::tanker) || v.body != goods.body || v.trailer_type_raw ||
        !(occupied.kg >= 0 && occupied.kg < v.capacity.kg && v.capacity.kg <= 100000 &&
          occupied.m3 >= 0 && occupied.m3 < v.capacity.m3 && v.capacity.m3 <= 10000))
        return std::nullopt;
    const auto by_mass = (v.capacity.kg - occupied.kg) / goods.unit_kg;
    const auto by_volume = (v.capacity.m3 - occupied.m3) / goods.unit_m3;
    const auto quantity = fill * std::min(by_mass, by_volume);
    if (!(quantity > 0 && quantity <= 1e7)) return std::nullopt;
    return Shipment{quantity, quantity * goods.unit_kg, quantity * goods.unit_m3, 0,
                    10 * std::sqrt(goods.unit_value * quantity), goods.resistance,
                    by_mass <= by_volume ? Limit::mass : Limit::volume};
}

double rate(const Product& goods, double full_value, double metres) noexcept {
    const auto distance = metres * (goods.body == Body::truck ? .115 : .040);
    return 3 * (distance + (1.2 - goods.pricing) * (full_value / 10));
}
} // namespace

Product disguise(const Product& goods,const std::vector<Product>& table,
                 unsigned progress,unsigned roll,unsigned pick) {
    if (!regular(goods) || goods.illegal || progress<=250000 || progress>1000000 || roll%5!=2)
        return goods;
    const auto candidate=[&](const Product& p) {
        return p.illegal && !p.fuel && p.body==goods.body && p.declared.empty() && p.key!=goods.key;
    };
    const auto count=static_cast<unsigned>(std::count_if(table.begin(),table.end(),candidate));
    if (!count) return goods;
    pick%=count;
    for (const auto& p:table) if (candidate(p) && pick--==0) {
        Product chosen=p;
        chosen.declared=goods.key;
        chosen.declared_id=goods.id;
        return chosen;
    }
    return goods;
}

std::optional<Shipment> specified(const Product& goods, double quantity, double metres) noexcept {
    if (!regular(goods) || !(quantity > 0 && quantity <= 1e7 && metres >= 100 && metres <= 100000))
        return std::nullopt;
    const auto value = 10 * std::sqrt(goods.unit_value * quantity);
    return Shipment{quantity, quantity * goods.unit_kg, quantity * goods.unit_m3,
                    rate(goods,value,metres), value, goods.resistance};
}

std::optional<Shipment> offer(const VehicleSpec& v, const Product& goods,
                              double metres, Capacity occupied) noexcept {
    if (!(metres >= 100 && metres <= 100000)) return std::nullopt;
    auto lot = pack(v,goods,occupied,.85);
    if (lot) lot->rate = rate(goods,lot->full_value,metres)*(v.attached==TrailerBody::none ? 1. : trailer_rate);
    return lot;
}

std::optional<Quote> warehouse_quote(const VehicleSpec& v, const Product& goods,
                                     FreightDistances distance) noexcept {
    const auto lot = offer(v,goods,distance.load_m);
    if (!lot || !(distance.town_m >= 100 && distance.town_m <= 100000)) return std::nullopt;
    return Quote{*lot,freight_seconds(distance.town_m,v.attached!=TrailerBody::none)};
}

std::optional<Shipment> competitor(const VehicleSpec& v, const Product& goods,
                                   const Shipment& lead) noexcept {
    if (!(lead.quantity > 0 && lead.rate > 0)) return std::nullopt;
    // Competitors sharing the player's contract take a full load and
    // retain its unit rate. An unrelated driver's order uses offer().
    auto lot = pack(v,goods,{},1);
    if (lot) {
        lot->rate = lead.rate * (lot->quantity / lead.quantity);
        if (!std::isfinite(lot->rate)) return std::nullopt;
    }
    return lot;
}

Settlement forecast(const Shipment& lot, double integrity, bool ahead) noexcept {
    return {lot.rate * (ahead ? 1 : 1.5), lot.full_value * (1 - integrity)};
}

double after_impact(double integrity, double resistance, double impact) noexcept {
    if (!std::isfinite(impact) || impact <= 2) return integrity;
    const double fraction = (1 - resistance) * impact * .02;
    if (fraction < .01) return integrity;
    return integrity * (1 - std::min(1.,fraction));
}

bool cargo_lost(double integrity) noexcept { return integrity < .01; }

} // namespace reht2::sim
