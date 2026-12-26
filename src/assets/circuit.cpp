#include <reht2/assets/circuit.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/formats/scene.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace reht2::assets {
namespace {
using namespace model;
using Node=formats::B3dNode;

[[noreturn]] void reject(const char* reason) { throw base::Diagnostic{"ENV/dr",0,"circuit",reason}; }

template<class T> T take(base::Result<T> value) {
    if (auto* error=std::get_if<base::Diagnostic>(&value)) throw *error;
    return std::get<T>(std::move(value));
}

struct Layout {
    Circuit track;
    RoadSurvey roads;
    std::map<std::string,Location> named;
    std::map<Location,double> stations;
    std::map<std::string,const Node*> roots;
    std::map<std::string,std::vector<const Node*>> portals;
    std::set<std::string> active_rooms;

    Location node(const std::string& id) const {
        const auto at=named.find(id);
        if (at==named.end()) reject("missing_node");
        return at->second;
    }

    double station(const Location& p) const {
        const auto it=stations.find(p);
        if (it==stations.end()) reject("node_outside_loop");
        return it->second;
    }

    void route(const Catalog& data) {
        roads=take(road_survey(data));
        const auto& links=roads.links;
        const auto key=std::to_string(track.direction);
        for (const auto& room:data.maps.front().way.rooms) for (const auto& n:room.nodes)
            if (!named.emplace(n.name,n.position).second) reject("duplicate_node");
        const auto origin=node("finish"+key+"_all");
        // Remove the parking spurs and peel the access road. The remaining
        // cycle includes the bridge twice, at different elevations.
        using Index=std::uint32_t;
        std::map<Index,std::set<Index>> joins;
        Index start=~Index{0};
        for (Index i=0;i<links.size();++i) {
            const auto& r=links[i];
            if (r.flags&16u) continue;
            if (r.marks.size()<2) reject("empty_link");
            joins[r.a].insert(i);
            joins[r.b].insert(i);
            if (r.marks.front().xyz==origin) start=r.a;
            if (r.marks.back().xyz==origin) start=r.b;
        }
        std::vector<Index> ends;
        for (const auto& j:joins) if (j.second.size()==1) ends.push_back(j.first);
        for (std::size_t k=0;k<ends.size();++k) {
            auto& at=joins[ends[k]];
            if (at.empty()) continue;
            const auto i=*at.begin();
            const auto& r=links[i];
            const auto v=r.a==ends[k] ? r.b : r.a;
            at.clear();
            joins[v].erase(i);
            if (joins[v].size()==1) ends.push_back(v);
        }
        std::size_t n=0;
        for (const auto& j:joins) if (!j.second.empty()) {
            if (j.second.size()!=2) reject("ambiguous_loop");
            ++n;
        }
        if (n<5 || joins[start].size()!=2) reject("missing_loop");
        Index current=start;
        auto& lap=track.lap;
        auto pos=origin;
        lap.marks.push_back({origin,0});
        for (std::size_t k=0;k<n;++k) {
            auto& at=joins[current];
            if (at.empty() || (k && at.size()!=1)) reject("broken_loop");
            auto i=*at.begin();
            if (!k) {
                const auto& first=links[i];
                const auto next=current==first.a ? first.marks.back().xyz : first.marks.front().xyz;
                if (next!=node("start"+key+"_8")) i=*at.rbegin();
            }
            const auto& r=links[i];
            const bool forward=current==r.a;
            const auto size=r.marks.size();
            if (!r.legal(forward) || pos!=(forward ? r.marks.front() : r.marks.back()).xyz ||
                !stations.emplace(pos,lap.metres).second) reject("invalid_loop");
            for (std::size_t j=1;j<size;++j) {
                const auto& m=r.marks[forward ? j : size-1-j];
                const double distance=lap.metres+(forward ? m.metres : r.length()-m.metres);
                if (!(distance>0 && distance<100000)) reject("invalid_length");
                const auto mm=static_cast<std::uint32_t>(std::llround(distance*1000.));
                if (mm>lap.length()) lap.marks.push_back({m.xyz,mm,r.width,r.flags,r.road_class});
            }
            lap.metres+=r.length();
            lap.legs.push_back({r.room,lap.length(),false,i,forward});
            active_rooms.insert(r.room);
            pos=lap.marks.back().xyz;
            at.erase(i);
            current=forward ? r.b : r.a;
            joins[current].erase(i);
        }
        if (current!=start || pos!=origin) reject("unclosed_loop");
        for (unsigned j=0;j<8;++j) {
            const auto suffix=key+"_"+std::to_string(j+1);
            const auto p=node("start"+suffix);
            auto& g=track.grid[j];
            g.station=station(p);
            const auto ahead=std::upper_bound(lap.marks.begin(),lap.marks.end(),std::llround(1000.*g.station),
                [](auto v,const RoadMark& m){return v<m.mm;});
            if (ahead==lap.marks.end()) reject("missing_grid_exit");
            g.pose={p[0],p[1],p[2],std::atan2(ahead->xyz[1]-p[1],ahead->xyz[0]-p[0])};
            g.parking=node("finish"+suffix);
        }
        for (unsigned i=0;i<3;++i) {
            const auto index=i==0 || track.direction==1 ? i+1 : 4-i;
            const auto p=node("check_point"+std::to_string(index));
            track.nodes[i]=p;
            track.node_m[i]=station(p);
            if (i && track.node_m[i]<=track.node_m[i-1]) reject("wrong_node_order");
        }
        track.rollers={node("pos_work_dr_33"),node("pos_work_dr_37")};
    }

    void bind(CircuitGate& gate) const {
        const auto& lap=track.lap;
        std::size_t j=1,found=0;
        for (const auto& leg:lap.legs) {
            for (;j<lap.marks.size() && lap.marks[j].mm<=leg.end_mm;++j) {
                if (leg.room!=gate.room) continue;
                const auto& a=lap.marks[j-1];
                const auto& b=lap.marks[j];
                const auto x=gate.side(a.xyz),y=gate.side(b.xyz);
                if (!((x<0 && y>=0) || (x>0 && y<=0))) continue;
                if (x>y) { gate.nx=-gate.nx; gate.ny=-gate.ny; gate.offset=-gate.offset; }
                const auto f=x/(x-y);
                for (unsigned q=0;q<3;++q) gate.centre[q]=a.xyz[q]+f*(b.xyz[q]-a.xyz[q]);
                gate.station=(a.mm+f*(b.mm-a.mm))*.001;
                ++found;
            }
        }
        if (found!=1) reject("ambiguous_line");
        // Clip the plane to the local portal corridor. A third, side
        // portal to the access road must not widen the finish.
        const auto it=portals.find(gate.room);
        if (it==portals.end()) reject("missing_portals");
        const auto& v=it->second;
        double lo=-1e9,hi=1e9;
        std::array<double,2> lows{},highs{};
        for (const auto* n:v) {
            const auto& p=n->space;
            const auto x=(p[4]+p[7])*.5,y=(p[5]+p[8])*.5;
            const double along=gate.side({x,y,0.});
            const auto a=(p[5]-gate.centre[1])*gate.nx-(p[4]-gate.centre[0])*gate.ny;
            const auto b=(p[8]-gate.centre[1])*gate.nx-(p[7]-gate.centre[0])*gate.ny;
            if (std::abs(a-b)<1.) continue;
            if (along<0 && along>lo) { lo=along; lows={std::min(a,b),std::max(a,b)}; }
            if (along>0 && along<hi) { hi=along; highs={std::min(a,b),std::max(a,b)}; }
        }
        // In a right-angle bend the far portal can be parallel to the
        // direction of motion. Continue the near aisle into the bend.
        if (lo<=-1000 && hi>=1000) reject("invalid_portals");
        const auto f=lo<=-1000 ? 1. : hi>=1000 ? 0. : -lo/(hi-lo);
        gate.left=lows[1]+f*(highs[1]-lows[1]);
        gate.right=-(lows[0]+f*(highs[0]-lows[0]));
        if (!(gate.left>0 && gate.right>0 && gate.left<200 && gate.right<200)) reject("invalid_gate_width");
    }

    void access(const std::string& room,const Node& parent) {
        auto& gate=track.entrance;
        const auto& events=parent.children;
        if (room.empty() || !gate.room.empty() || active_rooms.count(room) || parent.negative_only ||
            events.size()!=2 || events[0].argument || events[1].kind!=13 ||
            events[1].action!=26 || events[1].argument!=1) reject("bad_entrance");
        const auto& p=parent.space;
        if (std::abs(std::hypot(p[0],p[1])-1.)>1e-5 || p[2]!=0.) reject("tilted_entrance");
        gate.room=room;
        gate.nx=p[0]; gate.ny=p[1]; gate.offset=p[3];
        for (const auto& road:roads.links) if (room==road.room) {
            for (std::size_t i=1;i<road.marks.size();++i) {
                const auto& a=road.marks[i-1].xyz;
                const auto& b=road.marks[i].xyz;
                const auto u=gate.side(a),v=gate.side(b);
                if (!(u<0 && v>=0)) continue;
                if (gate.left || !(road.width>0 && road.width<=100.)) reject("ambiguous_entrance");
                const auto f=u/(u-v);
                for (unsigned j=0;j<3;++j) gate.centre[j]=a[j]+f*(b[j]-a[j]);
                gate.left=gate.right=road.width*.5;
            }
        }
        if (!gate.left) reject("missing_entrance_path");
    }

    void wall(const Location& a,const Location& b,bool stand) {
        if (track.walls.size()>=32768) reject("wall_limit");
        if (a[0]==b[0] && a[1]==b[1]) return;
        track.walls.push_back({a,b});
        if (stand) ++track.stand_walls;
    }

    void scene(const formats::B3d& file,bool network) {
        for (const auto& r:file.roots)
            if (!r.name.empty() && !roots.emplace(r.name,&r).second &&
                (r.kind==24 || r.name.find("Tribune")==0)) reject("duplicate_space");
        for (const auto& r:file.roots) {
            const auto room=r.kind==19 ? r.name : std::string{};
            const bool road=r.name.compare(0,9,"hit_road_")==0;
            const bool object=r.name.compare(0,8,"hit_obj_")==0;
            if (room.empty() && !road && !object) continue;
            const auto walk=[&](auto&& self,const Node& n,const Node* parent)->void {
                if (n.kind==30 && !room.empty()) portals[room].push_back(&n);
                if (n.kind==13 && n.action==26 && n.argument==0) {
                    if (!parent || parent->kind!=9) reject("missing_entrance_plane");
                    access(room,*parent);
                }
                if (n.kind==13 && n.action==7) {
                    if (!parent || parent->kind!=9 || n.argument>=track.gates.size() ||
                        !active_rooms.count(room) || !track.gates[n.argument].room.empty()) reject("bad_action");
                    const auto& p=parent->space;
                    if (std::abs(std::hypot(p[0],p[1])-1.)>1e-5 || p[2]!=0.) reject("tilted_gate");
                    auto& g=track.gates[n.argument];
                    g.room=room;
                    g.nx=p[0]; g.ny=p[1]; g.offset=p[3];
                }
                if (object && n.kind==18 && n.name.compare(0,16,"link_hit_Tribune")==0) {
                    const auto at=roots.find(n.references[0]),shape=roots.find(n.references[1]);
                    if (at==roots.end() || shape==roots.end() || at->second->kind!=24 || shape->second->kind!=5)
                        reject("missing_stand");
                    const auto& m=at->second->space;
                    const auto apply=[&](const auto& p) {
                        Location v{};
                        for (unsigned k=0;k<3;++k) v[k]=m[9+k]+m[k]*p[0]+m[3+k]*p[1]+m[6+k]*p[2];
                        return v;
                    };
                    for (const auto& line:shape->second->children) {
                        if (line.kind!=20) reject("stand_shape");
                        for (std::size_t i=1;i<line.rail.size();++i) wall(apply(line.rail[i-1]),apply(line.rail[i]),true);
                    }
                }
                if (object && n.kind==20 && !n.action) for (std::size_t i=1;i<n.rail.size();++i) {
                    const auto& a=n.rail[i-1];
                    const auto& b=n.rail[i];
                    wall({a[0],a[1],a[2]},{b[0],b[1],b[2]},false);
                }
                if (n.kind==23 && (road || object)) for (auto k=n.first_face;k<n.first_face+n.face_count;++k) {
                    const auto& tri=file.pavement[k];
                    TrackFace face{{},n.argument};
                    for (unsigned t=0;t<3;++t) {
                        const auto& p=tri[t];
                        face.points[t]={p[0],p[1],p[2]};
                    }
                    if (road && n.action) track.surface.push_back(face);
                    if (object && !n.action) {
                        // Only the bottom edge of vertical barriers participates
                        // in the planar contact solver. Leave ceilings passable.
                        const auto& p=face.points;
                        for (unsigned t=0;t<3;++t) {
                            const auto& q=p[(t+1)%3];
                            const auto& h=p[(t+2)%3];
                            if (h[2]>std::max(q[2],p[t][2])+2. &&
                                (std::hypot(h[0]-q[0],h[1]-q[1])<.01 ||
                                 std::hypot(h[0]-p[t][0],h[1]-p[t][1])<.01)) wall(p[t],q,false);
                        }
                    }
                }
                for (const auto& c:n.children) {
                    if (n.kind==21 && n.name=="refer_StartKey" && c.frame!=track.direction-1) continue;
                    self(self,c,&n);
                }
            };
            walk(walk,r,nullptr);
        }
        for (auto& g:track.gates) bind(g);
        for (unsigned i=1;i<4;++i) if (!(track.gates[i-1].station<track.gates[i].station)) reject("gate_order");
        if (!(track.gates[4].station<track.gates[0].station) || track.surface.empty() ||
            !track.stand_walls || (!network && track.entrance.room.empty()))
            reject("incomplete_layout");
    }
};
base::Result<model::Circuit> load_track(const ports::IReadStore& source,unsigned direction,bool network) {
    try {
        if (direction<1 || direction>2) reject("invalid_direction");
        Fingerprint hash;
        hash.word(direction);
        const auto read=[&](const std::string& path,std::size_t limit) {
            ports::ByteBuffer bytes;
            const auto handle=source.open(path);
            if (!handle || ports::read_all(*handle,limit,bytes)!=ports::IoError::none)
                throw base::Diagnostic{path,0,"circuit","unreadable_file"};
            hash.field(path);
            for (auto v:bytes) hash.byte(v);
            return bytes;
        };
        Layout layout;
        layout.track.direction=direction;
        const std::string prefix=network ? "MENV/dr" : "ENV/dr";
        const auto way=read(prefix+".way",formats::Way::max_bytes);
        Catalog data{};
        data.maps.push_back({prefix+".way",hash.value(),take(formats::parse_way(prefix+".way",{way.data(),way.size()}))});
        layout.route(data);
        const auto scene=read(prefix+".b3d",8*1024*1024);
        layout.scene(take(formats::parse_circuit(prefix+".b3d",{scene.data(),scene.size()})),network);
        layout.track.key=hash.value();
        return std::move(layout.track);
    } catch (const base::Diagnostic& error) { return error; }
}

} // namespace

base::Result<model::Circuit> circuit(const ports::IReadStore& source,unsigned direction) {
    return load_track(source,direction,false);
}
base::Result<model::Circuit> network_circuit(const ports::IReadStore& source,unsigned direction) {
    return load_track(source,direction,true);
}
} // namespace reht2::assets
