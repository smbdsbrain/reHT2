#pragma once
#include "firm_stand.hpp"
#include <reht2/session/road_fleet.hpp>

namespace encounter_stand {
using namespace firm_stand;

constexpr DriverId actor=3,worker=77;
constexpr double pi=3.141592653589793;
const std::vector<Product> goods{item};
inline const auto& pilot(const Employment& g) { return g.control()->order.value(); }
inline const auto& other(const Employment& g) { return g.haulers().at(actor).run.value(); }
inline const auto& hired(const Employment& g) { return *g.roster().find(worker); }
inline const auto& seat(const Employment& g) { return g.control()->crew.at(actor); }
inline bool close(double a,double b) { return std::abs(a-b)<1.e-7; }

struct Road {
    double y=0,z=0,x=3.116,length=200;
    Itinerary operator()(unsigned code,unsigned target) const {
        Itinerary r;
        r.from=depot_code(code); r.to=depot_code(target*100);
        const auto staff=code/100==1;
        const Location a=staff ? Location{x,y,z} : Location{};
        auto b=a;
        const auto dx=staff ? -length : 200.;
        b[0]+=dx;
        r.marks={{a,0},{b,static_cast<unsigned>(std::llround(std::abs(dx)*1000.))}};
        r.receiver=ReceivingArea{b,1,0,7.5,6,2,target*100};
        return r;
    }
};
struct Lab {
    Fleet f=fleet(8);
    std::vector<VehicleSpec> specs{service_stand::truck(),service_stand::truck()};
    DepotMap map{};
    Supply stock{};
    Employment base;
    Lab():base(Employment::start(f[0],capital).value()) {
        f[2].slot=1;
        specs[1].slot=1;
        specs[1].mass_kg*=1.5f;
        for (auto& car:f) car.ai_cost_factor=3;
        for (auto& town:map.metres) for (auto& bay:town) bay.fill(1000.);
        for (auto& options:stock) options={0};
        base=Employment::start(f[0],capital).value();
        earn(base);
        CHECK(base.invite(worker,{f[2],fee,0,0,true}) &&
              base.hire(worker)==HireStatus::hired && base.open_competition(f,42));
    }
    FreightDesk desk(Road r={}) const {
        return {DepotBoard::create(goods,stock,42,0,1357).value(),map,specs,r};
    }
    Employment start(Road r={},bool both=true) const {
        auto g=base;
        auto d=desk(r);
        CHECK(g.send(worker,1,f,42) && g.wait(2,f,&d) && g.haulers().at(actor).run);
        if (both) CHECK(g.collect(301,d));
        return g;
    }
    Employment read(const Bytes& data) const {
        CHECK(!data.empty() && valid_company_file({data.data(),data.size()}));
        auto g=std::get<Employment>(Employment::load({data.data(),data.size()},{},f));
        CHECK(g.save({})==data);
        return g;
    }
    bool push(Employment& g,unsigned ticks=5) const { return g.drive({},ticks,f,specs,goods); }
};
inline MovingTruck body(DriverId id,double x,double speed,double yaw=0,double mass=5000) {
    TruckPose p{x,0,0,yaw};
    auto q=p;
    q.x+=std::cos(yaw)*speed/hz;
    q.y+=std::sin(yaw)*speed/hz;
    return {id,{p,q,mass,speed}};
}
} // namespace encounter_stand
