#pragma once
#include <reht2/formats/scene.hpp>
#include <reht2/model/access.hpp>

namespace reht2::assets::detail {
inline void access(const formats::B3dNode& n,model::RoadAccess& result,const std::string& room) {
    if (n.kind==13 && n.action==27) {
        if (result.marker || !n.argument || n.argument>3)
            throw base::Diagnostic{room,n.offset,"entry","invalid_marker"};
        result.marker=n.argument;
    }
    if (n.kind==13 && n.action==22 && n.name=="tunnel") result.tunnel=true;
    for (const auto& child:n.children) access(child,result,room);
}
} // namespace reht2::assets::detail
