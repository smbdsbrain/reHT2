#include "atomic.hpp"
#include "check.hpp"
#include "fixtures.hpp"
#include <reht2/formats/scene.hpp>
#include <reht2/sim/traffic.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;

constexpr double pi=3.14159265358979323846;
constexpr auto start=RoadWorks::first_tick;

TrafficNetwork network(Hazard kind=Hazard::construction,unsigned active=0) {
    TrafficNetwork map;
    auto& e=map.events.emplace();
    e.active=active;
    e.permanent.push_back({1,{-40.,20.,0.},0.});
    RoadSite s;
    s.id="work";
    s.key="gate";
    s.kind=kind;
    s.focus=s.centre={500.,0.,0.};
    s.dx=1.;
    s.half=16.;
    s.walls.push_back({{500.,-12.,0.},{500.,kind==Hazard::lane ? 0. : 12.,0.}});
    s.rollers.push_back({2,{485.,-10.,0.},pi*.5});
    e.sites.push_back(s);
    return map;
}

void decode(std::string_view key) {
    using namespace fixture;
    Bytes b{'b','3','d',0};
    const auto push=[&](std::uint32_t x){ append(b,word(x)); };
    const auto value=[&](float x){ push(0); put_float(b,b.size()-4,x); };
    const auto label=[&](std::string_view name) {
        b.insert(b.end(),name.begin(),name.end());
        b.resize(b.size()+32-name.size());
    };
    for (auto v:{0u,6u,1u,7u,0u,0u,111u,333u}) push(v);
    label("gate");
    push(21);
    append(b,Bytes(16));
    push(2); push(0); push(2);
    const auto actor=[&](bool spark) {
        push(333);
        label("person");
        push(40);
        value(2); value(3); value(4); value(0);
        label("");
        label(spark ? "$$WeldingSparkles" : "$$People");
        push(0); push(0);
        push(spark ? (key=="count" ? 5 : 6) : 0);
        if (spark) {
            value(9); value(key=="nan" ? std::numeric_limits<float>::quiet_NaN() : 1.f);
            value(8); value(0); value(1); value(0);
        }
        push(555);
    };
    actor(false);
    push(444);
    if (key=="rail" || key=="large") {
        push(333); label("sharp_hfence_"); push(20);
        append(b,Bytes(16));
        push(key=="large" ? 1025 : 2);
        push(0); push(0); push(1); push(0);
        value(4); value(5); value(6); value(7); value(8); value(9);
        push(555);
    } else actor(true);
    push(555); push(222);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size);
    put(b,20,size-7);
    const auto parsed=formats::parse_barriers("work.b3d",{b.data(),b.size()},{"test"});
    if (key=="large" || key=="nan" || key=="count") {
        CHECK(std::holds_alternative<base::Diagnostic>(parsed));
        return;
    }
    CHECK(std::holds_alternative<formats::B3d>(parsed));
    const auto& gate=std::get<formats::B3d>(parsed).roots.at(0);
    CHECK(gate.action==2 && !gate.argument && gate.children.size()==2);
    const auto& a=gate.children.front();
    const auto& b2=gate.children.back();
    CHECK(!a.frame && a.space[0]==2 && b2.frame==1);
    if (key=="actors") CHECK(b2.space[0]==9 && b2.space[2]==8 && b2.space[4]==1);
    else CHECK(key=="rail" && b2.rail.size()==2 && b2.rail[0][1]==5 && b2.rail[1][2]==9);
}

void clock_test(std::string_view key) {
    RoadWorks w;
    auto map=network();
    auto& e=*map.events;
    Location p{};
    if (key=="period") {
        CHECK(RoadWorks::interval(0)==72000 && RoadWorks::interval(299)==899*hz);
        CHECK(RoadWorks::interval(300)==start && RoadWorks::interval(673)==673*hz);
        return;
    }
    if (key=="radius") {
        CHECK(!RoadWorks::distant(p,{300.,0.,400.}));
        CHECK(RoadWorks::distant(p,{300.,0.,400.001}));
        CHECK(!RoadWorks::distant(p,{499.999,0.,0.}));
        return;
    }
    if (key=="repeat" || key=="neighbour") {
        auto other=e.sites.front();
        other.id="next";
        other.key="other";
        other.focus[0]+=key=="repeat" ? 500.001 : 500.;
        e.sites.push_back(other);
    }
    CHECK(w.prepare(map,5));
    CHECK(w.next()==72000 && !w.update(map,71999,nullptr) && !w.draws() && !e.current());
    if (key=="boundary") {
        CHECK(!w.update(map,start,&p));
        CHECK(w.tries()==5 && w.draws()==6 && !e.current() && !w.deferred());
        p[0]=-.001;
        CHECK(w.update(map,w.next(),&p) && e.active==1 && w.draws()==8);
        return;
    }
    CHECK(w.update(map,start,nullptr) && e.current() && w.draws()==2 && w.tries()==1);
    const auto at=w.next();
    CHECK(at>=start*2 && at<=start+899*hz);
    if (key=="once") {
        CHECK(!w.update(map,start,nullptr) && !w.update(map,at-1,nullptr) && w.switches()==1);
    } else if (key=="defer") {
        CHECK(!w.update(map,at,&p) && w.deferred()==1 && w.tries()==1 && w.draws()==3);
        CHECK(e.active==1 && w.next()>=at+start);
    } else if (key=="neighbour" || key=="retry") {
        CHECK(!w.update(map,at,nullptr) && w.tries()==6 && w.draws()==8 && w.events()==1);
    } else if (key=="repeat") {
        auto second=map;
        second.events->active=0;
        RoadWorks b;
        CHECK(b.prepare(second,5));
        constexpr auto later=40*start;
        while (w.next()<=later) w.update(map,w.next(),nullptr);
        CHECK(b.update(second,later,nullptr) && w.events()>20);
        CHECK(w.events()==b.events() && w.next()==b.next() && w.draws()==b.draws());
        CHECK(second.events->active==e.active && w.draws()==w.tries()+w.switches());
    } else if (key=="bounds") {
        CHECK(!w.update(map,UINT64_MAX,nullptr) && !w.update(map,1,nullptr));
        CHECK(w.next()==at && w.draws()==2 && !w.prepare(map,9));
    } else CHECK(false);
}

void geometry(std::string_view key) {
    auto map=network(key=="water" ? Hazard::flood : Hazard::construction,1);
    RoadWorks w;
    CHECK(w.prepare(map,0) && !w.select(map,2) && map.events->active==1);
    if (key=="water") {
        auto& water=map.water;
        water.rooms["river"].push_back({2.,{},false,"refer_gate",1});
        water.frames["river2"]=1;
        CHECK(water.submerged("river",{}));
        CHECK(w.select(map,0) && !water.submerged("river",{}) && water.frames.at("river2")==1);
    } else if (key=="roller") {
        CHECK(!w.clear({485.,-6.57,0.},.01) && w.clear({485.,-6.,0.},.1));
        CHECK(!w.clear({483.65,-9.,0.},.01) && w.clear({483.,-9.,0.},.5));
        CHECK(!w.clear({485.,-13.47,0.},.01) && w.clear({485.,-13.47,3.},.1));
    } else if (key=="permanent") {
        CHECK(!w.clear({-36.57,20.,0.},.01) && w.select(map,0));
        CHECK(!w.clear({-36.57,20.,0.},.01) && w.clear({485.,-6.57,0.},.1));
    } else if (key=="reverse" || key=="hit" || key=="plant") {
        const double x=key=="plant" ? 485. : 500.;
        const double y=key=="plant" ? -10. : 0.;
        const double d=key=="reverse" ? -7. : 7.;
        const auto yaw=d>0. ? 0. : pi;
        Motion crossing{{x-d,y,0.,yaw},{x+d,y,0.,yaw},5400.,14.,Body::truck};
        auto free=crossing;
        const auto hit=w.resolve(crossing);
        CHECK(hit && hit.time<1. && (crossing.to.x-x)*d<0.);
        CHECK(w.select(map,0) && !w.resolve(free) && free.to.x==x+d);
    } else CHECK(false);
}

void invalid(std::string_view key) {
    RoadWorks w;
    auto map=network();
    auto& e=*map.events;
    auto& s=e.sites[0];
    const double bad=std::numeric_limits<double>::quiet_NaN();
    if (key=="active") e.active=2;
    else if (key=="clock") e.clock=UINT64_MAX;
    else if (key=="roller") e.permanent[0].yaw=bad;
    else if (key=="axis") s.dx=.001;
    else if (key=="height") s.focus[2]=bad;
    else if (key=="size") s.half=-5.;
    else if (key=="wall") s.walls[0].a[0]=bad;
    else if (key=="count") e.sites.resize(257);
    else if (key=="empty") e.sites.clear();
    else if (key=="off") map.events.reset();
    else CHECK(false);
    CHECK(!w.prepare(map,0));
}

void lane(std::string_view key) {
    auto map=network(Hazard::lane,1);
    auto& site=map.events->sites[0];
    const auto at=[&](double x,double y,double z=0.,double dir=0.) {
        return WorkLane::project(site,{x,y,z,dir});
    };
    if (key=="right") CHECK(std::abs(at(500.,-8.).adjust(site)-11.2)<1e-6);
    else if (key=="other") CHECK(std::abs(at(500.,9.,0.,pi).adjust(site)-.6)<1e-6);
    else if (key=="parallel") CHECK(!at(500.,26.).inside && !at(500.,0.,19.).inside);
    else if (key=="across") CHECK(!at(500.,0.,0.,pi*.5).inside);
    else if (key=="taper") {
        CHECK(at(350.,-4.).adjust(site)==0. && at(420.,-4.).adjust(site)>0.);
        CHECK(at(420.,-4.).adjust(site)<at(450.,-4.).adjust(site));
        CHECK(at(420.,-4.).adjust(site)==at(580.,-4.).adjust(site));
    } else if (key=="halt") {
        site.kind=Hazard::construction;
        CHECK(at(476.,0.).limit(site)==0. && at(524.,0.,0.,pi).limit(site)==0.);
        CHECK(at(475.,0.).limit(site)==2. && at(527.,0.).limit(site)>100.);
    } else if (key=="median") {
        LaneShift edge{true,true,false,120.};
        CHECK(edge.offset(40.,-8.)==-8. && edge.offset(106.,-8.)==3.5);
        CHECK(edge.offset(60.,-8.)>-8. && edge.offset(60.,-8.)<3.);
        edge.from_a=true;
        CHECK(edge.offset(14.,-8.)==3.5 && edge.offset(80.,-8.)==-8.);
    } else CHECK(false);
}

void road(std::string_view key) {
    const bool bypass=key=="split" || key=="pilot",idle=key=="idle";
    auto map=network(bypass ? Hazard::lane : Hazard::construction,idle ? 0u : 1u);
    TrafficLink link;
    link.a=0; link.b=1;
    link.width=24.;
    link.room="bridge";
    link.marks={{{0.,0.,0.},0.},{{1000.,0.,0.},1000.}};
    map.links.push_back(link);
    TrafficGoal goal;
    goal.vertex=1;
    goal.point=link.marks.back().xyz;
    goal.node=7;
    goal.next={{1000.,0,true},{0.}};
    map.goals.push_back(goal);
    goal.vertex=0;
    goal.node=8;
    goal.point={};
    goal.next={{0.},{1000.,0,false}};
    map.goals.push_back(goal);
    Itinerary route;
    route.marks={{{0.,0.,0.},0},{{1000.,0.,0.},1000000,24}};
    route.receiver=ReceivingArea{{1000.,0.,0.}};
    route.legs={{"bridge",1000000,false,0,true}};
    VehicleSpec spec{};
    spec.body=Body::car;
    spec.mass_kg=2000;
    Variant v;
    v.id=8;
    v.kind=VehicleKind::car;
    v.traffic=true;
    v.horsepower=400;
    TrafficStream flow;
    Fences walls;
    std::vector<RoadCar> cars(2);
    TrafficStream::Moves moves{};
    CHECK(flow.prepare(route,walls,{spec},{v},14,2));
    CHECK(flow.connect(route,std::move(map)));
    if (key=="spawn") {
        CHECK(!flow.place(cars,8,0,500.,0,0.,walls));
        CHECK(flow.select_worksite(0) && flow.place(cars,8,0,500.,0,0.,walls));
        return;
    }
    CHECK(flow.place(cars,8,0,370.,0,12.,walls));
    CHECK(flow.place(cars,8,0,630.,1,12.,walls));
    if (key=="pilot") {
        CHECK(flow.right(route,500.)>3.1 && flow.right(route,200.)<0.);
        CHECK(flow.select_worksite(0) && flow.right(route,500.)<0.);
        return;
    }
    CHECK(bypass || idle || key=="resume" || key=="stop");
    bool paired=false;
    for (unsigned tick=1;tick<=(idle ? 1800u : 3600u);++tick) {
        if (key=="resume" && tick==1750) CHECK(flow.select_worksite(0));
        flow.update(route,cars,tick,std::nullopt,nullptr,0,moves,&walls);
        flow.commit(cars,moves,walls);
        CHECK(!flow.counts().contacts && cars[0].live() && cars[1].live());
        if (std::abs(cars[0].cab.x-500.)<4. && std::abs(cars[1].cab.x-500.)<4.) {
            if (bypass) CHECK(cars[0].cab.y>3. && cars[1].cab.y>8.);
            paired=true;
        }
        if (tick==1749 && !bypass && !idle)
            CHECK(!cars[0].speed && !cars[1].speed && cars[0].cab.x<480. && cars[1].cab.x>520.);
    }
    if (key=="stop") CHECK(!cars[0].speed && !cars[1].speed && !paired);
    else CHECK(paired && cars[0].cab.x>570. && cars[1].cab.x<430.);
}
} // namespace

static bool run_case(std::string_view name) {
    const auto group=name.substr(0,name.find('.')),key=name.substr(name.find('.')+1);
    if (group=="data") decode(key);
    else if (group=="time") clock_test(key);
    else if (group=="hit") geometry(key);
    else if (group=="bad") invalid(key);
    else if (group=="lane") lane(key);
    else if (group=="road") road(key);
    else CHECK(false);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
