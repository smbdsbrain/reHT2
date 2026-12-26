#pragma once
#include "atomic.hpp"
#include "check.hpp"
#include <reht2/formats/station.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/employment.hpp>

#include <cmath>
#include <limits>
#include <numeric>

namespace service_stand {
using namespace reht2;
using namespace model;
using namespace session;
using A=sim::ShopAction;
using R=sim::ShopResult;
using P=sim::ShopPhase;
using M=sim::ShopMode;
using C=sim::Condition;
using U=sim::VehicleUse;
using Cash=std::int64_t;
constexpr Cash unit=1000000,rich=40000*unit;
constexpr Location north{-1720,3950,3},south{-3000,-4715,20};
inline VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    v.tank_l=100;
    v.full_load_s=800;
    v.engine_brake_raw=1;
    return v;
}
inline Stations catalog() {
    Stations data;
    data.sites={{"pump","room",north,0,1,10,7,true,0,0},
                {"shop","room",south,1,0,8,5,false,1,option_mask},
                {"pump","room",{-1700,3950,3},1,0,10,7,true,0,0}};
    std::iota(data.table.prices.begin(),data.table.prices.end(),10u);
    return data;
}
struct Stand {
    Stations data=catalog();
    U u;
    sim::StationVisit v;
    Cash money;
    explicit Stand(double fuel=.5,Cash amount=rich,unsigned eq=0)
        :u(*U::create(truck(),fuel,*sim::Equipment::from_buttons(eq))),money(amount) {}
    void worn(unsigned ppb) {
        C c=u.condition();
        c.brakes_ppb=c.tyres_ppb=C::full-ppb;
        c.damage_ppb.fill(ppb);
        c.heat_ppb=900000000;
        c.odometer_mm=12345678;
        u=*U::resume(truck(),c);
    }
    R at(Location p=north,double speed=0,M mode=M::manual) {
        return v.observe(data,p,speed,mode,u,money-v.spent());
    }
    R automatic(Location p=north) { return at(p,10,M::arcade); }
    R key(A action,unsigned value=0) { return v.press({action,value},u,money-v.spent()); }
    void open(Location p=north) {
        CHECK(at(p)==R::ok && key(A::open)==R::ok && v.phase()==P::order);
    }
    void buy(unsigned i) {
        open(south);
        CHECK(key(A::option,i)==R::ok && key(A::pay)==R::paid);
    }
};
inline Delivery trip(Product item={"ITEM",0,Body::truck,5.,.25,100,.8,.75}) {
    Order o;
    o.seed=42;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,rich,0,0,item};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{200,0,0},200000}};
    r.legs={{"unit",200000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{200,0,0},1,0,7.5,2,2,200};
    return std::get<Delivery>(Delivery::create(o,std::move(r),truck()));
}
} // namespace service_stand
