#include "atomic.hpp"
#include "check.hpp"
#include "store.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/roam.hpp>
#include <reht2/presentation/chart.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/sim/roam.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <set>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace assets;
using Name=std::string_view;

template<class T>T checked(base::Result<T> v) {
    if (auto* error=std::get_if<base::Diagnostic>(&v)) throw *error;
    return std::get<T>(std::move(v));
}
void portal_scan(const RoadCell& room,const Portal& p) {
    const auto dx=p.b.x-p.a.x,dy=p.b.y-p.a.y;
    const auto len=std::hypot(dx,dy);
    CHECK(len>.001 && p.target);
    RoadPoint a{(p.a.x+p.b.x)/2,(p.a.y+p.b.y)/2,(p.a.z+p.b.z)/2};
    RoadPoint b=a;
    a.x+=dy/len; a.y-=dx/len;
    b.x-=dy/len; b.y+=dx/len;
    RoadCell edge;
    edge.id=room.id;
    edge.exits={p};
    CHECK(sim::transit(edge,a,b)==p.target && sim::transit(edge,b,a)==room.id);
    a.z=b.z=std::max(p.a.z,p.b.z)+1;
    CHECK(sim::transit(edge,a,b)==room.id);
    std::cout << "P " << p.destination << ' ' << std::llround(len*1000) << '\n';
}
void segment_scan(const RoadWindow& road,const formats::Segment& seg) {
    const auto id=road.cells.front().id;
    const auto& pts=seg.points;
    std::cout << "S " << seg.flags << ' ' << seg.lanes << ' ' << pts.size();
    for (auto v:seg.width) std::cout << ' ' << std::llround(v*1000);
    for (auto i:{std::size_t(0),pts.size()-1}) for (auto v:pts[i]) std::cout << ' ' << std::llround(v*1000);
    // Evaluate both ends and the centre, also on the two sides of the lane.
    for (double t:{0.,.5,1.}) {
        const auto w=std::clamp(((1-t)*seg.width[0]+t*seg.width[1])*.25,0.,6.);
        unsigned mask=0;
        for (int side=-1;side<=1;++side) {
            const auto p=lane(seg,t,side*w);
            const auto hit=sim::footing(road,id,p);
            if (hit && std::abs(hit->z-p.z)<=1.2) mask|=1u<<unsigned(side+1);
        }
        std::cout << ' ' << mask;
    }
    std::cout << '\n';
}
int survey(const char* root) {
    auto store=checked(adapters::open_directory(std::filesystem::u8path(root)));
    const auto catalog=checked(load_catalog(*store));
    WorldStream stream(*store,catalog);
    std::map<std::string,const formats::Room*> ways;
    for (auto& map:catalog.maps) for (auto& room:map.way.rooms)
        CHECK(ways.emplace(room.name,&room).second);
    const auto graph=check_connectivity(catalog);
    std::cout << "G " << graph.vertices << ' ' << graph.components << ' ' << graph.attached_nodes << '\n';
    for (auto& end:graph.unresolved)
        std::cout << "E " << end.room << ' ' << end.offset << ' ' << end.last << '\n';
    const auto plan=checked(chart(catalog));
    std::map<unsigned,unsigned> types;
    for (auto& p:plan.atlas.points) CHECK(types.emplace(p.node,unsigned(p.type)+1).second);
    unsigned node=0;
    for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms) for (const auto& n:room.nodes) {
        std::cout << "N " << room.name << ' ' << n.name << ' ' << types[node++] << ' ' << n.flag;
        for (auto v:n.position) std::cout << ' ' << std::llround(v*1000);
        std::cout << ' ' << bool(n.orientation);
        if (n.orientation) for (auto v:*n.orientation) std::cout << ' ' << std::llround(v*1000);
        std::cout << '\n';
    }
    for (auto& map:catalog.maps) {
        const auto code=map.path.substr(0,map.path.size()-4);
        const auto tree=checked(load_library(*store,code));
        for (auto& r:tree.model.roots) {
            if (r.kind!=19) continue;
            auto result=stream.load(r.name,{2,0,1});
            if (auto* d=std::get_if<base::Diagnostic>(&result)) {
                if (d->reason=="empty_window" && r.name=="room_cf11") {
                    std::cout << "X " << r.name << '\n';
                    continue;
                }
                std::cerr << r.name << ' ';
                throw *d;
            }
            const auto& f=std::get<WorldFrame>(result);
            const auto& room=f.road->cells.front();
            CHECK(room.name==r.name && !f.unresolved && f.triangles && !f.view.materials.empty());
            auto frame=presentation::collect(f.view,{},{1,0,0});
            CHECK(presentation::validate(f.view,frame));
            CHECK(presentation::costs(f.view,frame).triangles==f.triangles);
            std::set<std::string> seen;
            for (auto& cell:f.road->cells) CHECK(seen.insert(cell.name).second);
            std::cout << "R " << room.name << ' ' << room.id << ' ' << f.modules << ' ' << seen.size()
                      << ' ' << room.faces.size() << ' ' << room.levels.size() << ' ' << room.walls.size()
                      << ' ' << f.triangles << ' ' << f.view.materials.size() << ' ' << room.tunnel
                      << ' ' << room.guide_surface << ' ' << room.collision_roots << ' ' << room.instances << ' ' << room.exits.size() << '\n';
            for (auto& portal:room.exits) {
                CHECK(seen.count(portal.destination));
                portal_scan(room,portal);
            }
            if (ways.count(room.name))
                for (auto& segment:ways.at(room.name)->segments) segment_scan(*f.road,segment);
        }
    }
    return 0;
}

RoadWindow sample() {
    RoadWindow road;
    road.cells.resize(2);
    auto& a=road.cells[0];
    a.id=1; a.name="room_aa00";
    a.exits.push_back({"room_aa01",{0,-2,-1},{0,2,2},2});
    auto& b=road.cells[1];
    b.id=2; b.name="room_aa01";
    b.exits.push_back({a.name,a.exits[0].b,a.exits[0].a,1});
    return road;
}
bool crossing(Name n) {
    auto w=sample();
    auto& cell=w.cells[0];
    auto& link=cell.exits[0];
    RoadPoint a{1,0,0},b{-1,0,0};
    unsigned id=1;
    if (n=="exit_forward") id=2;
    else if (n=="exit_reverse") std::swap(a,b);
    else if (n=="exit_touch") b.x=0;
    else if (n=="exit_start") {a.x=0; id=2;}
    else if (n=="exit_along") {a.x=b.x=0; b.y=1;}
    else if (n=="exit_still") b=a;
    else if (n=="exit_near") {b.x=.01;}
    else if (n=="exit_low") a.z=b.z=-1.251;
    else if (n=="exit_high") a.z=b.z=2.251;
    else if (n=="exit_bottom") {a.z=b.z=-1.25; id=2;}
    else if (n=="exit_top") {a.z=b.z=2.25; id=2;}
    else if (n=="exit_climb") {a.z=-8; b.z=9; id=2;}
    else if (n=="exit_skip") {a.z=-8; b.z=0;}
    else if (n=="exit_left") a.y=b.y=-2.01;
    else if (n=="exit_right") a.y=b.y=2.01;
    else if (n=="exit_tip") {a.y=b.y=2; id=2;}
    else if (n=="exit_oblique") {a.y=-6; b.y=4; id=2;}
    else if (n=="exit_empty") link.target=0;
    else if (n=="exit_short") link.b=link.a;
    else if (n=="exit_faster") {a.x=10; b.x=-10; id=2;}
    else if (n=="exit_first") {cell.exits.push_back({"", {.5,-2,0},{.5,2,2},3}); id=3;}
    else if (n=="exit_later") {cell.exits.push_back({"", {-.5,-2,0},{-.5,2,2},3}); id=2;}
    else if (n=="exit_peer") {CHECK(sim::transit(w.cells[1],b,a)==1); return true;}
    else if (n=="exit_deck") {cell.exits.push_back({"", {0,-2,4},{0,2,7},3}); a.z=b.z=6; id=3;}
    else if (n=="exit_rotate") {link.a={3,0,2}; link.b={-3,0,0}; a={0,1,1}; b={0,-1,1}; id=2;}
    else return false;
    CHECK(sim::transit(cell,a,b)==id);
    return true;
}
bool deck(Name n) {
    auto w=sample();
    auto& a=w.cells[0]; auto& b=w.cells[1];
    a.faces.push_back({{{0,0,0},{4,0,2},{0,4,0}}});
    a.material={9};
    unsigned owner=1,material=9,query=1;
    RoadPoint p{1,1,.5};
    double height=.5;
    if (n=="ground_slope") p.z=1;
    else if (n=="ground_tip") {p={4,0,2}; height=2;}
    else if (n=="ground_edge") {p={2,2,1}; height=1;}
    else if (n=="ground_hole") {p={3,3,1}; owner=0;}
    else if (n=="ground_behind") {p.x=-.1; owner=0;}
    else if (n=="ground_rise") p.z=-.75;
    else if (n=="ground_steep") {p.z=-.76; owner=0;}
    else if (n=="ground_fall") p.z=18.5;
    else if (n=="ground_void") {p.z=18.51; owner=0;}
    else if (n=="ground_id") {query=4; owner=0;}
    else if (n=="ground_plane") {a.levels={0}; a.level_material={4}; p.x=5; height=0; material=4;}
    else if (n=="ground_layers") {a.levels={7,1}; a.level_material={3,4}; p.z=7; height=7; material=3;}
    else if (n=="ground_lower") {a.levels={7}; a.level_material={4};}
    else if (n=="ground_empty") {a.faces.clear(); owner=0;}
    else if (n=="ground_missing") {a.material.clear(); owner=0;}
    else if (n=="ground_invalid") {a.faces.clear(); a.levels={0}; owner=0;}
    else if (n=="ground_line") {a.faces[0][2]=a.faces[0][0]; owner=0;}
    else if (n=="ground_winding") std::swap(a.faces[0][0],a.faces[0][2]);
    else if (n=="ground_peer") {b.faces=a.faces; b.material={6}; a.faces.clear(); owner=2; material=6;}
    else if (n=="ground_prefer") {b.faces=a.faces; b.material={6};}
    else if (n=="ground_guide") {a.guide_surface=true; b.faces=a.faces; b.material={6}; owner=2; material=6;}
    else if (n=="ground_adjacent") {b.levels={.5}; b.level_material={8}; p.x=-1; owner=2; material=8;}
    else if (n=="ground_remote") {b.levels={.5}; b.level_material={8}; p.x=8; owner=0;}
    else if (n=="ground_island") {b.levels={.5}; b.level_material={8}; a.exits.clear(); p.x=-1; owner=0;}
    else return false;
    const auto hit=sim::footing(w,query,p);
    CHECK(bool(hit)==bool(owner));
    if (hit) CHECK(hit->room==owner && hit->material==material && std::abs(hit->z-height)<1e-8);
    return true;
}
bool impact_case(Name n) {
    const std::string labels[]={"FL","FC","FR","L","R","BL","BC","BR"};
    const double x[]={2,2,2,0,0,-2,-2,-2};
    const double y[]={.75,0,-.75,.9,-.9,.75,0,-.75};
    auto road=sample();
    auto& walls=road.cells[0].walls;
    TripState old{};
    old.drive.speed_m_s=7;
    bool damage=true,hit=true,spin=false;
    unsigned want=2,part=1,prior=0;
    double z=0;
    if (n=="wall_soft") {old.drive.speed_m_s=1.49; want=0;}
    else if (n=="wall_light") {old.drive.speed_m_s=1.5; want=1;}
    else if (n=="wall_medium") {old.drive.speed_m_s=6.99; want=1;}
    else if (n=="wall_strong") {old.drive.speed_m_s=13.99;}
    else if (n=="wall_heavy") {old.drive.speed_m_s=14; want=3;}
    else if (n=="wall_backing") {old.drive.speed_m_s=-9; part=6;}
    else if (n=="wall_locked") {damage=false; want=0;}
    else if (n=="wall_add") {prior=1; want=3;}
    else if (n=="wall_limit") {prior=3; want=4;}
    else if (n=="wall_max") {prior=4; want=4;}
    else if (n=="wall_below") {z=-2.61; hit=false; want=0;}
    else if (n=="wall_above") {z=2.31; hit=false; want=0;}
    else if (n=="wall_lower") z=-2.6;
    else if (n=="wall_upper") z=2.3;
    else if (n=="wall_sweep") {old.x=-3; part=1;}
    else if (n=="wall_clear") {old.y=2; hit=false; want=0;}
    else if (n=="wall_cross") {old.y=-2; hit=false; want=0;}
    else if (n=="wall_peer") {}
    else {
        unsigned i=0;
        for (;i<8;++i) {
            const std::string key[]={"fl","fc","fr","l","r","bl","bc","br"};
            if (n=="dent_"+key[i]) break;
            if (n=="spin_"+key[i]) {spin=true; break;}
        }
        if (i==8) return false;
        part=i;
    }
    const RoadPoint p=spin ? RoadPoint{-y[part],x[part],z} : RoadPoint{x[part],y[part],z};
    if (spin) old.yaw=1.5707963267948966;
    walls.push_back({p,p});
    if (n=="wall_peer") std::swap(walls,road.cells[1].walls);
    old.dents[part]=prior;
    auto now=old;
    if (n=="wall_sweep") now.x=6;
    CHECK(sim::contact(road,old,now,damage)==hit);
    CHECK(old.dents[part]==prior);
    for (unsigned i=0;i<8;++i) CHECK(now.dents[i]==(i==part?want:0u));
    const auto look=appearance(now,2,0);
    CHECK(look.level==2 && !look.damage);
    CHECK(look.keys.size()==(want ? 2u : 0u));
    if (want) {
        CHECK(look.keys.at("refer_Damage"+labels[part]+"Key")==want);
        CHECK(look.keys.at("refer_Damage1Key")==want);
    }
    return true;
}

bool navigation(Name n) {
    auto line=[](double a,double b) {
        return formats::Segment{0,1,1,1,{},{8,8},{{a,0,0},{b,0,0}}};
    };
    Catalog c{};
    auto& rooms=c.maps.emplace_back().way.rooms;
    rooms={{"a",{},{line(0,20)}},{"b",{},{line(20,40)}},{"c",{},{line(40,60)}}};
    auto& start=rooms[0].segments[0];
    auto& mid=rooms[1].segments[0];
    auto& end=rooms[2].segments[0];
    std::string from="a",to="c",reason;
    bool reverse=false;
    if (n=="trail_direct") {}
    else if (n=="trail_return") {reverse=true; std::swap(from,to);}
    else if (n=="trail_island") {mid.points[0][2]=.001; reason="disconnected";}
    else if (n=="trail_gap") {mid.points[0][0]+=.001; reason="disconnected";}
    else if (n=="trail_absent") {from="d"; reason="no_segment";}
    else if (n=="trail_unknown") {to="d"; reason="no_segment";}
    else if (n=="trail_empty") {mid.points.clear(); reason="disconnected";}
    else if (n=="trail_point") {start.points.resize(1); reason="no_segment";}
    else if (n=="trail_small") {start.points[1][0]=.0001; reason="no_segment";}
    else if (n=="trail_big") {end.points[1][0]=30000; reason="no_segment";}
    else if (n=="trail_closed") {start.flags=12; reason="no_segment";}
    else if (n=="trail_hidden") {mid.flags=97; reason="disconnected";}
    else if (n=="trail_tunnel") {start.flags=98; mid.flags=97;}
    else if (n=="trail_wrong") {mid.flags=8; reason="disconnected";}
    else if (n=="trail_right") start.flags=mid.flags=end.flags=4;
    else if (n=="trail_oneway") {start.flags=mid.flags=end.flags=8; reverse=true; std::swap(from,to);}
    else if (n=="trail_ramp") {start.flags=8; reason="disconnected";}
    else if (n=="trail_block") {end.flags=8; reason="disconnected";}
    else if (n=="trail_loop") {to=from;}
    else if (n=="trail_spawn") {to="";}
    else if (n=="trail_choice") {
        auto detour=line(20,40);
        detour.points.insert(detour.points.begin()+1,{30,10,0});
        rooms[1].segments.insert(rooms[1].segments.begin(),detour);
    } else if (n=="trail_other") {
        auto inactive=line(700,740); inactive.flags=32;
        rooms[0].segments.push_back(inactive);
    } else if (n=="trail_parallel") {
        rooms[2].segments.push_back(line(90,160));
    } else if (n=="trail_region") {
        c.maps.push_back({"x",0,{"y",{rooms[2]}, {}}});
        c.maps[0].way.rooms.resize(2);
    } else return false;
    auto result=trail(c,from,to);
    if (!reason.empty()) {
        CHECK(std::holds_alternative<base::Diagnostic>(result));
        CHECK(std::get<base::Diagnostic>(result).reason==reason);
        return true;
    }
    const auto t=checked(std::move(result));
    CHECK(t.from==from && t.to==to && t.path.size()>2);
    if (to.empty() || to==from) {
        CHECK(std::abs(t.start.x-4)<1e-8 && std::abs(t.length-13.2)<1e-8);
    } else {
        CHECK(t.start.x==(reverse?50:10) && t.path.back().x==(reverse?10:50));
        CHECK(std::abs(t.length-40)<1e-8);
    }
    for (auto p:t.path) CHECK(p.y==(reverse?2:-2) && p.z==0);
    return true;
}
bool driving(Name n) {
    sim::Cruise pilot;
    TripState s{};
    Trail t;
    t.path={{0,0,0},{5,0,0},{10,0,0},{15,0,0},{20,0,0}};
    if (n=="steer_empty") {t.path.clear(); CHECK(pilot.command(t,s).pedals.brake==1000 && !pilot.arrived(t,s));}
    else if (n=="steer_left") {s.y=-2; CHECK(pilot.command(t,s).steer>0);}
    else if (n=="steer_right") {s.y=2; CHECK(pilot.command(t,s).steer<0);}
    else if (n=="steer_start") {const auto q=pilot.command(t,s); CHECK(!q.steer && q.pedals.throttle==1000 && !q.pedals.brake);}
    else if (n=="steer_fast") {s.drive.speed_m_s=20; CHECK(pilot.command(t,s).pedals.brake>0);}
    else if (n=="steer_stop") {s.x=18; CHECK(pilot.command(t,s).pedals.brake==1000 && pilot.arrived(t,s));}
    else if (n=="steer_rolling") {s.x=20; s.drive.speed_m_s=.051; pilot.command(t,s); CHECK(!pilot.arrived(t,s));}
    else if (n=="steer_far") {s.x=17; pilot.command(t,s); CHECK(!pilot.arrived(t,s));}
    else if (n=="steer_limit") {s.x=28; t.path.push_back({25,0,0}); pilot.command(t,s); CHECK(pilot.progress()==4);}
    else if (n=="steer_restart") {s.x=20; pilot.command(t,s); t.path.resize(2); pilot.command(t,s); CHECK(pilot.progress()==1);}
    else if (n=="steer_back") {s.x=15; pilot.command(t,s); s.x=0; pilot.command(t,s); CHECK(pilot.progress()==3);}
    else if (n=="steer_joint") {
        t.path={{0,0,0},{.1,1,0},{2,0,0},{4,0,0}};
        s.x=2; pilot.command(t,s); CHECK(pilot.progress()==2);
    }
    else if (n=="steer_curve") {
        t.path={{0,0,0},{2,0,0},{4,0,0},{4,2,0},{4,4,0}};
        s.drive.speed_m_s=12; CHECK(pilot.command(t,s).pedals.brake>0);
    }
    else if (n=="steer_cross") {t.path.push_back({0,0,1}); pilot.command(t,s); CHECK(!pilot.arrived(t,s));}
    else return false;
    return true;
}
bool fixture_case(Name n) {
    fixture::Store store({});
    Catalog c{};
    WorldStream world(store,c);
    WorldOptions opts;
    std::string room="room_zz",reason="invalid_profile";
    if (n=="load_short") {room="room_a"; reason="invalid_room";}
    else if (n=="load_prefix") {room="fake_aa"; reason="invalid_room";}
    else if (n=="load_path") {room="room_ab/xx"; reason="invalid_room";}
    else if (n=="load_dot") {room="room_ab.."; reason="invalid_room";}
    else if (n=="load_long") {room+=std::string(28,'x'); reason="invalid_room";}
    else if (n=="load_quality") opts.quality=3;
    else if (n=="load_level") opts.level=3;
    else if (n=="load_shallow") opts.hops=0;
    else if (n=="load_deep") opts.hops=3;
    else if (n=="load_event") opts.event=18;
    else if (n=="load_missing") {room="room_ab_000"; reason="cannot_read";}
    else return false;
    auto result=world.load(room,opts);
    CHECK(std::holds_alternative<base::Diagnostic>(result));
    CHECK(std::get<base::Diagnostic>(result).reason==reason && !world.reads() && !world.drops());
    return true;
}
bool selection(Name n) {
    const std::string keys[]={"","FallAB1Key","FallAB2Key","FallAB3Key","FallABDA1Key","FallABDA2Key",
        "FallAC1Key","FallAC2Key","FallAC3Key","FloodAWKey","FloodAX1Key","FloodAX2Key",
        "K_CLOSE_BB0","CLOSE_BD_L","CLOSE_BD_R","FallDA1Key","FallDA2Key","FallDA3Key",""};
    for (unsigned i=0;i<19;++i) if (n=="switch_"+std::to_string(i)) {
        CHECK(event_key(i)==(keys[i].empty()?"":"refer_"+keys[i]));
        return true;
    }
    TripState s{};
    s.dents={1,0,2,4,0,0,1,0};
    formats::Segment line{0,1,1,1,{},{8,8},{{0,0,0},{4,4,8},{8,0,0}}};
    if (n=="look_floor") CHECK(appearance(s,1,4).keys.empty());
    else if (n=="look_max") CHECK(appearance(s,1,1).keys.at("refer_Damage1Key")==4);
    else if (n=="look_keys") CHECK(appearance(s,1,1).keys.size()==3);
    else if (n=="look_repair") {s.dents={}; CHECK(appearance(s,1,0).keys.empty());}
    else if (n=="lane_empty") {line.points.clear(); CHECK(lane(line,.1).x==0);}
    else if (n=="lane_before") CHECK(lane(line,-2).x==0);
    else if (n=="lane_after") CHECK(lane(line,2).x==8);
    else if (n=="lane_height") CHECK(lane(line,.5).z==4);
    else if (n=="lane_bend") CHECK(lane(line,.5).y==2);
    else if (n=="lane_offset") CHECK(std::abs(lane(line,.5,3).y+1)<.0001);
    else if (n=="lane_cubic") {line.points.push_back({12,0,0}); CHECK(lane(line,.5).y==1.5);}
    else if (n=="lane_poly") {line.points.resize(5); CHECK(lane(line,.25).y==4);}
    else if (n=="lane_still") {line.points.resize(1); CHECK(lane(line,.25,1).x==0);}
    else return false;
    return true;
}
bool slope_trip(Name n) {
    if (n.substr(0,5)!="trip_") return false;
    auto road=std::make_shared<RoadWindow>(sample());
    auto& a=road->cells.front();
    a.exits.clear();
    auto slope=n=="trip_climb"?.15:n=="trip_descend" || n=="trip_reverse"?-.18:0.;
    const double bank=n=="trip_bank"?.09:0.;
    auto pt=[&](double x,double y){return RoadPoint{x,y,x*slope+y*bank};};
    a.faces={{pt(-80,-10),pt(80,-10),pt(-80,10)},{pt(-80,10),pt(80,-10),pt(80,10)}};
    a.material={4,4};
    Passage passage;
    passage.world=road;
    Spawn start{0,0,0,0,n=="trip_fall"?2.:0.,n=="trip_reverse"?-2000:0};
    if (n=="trip_solid") a.walls.push_back({pt(1,-1),pt(1,1)});
    if (n=="trip_block") a.walls.push_back({pt(9,-4),pt(9,4)});
    if (n=="trip_void") start.x=100;
    auto trip=session::Trip::create(session::synthetic_vehicle(),passage,start);
    if (n=="trip_solid" || n=="trip_void") {CHECK(!trip); return true;}
    CHECK(trip && !trip->missing() && trip->state().free_drive);
    CHECK(std::abs(trip->state().pitch-slope)<1e-8 && std::abs(trip->state().roll-bank)<1e-8);
    if (n=="trip_empty") {CHECK(!trip->replace({}) && !trip->replace(std::make_shared<RoadWindow>())); return true;}
    if (n=="trip_stale") {
        auto stale=std::make_shared<RoadWindow>(*road);
        std::swap(stale->cells[0],stale->cells[1]);
        CHECK(!trip->replace(stale)); return true;
    }
    if (n=="trip_swap") {CHECK(trip->replace(std::make_shared<RoadWindow>(*road))); return true;}
    if (n!="trip_reverse" && n!="trip_motion" && n!="trip_climb" && n!="trip_descend" &&
        n!="trip_bank" && n!="trip_block" && n!="trip_fall") return false;
    TripInput keys{};
    keys.pedals.selector=n=="trip_reverse"?Selector::reverse:Selector::drive;
    keys.pedals.throttle=1000;
    unsigned landed_count=0,impacts=0;
    for (unsigned i=0;i<240;++i) {
        CHECK(trip->step(keys)==session::Step::advanced);
        const auto& s=trip->state();
        if (s.events&landed) ++landed_count;
        if (s.events&impact) ++impacts;
        if (n!="trip_fall") CHECK(s.contacts==4 && s.surface==4);
    }
    const auto& end=trip->state();
    if (n=="trip_fall") CHECK(landed_count && end.contacts==4);
    else if (n=="trip_block") CHECK(impacts==1 && end.x<7 && end.dents[1]>0);
    else if (n=="trip_reverse") CHECK(end.x<0);
    else CHECK(end.x>1);
    return true;
}

bool chart_case(Name n) {
    if (n.substr(0,6)!="chart_") return false;
    Catalog catalog{};
    if (n=="chart_empty") {
        CHECK(std::holds_alternative<base::Diagnostic>(chart(catalog))); return true;
    }
    formats::Room room;
    room.name="room_ab_018";
    room.nodes={{"mapBenzo_a",{-8,-8,0},{},1},{"mapSto_b",{8,8,2},{},2},
                {"node_store_0612",{0,0,5},{},0},{"debris_ac20",{0,0,0},{},0}};
    room.segments={{0,1,1,1,{},{8,8},{{-10,-10,0},{0,10,0},{10,10,0}}},
                   {0,64,1,1,{},{8,8},{{10,-10,0},{-10,10,0}}}};
    catalog.maps.push_back({"x",0,{"y",{room},{}}});
    const auto plan=checked(chart(catalog));
    CHECK(plan.lines.size()==1 && plan.lines[0].size()==13 && plan.atlas.points.size()==3);
    presentation::TravelMap map;
    TripState s{};
    Scene scene;
    Trail path;
    if (n=="chart_off") {
        CHECK(!presentation::append_chart(scene,map,plan,path,s).area.width && scene.meshes.empty());
        return true;
    }
    map.tab();
    if (n=="chart_local") map.tab();
    if (n=="chart_filter") map.filter(1);
    auto page=presentation::append_chart(scene,map,plan,path,s);
    CHECK(scene.meshes.size()==2 && scene.materials.size()==2);
    CHECK(page.roads==1 && page.area.width==512);
    if (n=="chart_local" || n=="chart_filter") CHECK(page.places==1);
    else if (n=="chart_world") CHECK(page.places==3 && !page.recenter(s));
    else if (n=="chart_edge") {s.y=10; CHECK(page.recenter(s));}
    else if (n=="chart_target") {
        Scene marked;
        path.to="x"; path.path={{-5,0,0},{7,-1,0}};
        presentation::append_chart(marked,map,plan,path,s);
        CHECK(scene.materials[0].rgba!=marked.materials[0].rgba);
    } else {
        presentation::TruckFrame f;
        f.frame=presentation::collect(scene,{},{1,0,0});
        f.transforms.resize(2);
        TripState q{}; q.x=3; q.yaw=1.57079632679;
        page.update(f,2,s,q,.5);
        const auto& a=f.transforms[1];
        if (n=="chart_arrow") CHECK(a[0]>0 && std::abs(a[1]-2*a[0])<1e-6);
        else if (n=="chart_pose") CHECK(a[12]>f.transforms[0][12] && a[13]==f.transforms[0][13]);
        else if (n=="chart_aspect") CHECK(f.transforms[0][0]*2==f.transforms[0][5]);
        else if (n=="chart_unlit") CHECK(f.frame.commands[0].unlit && f.frame.commands[1].unlit);
        else if (n=="chart_depth") CHECK(a[14]<f.transforms[0][14]);
        else if (n=="chart_mesh") CHECK(presentation::validate(scene,f.frame));
        else return false;
    }
    return true;
}

bool test(Name n) {
    return chart_case(n) || slope_trip(n) || crossing(n) || deck(n) || impact_case(n) || navigation(n) ||
           driving(n) || fixture_case(n) || selection(n);
}
} // namespace
int main(int argc,char** argv) try {
    std::ios::sync_with_stdio(false);
    if (argc==3 && Name(argv[1])=="--survey") return survey(argv[2]);
    return atomic_main(argc,argv,test);
} catch (const reht2::base::Diagnostic& d) {
    std::cerr << d.path << " " << d.offset << " " << d.field << " " << d.reason << '\n';
    return 1;
}
