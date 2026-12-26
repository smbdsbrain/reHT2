#pragma once
#include "service_stand.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/assets/variants.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace firm_stand {
using namespace reht2;
using namespace sim;
using namespace model;
using namespace session;
using Name=std::string_view;
using Bytes=std::vector<std::uint8_t>;
using Fleet=Market::Fleet;
constexpr Money money=1000000,capital=2000000*money,fee=7*money,asset=100*money;
constexpr auto high=std::numeric_limits<Money>::max(),low=std::numeric_limits<Money>::min();
const Product item{"ITEM",0,Body::truck,5,.25,100,.8,.75};

inline Fleet fleet(unsigned n=6) {
    Fleet f(n);
    for (unsigned i=0;i<n;++i) {
        f[i].id=i;
        f[i].slot=0;
        f[i].kind=VehicleKind::lorry;
        f[i].trucker=true;
        f[i].price=100;
        f[i].capacity={1000.,10.};
    }
    return f;
}
inline ParkingSites sites(unsigned n=30) {
    ParkingSites s;
    for (unsigned i=0;i<n;++i) s.push_back({i+30,SiteKind::market,i%5,{double(i)*50,0,0},true});
    return s;
}
inline Delivery job(VehicleSpec vehicle,Money cash,unsigned wins,const Product& product,
             const std::vector<Entrant>* custom=nullptr) {
    Order o;
    o.from="0101"; o.to="0200";
    o.bill=Waybill{product.key,vehicle.slot,0,1000000000,static_cast<std::uint64_t>(cash),0,0,product};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{200,0,0},200000}};
    r.legs={{"firm",200000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{200,0,0},1,0,7.5,6,2,200};
    auto d=std::get<Delivery>(Delivery::create(o,std::move(r),vehicle));
    std::vector<Entrant> grid{{vehicle,10*hz,Location{10,0,0}}};
    CHECK(d.enable_race({},custom ? *custom : grid,{},wins));
    return d;
}
inline const Account& owner(const Employment& e) { return *e.roster().find(1); }
inline void earn(Employment& e,VehicleSpec vehicle=service_stand::truck(),const Product& product=item) {
    auto d=job(vehicle,owner(e).cash,e.consecutive_wins(),product);
    d.step(DepotAction::load);
    while (!d.finished() && d.state().tick<14000) d.step();
    CHECK(d.success() && d.place()==1 && e.receive(d));
}
inline std::uint64_t key(const Bytes& data) {
    assets::Fingerprint hash;
    for (auto v:data) hash.byte(v);
    return hash.value();
}

} // namespace firm_stand
