#pragma once
#include "train_stand.hpp"
#include <reht2/session/freight_save.hpp>
#include <reht2/session/hud.hpp>

namespace loaded_stand {
using namespace reht2::model;
using namespace reht2::sim;
using namespace reht2::session;
struct Rig:train_stand::Rig {
    Delivery start(bool pickup=false,double gap=0,unsigned seconds=90,bool include_train=true) const {
        auto t=ready();
        auto v=t.combined();
        const Product g{"STONE",0,Body::truck,10,.001,100,.8,.75};
        Supply s;
        for (auto& town:s) town={0};
        auto board=DepotBoard::create({g},s,42);
        CHECK(board);
        const auto* row=board->lookup(1,v.body);
        CHECK(row);
        const unsigned dst=row->target*100;
        Order o;
        o.from="0001"; o.to=depot_code(dst);
        o.bill=Waybill{"STONE",v.slot,0,1000000000,40000000000ull,0,0,g};
        Itinerary r;
        r.from=o.from; r.to=o.to;
        r.marks={{{0,0,0},0},{{100,0,0},100000}};
        r.legs={{"lane",100000,false}};
        r.pricing=FreightDistances{100,seconds*10.};
        r.receiver=ReceivingArea{{100,0,0},1,0,4,4,2,dst};
        DepotMap map;
        map.sites={{17,1,{{},1,0,3,3,2,1},0,true},{17,dst,*r.receiver,0,true}};
        map.metres[0][1].fill(100);
        map.metres[0][0].fill(seconds*10.);
        CHECK(board->take(map,v,1,row->ticket).result==DepotResult::loaded);
        auto result=Delivery::create(o,r,v);
        CHECK(result.index()==0);
        auto d=std::get<Delivery>(std::move(result));
        CHECK(d.enable_manifest(*board,map) && (!include_train || d.enable_train(t,pickup,gap)));
        return d;
    }
};
} // namespace loaded_stand
