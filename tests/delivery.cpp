#include "fixtures.hpp"

#include <reht2/assets/itinerary.hpp>
#include <reht2/session/checkpoint.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/sim/delivery.hpp>

#include <cmath>
#include <fstream>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace session;

template<class T> T ok(base::Result<T> result) {
    CHECK(std::holds_alternative<T>(result));
    return std::get<T>(std::move(result));
}
template<class T> void fails(base::Result<T> result,std::string_view reason) {
    CHECK(std::holds_alternative<base::Diagnostic>(result));
    CHECK(std::get<base::Diagnostic>(result).reason==reason);
}

assets::Catalog map(std::string to="1101") {
    const Location a{0,0,0},b{500,0,0},c{1000,0,0},d{500,375,0};
    formats::Room main{"bridge",{},{}},alt{"diversion",{},{}},end{"depot",{},{}};
    main.nodes.push_back({"node_store_0800",a,{},0});
    end.nodes.push_back({"node_store_"+to,c,{},0});
    auto edge=[](Location first,Location last) {
        formats::Segment s{};
        s.points={first,last};
        return s;
    };
    main.segments={edge(b,a),edge(b,c)};
    alt.segments={edge(a,d),edge(c,d)};
    assets::Catalog catalog{};
    catalog.dataset_id=8;
    catalog.maps.push_back({"map.way",1,{"zx",{main,alt,end},{}}});
    return catalog;
}

Itinerary road(const Order& o={}) {
    auto route=ok(assets::plan(map(o.to),o,12));
    if (o.bill) route.receiver=ReceivingArea{{1000,0,0},1,0,1.5,2,2,1100};
    return route;
}

void routes() {
    Order o;
    auto r=road();
    CHECK(r.length()==1000000 && r.marks.size()==3 && r.legs.size()==2);
    CHECK(sim::locate(r,650000)[0]==650);
    o.closed="bridge";
    r=road(o);
    CHECK(r.length()==1250000 && sim::locate(r,625000)[1]==375);
    CHECK(sim::locate(r,1250000)[0]==1000);
    for (const auto& leg : r.legs) CHECK(leg.room!="bridge");
    auto data=map();
    data.maps[0].way.rooms[1].segments.pop_back();
    fails(assets::plan(data,o,0),"unreachable");
    o.closed="typo";
    fails(assets::plan(data,o,0),"unknown_closure");
    o.closed.clear();
    o.to="1234";
    fails(assets::plan(data,o,0),"unknown_depot");
    o.to=o.from;
    fails(assets::plan(data,o,0),"same_depot");
    auto& main=data.maps[0].way.rooms[0];
    main.nodes.push_back({"node_store_0800",{2,3,4},{},0});
    fails(assets::plan(data,{},0),"ambiguous_depot");
    main.nodes.pop_back();
    main.segments[0].points.front()[0]+=.05; // No snapping outside the measured portal.
    fails(assets::plan(data,{},0),"unreachable");
    main.segments[0].points.front()[0]=1e20;
    fails(assets::plan(data,{},0),"coordinate_range");
}

Delivery make_run(Order o={}) { return ok(Delivery::create(o,road(o),synthetic_vehicle())); }
void finish(Delivery& run) { while (!run.finished()) run.step(); }

void receipt() {
    auto x=make_run();
    CHECK(!x.success() && x.fee()==7500 && x.deadline()==202*120);
    do {
        CHECK(x.state().balance==initial_cents);
        if (x.state().phase==Phase::driving) CHECK(x.state().cargo==500);
        x.step();
    } while (!x.finished());
    CHECK(x.success() && x.state().received==500 && !x.state().cargo);
    CHECK(x.state().balance==107500 && x.state().drive.speed_m_s==0);
    CHECK(x.position()[0]>=999 && x.position()[0]<=1000);
    const auto& events=x.events();
    CHECK(events.size()==6);
    CHECK(events[0].name=="offered" && events[1].name=="accepted" && events[1].tick==1);
    CHECK(events[2].name=="loaded" && events[2].tick==121 && events[3].name=="arrived");
    CHECK(events[4].name=="delivered" && events[4].tick==events[3].tick+120);
    CHECK(events[5].name=="paid" && events[5].tick==events[4].tick+1);
    x.step();
    CHECK(x.state().balance==107500 && x.events().size()==6);
    auto remote=road();
    remote.marks.back().xyz[0]=1100;
    DriveState stopped{};
    stopped.position_m=900;
    CHECK(!sim::at_dock(remote,stopped));
    stopped.position_m=999.8;
    stopped.speed_m_s=.001;
    CHECK(!sim::at_dock(remote,stopped));
}

void waybill() {
    Order o;
    o.to="1100";
    o.bill=Waybill{"AUTO_MECCANO",21,300000000,950000000,25000000000ull,1};
    auto truck=synthetic_vehicle();
    truck.slot=21;
    const auto run=[&]{ return Delivery::create(o,road(o),truck); };
    // Debug builds can reserve a full Delivery for every temporary until
    // this function returns. Keep repeated construction on its own frame.
    auto x=ok(run());
    const auto reset=[&]{ x=ok(run()); };
    const auto reject=[&](std::string_view reason){ fails(run(),reason); };
    x.step();
    CHECK(x.state().tick==0 && x.state().phase==Phase::offered && !x.state().cargo);
    CHECK(checkpoint(x).empty());
    x.step(DepotAction::load);
    CHECK(x.state().cargo==1800 && x.state().phase==Phase::driving);
    while (!x.finished()) x.step(DepotAction::load);
    CHECK(x.duration()==103 && x.deadline()==103*hz);
    CHECK(x.success() && x.state().received==1800 && x.state().balance==2573452);
    CHECK(x.state().drive.speed_m_s>0 && x.events()[3].tick==x.events()[5].tick);
    x.step(DepotAction::load);
    CHECK(x.events().size()==6 && x.state().balance==2573452 && !x.state().cargo);
    x.step(DepotAction::drop);
    CHECK(x.state().balance==2573452);
    reset();
    x.step(DepotAction::load);
    while (x.state().phase!=Phase::driving && !x.finished()) x.step();
    x.step(DepotAction::drop);
    x.step(DepotAction::drop);
    CHECK(x.finished() && !x.success() && !x.state().cargo && x.state().balance==2041742);
    CHECK(x.events().back().name=="forfeited");
    auto manual=ok(run());
    manual.step(DepotAction::load);
    for (unsigned i=0;i<90;++i) manual.step(DepotAction::none,DriveKey::release);
    CHECK(manual.progress()==0);
    WaybillPlayer player;
    bool throttle=false,braked=false;
    while (!manual.finished()) {
        auto key=player.decide(manual);
        throttle|=key==DriveKey::up || key==DriveKey::kickdown;
        braked|=key==DriveKey::down;
        manual.step(DepotAction::none,key);
    }
    CHECK(throttle && braked && manual.success() && manual.state().received==1800);
    CHECK(manual.state().balance==2573452 && manual.state().drive.speed_m_s<4);
    auto damaged=road(o);
    damaged.metres=1000.0006;
    fails(Delivery::create(o,damaged,truck),"invalid_length");
    o.bill->opening_micro+=4900;
    reset();
    x.step(DepotAction::load);
    x.step(DepotAction::drop);
    CHECK(x.opening_cents()==2500000 && x.paid_cents()==-458258);
    CHECK(x.state().balance==2041743);
    o.bill->opening_micro-=4900;
    o.bill->contract_mm=1100123;
    reset();
    CHECK(x.deadline()==13561 && x.route().length()==1000000);
    CHECK(std::abs(x.rate()-998.190153819)<.00001);
    o.bill->contract_mm=0;
    auto curve=map(o.to);
    auto& p=curve.maps[0].way.rooms[0].segments[0].points;
    p={{500,0,0},{500,50,0},{0,50,0},{0,0,0}};
    // Sub-millimetre differences on competing paths must survive until
    // path selection. Both alternatives round to the same whole millimetre.
    auto close=map(o.to);
    auto& arms=close.maps[0].way.rooms[0].segments;
    arms[0].points.insert(arms[0].points.begin()+1,{250,.3,0});
    auto& short_arms=close.maps[0].way.rooms[1].segments;
    short_arms=arms;
    short_arms[0].points[1][1]=.1;
    const auto shorter=ok(assets::plan(close,o,12));
    CHECK(shorter.length()==1000000 && shorter.legs[0].room=="diversion");
    CHECK(std::abs(shorter.metres-1000.00004)<1e-9);
    // Identical VDAT with and without the spline bit must give distinct costs.
    const auto polyline=ok(assets::plan(curve,o,12));
    CHECK(polyline.length()==1100000 && polyline.marks.size()==5);
    curve.maps[0].way.rooms[0].segments[0].flags=1;
    const auto curved=ok(assets::plan(curve,o,12));
    CHECK(curved.marks.size()==130 && curved.length()>1000000 && curved.length()<1100000);
    CHECK(curved.marks[1].xyz[0]<1 && curved.marks[64].xyz[1]==37.5);
    // Collinear non-uniform handles integrate exactly even on a reversed arc.
    p={{500,0,0},{450,0,0},{200,0,0},{0,0,0}};
    CHECK(std::abs(ok(assets::plan(curve,o,12)).metres-1000)<1e-9);
    p.erase(p.begin()+1);
    fails(assets::plan(curve,o,12),"unsupported_curve");
    o.bill->ahead=0;
    reset();
    x.step(DepotAction::load);
    finish(x);
    CHECK(x.success() && x.state().balance==2621634);
    o.bill->integrity_ppb=1000000000;
    reset();
    CHECK(x.fee()==144547);
    o.bill->cargo="MISSING";
    reject("invalid_waybill");
    o.bill->cargo="AUTO_MECCANO";
    o.bill->integrity_ppb=1000000001;
    reject("invalid_waybill");
    o.bill->integrity_ppb=1000000000;
    o.bill->quantity_micro=0;
    reject("invalid_waybill");
    o.bill->quantity_micro=300000000;
    o.seconds=5;
    reset();
    x.step(DepotAction::load);
    finish(x);
    CHECK(!x.success() && !x.state().received && x.state().balance==2500000);
    truck.slot=0;
    reject("unsupported_vehicle");
}

void rejection() {
    Order o;
    o.kilograms=1001;
    fails(Delivery::create(o,road(),synthetic_vehicle()),"payload_out_of_range");
    o.kilograms=0;
    fails(Delivery::create(o,road(),synthetic_vehicle()),"payload_out_of_range");
    o.kilograms=100;
    o.seconds=10;
    auto x=make_run(o);
    finish(x);
    CHECK(!x.success() && x.state().tick==1201 && x.events().back().name=="expired");
    CHECK(!x.state().received && x.state().balance==initial_cents);
    o.instruction=Instruction::cancel;
    o.at=600;
    x=make_run(o);
    finish(x);
    CHECK(!x.success() && x.events().back().name=="cancelled" && x.state().tick==600);
    o.instruction=Instruction::hold;
    o.at=5;
    x=make_run(o);
    finish(x);
    CHECK(!x.success() && x.events().back().name=="event_out_of_phase");
    o.instruction=static_cast<Instruction>(99);
    fails(Delivery::create(o,road(),synthetic_vehicle()),"unsupported_event");
    auto v=synthetic_vehicle();
    v.slot=2;
    fails(Delivery::create({},road(),v),"unsupported_vehicle");
}

void traffic() {
    auto a=make_run(), b=make_run();
    Order o;
    o.seed=12;
    auto other=make_run(o);
    CHECK(a.cars()[0].mm_s!=other.cars()[0].mm_s);
    while (!a.finished()) {
        a.step();
        b.step();
        CHECK(a.progress()==b.progress() && a.traffic()==b.traffic());
        for (std::size_t i=0;i<3;++i) {
            const auto p=a.traffic()[i];
            if (p<a.cars()[i].exit_mm) CHECK(p>=a.progress()+4000);
        }
    }
    CHECK(a.success() && a.state().following_ticks>0);
    o.instruction=Instruction::hold;
    o.at=1500;
    auto held=make_run(o);
    finish(held);
    CHECK(held.success() && held.state().tick>a.state().tick);
    CHECK(held.events()[3].name=="hold" && held.events()[4].tick==5100);
}

void saves() {
    Order o;
    o.instruction=Instruction::hold;
    o.at=1500;
    o.closed="bridge";
    auto x=make_run(o);
    for (unsigned tick : {1u,120u,121u,1700u,6100u}) {
        while (!x.finished() && x.state().tick<tick) x.step();
        CHECK(!x.finished());
        const auto bytes=checkpoint(x);
        auto y=ok(restore(bytes,road(o),synthetic_vehicle()));
        CHECK(y.state().tick==tick);
        auto control=x;
        while (!control.finished()) {
            control.step();
            y.step();
            CHECK(control.progress()==y.progress() && control.traffic()==y.traffic());
        }
        CHECK(y.success() && checkpoint(control)==checkpoint(y));
        CHECK(control.events().size()==y.events().size());
        for (std::size_t i=0;i<y.events().size();++i)
            CHECK(control.events()[i].tick==y.events()[i].tick && control.events()[i].name==y.events()[i].name);
    }
    auto bytes=checkpoint(x);
    CHECK(bytes.size()<=checkpoint_limit);
    for (std::size_t size=0;size<bytes.size();++size)
        CHECK(std::holds_alternative<base::Diagnostic>(read_checkpoint({bytes.data(),size})));
    auto foreign=road(o);
    ++foreign.edition;
    fails(restore(bytes,foreign,synthetic_vehicle()),"save_dataset");
    auto broken=bytes;
    broken[4]++;
    fails(restore(broken,road(o),synthetic_vehicle()),"save_version");
    broken=bytes;
    broken[bytes.size()-9]^=1;
    fails(restore(broken,road(o),synthetic_vehicle()),"save_checksum");
    // Even a well-formed file with a different simulated outcome must be rejected.
    auto other=synthetic_vehicle();
    other.mass_kg+=400;
    fails(restore(bytes,road(o),other),"save_state_mismatch");
}

void fixture_files() {
    using namespace fixture;
    auto write=[](const char* path,const Bytes& bytes) {
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        out.close();
        CHECK(out.good());
    };
    auto tech_data=tech();
    put(tech_data,57+2376,0);
    put(tech_data,57+144,4);
    for (unsigned i=2;i<=4;++i) put_float(tech_data,57+208+4*i,static_cast<float>(6-i));
    write("Data/vehicle.tech",tech_data);
    write("Data/merchandise.sch",word(123));
    Bytes room=block("RNAM",{'f','o','o',0});
    for (auto x : {0,1000}) {
        const std::string name=x?"node_store_1101":"node_store_0800";
        Bytes tag(name.begin(),name.end());
        tag.push_back(0);
        Bytes node=block("NNAM",tag);
        append(node,block("POSN",point(x)));
        append(node,block("FLAG",word(0)));
        append(room,block("RNOD",node));
    }
    const auto other=way(false,0,1000);
    room.insert(room.end(),other.begin()+static_cast<std::ptrdiff_t>(find(other,"RSEG")),other.end());
    auto body=block("MNAM",{'z','x',0});
    append(body,block("GDAT",block("GROM",room)));
    write("Data/ENV/demo.way",block("WTWR",body));
}
} // namespace

int main(int argc,char** argv) {
    CHECK(argc==2);
    const std::string_view cmd=argv[1];
    if (cmd=="routes") routes();
    else if (cmd=="receipt") receipt();
    else if (cmd=="waybill") waybill();
    else if (cmd=="rejection") rejection();
    else if (cmd=="traffic") traffic();
    else if (cmd=="saves") saves();
    else if (cmd=="fixture") fixture_files();
    else CHECK(false);
}
