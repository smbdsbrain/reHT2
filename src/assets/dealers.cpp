#include <reht2/assets/dealers.hpp>

#include <map>
#include <set>
#include <utility>

namespace reht2::assets {
base::Result<model::DealerCatalog> load_dealers(const std::string& path,base::ByteView bytes,
                                               const Variants& variants) {
    auto parsed=formats::parse_dealers(path,bytes);
    if (auto* error=std::get_if<base::Diagnostic>(&parsed)) return *error;
    std::map<std::string,std::uint32_t> ids;
    for (const auto& v:variants) {
        if (v.id>=variants.size() || &variants[v.id]!=&v || !ids.emplace(v.key,v.id).second)
            return base::Diagnostic{path,0,"evehicles","ambiguous_variant"};
    }
    std::map<std::uint32_t,std::size_t> slots;
    std::set<std::pair<std::uint32_t,std::uint32_t>> colors;
    model::DealerCatalog result;
    for (const auto& r:std::get<std::vector<formats::DealerName>>(parsed)) {
        result.rows.push_back({r.key,r.label,{}});
        const auto match=ids.find(r.key);
        if (match==ids.end()) continue;
        const auto& v=variants[match->second];
        result.rows.back().variant=v.id;
        if (!model::driveable(v)) continue;
        if (!colors.emplace(v.slot,v.color).second)
            return base::Diagnostic{path,r.offset,"vd","ambiguous_color"};
        const auto group=slots.emplace(v.slot,result.models.size());
        if (group.second) result.models.emplace_back();
        result.models[group.first->second].push_back(v.id);
    }
    return result;
}
} // namespace reht2::assets
