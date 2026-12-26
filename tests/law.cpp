#include "encounter_stand.hpp"
#include "patrol_world.hpp"
#include <reht2/session/hud.hpp>

namespace {
using namespace encounter_stand;
namespace pw=patrol_world;

bool causes(Name n) {
    using F=Fault;
    if (n=="wrong") return fault({1.501,0})==F::wrong_side;
    if (n=="wrong_edge") return fault({1.5,-1})!=F::wrong_side;
    if (n=="wrong_yard") return fault({20,-1,0,true})!=F::wrong_side;
    if (n=="back") return fault({-7,1})==F::reverse;
    if (n=="back_slow") return fault({-1.,1})==F::none;
    if (n=="back_slip") return fault({-7,.8})==F::changing_lane;
    if (n=="park") return fault({0,.8})==F::parking;
    if (n=="park_yard") return fault({0,.8,0,true})==F::none;
    if (n=="park_hit") return fault({0,1,0,false,false,true})==F::none;
    if (n=="solid") return fault({9,1,.301,false,true})==F::full_line;
    if (n=="solid_edge") return fault({9,1,.3,false,true})==F::none;
    if (n=="dashes") return fault({9,1,2})==F::none;
    if (n=="merge") return fault({14,.8,0,false,false,true})==F::changing_lane;
    if (n=="ahead") return fault({14,.801,0,false,false,true})==F::negligence;
    if (n=="rear") return fault({14,.801,0,false,false,false})==F::none;
    if (n=="invalid") return fault({NAN,1})==F::none && fault({1,INFINITY})==F::none;
    if (n=="bits") {
        constexpr unsigned mask[]={0,1,16,2,4,8,32,0};
        for (unsigned i=0;i<8;++i) if (fault_bit(static_cast<F>(i))!=mask[i]) return false;
        return true;
    }
    if (n=="soft") return severity(2.999,8000)==0 && severity(3.,8000)==0;
    if (n=="heavy") return close(severity(8,8000),1.) && close(severity(8,2000),.5);
    if (n=="nan") return severity(8,NAN)==0 && severity(INFINITY,8000)==0 && severity(8,-1)==0;
    if (n=="radius") return TrafficLaw::in_range({},{120,160,0});
    if (n=="height") return !TrafficLaw::in_range({},{120,160,1});
    if (n=="outside") return !TrafficLaw::in_range({},{0,-200.000001,0});
    return false;
}

bool book(Name n) {
    TrafficLaw l;
    const auto& p=l.pending();
    const auto& r=l.receipt();
    using F=Fault;
    if (n=="empty") return !l.collect() && !l.spent() && !l.payments() && !r.message();
    if (n=="innocent") return !l.crash(1,F::none,1,true,true);
    if (n=="blind") return !l.crash(1,F::reverse,.75,false,false);
    if (n=="police") return l.crash(1,F::reverse,.75,true,false) && p.amount()==9500*money;
    if (n=="minimum") return l.crash(1,F::parking,0,false,true) && p.amount()==1000*money;
    if (n=="fraction") return l.crash(1,F::parking,.1234567,false,true) && p.amount()==1617283500;
    if (n=="invalid") return !l.crash(1,F::parking,NAN,true,true) && !l.crash(1,F::reverse,-1,true,true);
    if (n=="clock") return !l.crash(0,F::parking,1,true,true);
    CHECK(l.crash(7,F::wrong_side,.25,false,true));
    const auto end=7+180*hz;
    if (n=="pending") return p.amount()==2250*money && !l.spent() && r.amount()==0;
    if (n=="older") return !l.crash(6,F::reverse,1,true,true) && l.accidents()==1;
    if (n=="boundary") return !l.expire(end) && p.reasons==1;
    if (n=="expire") return l.expire(end+1) && !p.amount() && !p.reasons && !l.collect();
    if (n=="later") return l.crash(end+1,F::reverse,0,false,true) && p.reasons==2 && p.amount()==1000*money;
    if (n=="accident") return l.collect() && r.message()==14 && r.reason()==F::wrong_side;
    if (n=="repeat") return l.crash(7,F::wrong_side,.25,false,true) && p.amount()==4500*money && p.reasons==1;
    CHECK(l.crash(8,F::changing_lane,.5,false,true));
    if (n=="priority") return p.reasons==17 && p.reason()==F::changing_lane && l.accidents()==2;
    if (n=="reset") return !l.expire(end+1) && p.reasons==17 && l.expire(end+2);
    CHECK(!l.cross(0,false,true) && l.cross(40,true,true));
    if (n=="series") return p.message()==15 && p.reason()==F::none && p.amount()==6580*money;
    if (n=="partial") return l.expire(end+2) && l.collect() && r.message()==12 && l.spent()==830*money;
    CHECK(l.collect());
    if (n=="debit") return l.payments()==1 && !p.amount() && !p.reasons && r.reasons==17;
    if (n=="once") return !l.collect() && l.spent()==6580*money && l.payments()==1;
    if (n=="new") return l.crash(20,F::parking,0,false,true) && l.collect() &&
                         l.payments()==2 && r.reasons==4 && l.spent()==7580*money;
    return false;
}

bool lights(Name n) {
    TrafficLaw l;
    if (n=="bare") return !l.cross(40,true,true) && !l.reds();
    if (n=="green") return !l.cross(10,true,true) && !l.cross(41,true,true);
    if (n=="invalid") return !l.cross(12,false,true) && !l.red_entry();
    if (n=="phases") {
        for (unsigned t=0;t<12;++t) for (unsigned a:{0u,1u,10u,11u,20u,21u,30u,31u}) {
            const bool pass=signal_clock(t*300).allows(a);
            if (l.cross(a,pass,true) || l.cross(40,true,true)==pass) return false;
        }
        return l.reds()==48 && l.pending().amount()==48*830*money;
    }
    CHECK(!l.cross(11,false,false));
    if (n=="enter") return l.red_entry() && !l.pending().amount();
    if (n=="replace") return !l.cross(20,true,true) && !l.red_entry() && !l.cross(40,true,true);
    if (n=="unseen") return !l.cross(41,true,false) && !l.red_entry() && !l.cross(41,true,true);
    if (n=="bad_exit") return !l.cross(42,true,true) && l.red_entry();
    CHECK(l.cross(41,true,true));
    if (n=="exit") return !l.red_entry() && !l.spent() && l.pending().lights==830*money;
    if (n=="double") return !l.cross(40,true,true) && l.reds()==1;
    if (n=="again") return !l.cross(31,false,false) && l.cross(40,true,true) && l.reds()==2 &&
                           l.collect() && l.receipt().message()==12 && l.spent()==1660*money;
    return false;
}

bool patrol(Name n) {
    pw::World w(0,true);
    const auto& law=w.flow.law();
    const auto& log=w.flow.patrols();
    CHECK(w.add({{0,0,55.,0.,120}}));
    w.player.cab={70.,10.,0.,0.};
    w.run(1);
    auto a=body(1,70,n=="stopped" ? 0. : n=="soft" ? 2. : n=="back" ? -10. : 10.).motion;
    if (n=="opposite") a.from.yaw=pi;
    const auto b=body(2,79,0).motion;
    Contact hit{.1,n=="rear" ? 1. : -1.,0,25000};
    if (n=="far" || n=="police") w.cars[0].cab.x=271.;
    if (n=="edge") w.cars[0].cab={270.,0.,0.,0.};
    if (n=="expired") w.cars[0].exit=0;
    if (n=="civil") w.cars[0].patrol.reset();
    if (n=="miss") hit.impulse=0;
    if (n=="red" || n=="other" || n=="wait") {
        bool waiting=false;
        auto m=body(1,99.95,n=="wait" ? 0. : 12.).motion;
        w.flow.observe_signals(w.route,99.95,m,n=="other" ? SignalUser::traffic : SignalUser::player,waiting,&w.cars);
        if (n=="wait") return waiting && law.red_entry() && !law.pending().amount();
        if (n=="red") return !law.red_entry() && law.reds()==1 && log.warning==1;
        return !law.red_entry() && !log.warning && !law.pending().amount();
    }
    w.flow.accident(w.cars,w.route,70000,a,b,hit,n=="police");
    if (n=="rear" || n=="soft" || n=="far" || n=="stopped" || n=="civil" || n=="expired" || n=="miss")
        return !log.warning && !law.accidents();
    CHECK(log.warning==1 && law.accidents()==1 && !law.spent());
    if (n=="edge") return law.pending().amount()==1500*money;
    if (n=="back") return law.pending().reason()==Fault::reverse;
    if (n=="opposite") return law.pending().reason()==Fault::wrong_side;
    if (n=="police") return law.pending().amount()==3000*money;
    if (n=="run") {
        w.player.speed=9.;
        w.run(2);
        return log.calls==1 && !law.spent() && law.pending().amount()==1500*money;
    }
    if (n=="timeout" || n=="manual") {
        if (n=="manual") w.flow.report_violation();
        w.tick+=180*hz;
        w.player.speed=9.;
        w.run(1);
        return !law.pending().amount() && !law.spent() && bool(log.warning)==(n=="manual");
    }
    w.run(3);
    return n=="stop" && !log.warning && log.complied==1 && law.spent()==1500*money && law.payments()==1;
}

bool queue_case(Name n) {
    constexpr auto grid_id=RoadContacts::racers, car_id=RoadContacts::traffic;
    std::vector<MovingTruck> trucks{body(1,-60,0),body(4,0,12),body(car_id,2.56,12,pi,10000)};
    if (n=="rival") trucks[2].id=grid_id+11;
    if (n=="last") trucks[2].id=car_id+TrafficStream::slots-1;
    Contacts c;
    RoadContacts log;
    RoadFrame frame{trucks,c,17,log};
    if (n=="invalid") { trucks[2].id=RoadContacts::wall; return !resolve_road(frame); }
    if (n=="stale") { frame.tick=0; return !resolve_road(frame); }
    if (n=="height") {
        trucks[2].motion.to.z=trucks[2].motion.from.z=3;
        return resolve_road(frame) && frame.hits.empty() && !log.mixed.count;
    }
    if (n=="parallel") {
        trucks[2].motion.to.y=trucks[2].motion.from.y=3;
        return resolve_road(frame) && frame.hits.empty() && !log.mixed.count;
    }
    if (n=="first") {
        trucks[0]=body(1,2.62,12,pi,10000);
        // The nearer car stops the forward sweep. The second car can
        // still run into that car, but it no longer hits the hauler.
        return resolve_road(frame) && log.mixed.count==1 && !c.count && frame.hits.front().a==1;
    }
    if (n=="two" || n=="tie") {
        trucks[0]=body(1,0,12);
        trucks.insert(trucks.begin()+2,body(grid_id,n=="tie" ? 2.56 : 2.6,12,pi,10000));
        for (auto k:{0u,2u}) trucks[k].motion.from.y=trucks[k].motion.to.y=40;
        CHECK(resolve_road(frame) && frame.hits.size()==2);
        return frame.hits.front().a==(n=="tie" ? 0u : 1u) && log.traffic_hit==1 && !log.racers_hit;
    }
    if (n=="all") {
        trucks.clear();
        for (DriverId id=1;id<RoadContacts::wall;++id) trucks.push_back(body(id,20.*id,10));
        return resolve_road(frame) && frame.hits.empty();
    }
    log.occupant(0,8);
    const auto initial=trucks;
    CHECK(resolve_road(frame) && frame.hits.size()==1 && log.mixed.count==1 && !c.count && c.touching.empty());
    const auto& hit=frame.hits.front();
    if (n=="rival") return log.racers_hit==1 && !log.traffic_hit && log.mixed.last.b==grid_id+11;
    if (n=="last") return log.mixed.last.b==car_id+48;
    if (n=="time") return close(hit.hit.time,.5) && hit.before_a==12 && hit.before_b==12;
    if (n=="delta") return close(log.mixed.last.first,16) && close(log.mixed.last.second,8);
    if (n=="mass") return close(trucks[1].motion.speed,-4.) && close(trucks[2].motion.speed,4.);
    if (n=="peak") return trucks[1].street_peak && !trucks[0].peak && close(trucks[1].peak.impulse,80000.);
    if (n=="pair") return log.mixed.touching.size()==1 && log.mixed.last.a==4 && log.traffic_hit==1;
    if (n=="gap") {
        trucks.clear();
        CHECK(resolve_road(frame) && frame.hits.empty() && log.mixed.touching.empty());
    }
    trucks=initial;
    ++frame.tick;
    log.occupant(0,n=="new" ? 9 : 8);
    CHECK(resolve_road(frame));
    if (n=="hold") return !frame.hits.front().begin && !trucks[1].peak && log.traffic_hit==1 &&
                          close(trucks[1].motion.speed,-4.);
    return (n=="new" || n=="gap") && frame.hits.front().begin && log.traffic_hit==2;
}

Delivery ticket(const VehicleSpec& spec,const Product& p) {
    Order o;
    o.from="0101"; o.to="0200";
    o.bill=Waybill{p.key,spec.slot,0,1000000000,capital,0,0,p};
    return std::get<Delivery>(Delivery::create(o,pw::road(),spec));
}

bool payment(Name n) {
    auto d=ticket(service_stand::truck(),item);
    CHECK(d.enable_race({},{}));
    auto map=pw::network();
    auto& arms=map.signals.rooms["road"];
    arms[0].line=arms[0].distance={1.,0.,0.,-.5};
    arms[0].code=n=="green" ? 10 : 0;
    arms[0].distance.offset=-500.5; // Deliberately displaced from the event plane.
    CHECK(d.enable_traffic({pw::car()},{pw::variant()},0,map));
    if (n!="alone") CHECK(d.enable_patrols({pw::car()},{pw::variant()},{{0,0,n=="far" ? 310. : 26.,0.,160}}));
    d.step(DepotAction::load);
    const auto& law=d.race()->stream()->law();
    for (unsigned i=0;i<600 && !d.finished() && d.state().cab.x<1.01;++i) {
        d.step(DepotAction::none,DriveKey::up);
        if (n=="line" && law.red_entry()) return !law.reds() && !law.spent() && !d.race()->stream()->patrols().warning;
    }
    CHECK(!d.finished() && d.state().cab.x>=1. && !law.red_entry());
    if (n=="alone" || n=="far" || n=="green") return !law.reds() && !law.pending().amount() && d.balance_micro()==capital;
    if (n=="pending") return dashboard(d).pending_fine_micro==830*money && !dashboard(d).payments;
    if (n=="entry") return law.reds()==1 && law.pending().lights==830*money && d.balance_micro()==capital;
    for (unsigned i=0;i<480 && !d.finished() && !law.payments();++i) d.step(DepotAction::none,DriveKey::down);
    CHECK(law.payments()==1 && d.race()->stream()->patrols().complied==1);
    if (n=="event") return std::count_if(d.events().begin(),d.events().end(),[](const auto& e){return e.name=="police_fine";})==1;
    if (n=="balance") return d.balance_micro()==capital-830*money && d.state().balance==d.balance_micro()/10000;
    if (n=="hud") return dashboard(d).cash_micro==capital-830*money;
    if (n=="receipt") {
        const auto h=dashboard(d);
        return h.payments==1 && h.last_fine_micro==830*money && !h.pending_fine_micro &&
               h.fine_message==12 && !h.fine_reasons;
    }
    if (n=="isolated") return !d.radio_spent_micro() && !d.service_spent_micro() && d.police_spent_micro()==830*money;
    for (int i=0;i<10;++i) d.step(DepotAction::none,DriveKey::release);
    return n=="once" && law.payments()==1 && d.balance_micro()==capital-830*money;
}

struct Result {
    long long impulse,first,second,load,grid,integrity,speed,advance;
};

Result meet(const VehicleSpec& spec,const VehicleSpec& staff,const Product& p,Name n) {
    auto d=ticket(spec,p);
    const auto& route=d.route();
    const auto traffic=n=="stream" || n=="police" || n=="release";
    const auto human=n=="blame" || n=="innocent";
    const bool wall=n=="wall";
    Race race;
    std::vector<Entrant> grid;
    if (!traffic && !wall) grid.push_back({spec,1,Location{50,0,0}});
    std::array<TrafficCar,3> cars{};
    std::vector<Fence> walls;
    if (n=="stream") cars[0]={50000,150000,0};
    if (wall) walls.push_back({{50,10,0},{50,25,0}});
    CHECK(race.prepare(route,p,d.shipment(),walls,grid,cars,d.deadline()));
    const auto police=traffic && n!="stream";
    if (police || human) {
        CHECK(race.enable_traffic(route,{pw::car()},{pw::variant()},9,0,pw::network()));
        CHECK(race.enable_patrols({pw::car()},{pw::variant()},{{0,0,police ? 50. : 80.,0.,160}}));
    }
    Contacts c;
    RoadContacts log;
    auto player=body(1,0,0).motion;
    const auto mass=staff.mass_kg+std::round(p.unit_kg*3.);
    const double gap=wall ? 1.28 : traffic ? 2.23 : 2.51;
    const auto target=wall ? TruckPose{50,17} : traffic ? (police ? race.flow().back() : race.flow().front()).cab : race.drivers()[0].cab;
    const double lane=n=="lane" ? 5. : 0.;
    auto freighter=body(3,target.x+gap,12,pi,mass);
    freighter.motion.from.y=freighter.motion.to.y=target.y+lane;
    if (n=="bridge") freighter.motion.from.z=freighter.motion.to.z=4.;
    if (human) {
        player=freighter.motion;
        if (n=="innocent") player=body(1,0,0).motion;
        freighter=body(3,110,0);
    }
    std::vector<MovingTruck> trucks{{1,player},freighter};
    RoadFrame frame{trucks,c,70,log};
    double advance=0.;
    if (!human && !traffic && !wall) {
        auto free=race;
        auto cab=player;
        CHECK(free.step(route,1,&cab));
        advance=free.drivers().front().cab.x-target.x;
    }
    CHECK(race.step(route,1,&player,human ? 52510u : 0u,false,&frame));
    CHECK(!c.count && trucks.size()==2);
    if (human) {
        CHECK(race.stream()->law().accidents()==(n=="blame" ? 1u : 0u));
        CHECK(race.stream()->law().pending().reason()==(n=="blame" ? Fault::wrong_side : Fault::none));
    } else CHECK(!race.damage_speed() && !race.collisions() && !player.speed);
    if (n=="lane" || n=="bridge") CHECK(!log.mixed.count && !trucks[1].peak && race.drivers()[0].integrity==1.);
    else if (wall) CHECK(log.walls_hit==1 && !log.mixed.count && trucks[1].peak && !trucks[1].motion.speed);
    else if (traffic) {
        const auto& car=police ? race.flow().back() : race.flow().front();
        CHECK(log.traffic_hit==1 && trucks[1].peak && !log.racers_hit);
        if (police) {
            CHECK(!race.stream()->law().accidents() && !race.stream()->patrols().warning);
            if (n=="release") CHECK(car.recovery.active());
        } else CHECK(car.cab.x<50.);
    } else if (!human) {
        const auto& r=race.drivers()[0];
        CHECK(log.racers_hit==1 && !log.traffic_hit && r.integrity<1. && trucks[1].peak);
        if (n=="retreat") CHECK(r.cab.x<50. && !r.finish && r.last_hit==1);
        if (n=="odometer") CHECK(r.drive.position_m<50.);
        if (n=="private") CHECK(!c.lost && !c.last.tick && log.mixed.last.tick==70);
        if (n=="driver") CHECK(log.mixed.last.a==3 && log.mixed.last.b==RoadContacts::racers);
        const auto& hit=log.mixed.last;
        return {std::llround(hit.hit.impulse*1000),std::llround(hit.first*1e6),std::llround(hit.second*1e6),
                std::llround(mass),std::llround(r.vehicle.mass_kg),std::llround(r.integrity*1e9),
                std::llround(frame.hits[0].before_b*1e9),std::llround(advance*1e9)};
    }
    return {};
}

bool company(Name n) {
    static const Lab lab;
    const auto& spec=lab.specs[0];
    const std::vector<Entrant> grid{{spec,1,Location{50,0,0}}};
    auto d=job(spec,owner(lab.base).cash,lab.base.consecutive_wins(),item,&grid);
    const auto cab=d.race()->drivers()[0].cab;
    auto g=lab.start({cab.y,0,cab.x+2.67},false);
    auto trip=job(spec,owner(g).cash,g.consecutive_wins(),item,&grid);
    auto scene=RoadFleet::begin(g,trip,lab.f,lab.specs,goods);
    CHECK(scene && scene->step(trip,DepotAction::load));
    const auto& live=scene->current();
    const auto& haul=other(live);
    const auto& rival=trip.race()->drivers()[0];
    const auto& log=scene->road_contacts();
    CHECK(log.racers_hit==1 && !log.traffic_hit);
    if (n=="clock") return live.now()==g.now()+1 && log.mixed.last.tick==live.now() && rival.last_hit==1;
    if (n=="unhurt") return trip.integrity()==1. && !live.contacts().count && !trip.race()->collisions();
    if (n=="both") return haul.integrity<1. && rival.integrity<1.;
    if (n=="seat") return live.control() && seat(live).account==worker && seat(live).condition.has_value();
    if (n=="distance") return haul.metres()>other(g).metres() && haul.metres()-other(g).metres()<.116;
    if (n=="correct") return haul.speed<other(g).speed && rival.cab.x<cab.x;
    if (n=="replay") return lab.read(live.save({})).contacts().count==0;
    if (n=="cancel") return !scene->commit(g,trip) && other(g).integrity==1.;
    CHECK(scene->step(trip,DepotAction::none,DriveKey::release));
    return n=="next" && log.racers_hit==1 && log.mixed.count==1;
}

bool following(Name n) {
    static const Lab lab;
    auto g=lab.start({},false);
    auto h=other(g);
    auto player=body(1,h.cab.x-12,0,pi).motion;
    if (n=="opposite") player.from.yaw=0.;
    if (n=="bridge") player.from.z=4.;
    if (n=="behind") player.from.x+=22.;
    if (n=="offset") player.from.y+=4.;
    Race r;
    FleetStep step{lab.specs,goods,player,{},{}};
    if (n!="solo") step.race=&r;
    if (n=="staff") {
        step.neighbours.push_back({player.from,0});
        player.from.x-=60.;
    }
    const auto limit=step.limit(h);
    if (n=="brake" || n=="staff") {
        const auto start=h.speed;
        const Location eye{};
        return !limit && h.advance(1,&eye,limit) && close(h.speed,start-4./hz);
    }
    return limit>h.speed;
}

bool test(Name key) {
    const auto sep=key.find('.');
    if (sep==key.npos) return false;
    const auto group=key.substr(0,sep),n=key.substr(sep+1);
    if (group=="fault") return causes(n);
    if (group=="book") return book(n);
    if (group=="light") return lights(n);
    if (group=="patrol") return patrol(n);
    if (group=="queue") return queue_case(n);
    if (group=="pay") return payment(n);
    if (group=="company") return company(n);
    if (group=="follow") return following(n);
    if (group=="meet") {
        meet(service_stand::truck(),service_stand::truck(),item,n);
        return true;
    }
    return false;
}

// Exercise every decoded split, including those whose brake plane is
// displaced. Generate a short sweep through the middle of the approach.
void junctions(const ports::IReadStore& source,const assets::Catalog& catalog) {
    auto map=pw::network();
    std::vector<std::string> names;
    for (const auto& file:catalog.maps) for (const auto& room:file.way.rooms)
        if (room.name.compare(0,5,"room_")==0) names.push_back(room.name);
    const auto scene=assets::route_fences(source,catalog,{},nullptr,names,&map.signals);
    CHECK(std::holds_alternative<std::vector<Fence>>(scene) && map.signals.rooms.size()==54);
    auto route=pw::road();
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{},{},42,0) && flow.connect(route,std::move(map)));
    const auto& grid=*flow.lights();
    std::vector<RoadCar> cars,witness(1);
    witness[0].patrol.emplace();
    witness[0].exit=1.;
    TrafficStream::Moves moves{};
    unsigned displaced=0;
    for (unsigned phase=0;phase<12;++phase) {
        flow.update(route,cars,phase*300+1,{},nullptr,0,moves);
        for (const auto& room:grid.rooms) {
            route.legs.front().room=room.first;
            for (const auto& arm:room.second) {
                const auto& a=arm.bounds[4];
                const auto& b=arm.bounds[5];
                const auto& line=arm.line;
                if (!phase && arm.distance.offset!=line.offset) ++displaced;
                const auto d=a.x*b.y-b.x*a.y;
                TruckPose p{(a.y*b.offset-b.y*a.offset)/d,(b.x*a.offset-a.x*b.offset)/d,
                            0.,std::atan2(line.y,line.x)};
                const auto scale=(line.side(p)+.05)/(line.x*line.x+line.y*line.y);
                p.x-=scale*line.x;
                p.y-=scale*line.y;
                auto q=p;
                q.x+=.1*line.x;
                q.y+=.1*line.y;
                CHECK(approach(grid,room.first,p)==&arm);
                witness.front().cab=q;
                bool waiting=false;
                const auto count=flow.law().reds();
                flow.observe_signals(route,0,{p,q,5000.,12.},SignalUser::player,waiting,&witness);
                const bool direct=arm.code==0 || arm.code==11 || arm.code==20 || arm.code==31;
                CHECK(flow.law().reds()==count+unsigned(direct!=(phase>=6 && phase<=10)));
            }
        }
        flow.commit(cars,moves,walls);
    }
    const auto& counts=flow.signals()[0];
    std::cout << grid.rooms.size() << ' ' << displaced << ' ' << counts.crossed << ' '
              << counts.forbidden << ' ' << flow.law().reds() << ' ' << flow.law().pending().amount() << ' ';
}

int survey(const char* root,const char* goods_file,const char* vehicles) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    junctions(dir,c);
    auto gb=adapters::read_file(std::filesystem::u8path(goods_file),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods_file,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto product=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(product!=products.end());
    const auto& spec=c.vehicles.at(f.at(64).slot);
    const auto& staff=c.vehicles.at(f.at(72).slot);
    const auto x=meet(spec,staff,*product,"driver");
    meet(spec,staff,*product,"stream");
    meet(spec,staff,*product,"police");
    meet(spec,staff,*product,"wall");
    meet(spec,staff,*product,"blame");
    TrafficLaw l;
    for (unsigned i=1;i<=6;++i) {
        const auto code=static_cast<Fault>(i);
        CHECK(l.crash(i,code,.25,i==6,true));
        std::cout << l.pending().reasons << ' ';
    }
    CHECK(!l.cross(0,false,false) && l.cross(40,true,true) && l.collect());
    std::cout << l.receipt().crashes << ' ' << l.receipt().lights << ' ' << l.receipt().message() << ' ' << l.spent()
              << ' ' << x.impulse << ' ' << x.first << ' ' << x.second << ' ' << x.load << ' ' << x.grid
              << ' ' << x.integrity << ' ' << x.speed << ' ' << x.advance << ' ' << std::llround(product->resistance*1.e9) << '\n';
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==5 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4]);
    return atomic_main(argc,argv,test);
}
