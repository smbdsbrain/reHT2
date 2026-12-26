#pragma once
#include <reht2/formats/scene.hpp>
#include <reht2/model/traffic_network.hpp>
#include <cmath>

namespace reht2::assets::detail {
// Action 16 is attached to a horizontal clip. A switch may choose
// between normal and high water. A second plane can split a room.
struct WaterReader {
    const std::string& path;
    std::vector<model::WaterZone> zones;
    const formats::B3dNode* nodes[3]{};
    unsigned branch[3]{};

    void visit(const formats::B3dNode& n,unsigned depth) {
        if (n.kind==13 && n.action==16) {
            const auto reject=[&]() { throw base::Diagnostic{path,n.offset,"water","invalid_zone"}; };
            if (depth<1 || depth>3 || zones.size()>=64 || n.argument) reject();
            const auto& clip=*nodes[depth-1];
            const auto& p=clip.space;
            if (clip.kind!=9 || clip.negative_only || clip.children.size()!=1 ||
                p[0]!=0 || p[1]!=0 || p[2]!=-1 || p[3]!=n.space[0]) reject();
            model::WaterZone zone;
            zone.level=n.space[0];
            unsigned i=0;
            if (nodes[0]->kind==21) {
                if (nodes[0]->name.empty()) reject();
                zone.selector=nodes[0]->name;
                zone.frame=branch[0];
                ++i;
            }
            if (i+1<depth) {
                const auto& plane=*nodes[i];
                const auto& s=plane.space;
                if (plane.kind!=9 || !std::isfinite(s[3]) || s[2]!=0 ||
                    std::abs(std::hypot(s[0],s[1])-1.)>1e-5 || plane.children.size()>2) reject();
                zone.bound=model::SignalPlane{s[0],s[1],s[2],s[3]};
                zone.negative=plane.negative_only || branch[i]!=0;
                ++i;
            }
            if (i+1!=depth) reject();
            zones.push_back(std::move(zone));
            return;
        }
        for (unsigned j=0;j<n.children.size();++j) {
            if (depth<3) {
                nodes[depth]=&n;
                branch[depth]=j;
            }
            visit(n.children[j],depth+1);
        }
    }
};

} // namespace reht2::assets::detail
