#include <reht2/assets/roadside.hpp>
#include <reht2/assets/oil.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::assets {
using namespace model;
std::vector<StandPoint> roadside_sites(const Catalog& c) {
    std::vector<StandPoint> out;
    std::vector<std::pair<unsigned,Location>> buyers;
    for (const auto& map:c.maps) for (const auto& room:map.way.rooms) for (const auto& n:room.nodes) {
        for (unsigned i=0;i<fuel_stops.size();++i)
            if (n.name==fuel_stops[i].road) buyers.emplace_back(first_buyer+i,n.position);
        if (n.name.size()==15 && !n.name.compare(0,11,"node_store_") && n.name.substr(13)=="00" &&
            n.name[11]>='0' && n.name[11]<='9' && n.name[12]>='0' && n.name[12]<='9') {
            const auto town=static_cast<unsigned>((n.name[11]-'0')*10+n.name[12]-'0');
            if (town<freight_towns) buyers.emplace_back(town,n.position);
        }
    }
    unsigned ordinal=0;
    for (const auto& map:c.maps) for (const auto& room:map.way.rooms) for (const auto& node:room.nodes) {
        const auto id=ordinal++;
        if (node.flag!=1) continue;
        PadKind type;
        if (!node.name.compare(0,11,"pos_hidden_")) type=PadKind::hidden;
        else if (!node.name.compare(0,9,"pos_base_")) type=PadKind::base;
        else if (!node.name.compare(0,9,"pos_road_")) type=PadKind::road;
        else if (!node.name.compare(0,12,"pos_parking_")) type=PadKind::parking;
        else continue;
        const auto& p=node.position;
        // An explicit orientation takes precedence. Otherwise use the tangent
        // of the closest road in the same room, with height in the metric.
        double yaw=0,best=1e12;
        if (node.orientation) {
            const auto& m=*node.orientation;
            yaw=std::atan2(m[4],m[3]);
        } else for (const auto& road:room.segments) for (std::size_t j=1;j<road.points.size();++j) {
            const auto& a=road.points[j-1];
            const auto& b=road.points[j];
            const auto dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
            if (dx*dx+dy*dy<1.e-10) continue;
            const auto t=std::clamp(((p[0]-a[0])*dx+(p[1]-a[1])*dy+(p[2]-a[2])*dz)/(dx*dx+dy*dy+dz*dz),0.,1.);
            const auto d=std::hypot(p[0]-a[0]-t*dx,p[1]-a[1]-t*dy,p[2]-a[2]-t*dz);
            if (d<best) { best=d; yaw=std::atan2(dy,dx); }
        }
        out.push_back({id,type,{p[0],p[1],p[2],yaw},room.name});
        for (const auto& buyer:buyers) {
            const auto& q=buyer.second;
            if (std::hypot(q[0]-p[0],q[1]-p[1],q[2]-p[2])<100.)
                out.back().local_targets|=1u<<buyer.first;
        }
    }
    return out;
}
} // namespace reht2::assets
