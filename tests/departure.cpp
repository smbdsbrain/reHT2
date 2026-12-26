#include "atomic.hpp"
#include "check.hpp"
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/session/radio.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using Stage=Departure::Phase;

constexpr Location site{0,100,0},dock{240,100,0};
constexpr std::uint64_t expiry=3500,launch=expiry+Departure::delay;
constexpr double pi=3.141592653589793;

formats::Segment lane(Location a,Location b,unsigned flags) {
    formats::Segment s{};
    s.flags=flags;
    s.lanes=1;
    s.width={12.,12.};
    s.points={a,b};
    return s;
}

assets::Catalog data() {
    formats::Room road{"road",{{"gate",{2000,0,0},{},2}}, {lane({0,0,0},{2000,0,0},0)}};
    formats::Room yard{"yard",{
        {"node_car_0101",site,{},0},{"node_store_0102",dock,{},0},
        {"node_car_0102",{0,200,0},{},0},{"node_car_0103",{0,300,0},{},1},
        {"node_store_0100",{80,100,0},{},0},{"node_car_fuel_01",{80,100,0},{},0}},
        {lane(site,{80,100,0},54),lane({80,100,0},dock,54)}};
    assets::Catalog catalog{};
    catalog.maps.push_back({"scene",1,{"zx",{road,yard},{}}});
    return catalog;
}

TrafficNetwork build(const assets::Catalog& catalog,const std::string& closed={}) {
    return std::get<TrafficNetwork>(assets::traffic_network(catalog,closed,true));
}

Itinerary road() {
    Itinerary r;
    r.from="0101";
    r.to="0200";
    r.marks={{{0,0,0},0},{{650,0,0},650000,14},{{1300,0,0},1300000,14},{{2000,0,0},2000000,14}};
    r.legs={{"road",2000000,false,0,true}};
    r.pricing=FreightDistances{2000,2500};
    r.receiver=ReceivingArea{{2000,0,0},1,0,7.5,2,2,200};
    return r;
}

VehicleSpec truck() {
    auto spec=session::synthetic_vehicle();
    spec.slot=0;
    spec.body=Body::truck;
    spec.capacity={1000,10};
    return spec;
}

Variant driver() {
    Variant v;
    v.kind=VehicleKind::lorry;
    v.trucker=true;
    v.horsepower=240;
    v.price=20000;
    return v;
}

Market place(Placement row={1,0,expiry}) {
    return Market::place(assets::parking_sites(data()),{driver()},0,{row}).value();
}

struct World {
    TrafficStream flow;
    Itinerary route=road();
    Fences walls;
    std::vector<RoadCar> cars;
    TrafficStream::Moves moves{};
    RoadUser player{{1000,0,0,0},0,1000.};
    unsigned tick=0;
    void start(std::uint64_t now=launch-1,const Market& market=place(),unsigned density=0) {
        CHECK(flow.prepare(route,walls,{truck()},{driver()},1,density));
        CHECK(flow.connect(route,build(data())));
        cars.resize(TrafficStream::capacity);
        CHECK(flow.park(cars,market,now,{truck()},{driver()}));
    }
    void input() { flow.update(route,cars,++tick,player.delivery_m,&player,1,moves,&walls); }
    void commit() { flow.commit(cars,moves,walls); }
    void step() { input(); commit(); }
    const RoadCar& cab() const { return cars.back(); }
    const Departure& state() const { return *cab().departure; }
};

void routing(std::string_view key) {
    auto scene=data();
    auto& yard=scene.maps[0].way.rooms[1];
    if (key=="reverse") {
        yard.segments.front()=lane({80,100,0},site,58);
    } else if (key=="flags") yard.segments.front().flags=58;
    else if (key=="no_store") yard.nodes[1].name="node_store_abc1";
    const auto map=build(scene,key=="closed" ? "yard" : "");
    CHECK(map.parking && map.goals.size()==1 && map.goals.front().node==0);
    if (key=="closed") {
        CHECK(map.parking->stands.empty() && map.parking->stores.empty());
        return;
    }
    CHECK(map.parking->stands.size()==1 && map.parking->stands[0].node==1);
    const auto& goals=map.parking->stores;
    if (key=="no_store" || key=="disconnected") {
        TrafficStream flow;
        std::vector<RoadCar> cars;
        CHECK(flow.connect({},map));
        CHECK(flow.park(cars,place({key=="no_store" ? 1u : 3u,0,expiry}),launch,{truck()},{driver()}));
        CHECK(cars.size()==1 && !cars[0].live() && cars[0].departure->phase==Stage::unreachable);
        CHECK(cars[0].parked() && !cars[0].route);
        return;
    }
    CHECK(goals.size()==2 && goals[0].node==2 && goals[0].store==102);
    TrafficPath path;
    const auto v=map.parking->stands[0].vertex;
    const auto ok=path.depart(map,v,key=="wrong_site" ? dock : site,goals.front());
    if (key=="wrong_site" || key=="flags") { CHECK(!ok); return; }
    CHECK(ok && (key=="reverse" || key=="forward"));
    CHECK(path.position(0).forward==(key!="reverse"));
    CHECK(path.length()==240. && path.position(0.).goal==2 && path.links()==2);
    path.prepare_lane(map,0.);
    CHECK(path.cab(0.).x==0 && path.cab(0.).y==100 && path.cab(0.).yaw==0.);
    CHECK(path.cab(240.).x==240 && path.cab(240.).y==100);
}

void timed(std::string_view key) {
    World w;
    if (key=="clock" || key=="expiry") {
        const auto shift=key=="clock" ? std::uint64_t{1}<<35 : 0;
        w.start(shift+expiry-2,place({1,0,shift+expiry}));
        CHECK(w.cab().parked() && w.state().phase==Stage::offer);
        w.step();
        CHECK(w.state().phase==Stage::offer);
        w.step();
        CHECK(w.state().phase==Stage::preparing && !w.state().released && w.cab().station==0.);
        return;
    }
    if (key=="wait") {
        w.start(expiry);
        for (unsigned i=1;i<Departure::delay;++i) w.step();
        CHECK(w.cab().parked() && !w.cab().speed && w.state().phase==Stage::preparing);
        CHECK(!w.state().blocked_ticks && w.cab().cab.x==0.);
        w.step();
        CHECK(w.state().released==Departure::delay);
        return;
    }
    w.start(key=="late" ? launch+4000 : launch-1);
    CHECK(w.cab().station==0);
    w.input();
    CHECK(w.cab().parked() && !w.state().released);
    if (key=="collision") {
        auto& move=w.moves[w.cars.size()-1];
        move.to=move.from;
        move.speed=0;
        w.commit();
        CHECK(w.cab().parked() && w.state().phase==Stage::blocked && w.state().blocked_ticks==1);
        w.step();
        CHECK(w.state().released==2);
        return;
    }
    w.commit();
    CHECK(!w.cab().parked() && w.state().released==1 && w.state().phase==Stage::driving);
    CHECK(std::abs(w.cab().speed-50./3.6)<.00001 && w.cab().station>0 && w.cab().station<.12);
    if (key=="late") return;
    if (key=="launch") {
        for (unsigned i=1;i<3*hz;++i) w.step();
        CHECK(std::abs(w.cab().station-3.*50/3.6)<.001 && w.cab().route->goal==2);
        return;
    }
    CHECK(key=="finish");
    while (w.tick<20*hz) w.step();
    CHECK(w.state().phase==Stage::arrived && !w.cab().live() && w.cab().station==240.);
    CHECK(w.cab().speed==0. && w.cab().cab.x==240. && !w.flow.counts().removed);
}

void obstacle(std::string_view key) {
    World w;
    w.start();
    if (key=="stationary" || key=="release") w.player.cab={10,100,0,0};
    if (key=="tail") w.player.cab={8,106,0,pi/2};
    if (key=="crossing") w.player={{10,74,0,pi/2},10.,0.};
    if (key=="wall") CHECK(w.walls.build({{{8,93,0},{8,105,0}}}));
    if (key=="bridge") w.player.cab={6,100,4,0};
    if (key=="parallel") w.player.cab={12,104,0,0};
    if (key=="side") CHECK(w.walls.build({{{1,101.35,0},{20,101.35,0}}}));
    w.step();
    if (key=="bridge" || key=="parallel" || key=="side") {
        CHECK(w.state().released==1 && !w.state().blocked_ticks);
        return;
    }
    CHECK(w.state().phase==Stage::blocked && w.cab().parked());
    CHECK(w.cab().station==0 && w.state().blocked_ticks==1 && !w.flow.counts().contacts);
    if (key=="release") {
        while (w.tick<300) w.step();
        w.player.cab.x=100.;
        w.step();
        CHECK(w.state().released==301 && w.state().blocked_ticks==300 && w.cab().station>0.);
    }
}

void market(std::string_view key) {
    World w;
    auto m=place();
    if (key=="sale" || key=="hired") {
        if (key=="sale") m=place({1,0,0});
        else CHECK(m.remove(1));
        w.start(launch,m);
        CHECK(w.cars.size()==TrafficStream::capacity);
        return;
    }
    if (key=="stale") {
        CHECK(!m.release({1,0,0},launch) && !m.release({1,1,expiry},launch));
        CHECK(!m.release({1,0,expiry+1},launch) && !m.release({1,0,expiry},expiry-1));
        CHECK(m.release({1,0,expiry},launch) && !m.release({1,0,expiry},launch));
        CHECK(m.stands().empty());
        return;
    }
    CHECK(w.flow.connect({},build(data())));
    if (key=="capacity") {
        ParkingSites sites;
        std::vector<Placement> initial;
        for (unsigned i=0;i<=TrafficStream::stand_limit;++i) {
            sites.push_back({i,SiteKind::market,0,site,true});
            initial.push_back({i,0,expiry});
        }
        m=Market::place(sites,{driver()},0,initial).value();
        CHECK(!w.flow.park(w.cars,m,0,{truck()},{driver()}));
    } else {
        CHECK(key=="overflow");
        CHECK(!w.flow.park(w.cars,m,std::numeric_limits<std::uint64_t>::max(),{truck()},{driver()}));
    }
    CHECK(w.cars.empty() && !w.flow.parking_clock());
    CHECK(w.flow.park(w.cars,place(),0,{truck()},{driver()}));
    CHECK(!w.flow.park(w.cars,place(),0,{truck()},{driver()}));
}

void local(std::string_view key) {
    World w;
    if (key=="traffic") {
        w.start(launch-1,place(),14);
        w.step();
        CHECK(w.cars.size()==15 && w.cab().departure && w.cab().live() && w.state().released);
        CHECK(w.flow.counts().created && w.flow.counts().created<=3 && !w.flow.counts().removed);
        return;
    }
    w.start();
    w.player.cab={0,180,0,0};
    w.step();
    CHECK(w.state().near_player && w.cab().speed>0. && w.cab().speed<.1);
    if (key=="near") return;
    CHECK(key=="hysteresis");
    w.player.cab.y=300;
    w.step();
    CHECK(w.state().near_player);
    w.player.cab.y=351;
    w.step();
    CHECK(!w.state().near_player);
}

void radio() {
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,40000000000ull,0,0,Product{"ITEM",0,Body::truck,5,.25,100,.8,.75}};
    auto run=std::get<session::Delivery>(session::Delivery::create(o,road(),truck()));
    const auto m=place();
    CHECK(!run.enable_parking(m,expiry-2,{truck()},{driver()}));
    CHECK(run.enable_race({},{}));
    CHECK(run.enable_traffic({truck()},{driver()},0,build(data())));
    CHECK(run.enable_parking(m,expiry-2,{truck()},{driver()}));
    Radio::Peers peers;
    session::radio_peers(peers,&run,&m,expiry-2);
    CHECK(peers.size()==1 && peers[0].id==0x80000001u);
    session::radio_peers(peers,&run,nullptr,expiry-2);
    CHECK(peers.size()==1 && peers[0].id==0x80000001u);
    run.step(DepotAction::load);
    while (run.race()->tick()<4) run.step();
    session::radio_peers(peers,&run,&m,expiry+2);
    CHECK(peers.empty());
    while (run.race()->tick()<Departure::delay+2) run.step();
    session::radio_peers(peers,&run,&m,launch);
    CHECK(peers.size()==1 && peers[0].id==129+TrafficStream::capacity);
}
} // namespace

static bool run_case(std::string_view key) {
    if (key=="flags" || key=="forward" || key=="reverse" || key=="closed" || key=="disconnected" ||
        key=="wrong_site" || key=="no_store") routing(key);
    else if (key=="clock" || key=="expiry" || key=="wait" || key=="launch" || key=="late" ||
             key=="finish" || key=="collision") timed(key);
    else if (key=="sale" || key=="hired" || key=="stale" || key=="capacity" || key=="overflow") market(key);
    else if (key=="near" || key=="hysteresis" || key=="traffic") local(key);
    else if (key=="radio") radio();
    else obstacle(key);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
