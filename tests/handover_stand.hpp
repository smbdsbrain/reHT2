#pragma once
#include "encounter_stand.hpp"

#include <reht2/session/career_tape.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/sim/drive.hpp>

namespace handover_stand {
using namespace encounter_stand;
constexpr TripInput gas{{Selector::drive,1000,0}};
constexpr auto idle=DepotAction::none;
constexpr Road route{800,0,3.116,100};

struct Yard : Lab {
    std::shared_ptr<RoadWindow> area=std::make_shared<RoadWindow>();
    Yard() {
        for (auto code:{301u,101u}) {
            const Location p=code==301 ? Location{} : Location{3.116,800,0};
            map.sites.push_back({17,code,{p,1,0,7.5,5,2,code},0,true});
        }
        RoadCell room;
        room.id=1; room.name="yard";
        room.levels={0}; room.level_material={1};
        area->cells={room};
    }
    Delivery sale(const Employment& g,const Posting& post,std::vector<Entrant> grid={},
                  std::optional<Dispatch> dispatch={},unsigned seed=42) const {
        const auto slot=g.garage()->owned.slot;
        auto r=route(post.code,post.target);
        r.pricing=FreightDistances{1000,1000};
        r.legs={{"yard",r.length(),false,0,true}};
        for (auto& m:r.marks) m.width_m=14;
        Order o;
        o.from=r.from; o.to=r.to; o.seed=seed;
        o.bill=Waybill{item.key,slot,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,item};
        auto d=std::get<Delivery>(Delivery::create(o,r,specs[slot]));
        CHECK(d.enable_race({},std::move(grid),dispatch,g.consecutive_wins()));
        CHECK(g.condition() ? d.resume_fuel(*g.condition()) : d.enable_fuel(.65));
        return d;
    }
    Trip truck(unsigned slot,TruckPose pose={}) const {
        Passage p;
        p.world=area;
        return Trip::create(specs[slot],p,{pose.x,pose.y,pose.z,pose.yaw}).value();
    }
    RoadFleet bind(const Employment& g,Delivery& d,const DepotBoard& b) const {
        auto jobs=desk(route);
        jobs.board=b;
        return RoadFleet::begin(g,d,f,specs,goods,&jobs).value();
    }
};

} // namespace handover_stand
