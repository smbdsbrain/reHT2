#include <reht2/assets/detail/water.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/detail/access.hpp>
#include <reht2/assets/roadworks.hpp>
#include <reht2/formats/scene.hpp>

#include <cmath>
#include <set>

namespace reht2::assets {
namespace {
using formats::B3dNode;

// Type 23 stores a material on the whole group of polygons. Gravel
// reserves the first two parameters for debris.
void floor_faces(const formats::B3d& file,const B3dNode& node,std::vector<model::RoadFace>& out) {
    if (node.kind==23 && node.action==1) {
        model::Ground g;
        g.kind=node.argument;
        const unsigned p=g.kind==8 ? 2 : 0;
        if ((g.kind==8 && node.parameters==4) ||
            ((g.kind==1 || g.kind==5) && node.parameters>=2) ||
            (g.kind>=2 && g.kind<=11 && g.kind!=8 && node.parameters==2)) {
            g.custom=true;
            g.coefficient=node.space[p];
            g.resistance=node.space[p+1];
        }
        for (auto k=node.first_face;k<node.first_face+node.face_count;++k)
            out.push_back({file.pavement[k],g});
    }
    for (const auto& child:node.children) floor_faces(file,child,out);
}

bool camera(const B3dNode& group,model::SpeedCamera& sensor) {
    if (group.kind!=5 || group.children.size()!=1) return false;
    const auto& plane=group.children.front();
    if (plane.kind!=9 || plane.children.size()!=2 || plane.negative_only) return false;
    const auto& after=plane.children.front();
    const auto& before=plane.children.back();
    const auto branch=[](const auto& clip) {
        return clip.kind==9 && !clip.negative_only && clip.children.size()==1 &&
               clip.children.front().kind==13 && clip.children.front().action==30;
    };
    if (!branch(before) || !branch(after)) return false;
    const auto& sensor_action=after.children.front();
    const auto& warning=before.children.front();
    const auto& p=plane.space;
    const auto& data=sensor_action.radar;
    if (warning.argument!=UINT32_MAX || sensor_action.argument==UINT32_MAX ||
        warning.radar!=data || !(data[0]>5 && data[0]<=360) || p[2]!=0 ||
        std::abs(std::hypot(p[0],p[1])-1.)>1e-5) return false;
    for (unsigned i=0;i<3;++i)
        if (p[i]!=data[i+1] || before.space[i]!=p[i] || after.space[i]!=-p[i]) return false;
    sensor.id=sensor_action.argument;
    sensor.threshold_kmh=data[0];
    sensor.nx=p[0];
    sensor.ny=p[1];
    sensor.offset=p[3];
    sensor.warning_m=before.space[3]-sensor.offset;
    sensor.active_m=after.space[3]+sensor.offset;
    return sensor.warning_m>0 && sensor.warning_m<=200 && sensor.active_m>0 && sensor.active_m<=200;
}

void find_cameras(const B3dNode& n,const std::string& path,const model::Itinerary& route,
                  const std::string& room,std::vector<model::SpeedCamera>& result) {
    if (n.name=="RadarEvents") {
        model::SpeedCamera sensor{};
        if (!camera(n,sensor)) throw base::Diagnostic{path,n.offset,"radar","invalid_zone"};
        std::uint32_t previous=0;
        for (const auto& leg:route.legs) {
            if (leg.room==room) {
                if (result.size()>=256) throw base::Diagnostic{path,n.offset,"radar","limit_exceeded"};
                sensor.begin_mm=previous;
                sensor.end_mm=leg.end_mm;
                if (!result.empty() && result.back().id==sensor.id && result.back().end_mm==previous)
                    result.back().end_mm=leg.end_mm;
                else result.push_back(sensor);
            }
            previous=leg.end_mm;
        }
    } else for (const auto& child:n.children) find_cameras(child,path,route,room,result);
}

// In an event tree a 9-node can also be a list of independent clips.
// Validate the actual shape before assigning the sign of a branch.
struct JunctionReader {
    const std::string& path;
    std::array<const B3dNode*,7> planes{};
    model::TrafficSignals::Junction arms{};
    unsigned seen=0;

    [[noreturn]] void reject(const B3dNode& n) const {
        throw base::Diagnostic{path,n.offset,"signal","invalid_zone"};
    }

    model::SignalPlane plane(const B3dNode& node) const {
        const auto& p=node.space;
        if (p[2]!=0 || !(std::hypot(p[0],p[1])>1e-6)) reject(node);
        return {p[0],p[1],p[2],p[3]};
    }

    void visit(const B3dNode& n,unsigned depth) {
        if (n.kind==13 && n.action==29) {
            if (depth!=planes.size()) reject(n);
            constexpr unsigned sizes[]={1,1,1,4,1,1,2};
            for (unsigned i=0;i<planes.size();++i) {
                const auto& p=*planes[i];
                if (p.kind!=9 || p.negative_only || p.children.size()!=sizes[i]) reject(p);
            }
            const auto& split=*planes.back();
            const auto& inside=split.children[0];
            const auto& approach=split.children[1];
            if (inside.kind!=13 || inside.action!=29 || approach.kind!=13 || approach.action!=29 ||
                approach.argument>=40 || inside.argument!=40+approach.argument%10 ||
                split.space[0]!=approach.space[0] || split.space[1]!=approach.space[1]) reject(split);
            if (&n==&inside) return;
            const auto index=approach.argument/10;
            if ((seen & (1u<<index)) || (seen && arms[0].code%10!=approach.argument%10)) reject(n);
            if (!seen) arms[0].code=approach.argument%10;
            seen|=1u<<index;
            auto& arm=arms[index];
            arm.code=approach.argument;
            arm.line=plane(split);
            arm.distance=plane(approach);
            if (std::abs(std::hypot(arm.line.x,arm.line.y)-1.)>1e-5) reject(n);
            for (unsigned i=0;i<arm.bounds.size();++i) arm.bounds[i]=plane(*planes[i]);
            return;
        }
        if (depth<planes.size()) planes[depth]=&n;
        for (const auto& child:n.children) visit(child,depth+1);
    }
};
} // namespace

base::Result<std::vector<model::Fence>> route_fences(
    const ports::IReadStore& source, const Catalog& catalog, const model::Itinerary& route,
    std::vector<model::SpeedCamera>* cameras,const std::vector<std::string>& extra_rooms,model::TrafficSignals* signals,
    model::RoadWater* water,model::RoadEvents* events,std::vector<model::RoadFace>* surfaces,model::AccessMap* access) {
    model::AccessMap gates;
    std::vector<model::RoadFace> ground;
    WorkReader works;
    if (events) {
        try { works.read(catalog); }
        catch (const base::Diagnostic& error) { return error; }
    }
    model::RoadWater levels;
    model::TrafficSignals lights;
    std::vector<model::SpeedCamera> collected;
    std::set<std::string> required(extra_rooms.begin(),extra_rooms.end());
    for (const auto& leg:route.legs) required.insert(leg.room);
    std::vector<model::Fence> fences;
    for (const auto& map:catalog.maps) {
        std::set<std::string> rooms;
        for (const auto& room:map.way.rooms) {
            if (!required.count(room.name)) continue;
            if (room.name.compare(0,5,"room_")!=0)
                return base::Diagnostic{map.path,0,"fence","unsupported_room"};
            rooms.insert(room.name.substr(5));
        }
        if (rooms.empty()) continue;
        const auto path=map.path.substr(0,map.path.size()-4)+".b3d";
        const auto file=source.open(path);
        ports::ByteBuffer bytes;
        if (!file || ports::read_all(*file,8*1024*1024,bytes)!=ports::IoError::none)
            return base::Diagnostic{path,0,"fence","unreadable_scene"};
        auto parsed=formats::parse_barriers(path,{bytes.data(),bytes.size()},rooms,surfaces!=nullptr);
        if (auto* error=std::get_if<base::Diagnostic>(&parsed)) return *error;
        const auto& scene=std::get<formats::B3d>(parsed);
        if (surfaces) for (const auto& root:scene.roots) {
            if (root.name.compare(0,9,"hit_road_")==0 && rooms.count(root.name.substr(9)))
                floor_faces(scene,root,ground);
            if (ground.size()>500000) return base::Diagnostic{path,root.offset,"surface","limit"};
        }
        std::set<std::size_t> conditional;
        if (events) {
            try { works.visit(scene,path,conditional); }
            catch (const base::Diagnostic& error) { return error; }
        }
        if (cameras || signals || water || access) {
            try {
                for (const auto& root:scene.roots) {
                    if (root.kind!=19) continue;
                    if (access) {
                        model::RoadAccess value;
                        detail::access(root,value,root.name);
                        if ((value.marker || value.tunnel) && !gates.emplace(root.name,value).second)
                            throw base::Diagnostic{path,root.offset,"entry","duplicate_room"};
                    }
                    if (water) {
                        detail::WaterReader reader{path,{}};
                        for (const auto& child:root.children) reader.visit(child,0);
                        if (!reader.zones.empty() && (levels.rooms.size()>=2048 ||
                            !levels.rooms.emplace(root.name,std::move(reader.zones)).second))
                            throw base::Diagnostic{path,root.offset,"water","duplicate_room"};
                    }
                    if (!required.count(root.name)) continue;
                    if (cameras) find_cameras(root,path,route,root.name,collected);
                    if (signals) {
                        JunctionReader reader{path};
                        for (const auto& child:root.children) reader.visit(child,0);
                        if (reader.seen && (reader.seen!=15 || lights.rooms.size()>=2048 ||
                            !lights.rooms.emplace(root.name,reader.arms).second)) reader.reject(root);
                    }
                }
            } catch (const base::Diagnostic& error) { return error; }
        }
        const auto& walls=scene.barriers;
        if (walls.size()+fences.size()>100000)
            return base::Diagnostic{path,0,"fence","limit_exceeded"};
        for (std::size_t i=0;i<walls.size();++i) {
            if (conditional.count(i)) continue;
            const auto& wall=walls[i];
            const auto& a=wall[0];
            const auto& b=wall[1];
            if (a[0]!=b[0] || a[1]!=b[1])
                fences.push_back({{a[0],a[1],a[2]},{b[0],b[1],b[2]}});
        }
    }
    if (events) {
        try { works.finish(); }
        catch (const base::Diagnostic& error) { return error; }
        *events=std::move(works.events);
    }
    if (access) *access=std::move(gates);
    if (surfaces) *surfaces=std::move(ground);
    if (water) water->rooms=std::move(levels.rooms);
    if (signals) signals->rooms=std::move(lights.rooms);
    if (cameras) *cameras=std::move(collected);
    return fences;
}
} // namespace reht2::assets
