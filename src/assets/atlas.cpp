#include <reht2/assets/atlas.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/formats/tech.hpp>
#include <reht2/assets/detail/geometry.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <tuple>

namespace reht2::assets {
namespace {
using geometry::Transform;
using formats::B3dNode;
using model::VisualModel;
using model::Vec3;

template<class T>T checked(base::Result<T> result) {
    if (auto* problem=std::get_if<base::Diagnostic>(&result)) throw *problem;
    return std::get<T>(std::move(result));
}
ports::ByteBuffer bytes(const ports::IReadStore& source,const std::string& path,std::size_t mb) {
    auto file=source.open(path);
    ports::ByteBuffer result;
    if (!file || ports::read_all(*file,mb*1024*1024,result)!=ports::IoError::none)
        throw base::Diagnostic{path,0,"file","missing_or_too_large"};
    return result;
}
bool map_key(std::string_view key) {
    return key.size()==6 && key.substr(0,4)=="env/" && key.substr(4).find_first_not_of("abcdefghijklmnopqrstuvwxyz")==key.npos;
}
void index(Library& book,const B3dNode& n) {
    ++book.nodes;
    if (n.kind==18) ++book.links;
    if (n.kind==24 && !n.name.empty()) book.spaces.emplace(n.name,n.space);
    for (auto& t:n.triangles) {
        if (t.material>=book.uses.size()) throw base::Diagnostic{book.path,n.offset,"material","index"};
        ++book.uses[t.material];
        ++book.faces;
    }
    for (const auto& child:n.children) index(book,child);
}

struct Batch {
    bool shared;
    unsigned slot,part,states;
    bool operator<(const Batch& b) const noexcept {
        return std::tie(shared,slot,part,states)<std::tie(b.shared,b.slot,b.part,b.states);
    }
};
unsigned attachment(std::string_view name,unsigned parent) {
    const auto ends=[&](std::string_view title) {
        return name.size()>=title.size() && name.substr(name.size()-title.size())==title;
    };
    if (ends("RuleSpace")) return VisualModel::steering;
    if (ends("SpeedSpace")) return VisualModel::speed;
    if (ends("TachoSpace")) return VisualModel::tachometer;
    if (ends("FuelArrowSpace")) return VisualModel::fuel;
    if (ends("W0Space")) return VisualModel::blade;
    if (ends("W1Space")) return VisualModel::blade+1;
    if (ends("W2Space")) return VisualModel::blade+2;
    const auto at=name.rfind("Wheel");
    if (at==name.npos || at+11!=name.size() || name.substr(at+6)!="Space") return parent;
    const auto digit=name[at+5];
    return digit>='0' && digit<='7' ? unsigned(digit-'0') : parent;
}

// The first 444 opens frame 1. StopLight is in frame 1, TailLight in
// frame 2 of StopFara. Zero leaves those meshes out of the command list.
std::optional<unsigned> light_frame(std::string_view key,unsigned state) {
    using V=VisualModel;
    const bool running=state&V::running;
    if (key=="StopFaraKeyR" || key=="StopFaraKeyL")
        return (state&V::brake) ? 1u : running ? 2u : 0u;
    if (key=="BackFaraKeyR" || key=="BackFaraKeyL") return unsigned(bool(state&V::reverse));
    if (key=="refer_SizeLightKey" || key=="refer_HeadLightKey") return unsigned(running);
    return std::nullopt;
}

class Builder {
    const Source& local;
    const Source* shared;
    const Selection& pick;
    VisualModel out;
    std::map<Batch,std::vector<model::Vertex>> batches;
    std::size_t remaining=250000;
    std::vector<const B3dNode*> stack;
    const B3dNode* find(const Source& src,const std::string& key) const {
        auto i=src.library.roots.find(key);
        return i==src.library.roots.end() ? nullptr : &src.library.model.roots.at(i->second);
    }
    unsigned select(const B3dNode& node,const Transform& t) const {
        if (node.kind==10) {
            double d=pick.distance;
            if (pick.eye) {
                const auto p=t.apply({{node.space[0],node.space[1],node.space[2]},{}},{}).position;
                d=std::hypot(p[0]-(*pick.eye)[0],p[1]-(*pick.eye)[1],p[2]-(*pick.eye)[2]);
            }
            return node.space[3]>0 && d>node.space[3] ? 1u : 0u;
        }
        const std::string_view name=node.name;
        auto frame=node.argument;
        if (auto override_key=pick.keys.find(node.name);override_key!=pick.keys.end()) frame=override_key->second;
        else if (name=="refer_GeometryKey") frame=pick.level;
        else if (name=="refer_TextureSizeKey") frame=local.package.quality;
        else if (name.substr(0,12)=="refer_Damage") frame=pick.damage;
        else if (name.substr(0,18)=="refer_ILLUM_LEVEL_") frame=unsigned(pick.night);
        else if (auto light=light_frame(name,pick.night ? VisualModel::running : 0)) frame=*light;
        return node.action ? std::min(node.action-1,frame) : 0;
    }
    void visit(const Source& src,const B3dNode& node,const Transform& world,unsigned part,bool placed=false,unsigned states=VisualModel::always) {
        if (!remaining || stack.size()>=96 || std::find(stack.begin(),stack.end(),&node)!=stack.end())
            throw base::Diagnostic{src.library.path,node.offset,"instance","limit_or_cycle"};
        --remaining;
        stack.push_back(&node);
        auto local_space=world;
        if (node.kind==24) local_space=world.compose(node.space);
        const auto& space=node.references[0];
        if (space=="$$world" && node.kind==18) local_space=Transform{};
        else if (!space.empty() && (node.kind==18 || (!placed && (node.kind==4 || node.kind==36)))) {
            auto i=src.library.spaces.find(space);
            if (i!=src.library.spaces.end()) {
                local_space=world.compose(i->second);
                part=attachment(space,part);
                if (part!=VisualModel::body) {
                    out.mounted[part]=true;
                    out.hubs[part]=local_space.apply({},pick.origin).position;
                }
            } else if (node.kind==18) ++out.unresolved;
        }
        if (node.kind==18) {
            const auto& key=node.references[1];
            if (auto* object=find(src,key)) {
                ++out.instances;
                visit(src,*object,local_space,part,!space.empty(),states);
            } else if (shared && &src.library!=&shared->library && find(*shared,key)) {
                ++out.shared;
                visit(*shared,*find(*shared,key),local_space,part,!space.empty(),states);
            } else ++out.unresolved;
        }
        if (pick.root=="k50" && node.kind==37 && node.name.rfind("vint",0)==0)
            part=node.name.rfind("vint1",0)==0 ? VisualModel::lower_rotor : VisualModel::upper_rotor;
        for (auto& f:node.triangles) {
            if (++out.triangles>400000) throw base::Diagnostic{src.library.path,node.offset,"mesh","too_many_faces"};
            auto& target=batches[{&src.library!=&local.library,f.material,part,states}];
            for (const auto& c:f.corners) {
                auto p=local_space.apply(c,pick.origin);
                if (out.triangles==1 && target.empty()) out.low=out.high=p.position;
                for (unsigned k=0;k<3;++k) {
                    out.low[k]=std::min(out.low[k],p.position[k]);
                    out.high[k]=std::max(out.high[k],p.position[k]);
                }
                target.push_back(p);
            }
        }
        const bool branch=node.kind==21 || node.kind==10;
        if (branch) ++out.switches;
        const auto frame=branch ? select(node,local_space) : 0;
        const bool lamp=pick.live_lights && node.kind==21 && light_frame(node.name,0).has_value();
        for (const auto& child:node.children) {
            if (lamp) {
                unsigned visible=0;
                for (unsigned i=0;i<8;++i)
                    if (*light_frame(node.name,i)==child.frame) visible|=1u<<i;
                if (states&visible) visit(src,child,local_space,part,false,states&visible);
            } else if (!branch || child.frame==frame) visit(src,child,local_space,part,false,states);
        }
        stack.pop_back();
    }
public:
    Builder(const Source& p,const Selection& s,const Source* common):local(p),shared(common),pick(s) {}
    VisualModel build() {
        auto& scene=out.scene;
        scene.origin=pick.origin;
        if (pick.eye) for (float v:*pick.eye)
            if (!std::isfinite(v)) throw base::Diagnostic{local.library.path,0,"eye","invalid"};
        if (pick.level>2 || pick.paint>5 || pick.damage>4 || !(pick.distance>=0 && pick.distance<=1e7f))
            throw base::Diagnostic{local.library.path,0,"selection","invalid"};
        if (!pick.rooms.empty()) {
            if (!pick.root.empty() || pick.rooms.size()>32)
                throw base::Diagnostic{local.library.path,0,"selection","invalid_rooms"};
            std::set<std::string> seen;
            for (const auto& name:pick.rooms) {
                const auto* start=find(local,name);
                if (!start || start->kind!=19 || !seen.insert(name).second)
                    throw base::Diagnostic{local.library.path,0,"room","invalid"};
                visit(local,*start,{},VisualModel::body);
            }
        } else if (pick.root.empty()) {
            for (auto& root:local.library.model.roots) if (root.kind==19) visit(local,root,{},VisualModel::body);
        } else {
            auto* start=find(local,pick.root);
            if (!start) throw base::Diagnostic{local.library.path,0,"root","missing"};
            visit(local,*start,{},VisualModel::body);
        }
        if (pick.root=="k50") for (auto part:{VisualModel::lower_rotor,VisualModel::upper_rotor}) {
            auto low=out.high,high=out.low;
            for (const auto& pair:batches) if (pair.first.part==part) for (const auto& vertex:pair.second) {
                out.mounted[part]=true;
                for (unsigned k=0;k<3;++k) {
                    low[k]=std::min(low[k],vertex.position[k]);
                    high[k]=std::max(high[k],vertex.position[k]);
                }
            }
            for (unsigned k=0;k<3;++k) out.hubs[part][k]=.5f*(low[k]+high[k]);
        }
        if (!out.triangles) throw base::Diagnostic{local.library.path,0,"geometry","empty"};
        std::size_t budget=64*1024*1024;
        std::map<std::pair<bool,unsigned>,unsigned> materials;
        for (auto& [batch,vertices]:batches) {
            const auto& src=batch.shared ? *shared : local;
            const auto slot=pick.paint ? checked(paint_slot(src.package.res,batch.slot,pick.paint)) : batch.slot;
            const auto key=std::make_pair(batch.shared,slot);
            auto it=materials.emplace(key,static_cast<unsigned>(scene.materials.size()));
            if (it.second) {
                auto m=checked(src.decode(slot));
                if (m.rgba.size()>budget) throw base::Diagnostic{src.package.path,0,"materials","budget"};
                budget-=m.rgba.size();
                out.shared_material.push_back(batch.shared);
                scene.materials.push_back(std::move(m));
            }
            std::vector<std::uint32_t> indices(vertices.size());
            std::iota(indices.begin(),indices.end(),0u);
            auto meshes=checked(split_mesh(vertices,indices,it.first->second));
            for (auto& mesh:meshes) {
                scene.meshes.push_back(std::move(mesh));
                out.attachment.push_back(batch.part);
                out.states.push_back(batch.states);
            }
        }
        return std::move(out);
    }
};
} // namespace

unsigned fleet_level(double metres,unsigned previous) noexcept {
    // A small dead band avoids rebuilding a model every frame near a cut.
    if (metres<(previous==0 ? 50. : previous<3 ? 40. : 45.)) return 0;
    if (metres<(previous==2 ? 100. : previous<2 ? 120. : 110.)) return 1;
    return 2;
}

bool valid_library(std::string_view key) noexcept {
    return map_key(key) || key=="menv/dr" || key=="mtb/tb" || key=="mtr/tr" ||
           key=="common/common" || key=="common/trucks" || key=="common/cabines";
}
base::Result<Library> index_library(std::string path,formats::B3d tree) {
    Library book;
    book.path=std::move(path);
    book.model=std::move(tree);
    book.uses.resize(book.model.materials.size());
    try {
        for (std::size_t i=0;i<book.model.roots.size();++i) {
            const auto& n=book.model.roots[i];
            if (!n.name.empty() && n.kind!=24 && !book.roots.emplace(n.name,i).second)
                return base::Diagnostic{book.path,n.offset,"definition","duplicate"};
            index(book,n);
        }
        return book;
    } catch (const base::Diagnostic& error) { return error; }
}

base::Result<Library> load_library(const ports::IReadStore& source,const std::string& key) {
    if (!valid_library(key)) return base::Diagnostic{key,0,"library","invalid_key"};
    const auto path=key+".b3d";
    try {
        const auto data=bytes(source,path,32);
        return index_library(path,checked(formats::parse_visual(path,{data.data(),data.size()})));
    } catch (const base::Diagnostic& error) { return error; }
}
base::Result<Package> load_package(const ports::IReadStore& source,const std::string& key,unsigned quality) {
    const bool menu=key=="load" || key=="common/esc15" || key=="common/esc16" ||
                    key=="common/ind15" || key=="common/ind16";
    if ((!menu && !valid_library(key)) || quality>(menu ? 0u : key=="common/trucks" ? 3u : 2u))
        return base::Diagnostic{key,0,"quality","invalid_package"};
    const auto base=key+(quality ? std::to_string(quality) : std::string{});
    Package pack;
    pack.quality=quality;
    pack.path=base+".res";
    try {
        pack.bytes=bytes(source,pack.path,64);
        const base::ByteView view{pack.bytes.data(),pack.bytes.size()};
        pack.res=checked(menu ? formats::parse_package(pack.path,view) : formats::parse_res(pack.path,view));
        if (key=="load" || (key.substr(0,7)=="common/" && !menu)) {
            const auto layout=bytes(source,base+".ovl",1);
            pack.overlay=checked(formats::parse_overlay(base+".ovl",{layout.data(),layout.size()},pack.res));
        }
        return pack;
    } catch (const base::Diagnostic& error) { return error; }
}

base::Result<model::Material> Source::decode(std::size_t slot) const {
    if (const auto i=cache_.find(slot);i!=cache_.end()) return i->second;
    auto result=material_at(*this,slot);
    auto* material=std::get_if<model::Material>(&result);
    if (material && material->rgba.size()<=free_) {
        free_-=material->rgba.size();
        cache_.emplace(slot,*material);
    }
    return result;
}

base::Result<VisualModel> bake(const Source& src,const Selection& selection,const Source* shared) {
    try { return Builder(src,selection,shared).build(); }
    catch (const base::Diagnostic& error) { return error; }
}
base::Result<VisualModel> load_visual(const ports::IReadStore& source,const std::string& key,
                                      unsigned quality,const Selection& selection) {
    try {
        const auto book=checked(load_library(source,key));
        const auto pack=checked(load_package(source,key,quality));
        auto result=bake({book,pack},selection);
        auto* model=std::get_if<VisualModel>(&result);
        if (!model || !model->unresolved || key=="common/common" || key=="common/trucks") return result;
        const std::string companion=key=="common/cabines" ? "common/trucks" : "common/common";
        result=base::Diagnostic{};
        const auto shared=checked(load_library(source,companion));
        const auto layout=checked(load_package(source,companion,quality));
        const Source other{shared,layout};
        return bake({book,pack},selection,&other);
    } catch (const base::Diagnostic& error) { return error; }
}
base::Result<std::string> cockpit_name(const ports::IReadStore& source,unsigned slot) {
    try {
        const std::string file="vehicle.tech";
        const auto data=bytes(source,file,1);
        auto tech=checked(formats::parse_tech(file,{data.data(),data.size()}));
        auto bodies=checked(formats::chassis(file,{data.data(),data.size()}));
        if (slot>=tech.records.size() || slot>=bodies.size() ||
            tech.records[slot].trailer_type || bodies[slot].cabin.empty())
            return base::Diagnostic{file,slot,"cabin","unavailable"};
        return bodies[slot].cabin+"Cab";
    } catch (const base::Diagnostic& error) { return error; }
}

base::Result<VehicleLook> load_vehicle(const ports::IReadStore& source,const std::string& name,unsigned slot,
                                      unsigned quality,Selection pick) {
    try {
        const auto cab=checked(cockpit_name(source,slot));
        const auto fleet=checked(load_library(source,"common/trucks"));
        const auto skin=checked(load_package(source,"common/trucks",quality));
        const Source body{fleet,skin};
        pick.live_lights=true;
        pick.root=name;
        auto exterior=checked(bake(body,pick));
        const auto inside=checked(load_library(source,"common/cabines"));
        const auto trim=checked(load_package(source,"common/cabines",std::min(quality,2u)));
        pick.root=cab;
        auto cockpit=checked(bake({inside,trim},pick,&body));
        if (exterior.unresolved || cockpit.unresolved)
            return base::Diagnostic{fleet.path,slot,"vehicle","unresolved"};
        return VehicleLook{std::move(exterior),std::move(cockpit),name,cab};
    } catch (const base::Diagnostic& error) { return error; }
}
} // namespace reht2::assets
