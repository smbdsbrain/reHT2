#include <reht2/assets/oil.hpp>
#include <reht2/assets/station.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::assets {
using namespace model;
namespace {
std::optional<Location> anchor(const Catalog& c,std::string_view key) {
    std::optional<Location> found;
    for (const auto& m:c.maps) for (const auto& r:m.way.rooms)
        for (const auto& n:r.nodes) if (n.name==key) {
            if (found) return {};
            found=n.position;
        }
    return found;
}
base::Diagnostic invalid(unsigned id,const char* why) { return {"ENV",id,"oil",why}; }
}

base::Result<DepotMap> oil_map(const ports::IReadStore& source,const Catalog& catalog,
                               const std::string& closed,const Stations* loaded) {
    auto depot=depot_map(source,catalog,closed);
    if (const auto* d=std::get_if<base::Diagnostic>(&depot)) return *d;
    auto& out=std::get<DepotMap>(depot);
    auto prices=oil_costs(catalog,closed);
    if (const auto* d=std::get_if<base::Diagnostic>(&prices)) return *d;
    out.oil_metres=std::get<DepotMap::OilCosts>(prices);

    for (unsigned i=freight_towns;i<first_buyer;++i) {
        const auto id=100*i+1;
        const auto p=anchor(catalog,id==1201 ? "gasholder_BB" : "node_store_"+std::to_string(id));
        if (!p) return invalid(id,"missing_terminal_node");
        unsigned count=0;
        for (auto& site:out.sites) if (site.action==17 && site.code==id) {
            const auto& c=site.area.centre;
            // Measured spherical loading events, including the offset yard
            // in AX. Never splice in a remote store or another road level.
            if (!(site.radius>0 && site.radius<=20 && std::abs(c[2]-(*p)[2])<=2 &&
                  std::hypot(c[0]-(*p)[0],c[1]-(*p)[1])<=60)) return invalid(id,"terminal_mismatch");
            site.has_way=true;
            ++count;
        }
        if (count!=1) return invalid(id,"ambiguous_terminal");
    }
    Stations local;
    if (!loaded) {
        auto result=stations(source,catalog);
        if (const auto* d=std::get_if<base::Diagnostic>(&result)) return *d;
        local=std::move(std::get<Stations>(result));
        loaded=&local;
    }
    for (unsigned i=0;i<fuel_stops.size();++i) {
        const auto id=100*(first_buyer+i);
        const auto& key=fuel_stops[i];
        const auto p=anchor(catalog,key.road);
        if (!p) return invalid(id,"missing_unload_node");
        unsigned primary=0;
        for (const auto& s:loaded->sites) if (s.pump && s.node==key.pump) {
            const double x=(*p)[0]-s.centre[0], y=(*p)[1]-s.centre[1], z=(*p)[2]-s.centre[2];
            if (!(std::hypot(x,y)<=50 && std::abs(z)<=4 && s.half_x>0 && s.half_x<=100 &&
                  s.half_y>0 && s.half_y<=100 && std::abs(s.c*s.c+s.s*s.s-1)<.00001))
                return invalid(id,"station_mismatch");
            const bool inside=std::abs(s.c*x+s.s*y)<=s.half_x && std::abs(s.c*y-s.s*x)<=s.half_y;
            if (inside) ++primary;
            out.pumps.push_back({14,id,{s.centre,s.c,s.s,s.half_x,s.half_y,4,id},0,inside});
        }
        if (primary!=1) return invalid(id,"ambiguous_forecourt");
    }
    return depot;
}
} // namespace reht2::assets
