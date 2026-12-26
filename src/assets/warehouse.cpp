#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/depot.hpp>
#include <set>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/formats/scene.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::assets {
namespace {
using formats::B3dNode;

// In an event tree a 444 placeholder before the only child denotes
// the negative half-space. Split distances use n dot point + d.
struct Bounds {
    double lo[2]{-1e7,-1e7}, hi[2]{1e7,1e7};
    bool supported=true;

    void cut(const B3dNode& n, bool negative) {
        const auto& p=n.space;
        const unsigned k=std::abs(p[0])>.5f ? 0u : 1u;
        if (std::abs(p[k])!=1 || p[1-k]!=0 || p[2]!=0 || n.children.size()>2 ||
            (n.negative_only && n.children.size()!=1)) {
            supported=false;
            return;
        }
        const double split=-p[3]/p[k];
        if ((p[k]>0)!=negative) lo[k]=std::max(lo[k],split);
        else hi[k]=std::min(hi[k],split);
    }
};

struct Search {
    const std::string& path;
    std::uint32_t wanted;
    const B3dNode* object=nullptr;
    Bounds local{};
    const B3dNode* link=nullptr;

    void visit(const B3dNode& parent, const B3dNode& n, Bounds b) {
        if (n.kind==13 && n.action==17 && n.argument==wanted) {
            if (object) throw base::Diagnostic{path,n.offset,"warehouse","multiple_actions"};
            if (!b.supported || parent.kind!=5 || parent.name.empty())
                throw base::Diagnostic{path,n.offset,"warehouse","unsupported_planes"};
            object=&parent;
            local=b;
        }
        for (std::size_t i=0;i<n.children.size();++i) {
            auto sub=b;
            if (n.kind==9) sub.cut(n,i>0 || n.negative_only);
            if (n.kind!=5 && n.kind!=9 && n.kind!=10) sub.supported=false;
            visit(parent,n.children[i],sub);
        }
    }

    void instance(const B3dNode& n) {
        if (n.kind==18 && n.references[1]==object->name) {
            if (link) throw base::Diagnostic{path,n.offset,"warehouse","multiple_instances"};
            link=&n;
        }
        for (const auto& child:n.children) instance(child);
    }

    model::ReceivingArea find(const formats::B3d& data) {
        for (const auto& root:data.roots) visit(root,root,{});
        if (!object) throw base::Diagnostic{path,0,"warehouse","missing_action"};
        for (const auto& root:data.roots) instance(root);
        if (!link) throw base::Diagnostic{path,0,"warehouse","missing_instance"};
        const B3dNode* space=nullptr;
        for (const auto& r:data.roots) if (r.kind==24 && r.name==link->references[0]) {
            if (space) throw base::Diagnostic{path,r.offset,"warehouse","duplicate_space"};
            space=&r;
        }
        if (!space) throw base::Diagnostic{path,0,"warehouse","missing_space"};
        const auto& m=space->space;
        const double c=m[0], s=m[1];
        if (std::abs(c*c+s*s-1)>.00001 || m[2]!=0 || std::abs(m[3]+s)>.00001 ||
            std::abs(m[4]-c)>.00001 || m[5]!=0 || m[6]!=0 || m[7]!=0 || m[8]!=1)
            throw base::Diagnostic{path,space->offset,"warehouse","unsupported_transform"};
        for (unsigned i=0;i<2;++i)
            if (local.hi[i]<=local.lo[i] || local.hi[i]-local.lo[i]>200)
                throw base::Diagnostic{path,object->offset,"warehouse","invalid_extent"};
        const auto x=.5*(local.lo[0]+local.hi[0]), y=.5*(local.lo[1]+local.hi[1]);
        // The BSP only defines XY. Require the projected road level to agree.
        return {{m[9]+x*c-y*s,m[10]+y*c+x*s,m[11]},c,s,
                .5*(local.hi[0]-local.lo[0]),.5*(local.hi[1]-local.lo[1]),2.,wanted,0};
    }
};

// A single information template can be instantiated in several rooms.
// Repeated references to the same transform only describe one site.
struct Sites {
    const std::string& path;
    const formats::B3d& file;
    const std::set<unsigned>& way;
    std::vector<model::DepotSite>& out;
    std::map<std::string,std::set<std::string>> instances;
    std::map<std::string,const B3dNode*> spaces;

    void collect(const B3dNode& n) {
        if (n.kind==18) instances[n.references[1]].insert(n.references[0]);
        for (const auto& child:n.children) collect(child);
    }
    void emit(const B3dNode& n,const B3dNode* frame,const Bounds& box,const B3dNode* range) {
        const auto id=n.argument;
        const double c=frame ? frame->space[0] : 1., s=frame ? frame->space[1] : 0.;
        const double x=frame ? frame->space[9] : 0., y=frame ? frame->space[10] : 0.;
        const double z=frame ? frame->space[11] : 0.;
        if (std::abs(c*c+s*s-1)>.0001 ||
            (frame && (std::abs(frame->space[3]+s)>.0001 || std::abs(frame->space[4]-c)>.0001 ||
             frame->space[2]!=0 || frame->space[5]!=0 || frame->space[8]!=1)))
            throw base::Diagnostic{path,n.offset,"depot","tilted_frame"};
        const auto dx=.5*(box.hi[0]-box.lo[0]),dy=.5*(box.hi[1]-box.lo[1]);
        double u=0,v=0,h=0,radius=0;
        if (box.supported && dx>0 && dx<=100 && dy>0 && dy<=100) {
            u=.5*(box.lo[0]+box.hi[0]);
            v=.5*(box.lo[1]+box.hi[1]);
        } else {
            if (!range || !(range->space[3]>0 && range->space[3]<100))
                throw base::Diagnostic{path,n.offset,"depot","invalid_extent"};
            u=range->space[0]; v=range->space[1]; h=range->space[2]; radius=range->space[3];
        }
        model::ReceivingArea area{{x+u*c-v*s,y+u*s+v*c,z+h},c,s,
                                  radius ? radius : dx,radius ? radius : dy,radius ? radius : 2.,id,0};
        if (out.size()>=1024) throw base::Diagnostic{path,n.offset,"depot","too_many_sites"};
        out.push_back({n.action,id,area,radius,n.action==17 && way.count(id)!=0});
    }
    void visit(const B3dNode& root,const B3dNode& n,Bounds box,const B3dNode* range) {
        if (n.kind==10) range=&n;
        if (n.kind==13 && (n.action==17 || n.action==19)) {
            if (root.kind==19) emit(n,nullptr,box,range);
            else {
                const auto links=instances.find(root.name);
                if (links==instances.end() || root.kind!=5)
                    throw base::Diagnostic{path,n.offset,"depot","unplaced"};
                for (const auto& key:links->second) {
                    const auto frame=spaces.find(key);
                    if (frame==spaces.end() || !frame->second)
                        throw base::Diagnostic{path,n.offset,"depot","ambiguous_transform"};
                    emit(n,frame->second,box,range);
                }
            }
        }
        for (std::size_t i=0;i<n.children.size();++i) {
            auto sub=box;
            if (n.kind==9) sub.cut(n,i>0 || n.negative_only);
            visit(root,n.children[i],sub,range);
        }
    }
    void read() {
        for (const auto& root:file.roots) {
            if (root.kind==24 && !spaces.emplace(root.name,&root).second) spaces[root.name]=nullptr;
            collect(root);
        }
        for (const auto& root:file.roots) visit(root,root,{},nullptr);
    }
};
}

base::Result<model::DepotMap> depot_map(const ports::IReadStore& source,const Catalog& catalog,
                                         const std::string& closed) {
    auto prices=depot_costs(catalog,closed);
    if (const auto* d=std::get_if<base::Diagnostic>(&prices)) return *d;
    model::DepotMap result;
    result.metres=std::get<model::DepotMap::Costs>(prices);
    std::set<unsigned> way;
    for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms)
        for (const auto& node:room.nodes) if (node.name.size()==15 && !node.name.compare(0,11,"node_store_")) {
            unsigned id=0;
            for (unsigned j=11;j<15;++j) {
                const auto ch=node.name[j];
                if (ch<'0' || ch>'9') return base::Diagnostic{map.path,0,"depot","invalid_address"};
                id=id*10+static_cast<unsigned>(ch-'0');
            }
            if (!way.insert(id).second) return base::Diagnostic{map.path,0,"depot","duplicate_address"};
        }
    try {
        ports::ByteBuffer bytes;
        for (const auto& map:catalog.maps) {
            const auto path=map.path.substr(0,map.path.size()-4)+".b3d";
            const auto file=source.open(path);
            if (!file || ports::read_all(*file,8*1024*1024,bytes)!=ports::IoError::none)
                return base::Diagnostic{path,0,"depot","unreadable_scene"};
            auto parsed=formats::parse_barriers(path,{bytes.data(),bytes.size()},{});
            if (const auto* d=std::get_if<base::Diagnostic>(&parsed)) return *d;
            Sites{path,std::get<formats::B3d>(parsed),way,result.sites,{},{}}.read();
        }
    } catch (const base::Diagnostic& d) { return d; }
    for (const auto& s:result.sites) if (s.has_way && !way.erase(s.code))
        return base::Diagnostic{"ENV",s.code,"depot","duplicate_gate"};
    if (!way.empty()) return base::Diagnostic{"ENV",*way.begin(),"depot","missing_gate"};
    return result;
}

base::Result<model::ReceivingArea> warehouse(const ports::IReadStore& source,
                                            const Catalog& catalog, const model::Itinerary& route) {
    if (route.to.size()!=4 || route.to.substr(2)!="00" || route.marks.empty() ||
        route.to.find_first_not_of("0123456789")!=std::string::npos)
        return base::Diagnostic{"ENV",0,"warehouse","not_receiving_depot"};
    std::string path;
    for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms)
        for (const auto& node:room.nodes) if (node.name=="node_store_"+route.to) {
            if (!path.empty() || node.position!=route.marks.back().xyz ||
                map.path.size()<5 || map.path.substr(map.path.size()-4)!=".way")
                return base::Diagnostic{map.path,0,"warehouse","ambiguous_depot"};
            path=map.path.substr(0,map.path.size()-4)+".b3d";
        }
    if (path.empty()) return base::Diagnostic{"ENV",0,"warehouse","missing_depot"};
    auto file=source.open(path);
    ports::ByteBuffer bytes;
    if (!file || ports::read_all(*file,8*1024*1024,bytes)!=ports::IoError::none)
        return base::Diagnostic{path,0,"warehouse","unreadable_scene"};
    auto result=formats::parse_events(path,{bytes.data(),bytes.size()});
    if (auto* error=std::get_if<base::Diagnostic>(&result)) return *error;
    try {
        std::uint32_t id=0;
        for (char digit:route.to) id=id*10+static_cast<unsigned>(digit-'0');
        auto area=Search{path,id}.find(std::get<formats::B3d>(result));
        Fingerprint key;
        key.field(path);
        for (auto v:bytes) key.byte(v);
        area.map_key=key.value();
        return area;
    } catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::assets
