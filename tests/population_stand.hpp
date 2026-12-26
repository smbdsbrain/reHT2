#pragma once
#include "firm_stand.hpp"
#include <reht2/session/road_fleet.hpp>

namespace population_stand {
using namespace firm_stand;

inline Itinerary path(unsigned code,unsigned target) {
    Itinerary r;
    r.from=depot_code(code);
    r.to=depot_code(target*100);
    const auto y=double(code)*40;
    r.marks={{{0,y,0},0},{{200,y,0},200000}};
    r.legs={{"test",200000,false}};
    r.receiver=ReceivingArea{{200,y,0},1,0,7.5,6,2,target*100};
    return r;
}

struct World {
    Fleet f=fleet(52);
    ParkingSites places=sites(59);
    std::vector<VehicleSpec> specs=std::vector<VehicleSpec>(4,service_stand::truck());
    DepotMap map{};
    Supply stock{};
    Product fuel{"FUEL",1,Body::truck,1000.,.8,800.,.89,.89,true};
    World() {
        for (auto& town:map.metres) for (auto& bay:town) bay.fill(1000.);
        for (auto& row:map.oil_metres) row.fill(1200.);
        for (auto& s:stock) s={0};
        for (auto& v:f) {
            v.ai_cost_factor=2;
            if (v.id>=50) {
                v.kind=VehicleKind::semitrailer;
                v.slot=v.id-48;
                v.tanker=v.id==51;
                v.trucker=false;
            } else if (v.id>=28) {
                v.kind=VehicleKind::tractor;
                v.slot=1;
                v.trailers={v.id<46 ? 50u : 51u};
            }
        }
        for (unsigned i=0;i<specs.size();++i) {
            specs[i].slot=i;
            if (i) specs[i].body=Body::none;
            if (i>=2) {
                specs[i].trailer_type_raw=i==2 ? 1u : 3u;
                specs[i].capacity.m3=i==2 ? 4. : 3.;
            }
        }
        for (unsigned i=0;i<5;++i) {
            places[i].kind=SiteKind::used;
            places[i+5].kind=i%2 ? SiteKind::hidden : SiteKind::stolen;
        }
        places.back().enabled=false;
    }
    FreightDesk desk() const {
        return {DepotBoard::create({item,fuel},stock,42,0,1357).value(),map,specs,path};
    }
    Employment start(bool populated=true,unsigned seed=42) const {
        auto g=Employment::start(f[0],capital).value();
        CHECK(g.open_competition(f,seed) && g.populate(places,f,seed));
        if (populated) CHECK(g.launch(f,seed));
        return g;
    }
    Employment copy(const Employment& g) const {
        const auto data=g.save({});
        CHECK(!data.empty() && valid_company_file({data.data(),data.size()}));
        auto loaded=Employment::load({data.data(),data.size()},{},f,places);
        CHECK(!loaded.index());
        auto other=std::get<Employment>(std::move(loaded));
        CHECK(other.save({})==data);
        return other;
    }
};

} // namespace population_stand
