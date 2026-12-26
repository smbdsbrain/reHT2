#include <reht2/assets/map.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::assets {
base::Result<model::RoadAtlas> road_atlas(const Catalog& catalog) {
    using namespace model;
    RoadAtlas out;
    bool empty=true;
    std::uint32_t id=0;
    const auto include=[&](const Location& p) {
        if (empty) out.low=out.high=p;
        empty=false;
        for (unsigned j=0;j<3;++j) {
            out.low[j]=std::min(out.low[j],p[j]);
            out.high[j]=std::max(out.high[j],p[j]);
        }
    };
    constexpr std::pair<const char*,Place> names[]={
        {"mapBenzo_",Place::fuel},{"mapSto_",Place::repair},{"mapPark_",Place::park},
        {"map_town_",Place::town},{"mapNumBenzo_",Place::number},
        {"mapNameStore_",Place::name},{"node_store_",Place::store},{"map_gasholder_",Place::oil}};
    for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms) {
        for (const auto& segment:room.segments) for (const auto& p:segment.points) include(p);
        for (const auto& n:room.nodes) {
            for (const auto& name:names) if (n.name.find(name.first)==0) {
                if (out.points.size()>=4096 || n.name.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos)
                    return base::Diagnostic{map.path,id,"map","invalid_landmark"};
                out.points.push_back({name.second,id,n.name,n.position});
                include(n.position);
                break;
            }
            ++id;
        }
    }
    if (empty || !(out.high[0]>out.low[0]) || !(out.high[1]>out.low[1]))
        return base::Diagnostic{"ENV",0,"map","invalid_bounds"};
    return out;
}
} // namespace reht2::assets
