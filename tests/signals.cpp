#include "atomic.hpp"
#include "store.hpp"

#include <reht2/assets/itinerary.hpp>
#include <reht2/sim/traffic.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using namespace fixture;

Bytes scene(std::string_view fault) {
    Bytes b{'b','3','d',0};
    const auto push=[&](std::uint32_t x){ append(b,word(x)); };
    const auto number=[&](float x){ push(0); put_float(b,b.size()-4,x); };
    const auto node=[&](unsigned kind,std::string_view name="") {
        push(333);
        b.insert(b.end(),name.begin(),name.end());
        b.resize(b.size()+32-name.size());
        push(kind);
    };
    const auto plane=[&](float x,float offset,unsigned children) {
        node(9);
        append(b,Bytes(16));
        number(x); number(0); number(0); number(offset);
        push(children);
    };
    for (auto x:{0u,6u,1u,7u,0u,0u,111u}) push(x);
    node(19,"room_s");
    push(1);
    const auto count=fault=="partial" ? 3u : 4u;
    for (unsigned i=0;i<4;++i) plane(1,100,i==3 ? count : 1);
    for (unsigned i=0;i<count;++i) {
        plane(3,120,1);
        plane(1,35,1);
        plane(fault=="unit" ? 2.f : 1.f,-55,2);
        node(13);
        append(b,Bytes(16));
        push(29);
        push(fault=="code" ? 42u : fault=="channel" ? 41u : 40u);
        push(0);
        push(555);
        push(444);
        node(13);
        append(b,Bytes(16));
        push(29);
        push(fault=="duplicate" ? 0u : i*10);
        push(fault=="count" ? 2u : 4u);
        number(fault=="opposite" ? -1.f : fault=="unit" ? 2.f : 1.f);
        number(0); number(0);
        number(fault=="nan" ? std::numeric_limits<float>::quiet_NaN() : fault=="offset" ? -555.f : -55.f);
        for (auto end:{555u,555u,555u,555u}) push(end);
    }
    for (auto x:{555u,555u,555u,555u,555u,222u}) push(x);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size);
    put(b,20,size-7);
    return b;
}

void decode(std::string_view name) {
    Store files({{"env/s.b3d",scene(name)}});
    assets::Catalog catalog{};
    catalog.maps.push_back({"env/s.way",0,{"s",{{"room_s",{},{}}},{}}});
    TrafficSignals grid;
    grid.rooms["previous"]={};
    const auto result=assets::route_fences(files,catalog,{},nullptr,{"room_s"},&grid);
    if (name=="map" || name=="offset") {
        CHECK(std::holds_alternative<std::vector<Fence>>(result));
        CHECK(grid.rooms.size()==1 && grid.rooms.count("room_s"));
        const TruckPose p{40,0,0,0};
        const auto* arm=approach(grid,"room_s",p);
        CHECK(arm && arm->line.side(p)==-15.);
        CHECK(arm->distance.side(p)==(name=="offset" ? -515. : -15.));
        CHECK(grid.rooms.at("room_s")[3].code==30);
    } else {
        CHECK(std::holds_alternative<base::Diagnostic>(result));
        CHECK(grid.rooms.size()==1 && grid.rooms.count("previous"));
    }
}

void timing(std::string_view name) {
    if (name=="cycle") {
        for (unsigned t=0;t<7200;++t) {
            const auto time=signal_clock(t);
            CHECK(time.phase==t%3600/300);
            CHECK(time.frames[0]==signal_clock(t,1800).frames[1]);
            for (unsigned i=0;i<4;++i) {
                const auto open=t%3600>=1800 && t%3600<3300;
                CHECK(time.allows(10*i)==(open!=(i%2==1)));
                CHECK(time.allows(10*i+1)!=time.allows(10*i));
            }
        }
    } else if (name=="flash") {
        for (unsigned i=0;i<5;++i) {
            const auto t=1200+60*i;
            CHECK(signal_clock(t).frames[0]==i%2 && signal_clock(t).frames[1]==3+i%2);
            CHECK(signal_clock(t+59).frames==signal_clock(t).frames);
            CHECK(signal_clock(t+1800).frames[0]==3+i%2);
        }
    } else if (name=="yellow") {
        const auto first=signal_clock(1500),second=signal_clock(3300);
        CHECK(first.frames[0]==2 && first.frames[1]==5 && first.allows(10));
        CHECK(second.frames[0]==5 && second.frames[1]==2 && !second.allows(0));
        CHECK(!signal_clock(1799).allows(0) && signal_clock(1800).allows(0));
        CHECK(signal_clock(3299).allows(0) && signal_clock(3300).allows(10));
    } else if (name=="anticipate") {
        CHECK(!signal_clock(1300).stop(10,25.,15.));
        CHECK(signal_clock(1650).stop(10,25.,15.));
        CHECK(!signal_clock(1650).stop(10,5.,15.));
        CHECK(signal_clock(1799).stop(10,5.,15.));
        CHECK(!signal_clock(3300).stop(10,30.,0.));
        CHECK(!signal_clock(0).stop(0,-50.,10.));
    } else if (name=="exit") {
        for (unsigned i=0;i<12;++i) {
            const auto c=signal_clock(300*i);
            CHECK(c.allows(40) && c.allows(41) && !c.allows(2) && !c.allows(50));
        }
    } else {
        CHECK(name=="wrap");
        CHECK(signal_clock(3599,1).phase==0);
        CHECK(signal_clock(UINT64_MAX,UINT32_MAX).phase==(UINT64_MAX%3600+UINT32_MAX%3600)%3600/300);
    }
}

void test(std::string_view key) {
    if (key.substr(0,5)=="data.") return decode(key.substr(5));
    if (key.substr(0,5)=="time.") return timing(key.substr(5));
    TrafficSignals grid;
    auto& arm=grid.rooms["first"][0];
    arm.line=arm.distance={1,0,0,-80};
    arm.bounds[4]={1,-1,0,-20};
    arm.bounds[5]={1,1,0,-20};
    TruckPose p{76,0,0,0};
    CHECK(approach(grid,"first",p)==&arm);
    if (key=="line") {
        CHECK(!approach(grid,"first",{80,0,0,0}));
        CHECK(!approach(grid,"first",{80.01,0,0,0}));
        CHECK(approach(grid,"first",{79.99,0,0,0}));
    } else if (key=="heading") {
        p.yaw=3.141592653589793;
        CHECK(!approach(grid,"first",p));
    } else if (key=="bounds") {
        CHECK(!approach(grid,"first",{30.,12.,0.,0.}));
        CHECK(!approach(grid,"first",{30.,-12.,0.,0.}));
        CHECK(approach(grid,"first",{30.,10.,0.,0.}));
    } else if (key=="room") {
        Itinerary route;
        route.legs={{"first",76000,false},{"second",130000,false}};
        CHECK(approach(grid,route,75.99,p)==&arm);
        CHECK(!approach(grid,route,76.,p) && !approach(grid,route,130.,p));
    } else if (key=="queue") {
        CHECK(queue_limit(0.,14.,8.)==0.);
        CHECK(queue_limit(0.,26.,10.)<6.);
        CHECK(queue_limit(8.,26.,10.)>=8.);
        CHECK(queue_limit(16.,40.,18.)>=18.);
        CHECK(queue_limit(-2.,8.,3.)==0.);
    } else if (key=="manual" || key=="stop") {
        SignalCounts count;
        bool waiting=false;
        for (unsigned i=0;i<120;++i) count.observe(&arm,signal_clock(i),p,p,0.,waiting);
        CHECK(waiting && count.waiting_ticks==120 && count.stops==1 && count.restarts==0);
        const auto time=signal_clock(key=="manual" ? 800 : 2000);
        count.observe(&arm,time,p,{81,0,0,0},4.,waiting);
        CHECK(count.crossed==1 && count.forbidden==(key=="manual" ? 1u : 0u));
        CHECK(count.restarts==(key=="stop" ? 1u : 0u));
        count.observe(nullptr,time,p,p,0.,waiting);
        CHECK(!waiting);
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view key) {
    test(key);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
