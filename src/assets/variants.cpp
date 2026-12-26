#include <reht2/assets/variants.hpp>

#include <map>
#include <utility>

namespace reht2::assets {
using model::VehicleKind;

base::Result<Variants> load_variants(const std::string& path,base::ByteView bytes,
                                     const Catalog& catalog) {
    auto parsed=formats::parse_variants(path,bytes);
    if (auto* error=std::get_if<base::Diagnostic>(&parsed)) return *error;
    const auto& rows=std::get<std::vector<formats::VariantRow>>(parsed);
    std::map<std::string,std::uint32_t> keys, slots;
    for (const auto& spec:catalog.vehicles)
        if (spec.slot>=catalog.vehicles.size() || &catalog.vehicles[spec.slot]!=&spec ||
            !slots.emplace(spec.key,spec.slot).second)
            return base::Diagnostic{path,0,"vehicle.tech","ambiguous_slot"};
    for (std::uint32_t id=0;id<rows.size();++id) keys.emplace(rows[id].key,id);
    Variants result;
    for (const auto& r:rows) {
        const auto it=slots.find(r.node);
        if (it==slots.end()) return base::Diagnostic{path,r.offset,"car_node","unknown_slot"};
        model::Variant v;
        v.id=static_cast<std::uint32_t>(result.size());
        v.key=r.key;
        v.color=r.color;
        v.slot=it->second;
        v.kind=v.slot<catalog.bounds[0] ? VehicleKind::car :
               v.slot<catalog.bounds[1] ? VehicleKind::lorry :
               v.slot<catalog.bounds[2] ? VehicleKind::tractor : VehicleKind::semitrailer;
        const auto expected=v.kind==VehicleKind::car ? "car" : v.kind==VehicleKind::lorry ? "lorry" :
                            v.kind==VehicleKind::tractor ? "tractor" : "semitrailer";
        if (r.category!=expected) return base::Diagnostic{path,r.offset,"class","slot_mismatch"};
        v.price=r.price;
        v.horsepower=r.horsepower;
        v.capacity=catalog.vehicles[v.slot].capacity;
        v.ai_cost_factor=catalog.vehicles[v.slot].ai_cost_factor;
        v.tanker=r.tanker;
        for (const auto& role:r.roles) {
            if (role=="trucker") v.trucker=true;
            else if (role=="dumb") v.traffic=true;
            else if (role=="mafia") v.mafia=true;
            else if (role=="police") v.police=true;
            else if (r.roles.size()>1 || v.kind!=VehicleKind::semitrailer)
                return base::Diagnostic{path,r.offset,"role","invalid_role"};
        }
        if (v.kind==VehicleKind::semitrailer && r.roles.front()!="none")
            return base::Diagnostic{path,r.offset,"role","invalid_role"};
        for (const auto& trailer:r.trailers) {
            const auto link=keys.find(trailer);
            if (link==keys.end() || rows[link->second].category!="semitrailer")
                return base::Diagnostic{path,r.offset,"trailer","invalid_link"};
            v.trailers.push_back(link->second);
        }
        result.push_back(std::move(v));
    }
    return result;
}
} // namespace reht2::assets
