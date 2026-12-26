#include <reht2/assets/roadworks.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::assets {
namespace {
using namespace model;
using formats::B3dNode;

[[noreturn]] void reject(const char* reason) {
    throw base::Diagnostic{"ENV",0,"road_events",reason};
}

void add_unique(std::vector<Location>& points,const Location& point) {
    if (std::find(points.begin(),points.end(),point)==points.end()) points.push_back(point);
}

Location position(const std::array<float,3>& v) { return {v[0],v[1],v[2]}; }

// The two views of a welder share one anchor. The sign and its collision
// reference likewise refer to one placement in the module's space table.
void actors(const B3dNode& n,const formats::B3d& scene,RoadSite& site,std::set<std::size_t>& conditional) {
    if (n.kind==18 && n.references[1].compare(0,2,"e_")!=0) {
        const auto space=std::find_if(scene.roots.begin(),scene.roots.end(),[&](const auto& item) {
            return item.kind==24 && item.name==n.references[0];
        });
        if (space==scene.roots.end()) reject("unbound_sign");
        add_unique(site.signs,{space->space[9],space->space[10],space->space[11]});
    }
    if (n.kind==40) {
        Location anchor{n.space[0],n.space[1],n.space[2]};
        if (n.references[1]=="$$People") add_unique(site.workers,anchor);
        if (n.references[1]=="$$WeldingSparkles") add_unique(site.welds,anchor);
    }
    if (site.walls.size()+n.wall_count+n.rail.size()>4096) reject("too_many_walls");
    for (auto i=n.first_wall;i<n.first_wall+n.wall_count;++i) {
        if (i>=scene.barriers.size() || !conditional.insert(i).second) reject("duplicate_wall");
        const auto& wall=scene.barriers[i];
        site.walls.push_back({position(wall[0]),position(wall[1])});
    }
    for (std::size_t i=1;i<n.rail.size();++i)
        site.walls.push_back({position(n.rail[i-1]),position(n.rail[i])});
    for (const auto& child:n.children) actors(child,scene,site,conditional);
}

void collect_slide(const B3dNode& n,const formats::B3d& scene,SlideFrame& frame) {
    if (n.kind==18 && n.references[1].compare(0,2,"e_")!=0) {
        const auto it=std::find_if(scene.roots.begin(),scene.roots.end(),[&](const auto& r){
            return r.kind==24 && r.name==n.references[0];
        });
        if (it==scene.roots.end()) reject("unbound_slide_sign");
        add_unique(frame.signs,{it->space[9],it->space[10],it->space[11]});
    }
    if (n.kind==23) {
        auto& dst=n.action ? frame.road : frame.rock;
        if (dst.size()+n.face_count>1024 || n.first_face+n.face_count>scene.switch_faces.size())
            reject("invalid_slide_geometry");
        for (auto i=n.first_face;i<n.first_face+n.face_count;++i) {
            const auto& f=scene.switch_faces[i];
            dst.push_back({position(f[0]),position(f[1]),position(f[2])});
        }
    }
    for (const auto& child:n.children) collect_slide(child,scene,frame);
}

} // namespace

void WorkReader::read(const Catalog& catalog) {
    std::map<std::string,Roller> by_name;
    std::uint32_t id=0;
    for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms)
        for (const auto& node:room.nodes) {
            const auto ordinal=id++;
            if (node.name.compare(0,7,"debris_") && node.name.compare(0,9,"pos_work_")) continue;
            const auto yaw=node.orientation ? std::atan2((*node.orientation)[4],(*node.orientation)[3]) : 0.;
            if (!by_name.emplace(node.name,Roller{ordinal,node.position,yaw}).second) reject("duplicate_node");
        }
    const auto at=[&](const std::string& name) {
        auto i=by_name.find(name);
        if (i==by_name.end()) reject("missing_node");
        return i->second;
    };
    events.permanent={at("pos_work_dr_33"),at("pos_work_dr_37")};
    // Bind names from the external WAY and B3D catalogues. IDs follow the
    // order of the OBST records, independent of filesystem traversal order.
    const auto span=[&](std::string code,std::string key,const std::string& name,Hazard kind) {
        RoadSite s;
        s.id="OBST_"+code;
        s.key=std::move(key);
        s.kind=kind;
        const auto a=at("debris_"+name+"0").position,b=at("debris_"+name+"1").position;
        for (unsigned j=0;j<3;++j) s.centre[j]=(a[j]+b[j])*.5;
        const auto length=std::hypot(b[0]-a[0],b[1]-a[1]);
        if (!(length>1. && length<1000.)) reject("invalid_span");
        s.dx=(b[0]-a[0])/length;
        s.dy=(b[1]-a[1])/length;
        s.half=length*.5;
        s.focus=s.centre;
        if (kind==Hazard::rockfall) s.fall.emplace().ends={a,b};
        if (kind==Hazard::construction) {
            s.rollers={at("pos_work_bb0"),at("pos_work_bb1")};
            s.focus=s.rollers.back().position;
        }
        events.sites.push_back(std::move(s));
    };
    const auto falls=[&](const std::string& module,const std::string& stem) {
        for (int j=1;j<=3;++j) {
            const auto n=std::to_string(j);
            span(module+"_"+n,"Fall"+module+n+"Key",stem+n,Hazard::rockfall);
        }
    };
    falls("AB","ab");
    span("AB_4","FallABDA1Key","abda1",Hazard::rockfall);
    span("AB_5","FallABDA2Key","abda2",Hazard::rockfall);
    falls("AC","ac");
    span("AW_1","FloodAWKey","aw1",Hazard::flood);
    span("AX_1","FloodAX1Key","ax1",Hazard::flood);
    span("AX_2","FloodAX2Key","ax2",Hazard::flood);
    span("BB_1","K_CLOSE_BB0","BB",Hazard::construction);
    for (bool left:{true,false}) {
        RoadSite s;
        s.id=left ? "OBST_BD_1" : "OBST_BD_2";
        s.key=left ? "CLOSE_BD_L" : "CLOSE_BD_R";
        if (left) s.other_key="CLOSE_BD_L_BE";
        s.kind=Hazard::lane;
        s.centre=at("debris_BD").position;
        const auto unit=at(left ? "pos_work_bd1" : "pos_work_bd0");
        s.rollers.push_back(unit);
        s.focus=unit.position;
        s.dx=std::cos(unit.yaw);
        s.dy=std::sin(unit.yaw);
        s.half=0.;
        events.sites.push_back(std::move(s));
    }
    falls("DA","da");
}

void WorkReader::visit(const formats::B3d& scene,const std::string& path,std::set<std::size_t>& conditional) {
    const auto visit_node=[&](const auto& recurse,const B3dNode& n)->void {
        if (n.kind==21 && !n.name.empty()) {
            const bool ref=n.name.compare(0,6,"refer_")==0;
            const auto name=ref ? n.name.substr(6) : n.name;
            for (auto& site:events.sites) {
                if (name.empty() || (site.key!=name && site.other_key!=name)) continue;
                if (n.action!=2 || n.argument>1 || (!ref && !seen.insert(name).second))
                    throw base::Diagnostic{path,n.offset,"road_events","invalid_selector"};
                if (site.kind==Hazard::flood) break;
                for (const auto& child:n.children) {
                    if (child.frame>1) reject("invalid_child_frame");
                    if (site.fall) collect_slide(child,scene,site.fall->frames[child.frame]);
                    else if (child.frame==1) actors(child,scene,site,conditional);
                }
                break;
            }
        }
        for (const auto& child:n.children) recurse(recurse,child);
    };
    for (const auto& r:scene.roots) visit_node(visit_node,r);
}

void WorkReader::finish() {
    for (auto& site:events.sites) {
        if (!seen.count(site.key) || (!site.other_key.empty() && !seen.count(site.other_key)))
            reject("missing_selector");
        if (site.fall) {
            const auto& frames=site.fall->frames;
            if (frames[0].rock.empty() || frames[1].rock.empty() ||
                frames[0].road.empty()!=frames[1].road.empty()) reject("missing_slide_mesh");
        }
        if (site.kind==Hazard::lane) {
            if (site.signs.size()!=1 || site.walls.empty()) reject("incomplete_lane");
            for (const auto& w:site.walls) for (const auto& p:{w.a,w.b}) {
                const double x=p[0]-site.centre[0],y=p[1]-site.centre[1];
                site.half=std::max(site.half,std::abs(x*site.dx+y*site.dy));
            }
            if (!(site.half>=5. && site.half<40.)) reject("invalid_rail");
        }
        if (site.kind==Hazard::construction && (site.signs.size()!=2 || site.workers.size()!=2 ||
            site.welds.size()!=2 || site.walls.empty())) reject("incomplete_worksite");
    }
}
} // namespace reht2::assets
