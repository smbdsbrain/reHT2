#pragma once
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/roadside.hpp>
#include <reht2/sim/depot.hpp>
#include <reht2/sim/roadside.hpp>

namespace trip {
// Nearby coordinates can lie on different carriageways. Refine the small
// set of local candidates once at startup, never on a frame or respawn.
inline std::vector<reht2::model::StandPoint> find_sites(const reht2::assets::Catalog& data) {
    using namespace reht2;
    using namespace model;
    auto pads=assets::roadside_sites(data);
    for (unsigned town=0;town<first_buyer+fuel_buyers;++town) {
        const auto mask=1u<<town;
        std::optional<base::Result<RoadField>> main,minor;
        for (auto& site:pads) {
            if (!(site.local_targets&mask) ||
                (site.type!=PadKind::road && !(site.type==PadKind::hidden && town<freight_towns))) continue;
            const auto code=sim::depot_code(town*100);
            if (!main) main=assets::road_field(data,code);
            if (!minor) minor=assets::minor_road_field(data,code);
            const auto* regular=std::get_if<RoadField>(&*main);
            const auto* side=std::get_if<RoadField>(&*minor);
            if (!regular || !side) continue;
            const auto& p=site.pose;
            const auto path=sim::roadside_path(*regular,{p.x,p.y,p.z},side);
            if (path && path->guide.cost_mm>=100000 && path->guide.cost_mm<=100000000)
                site.local_targets&=~mask;
        }
    }
    return pads;
}
} // namespace trip
