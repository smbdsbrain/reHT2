#include "atomic.hpp"
#include "store.hpp"

#include <reht2/assets/itinerary.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/session/employment.hpp>

#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace fixture;
constexpr std::int64_t unit=250000000;
constexpr SpeedCamera device{17,100,800,65,.6,.8,-100,40,40};

Bytes scene(std::string_view fault) {
    Bytes b{'b','3','d',0};
    const auto push=[&](std::uint32_t x){ append(b,word(x)); };
    const auto number=[&](float x){ push(0); put_float(b,b.size()-4,x); };
    const auto node=[&](std::uint32_t kind,std::string_view name="") {
        push(333);
        b.insert(b.end(),name.begin(),name.end());
        b.resize(b.size()+32-name.size());
        push(kind);
    };
    const auto plane=[&](float nx,float distance,unsigned n) {
        node(9);
        append(b,Bytes(16));
        number(nx); number(0); number(0); number(distance);
        push(n);
    };
    const auto event=[&](bool warning) {
        node(13);
        append(b,Bytes(16));
        push(30);
        push(warning && fault!="id" ? 0xffffffffu : 7u);
        push(fault=="count" ? 3u : 4u);
        number(fault=="nan" ? std::numeric_limits<float>::quiet_NaN() : 65.f);
        number(warning && fault=="orientation" ? -1.f : 1.f);
        number(0); number(0);
        push(555);
    };
    for (auto x:{0u,6u,1u,7u,0u,0u,111u}) push(x);
    node(19,"room_s");
    push(1);
    node(5,"RadarEvents");
    append(b,Bytes(48));
    push(1);
    plane(1,-100,2);
    plane(-1,fault=="extent" ? 90.f : 140.f,1);
    event(false);
    push(555); push(444);
    plane(1,-60,1);
    event(true);
    for (auto x:{555u,555u,555u,555u,222u}) push(x);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size);
    put(b,20,size-7);
    return b;
}

void decode(std::string_view name) {
    Store files({{"env/s.b3d",scene(name)}});
    assets::Catalog catalog{};
    catalog.maps.push_back({"env/s.way",0,{"s",{{"room_s",{},{}}},{}}});
    Itinerary route;
    route.legs={{"room_t",100,false},{"room_s",700,false},{"room_s",800,false},{"room_t",1000,false}};
    std::vector<SpeedCamera> result{device};
    auto fences=assets::route_fences(files,catalog,route,&result);
    if (name=="map") {
        CHECK(std::get<std::vector<Fence>>(fences).empty());
        CHECK(result.size()==1);
        const auto& c=result.front();
        CHECK(c.id==7 && c.begin_mm==100 && c.end_mm==800 && c.threshold_kmh==65);
        CHECK(c.nx==1 && !c.ny && c.offset==-100 && c.active_m==40 && c.warning_m==40);
    } else {
        CHECK(std::holds_alternative<base::Diagnostic>(fences));
        CHECK(result.size()==1 && result.front().id==device.id);
    }
}

void ledger(bool cancel) {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    Order o;
    o.from="0101";
    o.to="0200";
    Product item{"ITEM",0,Body::truck,5.,.25,100,.8,.75};
    constexpr auto initial=40000000000ll;
    o.bill=Waybill{"ITEM",0,0,1000000000,initial,0,0,item};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    auto run=std::get<Delivery>(Delivery::create(o,r,v));
    CHECK(!run.enable_radars({}) && run.enable_race({},{}));
    CHECK(run.enable_radars({{8,0,1000000,55,1,0,-500,40,40}}));
    CHECK(!run.enable_radars({}));
    run.step(DepotAction::load);
    while (!run.finished() && run.speed_checks()->tickets().empty()) run.step();
    CHECK(run.speed_checks()->tickets().size()==1 && dashboard(run).radar);
    const auto cost=run.speed_checks()->spent();
    CHECK(cost>=unit && dashboard(run).cash_micro==initial-cost);
    CHECK(run.events().back().name=="speeding");
    if (cancel) run.step(DepotAction::drop);
    while (!run.finished()) run.step();
    CHECK(run.success()!=cancel && run.speed_checks()->spent()==cost);
    CHECK(run.balance_micro()==initial+run.transaction_micro()-cost);
    if (!cancel) {
        auto company=Employment::after(run);
        CHECK(company && company->roster().find(Employment::player)->cash==run.balance_micro());
    }
}

void trial(std::string_view name) {
    if (name=="ledger" || name=="cancel") return ledger(name=="cancel");
    if (name.substr(0,5)=="data.") return decode(name.substr(5));
    sim::SpeedChecks scan;
    auto c=device;
    TruckPose p{60,80,0,std::atan2(.8,.6)};
    if (name=="invalid") {
        c.nx=0;
        CHECK(!scan.prepare({c},1000));
        c=device;
        c.active_m=-5;
        CHECK(!scan.prepare({c},1000) && !scan.prepare({device},799));
        CHECK(!scan.prepare(std::vector<SpeedCamera>(257,device),1000));
        c=device;
        c.threshold_kmh=std::numeric_limits<double>::quiet_NaN();
        CHECK(!scan.prepare({c},1000));
        return;
    }
    const auto charge=[&](double kmh) {
        sim::SpeedChecks meter;
        CHECK(meter.prepare({device},1000));
        meter.observe(1,p,400,kmh/3.6);
        return meter.spent();
    };
    if (name=="thresholds") {
        CHECK(charge(65)==0 && charge(65.001)==unit);
        CHECK(charge(80)==unit && charge(80.001)==2*unit);
        CHECK(charge(100)==2*unit && charge(100.001)==3*unit);
        return;
    }
    CHECK(scan.prepare({device,device},1000) && !scan.prepare({device},1000));
    if (name=="direction") {
        scan.observe(1,p,100,-25);
        p.yaw-=3.141592653589793;
        scan.observe(2,p,100,25);
        CHECK(!scan.warning(2) && !scan.spent());
    } else if (name=="scope") {
        scan.observe(1,p,99,25);
        scan.observe(2,p,801,25);
        p.y=131;
        scan.observe(3,p,300,25);
        CHECK(!scan.warning(3) && !scan.spent());
        p.y=130;
        scan.observe(4,p,800,25);
        CHECK(scan.spent()==2*unit);
    } else if (name=="warning") {
        p.y=30;
        scan.observe(1,p,400,25);
        CHECK(!scan.spent() && scan.warning(60) && !scan.warning(61));
        p.y=80;
        scan.observe(62,p,400,10);
        scan.observe(63,p,400,20);
        CHECK(scan.tickets().size()==1 && scan.tickets().front().tick==63);
    } else if (name=="expiry") {
        scan.observe(1,p,400,20);
        scan.observe(1,p,400,25);
        scan.observe(361,p,400,25);
        CHECK(scan.spent()==unit && scan.tickets().size()==1);
        scan.observe(362,p,400,25);
        CHECK(scan.spent()==3*unit && scan.tickets().size()==2);
    } else CHECK(false);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        trial(name);
        return true;
    });
}
