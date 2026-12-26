#include <reht2/assets/roam.hpp>
#include <reht2/assets/terrain.hpp>
#include <reht2/assets/detail/access.hpp>
#include <reht2/assets/detail/water.hpp>
#include <reht2/assets/detail/geometry.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace reht2::assets {
namespace {
using namespace model;
using formats::B3dNode;

template<class T>T checked(base::Result<T> result) {
    if (auto* problem=std::get_if<base::Diagnostic>(&result)) throw *problem;
    return std::get<T>(std::move(result));
}
[[noreturn]] void reject(const std::string& path,const char* why) {
    throw base::Diagnostic{path,0,"world",why};
}
std::string district(const std::string& name) {
    if (name.size()<7 || name.size()>32 || name.compare(0,5,"room_") ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=name.npos)
        reject(name,"invalid_room");
    const auto key="env/"+name.substr(5,2);
    if (!valid_library(key)) reject(name,"invalid_region");
    return key;
}
unsigned room_id(const Library& lib,const std::string& name) {
    const auto i=lib.roots.find(name);
    if (i==lib.roots.end() || i->second>=65536 || lib.model.roots.at(i->second).kind!=19)
        reject(name,"missing_room");
    return ((1u+26u*unsigned(name[5]-'a')+unsigned(name[6]-'a'))<<16)+static_cast<unsigned>(i->second);
}
void links(const B3dNode& n,RoadCell& cell) {
    if (n.kind==30) {
        auto key=n.references[0];
        const auto sep=key.find(':');
        if (sep!=key.npos) {
            if (sep!=2 || key.size()<sep+8 || key.substr(0,2)!=key.substr(sep+6,2)) reject(cell.name,"portal_region");
            key=key.substr(sep+1);
        }
        district(key);
        const auto& v=n.space;
        if (cell.exits.size()>=16) reject(cell.name,"too_many_portals");
        cell.exits.push_back({key,{v[4],v[5],v[6]},{v[7],v[8],v[9]},0});
    }
    for (const auto& child:n.children) links(child,cell);
}
void collision(const Library& lib,const Library& common,const B3dNode& n,const Selection& s,
               RoadCell& cell,bool deck,bool obstacle=false,const geometry::Transform& space={},bool instance=false) {
    const auto& file=lib.model;
    const auto point=[&](const formats::B3d::Position& p){
        auto v=space.apply({p,{}},{}).position;
        return RoadPoint{v[0],v[1],v[2]};
    };
    if (n.kind==18) {
        // Collision templates share the basis used to place the visible object.
        // The shipping hit libraries have exactly one level of indirection.
        if (instance || cell.instances>=128) reject(cell.name,"nested_hit_template");
        auto basis=lib.spaces.find(n.references[0]);
        if (basis==lib.spaces.end()) reject(cell.name,"missing_hit_basis");
        const auto& key=n.references[1];
        const auto& target=lib.roots.count(key) ? lib : common;
        auto found=target.roots.find(key);
        if (found==target.roots.end()) reject(cell.name,"missing_hit_template");
        ++cell.instances;
        collision(target,common,target.model.roots.at(found->second),s,cell,deck,obstacle,
                  space.compose(basis->second),true);
        return;
    }
    if (n.kind==12 && n.action==1) {
        if (n.space[0]!=0 || n.space[1]!=0 || n.space[2]!=1) reject(cell.name,"unsupported_plane");
        cell.levels.push_back(-n.space[3]);
        cell.level_material.push_back(n.argument);
    }
    if (n.kind==20) for (auto k=n.first_wall;k<n.first_wall+n.wall_count;++k) {
        const auto& line=file.barriers.at(k);
        cell.walls.push_back({point(line[0]),point(line[1])});
    }
    if (n.kind==23) for (auto k=n.first_face;k<n.first_face+n.face_count;++k) {
        const auto& f=file.pavement.at(k);
        if (n.action==1) {
            cell.faces.push_back({point(f[0]),point(f[1]),point(f[2])});
            cell.material.push_back(n.argument);
            if (instance) ++cell.instance_faces;
        } else if (deck && !instance && !obstacle && !n.action &&
                   f[0][2]==f[1][2] && f[1][2]==f[2][2]) {
            // Some forecourts have a flat, untyped backing polygon. Keep it
            // below typed pavement in the contact priority order.
            cell.faces.push_back({point(f[0]),point(f[1]),point(f[2])});
            cell.material.push_back(0);
        } else if (obstacle && !n.action) {
            for (unsigned j=0;j<3;++j) cell.walls.push_back({point(f[j]),point(f[(j+1)%3])});
        }
    }
    if (n.kind==21) {
        auto i=s.keys.find(n.name);
        const auto branch=i!=s.keys.end() ? i->second : n.argument;
        for (const auto& child:n.children) if (child.frame==branch)
            collision(lib,common,child,s,cell,deck,obstacle || (branch && !n.name.compare(0,10,"refer_Fall")),space,instance);
    } else for (const auto& child:n.children) collision(lib,common,child,s,cell,deck,obstacle,space,instance);
}
void guide(const formats::Room& room,RoadCell& cell) {
    // When the terrain generator is external, keep the surveyed road usable.
    // These marked strips never replace measured contact faces or water.
    for (const auto& s:room.segments) {
        if (s.points.size()<2) continue;
        const auto steps=s.points.size()>4 ? s.points.size()-1 : s.points.size()==2 ? 1u : 16u;
        auto half=[&](double t){return std::clamp((s.width[0]*(1-t)+s.width[1]*t)*.5,2.,24.);};
        auto l=lane(s,0,-half(0)),r=lane(s,0,half(0));
        for (std::size_t j=1;j<=steps;++j) {
            const auto t=double(j)/double(steps);
            auto u=lane(s,t,-half(t)),v=lane(s,t,half(t));
            cell.faces.push_back({l,r,v}); cell.faces.push_back({l,v,u});
            cell.material.insert(cell.material.end(),2,1);
            cell.guide_surface=true;
            l=u; r=v;
        }
    }
}
} // namespace

std::string event_key(unsigned code) {
    constexpr const char* names[]={"","FallAB1Key","FallAB2Key","FallAB3Key","FallABDA1Key","FallABDA2Key",
        "FallAC1Key","FallAC2Key","FallAC3Key","FloodAWKey","FloodAX1Key","FloodAX2Key",
        "K_CLOSE_BB0","CLOSE_BD_L","CLOSE_BD_R","FallDA1Key","FallDA2Key","FallDA3Key"};
    return code && code<=17 ? std::string("refer_")+names[code] : "";
}
Selection appearance(const TripState& state,unsigned level,unsigned minimum) {
    Selection s;
    s.level=level; s.damage=minimum;
    constexpr const char* labels[]={"FL","FC","FR","L","R","BL","BC","BR"};
    unsigned highest=minimum;
    for (unsigned i=0;i<8;++i) {
        if (state.dents[i]<=minimum) continue;
        highest=std::max(highest,state.dents[i]);
        s.keys[std::string("refer_Damage")+labels[i]+"Key"]=state.dents[i];
    }
    if (highest>minimum) s.keys["refer_Damage1Key"]=highest;
    return s;
}

WorldStream::WorldStream(const ports::IReadStore& source,const Catalog& catalog):source_(source),catalog_(catalog) {
    for (const auto& map:catalog_.maps) for (auto& room:map.way.rooms)
        ways_.emplace(room.name,&room);
}
WorldStream::Module& WorldStream::get(const std::string& key,unsigned q) {
    auto found=cache_.find(key);
    if (found!=cache_.end() && found->second->pack.quality==q) {
        found->second->used=true;
        return *found->second;
    }
    const bool common=key=="common/common";
    auto m=std::make_unique<Module>();
    {
        const auto path=key+".b3d";
        auto f=source_.open(path);
        ports::ByteBuffer data;
        if (!f || ports::read_all(*f,8*1024*1024,data)!=ports::IoError::none) reject(path,"cannot_read");
        m->book=checked(index_library(path,checked(formats::parse_world(path,{data.data(),data.size()}))));
    }
    m->pack=checked(load_package(source_,key,q));
    m->src=std::make_unique<Source>(m->book,m->pack,common ? 4*1024*1024 : 2*1024*1024);
    m->used=true;
    ++reads_;
    if (found!=cache_.end()) ++drops_;
    auto& result=cache_[key];
    result=std::move(m);
    return *result;
}

base::Result<WorldFrame> WorldStream::load(const std::string& name,WorldOptions options) {
    try {
        if (!options.hops || options.hops>2 || options.quality>2 || options.level>2 || options.event>17)
            reject(name,"invalid_profile");
        for (auto& entry:cache_) entry.second->used=false;
        WorldFrame out;
        auto road=std::make_shared<RoadWindow>();
        Selection pick;
        pick.night=options.night; pick.level=options.level;
        if (options.event) {
            pick.keys[event_key(options.event)]=1;
            if (options.event==13) pick.keys["refer_CLOSE_BD_L_BE"]=1;
        }
        std::map<std::string,std::vector<std::string>> batches;
        std::vector<std::pair<std::string,unsigned>> todo{{name,0}};
        std::set<std::string> seen{name};
        for (std::size_t i=0;i<todo.size();++i) {
            auto [key,depth]=todo[i];
            const auto code=district(key);
            auto& module=get(code,options.quality);
            const auto& lib=module.book;
            auto& cell=road->cells.emplace_back();
            cell.id=room_id(lib,key);
            const auto& root=lib.model.roots.at(lib.roots.at(key));
            cell.name=key;
            RoadAccess zone;
            detail::access(root,zone,key);
            cell.entry=zone.marker;
            cell.tunnel=zone.tunnel;
            detail::WaterReader reader{key,{}};
            for (const auto& child:root.children) reader.visit(child,0);
            cell.water_profile=!reader.zones.empty();
            for (auto& clip:reader.zones) {
                auto selected=pick.keys.find(clip.selector);
                if (!clip.selector.empty() && clip.frame!=(selected==pick.keys.end() ? 0u : selected->second)) continue;
                clip.selector.clear();
                cell.water.push_back(std::move(clip));
            }
            links(root,cell);
            for (auto& link:cell.exits) {
                if (depth==options.hops) continue;
                if (seen.insert(link.destination).second) todo.emplace_back(link.destination,depth+1);
                if (todo.size()>24) reject(name,"room_budget");
            }
            const auto& common=get("common/common",options.quality).book;
            for (std::string prefix:{"hit_road_","hit_obj_"}) {
                auto k=lib.roots.find(prefix+key.substr(5));
                if (k!=lib.roots.end()) {
                    const auto& tree=lib.model.roots.at(k->second);
                    for (const auto& n:tree.children) if (n.kind==40 && n.references[0]=="$$CollisionOfTerrain") {
                        if (cell.terrain || !ways_.count(key)) reject(key,"invalid_terrain");
                        if (!module.terrain) module.terrain=checked(terrain(source_));
                        cell.terrain=module.terrain;
                    }
                    collision(lib,common,tree,pick,cell,prefix=="hit_road_");
                    cell.collision_roots|=prefix=="hit_road_" ? 1u : 2u;
                }
            }
            if (!cell.terrain && ways_.count(key) && cell.levels.empty() &&
                cell.faces.size()==cell.instance_faces)
                guide(*ways_.at(key),cell);
            batches[code].push_back(key);
            if (!i && !cell.exits.empty()) {
                const auto& a=cell.exits.front().a; const auto& b=cell.exits.front().b;
                pick.origin={float((a.x+b.x)*.5),float((a.y+b.y)*.5),0};
            }
        }
        if (road->bytes()>16*1024*1024 || batches.size()>6) reject(name,"window_budget");
        for (auto& cell:road->cells) for (auto& link:cell.exits)
            for (const auto& peer:road->cells) if (peer.name==link.destination) link.target=peer.id;
        const auto* objects=get("common/common",options.quality).src.get();
        for (auto i=cache_.begin();i!=cache_.end();) {
            if (!i->second->used) { i=cache_.erase(i); ++drops_; }
            else ++i;
        }
        out.view.origin=pick.origin;
        std::map<unsigned,unsigned> shared;
        std::size_t bytes=0;
        for (auto& [code,rooms]:batches) {
            pick.rooms=rooms;
            auto baked=bake(*cache_.at(code)->src,pick,objects);
            if (auto* error=std::get_if<base::Diagnostic>(&baked)) {
                if (error->field=="geometry" && error->reason=="empty") continue;
                throw *error;
            }
            auto& visual=std::get<VisualModel>(baked);
            out.unresolved+=unsigned(visual.unresolved);
            out.switches+=unsigned(visual.switches);
            out.triangles+=visual.triangles;
            if (out.unresolved || out.triangles>400000) reject(name,"incomplete_mesh");
            std::vector<unsigned> indices;
            for (std::size_t i=0;i<visual.scene.materials.size();++i) {
                auto& material=visual.scene.materials[i];
                auto id=unsigned(out.view.materials.size());
                if (visual.shared_material[i]) {
                    auto r=shared.emplace(material.slot,id);
                    if (!r.second) { indices.push_back(r.first->second); continue; }
                }
                bytes+=material.rgba.size();
                if (bytes>64*1024*1024) reject(name,"texture_budget");
                indices.push_back(id);
                out.view.materials.push_back(std::move(material));
            }
            for (auto& mesh:visual.scene.meshes) {
                mesh.material=indices.at(mesh.material);
                out.view.meshes.push_back(std::move(mesh));
            }
        }
        for (const auto& room:road->cells) if (room.terrain) {
            std::optional<double> water;
            if (room.water.size()==1 && !room.water.front().bound) water=room.water.front().level;
            out.triangles+=append_terrain(out.view,*room.terrain,*ways_.at(room.name),water);
            bytes+=out.view.materials[out.view.materials.size()-(water ? 2 : 1)].rgba.size();
            if (out.triangles>400000 || bytes>64*1024*1024) reject(name,"terrain_budget");
        }
        if (!out.triangles) reject(name,"empty_window");
        out.modules=unsigned(batches.size());
        out.road=std::move(road);
        return out;
    } catch (const base::Diagnostic& d) {
        for (auto i=cache_.begin();i!=cache_.end();) {
            if (i->second->used) { i=cache_.erase(i); ++drops_; }
            else ++i;
        }
        return d;
    }
}
} // namespace reht2::assets
