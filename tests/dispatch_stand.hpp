#pragma once
#include "encounter_stand.hpp"
#include "patrol_world.hpp"

#include <reht2/session/freight_world.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/road_desk.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/presentation/truck.hpp>

namespace dispatch_stand {
using namespace encounter_stand;
namespace pw=patrol_world;
constexpr TripInput gas{{Selector::drive,1000,0}};
constexpr TripInput stop{{Selector::neutral,0,1000}};
constexpr auto load=DepotAction::load;
constexpr auto drop=DepotAction::drop;
inline DepotSite site(unsigned code,double x=0,double y=0) {
    return {17,code,{{x,y,0},1,0,7.5,5,2,code},0,true};
}
struct Yard {
    Fleet f=fleet(8);
    std::vector<VehicleSpec> specs{service_stand::truck()};
    DepotMap map{};
    Supply stock{};
    Employment base;
    ParkingSites stands=sites();
    Yard():base(Employment::start(f[0],capital).value()) {
        for (auto& v:f) v.ai_cost_factor=3;
        for (auto& town:map.metres) {
            for (auto& row:town) row.fill(1000);
            town[0].fill(2500);
        }
        for (auto& row:stock) row={0};
        map.sites={site(101),site(102,15),site(100,-15),site(200,200)};
        base=Employment::start(f[0],capital).value();
        CHECK(base.open_competition(f,42));
    }
    FreightDesk desk(unsigned seed=42) const {
        return {DepotBoard::create(goods,stock,seed,0,514).value(),map,specs,Road{800}};
    }
    Delivery sale(const Employment& g,const DepotBoard& b,unsigned code=101,bool rival=false,
                  bool graph=false,bool bad_price=false) const {
        const auto& post=*b.lookup(code,Body::truck);
        Order o;
        o.from=depot_code(code); o.to=depot_code(post.target*100);
        o.bill=Waybill{item.key,0,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,item};
        Itinerary r;
        r.from=o.from; r.to=o.to;
        const double start=code==101 ? 0. : 15.;
        r.marks={{{start,0,0},0},{{start+200,0,0},200000,14}};
        r.legs={{"road",200000,false,0,true}};
        r.receiver=ReceivingArea{{start+200,0,0},1,0,7.5,6,2,post.target*100};
        r.pricing=FreightDistances{bad_price ? 2000. : 1000.,2500};
        auto d=std::get<Delivery>(Delivery::create(o,r,specs.front()));
        std::vector<Entrant> grid;
        if (rival) grid.push_back({specs.front(),10*hz,Location{10,0,0}});
        CHECK(d.enable_race({},grid,{},g.consecutive_wins()));
        if (graph) {
            CHECK(d.enable_traffic({pw::car()},{pw::variant(false)},1,pw::network(true)));
            CHECK(d.enable_patrols({pw::car()},{pw::variant(false),pw::variant()},{{0,0,55.,9.}}));
        }
        CHECK(g.condition() ? d.resume_fuel(*g.condition()) : d.enable_fuel(.65));
        return d;
    }
    Trip truck(double x=0,double y=0,double yaw=0,int speed=0) const {
        RoadCell room;
        room.id=1; room.name="road";
        room.levels={0}; room.level_material={1};
        auto window=std::make_shared<RoadWindow>();
        window->cells={room};
        Passage p;
        p.world=window;
        return Trip::create(specs.front(),p,{x,y,0,yaw,0,speed}).value();
    }
    RoadFleet bind(const Employment& g,Delivery& d,const FreightDesk& b) const {
        return RoadFleet::begin(g,d,f,specs,goods,&b).value();
    }
};
} // namespace dispatch_stand
