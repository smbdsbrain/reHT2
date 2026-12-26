#include <reht2/assets/sport.hpp>
#include <reht2/assets/circuit.hpp>
#include <reht2/assets/terrain.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/formats/scene.hpp>
#include <reht2/formats/way.hpp>

#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace reht2::assets {
namespace {
using namespace model;
using Node=formats::B3dNode;
void check(bool valid,const char* why) {
    if (!valid) throw base::Diagnostic{"sport",0,"layout",why};
}
template<class T> T take(base::Result<T> v) {
    if (auto* e=std::get_if<base::Diagnostic>(&v)) throw *e;
    return std::get<T>(std::move(v));
}
struct Input {
    const ports::IReadStore& source;
    Fingerprint key{};
    ports::ByteBuffer read(const std::string& path,std::size_t limit) {
        ports::ByteBuffer b;
        const auto f=source.open(path);
        if (!f || ports::read_all(*f,limit,b)!=ports::IoError::none)
            throw base::Diagnostic{path,0,"sport","unreadable_file"};
        key.field(path);
        for (auto v:b) key.byte(v);
        return b;
    }
};

void lanes(Arena& a,const formats::Way& way) {
    std::map<std::string,Location> named;
    std::map<Location,const formats::Segment*> next;
    for (const auto& r:way.rooms) {
        for (const auto& n:r.nodes) check(named.emplace(n.name,n.position).second,"duplicate_node");
        for (const auto& s:r.segments)
            check(s.points.size()>1 && next.emplace(s.points.front(),&s).second,"ambiguous_route");
    }
    const auto node=[&](const std::string& name){
        auto it=named.find(name);
        check(it!=named.end(),"missing_route_node");
        return it->second;
    };
    for (unsigned i=0;i<seats;++i) {
        auto& lane=a.routes[i];
        auto& r=lane.road;
        const std::string suffix="1_"+std::to_string(i+1);
        auto p=node("start"+suffix);
        r.marks.push_back({p,0});
        unsigned end=0;
        for (const auto* prefix:{"check","fline","finish"}) {
            auto goal=node(prefix+suffix);
            // The sixth route stores a connector after its successor.
            // Internal joints are exact. At RNODs the end and next start can
            // differ by less than 0.25 mm because of their source precision.
            do {
                const auto it=next.find(p);
                check(it!=next.end(),"broken_trial_route");
                const auto& s=*it->second;
                next.erase(it);
                for (std::size_t j=1;j<s.points.size();++j) {
                    const auto& b=s.points[j];
                    r.metres+=std::hypot(b[0]-p[0],b[1]-p[1],b[2]-p[2]);
                    check(r.metres<100000.,"trial_length");
                    const auto mm=static_cast<unsigned>(std::llround(r.metres*1000));
                    if (mm>r.length()) r.marks.push_back({b,mm,s.width[0]+s.width[1],s.flags});
                    p=b;
                }
                r.legs.push_back({"room_tr_000",r.length(),false});
            } while (std::hypot(p[0]-goal[0],p[1]-goal[1],p[2]-goal[2])>.0005);
            p=goal;
            lane.ends[end++]=r.length();
        }
        check(r.marks.size()>1 && lane.ends[0] && lane.ends[0]<lane.ends[1] && lane.ends[1]<lane.ends[2],"trial_empty");
        const auto& b=r.marks[0].xyz;
        const auto& c=r.marks[1].xyz;
        lane.grid={b[0],b[1],b[2],std::atan2(c[1]-b[1],c[0]-b[0])};
    }
    check(next.empty(),"unused_segment");
}

void terrain(Arena& a,const formats::B3d& file) {
    unsigned mask=0;
    std::vector<const Node*> path;
    for (const auto& root:file.roots) {
        const bool road=root.name=="hit_road_tr_000",wall=root.name=="hit_obj_tr_000";
        if (!road && !wall && root.name!="room_tr_000") continue;
        const auto walk=[&](const auto& self,const Node& n)->void {
            if (n.kind==13 && n.action==7) {
                check(path.size()>=4 && n.argument<3 && !(mask&(1u<<n.argument)),"invalid_gate");
                mask|=1u<<n.argument;
                auto& b=a.boxes[n.argument];
                unsigned sides=0;
                for (auto i=path.size()-4;i<path.size();++i) {
                    const auto& p=path[i]->space;
                    check(path[i]->kind==9 && std::abs(p[2])<.001,"tilted_gate");
                    if (p[0]>.999) { b.west=-p[3]/p[0]; sides|=1; }
                    if (p[0]<-.999) { b.east=-p[3]/p[0]; sides|=2; }
                    if (p[1]>.999) { b.south=-p[3]/p[1]; sides|=4; }
                    if (p[1]<-.999) { b.north=-p[3]/p[1]; sides|=8; }
                }
                check(sides==15 && b.west<b.east && b.south<b.north,"unbounded_trial_gate");
            }
            if (road && n.kind==23 && n.action)
                for (auto j=n.first_face;j<n.first_face+n.face_count;++j) {
                    TrackFace face{{},n.argument};
                    for (unsigned i=0;i<3;++i) {
                        auto p=file.pavement[j][i];
                        face.points[i]={p[0],p[1],p[2]};
                    }
                    a.track.surface.push_back(face);
                }
            if (wall && n.kind==20 && !n.action) for (std::size_t i=1;i<n.rail.size();++i) {
                const auto& p=n.rail[i-1]; const auto& q=n.rail[i];
                if (std::hypot(q[0]-p[0],q[1]-p[1])>.01)
                    a.track.walls.push_back({{p[0],p[1],p[2]},{q[0],q[1],q[2]}});
            }
            path.push_back(&n);
            for (const auto& c:n.children) self(self,c);
            path.pop_back();
        };
        walk(walk,root);
    }
    check(mask==7,"missing_gate");
}

void field(Arena& a,const formats::B3d& file) {
    unsigned targets=0;
    const auto visit=[&](const auto& self,const Node& n)->void {
        if (n.kind==24 && n.name=="AnmObj0251000Space")
            a.centre={n.space[9],n.space[10],n.space[11]};
        if (n.kind==37 && n.name=="Ball_0") a.radius=n.space[3];
        if (n.kind==20 && n.name.compare(0,2,"s_")==0) {
            unsigned points=0;
            if (n.action) {
                check(n.action==2 && n.argument==2 && n.parameters==4 && n.rail.size()==2 &&
                      n.space[0]>0 && n.space[0]<=1000 && std::floor(n.space[0])==n.space[0],"invalid_goal");
                points=static_cast<unsigned>(n.space[0]);
                ++targets;
            }
            for (std::size_t i=1;i<n.rail.size();++i) {
                auto p=n.rail[i-1],q=n.rail[i];
                Fence f{{p[0],p[1],p[2]},{q[0],q[1],q[2]}};
                const auto dx=q[0]-p[0],dy=q[1]-p[1];
                check(dx*(a.centre[1]-p[1])-dy*(a.centre[0]-p[0])>0,"invalid_winding");
                check(a.rink.empty() || a.rink.back().edge.b==f.a,"open_field");
                a.rink.push_back({f,points});
                a.track.walls.push_back(f);
            }
        }
        for (const auto& child:n.children) self(self,child);
    };
    for (const auto& r:file.roots) visit(visit,r);
    check(targets && a.centre[2]>0 && a.radius>0 && a.radius<4 && a.rink.front().edge.a==a.rink.back().edge.b,"incomplete_field");
}
} // namespace

base::Result<model::Arena> arena(const ports::IReadStore& source,model::Sport sport,unsigned direction) {
    try {
        Arena a;
        a.sport=sport;
        check(GameOptions{sport,direction}.valid(),"invalid_sport");
        if (sport==Sport::circuit) {
            a.track=take(network_circuit(source,direction));
            a.key=a.track.key;
        } else {
            Input input{source};
            const std::string name=sport==Sport::ball ? "MTB/tb.b3d" : "MTR/tr.b3d";
            const auto bytes=input.read(name,8*1024*1024);
            auto file=take(formats::parse_circuit(name,{bytes.data(),bytes.size()}));
            if (sport==Sport::ball) field(a,file);
            else {
                const auto data=input.read("MTR/tr.way",formats::Way::max_bytes);
                lanes(a,take(formats::parse_way("MTR/tr.way",{data.data(),data.size()})));
                terrain(a,file);
                std::array<ports::ByteBuffer,3> tiles;
                std::array<base::ByteView,3> views{};
                for (unsigned i=0;i<3;++i) {
                    tiles[i]=input.read("MTR/terrain"+std::to_string(i)+".raw",257*257*2);
                    views[i]={tiles[i].data(),tiles[i].size()};
                }
                a.land=take(terrain(views));
            }
            a.key=input.key.value();
        }
        return a;
    } catch (const base::Diagnostic& e) { return e; }
}
} // namespace reht2::assets
