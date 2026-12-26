#include "atomic.hpp"
#include <reht2/session/circuit.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/formats/scene.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace sim;

#define CHECK(expr) do { if (!(expr)) { std::cerr << name << " line " << __LINE__ << " failed: " #expr << '\n'; return false; } } while (false)

Circuit loop() {
    Circuit c;
    c.key=42;
    c.lap.metres=1000;
    c.lap.marks={{{0,0,0},0},{{400,0,0},400000},{{400,100,0},500000},
                 {{0,100,0},900000},{{0,0,0},1000000}};
    for (unsigned j=0;j<c.grid.size();++j) {
        auto& g=c.grid[j];
        g.station=20.*(j+1);
        g.pose.x=g.station;
    }
    for (unsigned i=0;i<5;++i) {
        const double s=i==4 ? 10. : 23.+100.*i;
        c.gates[i]={"test",{s,0,0},1.,0.,-s,s,3.,7.};
    }
    c.nodes={Location{175,0,0},Location{400,100,0},Location{120,100,0}};
    c.node_m={175,500,780};
    c.surface.push_back({{Location{0,0,0},Location{400,0,0},Location{0,100,2}},6});
    return c;
}

VehicleSpec vehicle() {
    auto v=synthetic_vehicle();
    v.body=Body::truck;
    return v;
}

bool run(const std::string& name) {
    auto c=loop();
    using R=RaceInvitation;
    constexpr auto max=std::numeric_limits<std::uint64_t>::max();
    auto call=R::make(100,700.,1250.,4);
    if (name=="invite.range") CHECK(call && !R::make(100,699.999,1250.,4));
    else if (name=="invite.fleet") CHECK(!R::make(0,800,0,3) && !R::make(0,800,0,9) && R::make(0,800,0,2,2));
    else if (name=="invite.floor") CHECK(R::make(0,700,599.999,8)->deadline==0 && R::make(0,700,600.,8)->deadline==60*hz);
    else if (name=="invite.cap") CHECK(R::make(9,701,80000,4)->deadline==9+3660*hz);
    else if (name=="invite.invalid") CHECK(!R::make(max,800,600,4) && !R::make(0,700,NAN,4) && !R::make(0,INFINITY,0,4));
    else if (name=="invite.open") CHECK(!call->enter(99) && call->enter(100));
    else if (name=="invite.close") CHECK(call->enter(14500) && !call->enter(14501));
    else if (name=="invite.cooldown") CHECK(!R::ready_again(8,7) && !R::ready_again(8,36008) && R::ready_again(8,36009));
    else if (name=="lamp.blink") {
        for (auto k:{0u,120u,240u}) {
            CHECK(start_lamp(k+79)==StartLamp::dark && start_lamp(k+80)==StartLamp::amber);
            CHECK(start_lamp(k+119)==StartLamp::amber && start_lamp(k+120)==StartLamp::dark);
        }
    } else if (name=="lamp.green") CHECK(start_lamp(420)==StartLamp::dark && start_lamp(421)==StartLamp::green);
    else if (name=="lamp.off") CHECK(start_lamp(1021)==StartLamp::green && start_lamp(1022)==StartLamp::off);
    else if (name.find("entry.")==0) {
        c.entrance=c.gates.front();
        const Location a{22,0,0},b{24,0,0};
        if (name=="entry.accept") CHECK(crossing_access(c,a,b,false,call,14500)==CircuitAccess::enter);
        else if (name=="entry.exit") CHECK(crossing_access(c,b,a,true,{},1)==CircuitAccess::withdraw);
        else if (name=="entry.late") CHECK(crossing_access(c,a,b,false,call,14501)==CircuitAccess::late);
        else if (name=="entry.wait") CHECK(crossing_access(c,a,b,false,{},1)==CircuitAccess::waiting);
        else if (name=="entry.side") CHECK(crossing_access(c,{22,12,0},{24,12,0},false,call,14500)==CircuitAccess::none);
        else if (name=="entry.reverse") CHECK(crossing_access(c,b,a,false,call,100)==CircuitAccess::none);
        else return false;
    }
    else if (name.find("plane.")==0) {
        auto& g=c.gates.front();
        if (name=="plane.pierce") CHECK(gate_crossing(g,{22,0,0},{26,0,0})==.25);
        else if (name=="plane.arrive") CHECK(gate_crossing(g,{22,0,0},{23,0,0})==1.);
        else if (name=="plane.repeat") CHECK(!gate_crossing(g,{23,0,0},{24,0,0}));
        else if (name=="plane.reverse") CHECK(!gate_crossing(g,{24,0,0},{22,0,0}));
        else if (name=="plane.left") CHECK(gate_crossing(g,{22,3,0},{24,3,0}) && !gate_crossing(g,{22,3.1,0},{24,3.1,0}));
        else if (name=="plane.right") CHECK(gate_crossing(g,{22,-7,0},{24,-7,0}) && !gate_crossing(g,{22,-7.1,0},{24,-7.1,0}));
        else if (name=="plane.oblique") CHECK(gate_crossing(g,{22,5,0},{24,1,0}) && !gate_crossing(g,{22,6,0},{24,1,0}));
        else if (name=="plane.bridge") CHECK(!gate_crossing(g,{22,0,7},{24,0,2}) && gate_crossing(g,{22,0,7},{24,0,1}));
        else if (name=="plane.parallel") CHECK(!gate_crossing(g,{23,-2,0},{23,3,0}));
        else return false;
    } else if (name.find("lap.")==0) {
        LapState l;
        const auto mark=[&](unsigned i){ return player_marker(l,i,l.laps*10+i+1); };
        const auto finish=[&](){ for (unsigned i=0;i<4;++i) mark(i); return mark(4); };
        if (name=="lap.time") CHECK(player_marker(l,0,0)==Marker::ignored && player_marker(l,0,1,NAN)==Marker::ignored);
        else if (name=="lap.order") CHECK(mark(0)==Marker::checkpoint && mark(1)==Marker::checkpoint && l.expected==2);
        else if (name=="lap.skip") CHECK(mark(0)==Marker::checkpoint && mark(2)==Marker::missed && l.expected==1 && l.warnings==1);
        else if (name=="lap.repeat") CHECK(mark(0)==Marker::checkpoint && mark(0)==Marker::ignored && l.expected==1);
        else if (name=="lap.cut") { mark(0); mark(1); mark(3); CHECK(mark(4)==Marker::ignored && !l.laps); }
        else if (name=="lap.return") { mark(0); mark(2); mark(1); mark(2); mark(3); CHECK(mark(4)==Marker::lap && !l.expected); }
        else if (name=="lap.two") CHECK(finish()==Marker::lap && finish()==Marker::lap && !l.finish && l.splits[1]==15);
        else if (name=="lap.three") { finish(); finish(); CHECK(finish()==Marker::finish && l.finish==25 && !l.active()); }
        else if (name=="lap.four") { finish(); finish(); finish(); CHECK(finish()==Marker::ignored && l.laps==3 && !l.expected); }
        else if (name=="lap.rewind") { finish(); CHECK(player_marker(l,0,5)==Marker::ignored && !l.expected); }
        else if (name=="lap.withdraw") { l.withdrawn=true; CHECK(finish()==Marker::ignored && !l.laps); }
        else return false;
    } else if (name.find("ai.")==0) {
        LapState l;
        if (name=="ai.radius") CHECK(rival_target(c,l,{75,0,0})==Marker::ignored && rival_target(c,l,{75.01,0,0})==Marker::checkpoint);
        else if (name=="ai.z") CHECK(rival_target(c,l,{175,0,100})==Marker::ignored && rival_target(c,l,{175,0,99})==Marker::checkpoint);
        else if (name=="ai.order") CHECK(rival_target(c,l,c.nodes[1])==Marker::ignored && l.targets==0);
        else if (name=="ai.early") { l.targets=2; CHECK(rival_line(l,10)==Marker::ignored); }
        else if (name=="ai.twice") { l.targets=3; CHECK(rival_line(l,10)==Marker::lap && rival_line(l,11)==Marker::ignored); }
        else if (name=="ai.nine") {
            for (unsigned i=1;i<=3;++i) {
                for (auto p:c.nodes) CHECK(rival_target(c,l,p)==Marker::checkpoint);
                CHECK(rival_line(l,i)==(i==3 ? Marker::finish : Marker::lap));
            }
            CHECK(l.finish==3 && l.targets==9 && rival_target(c,l,c.nodes.front())==Marker::ignored);
        } else return false;
    } else if (name.find("rank.")==0) {
        RaceStanding a{{},100.,2,true},b{{},99.,1,true};
        if (name=="rank.close") b.station=99.9999;
        else if (name=="rank.lap") { a.lap.laps=1; b.station=950; }
        else if (name=="rank.wrap") { a.computer=false; a.station=7; a.lap.expected=4; b.station=998; }
        else if (name=="rank.false") { b.computer=false; b.station=300; }
        else if (name=="rank.withdraw") { b.lap.withdrawn=true; b.station=500; }
        else if (name=="rank.line") { a.lap.finish=50; b.station=500; }
        else if (name=="rank.time") { a.lap.finish=50; b.lap.finish=51; }
        else if (name=="rank.subtick") { a.lap.finish=b.lap.finish=34; b.lap.fraction=.1; }
        else if (name=="rank.equal") { a.lap.finish=b.lap.finish=34; std::swap(a.slot,b.slot); }
        else return false;
        CHECK(circuit_ahead(c,a,b) && !circuit_ahead(c,b,a) && !circuit_ahead(c,a,a));
    } else if (name.find("prize.")==0) {
        CircuitPrize prize;
        LapState l;
        l.finish=123; l.laps=3;
        const auto award=[&](){return prize.award(l,1,8,900,42);};
        if (name=="prize.first") CHECK(award() && prize.amount_micro==5000000000LL && prize.licences.count()==1);
        else if (name=="prize.two") CHECK(prize.award(l,1,2,900,42,1) && prize.streak==2 && prize.licences.count()==1);
        else if (name=="prize.three") CHECK(prize.award(l,1,2,900,42,2) && prize.streak==3 && prize.licences.count()==2);
        else if (name=="prize.seven") CHECK(prize.award(l,1,2,900,42,6) && prize.streak==7 && prize.licences.count()==2);
        else if (name=="prize.eight") CHECK(prize.award(l,1,2,900,42,7) && prize.streak==8 && prize.licences.count()==3);
        else if (name=="prize.loss") CHECK(prize.award(l,2,2,900,42,8) && !prize.streak && !prize.licences.count());
        else if (name=="prize.expiry") CHECK(award() && prize.licences.first()>=900+360u*hz && prize.licences.first()<900+720u*hz);
        else if (name=="prize.solo") CHECK(prize.award(l,1,1,900,42) && !prize.amount_micro && !prize.licences.count());
        else if (name=="prize.second") CHECK(prize.award(l,2,8,900,42) && !award() && !prize.amount_micro);
        else if (name=="prize.repeat") CHECK(award() && !award() && prize.licences.count()==1);
        else if (name=="prize.early") { l.laps=2; CHECK(!award() && !prize.settled); }
        else if (name=="prize.overflow") CHECK(!prize.award(l,1,8,max,42) && !prize.amount_micro && !prize.settled);
        else return false;
    } else if (name.find("career.")==0) {
        auto spec=vehicle();
        spec.tank_l=100; spec.full_load_s=1800;
        Variant truck{};
        truck.kind=VehicleKind::lorry;
        truck.trucker=true;
        truck.price=100;
        auto firm=Employment::start(truck,83);
        CHECK(firm);
        CircuitGame game(c);
        CircuitEntry e;
        e.cash=83;
        if (name=="career.slot") e.vehicle.slot=5;
        if (name=="career.empty") e.vehicle.fuel_ppb=0;
        if (name=="career.trailer") spec.trailer_type_raw=1;
        if (name=="career.slot" || name=="career.trailer") return !game.line_up({spec},1,2,3,4,e);
        CHECK(game.line_up({spec},1,2,3,4,e));
        for (unsigned j=0;j<800;++j) CHECK(game.step(CircuitInput{DriveKey::up}));
        if (name=="career.empty") return game.use()->empty() && game.cars()[0].cab.x==20;
        if (name=="career.early") return !firm->receive(game) && !firm->now();
        if (name=="career.binding") {
            const auto bytes=game.save();
            e.time=2;
            CircuitGame other(c);
            CHECK(other.line_up({spec},1,2,3,4,e));
            return !other.resume({bytes.data(),bytes.size()}) && !other.tick();
        }
        CHECK(game.step(CircuitInput{DriveKey::release,Turn::centre,true}) && firm->receive(game));
        if (name=="career.duplicate") return !firm->receive(game) && firm->now()==801;
        if (name=="career.wear") return firm->condition() && firm->condition()->tyres_ppb<sim::Condition::full &&
            firm->condition()->fuel_ppb<sim::Condition::full && firm->condition()->odometer_mm>3000;
        if (name=="career.quit") return !firm->circuit_wins() && firm->roster().find(1)->cash==83;
        if (name=="career.reload") {
            const auto bytes=firm->save({1,2,3,4});
            CHECK(valid_company_file({bytes.data(),bytes.size()}) && bytes[4]==4);
            auto copy=Employment::load({bytes.data(),bytes.size()},{1,2,3,4},{truck});
            CHECK(std::holds_alternative<Employment>(copy));
            return std::get<Employment>(copy).save({1,2,3,4})==bytes;
        }
        return false;
    } else if (name.find("road.")==0) {
        TrackSurface road;
        auto upper=c.surface[0];
        for (auto& p:upper.points) p[2]+=8.;
        upper.material=9;
        c.surface.push_back(upper);
        if (name=="road.nan") { c.surface[0].points[0][1]=NAN; CHECK(!road.build(c)); }
        else {
            CHECK(road.build(c));
            if (name=="road.under") CHECK(road.query(c,{20,25,0}).material==6 && road.query(c,{20,25,0}).z==.5);
            else if (name=="road.over") CHECK(road.query(c,{20,25,8}).material==9 && road.query(c,{20,25,8}).z==8.5);
            else if (name=="road.out") CHECK(!road.query(c,{400,25,0}).material && !road.query(c,{1,2,-6}).material);
            else if (name=="road.edge") CHECK(road.query(c,{200,50,0}).material==6);
            else return false;
        }
    } else if (name=="scene.invalid") {
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_circuit("dr",{})));
    } else {
        if (name=="grid.full") c.gates[0].station=200.;
        CircuitGame game(c);
        std::vector<VehicleSpec> grid(2,vehicle());
        if (name=="grid.empty") return !game.line_up({},1,42,1,1);
        if (name=="grid.large") return !game.line_up(std::vector<VehicleSpec>(9,vehicle()),1,42,1,1);
        if (name=="grid.slot") return !game.line_up(grid,0,42,1,1) && !game.line_up(grid,9,42,1,1);
        if (name=="grid.invalid") { grid[1].body=Body::none; return !game.line_up(grid,1,42,1,1) && game.cars().empty(); }
        if (name=="grid.full") {
            CHECK(game.line_up(std::vector<VehicleSpec>(8,vehicle()),6,42,1,1));
            return game.cars()[0].standing.slot==6 && game.cars()[6].standing.slot==7 && game.place(0)==3;
        }
        CHECK(game.line_up(grid,1,42,1,2));
        if (name=="grid.withdraw") return game.step(CircuitInput{DriveKey::release,Turn::centre,true}) && game.ended()
            && !game.step() && game.save().empty() && !game.prize().settled;
        const auto& player=game.cars()[0];
        const CircuitInput up{DriveKey::up,Turn::centre};
        const auto ticks=name=="save.early" ? 120u : green_tick;
        for (unsigned j=0;j<ticks;++j) CHECK(game.step(up));
        if (name=="grid.block") return player.cab.x==20 && player.drive.speed_m_s==0. && game.events().empty();
        if (name!="save.early") for (unsigned j=0;j<360;++j) CHECK(game.step(up));
        if (name=="grid.launch") return player.cab.x>23. && game.cars()[1].cab.x>40. && player.standing.lap.expected==1;
        if (name=="grid.turn") {
            for (unsigned j=0;j<60;++j) CHECK(game.step(CircuitInput{DriveKey::up,Turn::left}));
            return player.cab.y>0 && player.cab.yaw>0;
        }
        auto bytes=game.save();
        const auto view=[&](){return base::ByteView{bytes.data(),bytes.size()};};
        CHECK(valid_circuit_file(view()) && game.commands().size()==1);
        if (name=="save.track") c.key=44;
        if (name=="save.roster") grid[1].slot+=1;
        CircuitGame restored(c);
        CHECK(restored.line_up(grid,name=="save.grid" ? 2 : 1,name=="save.seed" ? 43 : 42,
                               name=="save.tech" ? 2 : 1,name=="save.edition" ? 3 : 2));
        if (name=="save.early" || name=="save.mid") {
            CHECK(restored.resume(view()) && restored.save()==bytes && restored.tick()==game.tick() && !restored.resume(view()));
            for (unsigned j=0;j<300;++j) CHECK(game.step() && restored.step());
            CHECK(restored.save()==game.save() && restored.events().size()==game.events().size());
            CHECK(restored.cars()[1].cab.x==game.cars()[1].cab.x && restored.cars()[0].cab.y==player.cab.y);
        } else if (name=="save.truncated") {
            for (std::size_t n=0;n<bytes.size();++n) CHECK(!valid_circuit_file({bytes.data(),n}));
        } else {
            if (name=="save.damaged") bytes.back()^=4;
            else if (name=="save.trailing") bytes.push_back(0);
            else if (name=="save.cmd" || name=="save.count" || name=="save.duration") {
                const auto k=bytes.size()-(name=="save.cmd" ? 8 : name=="save.duration" ? 12 : 16);
                for (unsigned i=0;i<4;++i) bytes[k+i]=255;
                auto hash=detail::checksum({bytes.data(),bytes.size()-4});
                for (unsigned i=0;i<4;++i,hash>>=8) bytes[bytes.size()-4+i]=static_cast<std::uint8_t>(hash);
                CHECK(!valid_circuit_file(view()));
            } else if (name!="save.track" && name!="save.roster" && name!="save.grid" &&
                       name!="save.seed" && name!="save.tech" && name!="save.edition") return false;
            CHECK(!restored.resume(view()) && !restored.tick() && restored.commands().empty());
        }
    }
    return true;
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run);
}
