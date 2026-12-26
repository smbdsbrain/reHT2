#pragma once
#include "check.hpp"
#include <reht2/session/radio.hpp>
#include <reht2/sim/traffic.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace patrol_world {
using namespace reht2;
using namespace sim;
using namespace model;
inline Itinerary road() {
    Itinerary r;
    r.from="0101";
    r.to="0200";
    r.marks={{{0,0,0},0},{{650,0,0},650000,14},{{1300,0,0},1300000,14},{{2000,0,0},2000000,14}};
    r.legs={{"road",2000000,false,0,true}};
    r.pricing=FreightDistances{2000,2500};
    r.receiver=ReceivingArea{{2000,0,0},1,0,7.5,2,2,200};
    return r;
}

inline TrafficNetwork network(bool lights=false) {
    TrafficNetwork map;
    TrafficLink link;
    link.a=0; link.b=1;
    link.width=14.;
    link.room="road";
    link.marks={{{0.,0.,0.},0.},{{2000.,0.,0.},2000.}};
    map.links.push_back(link);
    TrafficGoal goal;
    goal.vertex=1;
    goal.point=link.marks.back().xyz;
    goal.node=7;
    goal.next={{2000.,0,true},{0.}};
    map.goals.push_back(goal);
    goal.vertex=0;
    goal.node=8;
    goal.point={};
    goal.next={{0.},{2000.,0,false}};
    map.goals.push_back(goal);
    link.a=2; link.b=3; link.flags=16;
    link.room="minor";
    link.marks={{{100.,-110.,0.},0.},{{100.,1890.,0.},2000.}};
    map.links.push_back(link);
    goal.vertex=3;
    goal.node=9;
    goal.point=link.marks.back().xyz;
    goal.next={{},{},{2000.,1,true},{0.}};
    map.goals.push_back(goal);
    if (lights) {
        auto& arm=map.signals.rooms["road"][0];
        arm.line=arm.distance={1.,0.,0.,-100.};
        arm.code=0;
    }
    return map;
}

inline VehicleSpec car() {
    VehicleSpec v{};
    v.body=Body::car;
    v.mass_kg=2000;
    return v;
}

inline Variant variant(bool police=true) {
    Variant v;
    v.id=police ? 9 : 8;
    v.kind=VehicleKind::car;
    v.police=police;
    v.traffic=!police;
    v.horsepower=400;
    return v;
}

struct World {
    TrafficStream flow;
    Itinerary route=road();
    Fences walls;
    std::vector<RoadCar> cars;
    RoadUser player{{45.,-55.,0.,0.},0.};
    TrafficStream::Moves moves{};
    unsigned tick=0;
    explicit World(unsigned other=0,bool lights=false) : cars(other) {
        CHECK(flow.prepare(route,walls,{car()},{variant(),variant(false)},14,other));
        CHECK(flow.connect(route,network(lights)));
    }
    bool add(std::vector<PatrolStart> grid={{0,0,55.,9.}}) {
        return flow.deploy(cars,walls,{car()},{variant(false),variant()},grid);
    }
    void run(unsigned ticks,bool observe=true) {
        while (ticks--) {
            ++tick;
            const auto at=observe ? std::optional<double>{player.cab.x} : std::nullopt;
            flow.update(route,cars,tick,at,&player,1,moves,&walls);
            flow.commit(cars,moves,walls);
        }
    }
};

} // namespace patrol_world
