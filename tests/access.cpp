#include "dispatch_stand.hpp"
#include <reht2/assets/detail/access.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/roam.hpp>
#include <reht2/assets/terrain.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/formats/supply.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/sim/roam.hpp>
#include <cmath>

namespace {
using namespace dispatch_stand;
using E=Access::Event;
const AccessMap gates{{"approach",{3}},{"post",{2}},{"interior",{1}},{"return",{2}}};

Delivery order(std::string from,unsigned target) {
    auto r=pw::road();
    r.from=from; r.to=depot_code(100*target); r.receiver->store=target*100;
    r.legs={{"approach",500,false},{"post",2000,false},{"interior",12500,false},{"return",2000000,false}};
    Order o;
    o.from=from; o.to=r.to;
    o.bill=Waybill{item.key,0,0,1000000000,40000000000ull,0,0,item};
    auto d=std::get<Delivery>(Delivery::create(o,r,service_stand::truck()));
    CHECK(d.enable_race({},{}));
    CHECK(d.enable_fuel(1.));
    return d;
}

void drive_to(Delivery& d,unsigned changes) {
    while (d.race()->access().changes()<changes && d.state().tick<15*hz && !d.finished())
        d.step(DepotAction::none,DriveKey::up);
    CHECK(d.race()->access().changes()==changes && !d.finished());
}

// Select two compatible orders, changing which one grants entry. The second
// expires first. Its receiver is independent of the order of collection.
Manifest pair_book(bool second) {
    std::vector<Product> types{{"ORE",0,Body::truck,10,.001,100,.8,.75},
                               {"BOX",1,Body::truck,.1,1,25,.5,.5}};
    auto truck=service_stand::truck();
    Supply stock;
    for (auto& town:stock) town={0};
    stock[1]={1};
    for (unsigned seed=0;seed<256;++seed) {
        auto b=DepotBoard::create(types,stock,seed).value();
        auto row=*b.lookup(1,Body::truck);
        auto other=*b.lookup(101,Body::truck);
        if ((row.target==10)==second || (other.target==10)!=second) continue;
        DepotMap m;
        m.sites={site(1),site(101,12),site(row.target*100,100),site(other.target*100,50)};
        for (auto& town:m.metres) for (auto& gateset:town) gateset.fill(200);
        m.metres[0][0].fill(6000);
        CHECK(b.take(m,truck,1,row.ticket).result==DepotResult::loaded);
        return Manifest::start(b,m,truck,{}).value();
    }
    throw std::runtime_error("missing independent orders");
}

bool check_post(Name n) {
    Access zone;
    PatrolLog log;
    unsigned now=0;
    auto visit=[&](unsigned m,bool permit=false,bool broken=false) {
        return zone.visit(m,permit,broken,log,++now);
    };
    if (n=="fresh") return !zone.since() && !zone.current() && !zone.latched();
    if (n=="invalid") return visit(4)==E::none && !zone.changes();
    if (n=="single") return visit(1)==E::none && !log.warning;
    if (n=="inner") return visit(2)==E::none && !zone.warnings();
    if (n=="exit") { visit(1); visit(2); visit(3); return !log.warning && !zone.warnings(); }
    if (n=="decline") { log.report(); visit(2); return !log.warning && !log.complied; }
    visit(3);
    if (n=="approach") return zone.changes()==1 && !zone.notice() && zone.current()==3;
    if (n=="hold") { visit(3); return zone.since()==1 && !zone.previous(); }
    if (n=="gap") { visit(0); return visit(2)==E::warn && zone.previous()==3; }
    if (n=="skip") { visit(1); return !log.warning && !zone.earlier(); }
    if (n=="legal") { visit(2,true); return visit(1,true)==E::admit && zone.admitted()==1 && !zone.warnings(); }
    if (n=="late") { visit(2,true); return visit(2)==E::warn && zone.changes()==2; }
    if (n=="loss") { visit(2,true); return visit(1)==E::enter && !zone.warnings(); }
    if (n=="expiry") { visit(2,true); visit(1,true); return visit(1)==E::enter && zone.changes()==3; }
    if (n=="once_legal") { visit(2,true); visit(1,true); return visit(1,true)==E::none && zone.admitted()==1; }
    if (n=="after") { visit(2,true); visit(1,true); return visit(0)==E::none && !log.warning; }
    CHECK(visit(2)==E::warn);
    if (n=="text") return zone.latched() && zone.notice() && zone.message==87;
    if (n=="repeat") return visit(2)==E::none && zone.warnings()==1 && zone.since()==2;
    if (n=="turn") { visit(3); return !zone.notice() && zone.latched() && !log.warning; }
    if (n=="loop") { visit(3); return visit(2)==E::none && zone.warnings()==1; }
    if (n=="rescued") return visit(1,true)==E::admit && !log.warning && !zone.latched();
    if (n=="wreck") return visit(1,false,true)==E::none && !log.warning;
    if (n=="slow") { now+=7200*hz; return visit(1)==E::enter; }
    if (n=="stale") { visit(3); visit(1); return !log.warning; }
    if (n=="promote") { log.report(); visit(1); return log.alerts==2 && log.restricted(); }
    CHECK(visit(1)==E::enter && log.warning==34 && !zone.notice());
    if (n=="history") return zone.earlier()==3 && zone.previous()==2 && zone.current()==1;
    if (n=="clock") return zone.since()==now && log.since==now;
    if (n=="quiet") return visit(1)==E::none && zone.violations()==1 && log.alerts==1;
    if (n=="away") return visit(0)==E::none && log.restricted();
    if (n=="late_order") return visit(0,true)==E::none && log.restricted();
    if (n=="compliance") { log.update(now,true,true,0); return log.restricted() && !log.complied; }
    if (n=="disabled") return visit(0,false,true)==E::disabled && zone.disabled()==1 && !log.warning;
    if (n=="clear") return visit(2)==E::clear && zone.cleared()==1 && !log.warning;
    if (n=="cycle") { visit(2); visit(3); visit(2); visit(1); return zone.warnings()==2 && zone.violations()==2; }
    if (n=="u_turn") { visit(2); visit(1); return !log.warning && zone.warnings()==1; }
    return false;
}

bool check_air(Name n) {
    pw::World w;
    Access a;
    if (n!="alone") CHECK(w.add());
    const auto& log=w.flow.patrols();
    const auto& p=w.flow.pursuit();
    w.player.cab={10,0,0,0}; w.player.speed=0;
    auto go=[&](unsigned marker) { w.flow.boundary(a,marker,false,false,w.tick+1); };
    go(3); go(2);
    if (n=="sign") { w.run(2); return !p.air.flying() && !log.warning; }
    if (n=="garage") w.flow.shelter(true);
    if (n=="paint") w.flow.paint(true);
    go(1); w.run(1);
    if (n=="alone") return !log.deployed && p.air.flying();
    if (n=="paint") return p.air.flying();
    if (n=="garage") return !p.air.flying() && log.restricted();
    if (n=="brake") return !log.complied && log.restricted();
    if (n=="cop") return !w.cars[0].priority() && !log.activations;
    if (n=="fine") return !w.flow.law().pending().amount() && !w.flow.law().receipt().amount();
    if (n=="forgive") { w.flow.clear_violation(); return log.restricted(); }
    if (n=="radio") { w.flow.report_violation(); return log.restricted() && log.alerts==1; }
    if (n=="stopped") return p.air.flying() && !w.player.speed;
    w.tick=hz; w.run(1);
    if (n=="attack") return p.air.phase==AirPatrol::Phase::intercept && p.air.intercepts==1;
    if (n=="direct") return !p.air.warnings && !log.calls && !log.repeats && !log.ignored;
    if (n=="escape") { w.player.cab.y+=600.; w.run(1); return p.air.departures && !p.air.sight; }
    if (n=="hide") { w.flow.shelter(true); w.run(2); return p.air.hidden==2 && !p.air.sight && !p.fired; }
    if (n=="shelter") { w.flow.shelter(true); w.run(1); w.flow.shelter(false); w.run(1); return p.air.intercepts==2; }
    w.player.cab.x=35; w.run(1);
    if (n=="stationary") return p.fired==1 && p.shot.gun==Gun::aircraft;
    if (n=="duration") { w.run(Pursuit::interval-1); return p.fired==1; }
    if (n=="burst") { w.run(Pursuit::interval); return p.fired==2; }
    if (n=="cover") { w.flow.shelter(true); w.run(Pursuit::interval); return p.fired==1; }
    if (n=="angle") return p.shot.forward>0 && p.shot.left!=0;
    if (n=="label") return p.under_fire(w.tick,log,w.flow.street())==Gun::aircraft;
    if (n=="renew") { go(2); w.run(1); go(3); go(2); go(1); w.tick+=5*hz; w.run(2); return p.air.sorties==2; }
    go(2); w.run(1);
    if (n=="cancel") return p.air.departures==1 && !log.warning;
    if (n=="cease") return p.under_fire(w.tick,log,w.flow.street())==Gun::none && p.shot.gun==Gun::none;
    if (n=="depart") { w.tick+=5*hz; w.run(1); return !p.air.flying() && p.fired==1; }
    return false;
}

bool check_cargo(Name n) {
    if (n=="exact") return Access::destination("1000") && !Access::destination("0100");
    if (n=="malformed") return !Access::destination("10000") && !Access::destination("1001") && !Access::destination("AA");
    if (n=="exit") return !order("1001",2).entry_permit();
    auto d=order("0101",10);
    if (n=="offer") return !d.entry_permit() && !d.empty_run();
    if (n=="bad_room") return !d.enable_access({{"",{1,false}}});
    if (n=="bad_mark") return !d.enable_access({{"test",{4,false}}});
    if (n=="empty") return !d.enable_access({{"test",{}}});
    if (n=="duplicate") return d.enable_access(gates) && !d.enable_access(gates);
    CHECK(d.enable_access(gates));
    d.step(load);
    CHECK(d.entry_permit());
    if (n=="loading") return d.state().cargo>0;
    if (n=="started") return !d.enable_access(gates);
    if (n=="cancel") { d.step(drop); return !d.entry_permit() && d.finished() && d.transaction_micro()<0; }
    if (n=="reject") { auto no=order("0101",2); no.step(load); return !no.entry_permit(); }
    if (n=="return") { auto no=order("1001",2); no.step(load); return !no.entry_permit(); }
    if (n=="permit" || n=="exit_post" || n=="intact" || n=="movement") {
        drive_to(d,3);
        if (n=="permit") return d.race()->access().admitted()==1;
        if (n=="intact") return d.integrity()==1. && !d.race()->pursuit().air.sorties;
        if (n=="movement") return d.progress()>=2000 && d.state().drive.speed_m_s>0;
        d.step(drop);
        return !d.entry_permit() && !d.race()->patrols().warning;
    }
    auto v=order("0101",2);
    CHECK(v.enable_access(gates)); v.step(load);
    drive_to(v,2);
    if (n=="warning") return v.events().back().name=="entry_warning" && !v.race()->patrols().warning;
    drive_to(v,3);
    const auto& r=*v.race();
    if (n=="fire") return v.events().back().name=="entry_violation" && r.patrols().restricted();
    if (n=="copy") {
        auto other=order("0101",2); auto race=*other.race();
        CHECK(race.continue_from(r));
        return race.patrols().restricted() && race.pursuit().air.flying() && race.access().violations()==1 &&
               race.road_tick(0)==r.tick() && !race.tick();
    }
    if (n=="detach") { auto split=r.detached(); return !split.access().changes() && !split.patrols().warning && !split.pursuit().air.flying(); }
    for (unsigned i=0;i<3*hz && !v.finished();++i) v.step(DepotAction::none,DriveKey::up);
    if (n=="hits") return r.pursuit().hits && v.vehicle_use()->condition().damage_ppb[VehicleUse::cab_job]>0;
    if (n=="evidence") {
        const auto count=std::count_if(v.events().begin(),v.events().end(),[](const auto& e){return e.name=="air_fire";});
        return static_cast<unsigned>(count)==r.pursuit().fired && r.pursuit().fired>0;
    }
    if (n=="invoice") return !v.police_spent_micro() && !v.transaction_micro();
    if (n=="release") { drive_to(v,4); return r.access().cleared()==1 && !r.patrols().warning; }
    return false;
}

bool check_manifest(Name n) {
    const bool second=n=="second" || n=="partial" || n=="timer" || n=="revoke" || n=="only";
    auto book=pair_book(second);
    auto allowed=[&](){return Access::permits(book,book.now());};
    if (n=="first") return allowed();
    if (n=="only") return !allowed();
    if (n=="deadline") {
        const auto due=book.deadline(book.cargo().front());
        return book.advance(due) && allowed() && book.advance(due+1) && !allowed();
    }
    const auto id=book.board().lookup(101,Body::truck)->ticket;
    CHECK(book.advance(5) && book.pickup({12,0,0},id)==DepotResult::loaded);
    CHECK(allowed() && book.cargo().size()==2);
    if (n=="second") return book.cargo().back().post.target==10;
    if (n=="cancel") return book.cancel()==2 && !allowed();
    if (n=="loss") return book.impact(210) && !allowed();
    if (n=="robbed") return book.surrender()==2 && !allowed();
    if (n=="legal") return book.confiscate()==0 && allowed();
    if (n=="timer") return book.advance(book.deadline(book.cargo().back())+1) && !allowed() && book.cargo().size()==1;
    if (n=="refresh") return book.advance(501*hz) && allowed() && book.board().lookup(1,Body::truck)->ticket!=book.cargo().front().post.ticket;
    if (n=="off_axis") return !book.receive({89,20,0},{111,20,0},false) && allowed();
    if (n=="partial") return book.receive({90,0,0},{110,0,0},false)==1 && allowed() && book.cargo().size()==1;
    if (n=="revoke") return book.receive({40,0,0},{60,0,0},true)==1 && !allowed() && book.cargo().size()==1;
    CHECK(book.receive({90,0,0},{110,0,0},n=="behind")==1 && !allowed());
    const auto& receipt=book.receipts().front();
    if (n=="delivered") return receipt.outcome==Outcome::delivered && receipt.amount_micro>0;
    if (n=="behind") return !receipt.premium && receipt.amount_micro>0;
    if (n=="premium") return receipt.premium;
    if (n=="again") return !book.receive({110,0,0},{90,0,0},false) && !allowed();
    if (n=="final") return book.receive({40,0,0},{60,0,0},true)==1 && book.receipts().size()==2 && !allowed();
    return false;
}

bool check_yard(Name n) {
    Yard yard;
    auto ore=item,gem=item;
    ore.mafia=gem.mafia=true;
    ore.key="ORE"; gem.key="GEM";
    gem.id=1; gem.body=Body::car;
    for (auto& town:yard.stock) town={0,1};
    const auto progress=n=="late" ? 950000u : 0u;
    auto stock=DepotBoard::create({ore,gem},yard.stock,17,progress).value();
    auto& m=yard.map;
    m.sites={site(1000,-20),site(1001),site(1002,20),site(1003,40),site(1004,60)};
    auto truck=service_stand::truck(),car=truck;
    car.body=Body::car;
    const auto& offer=*stock.lookup(1001,Body::truck);
    const auto ticket=offer.ticket;
    auto local=[&](Body body){
        const auto all=stock.list(10,body);
        return std::count_if(all.begin(),all.end(),[](const auto& post){return post.code/100==Access::town;});
    };
    if (n=="crate") return local(Body::truck)==4 && stock.lookup(1003,Body::truck)->goods.key=="ORE";
    if (n=="gem") return local(Body::car)==4 && stock.lookup(1004,Body::car)->goods.key=="GEM";
    if (n=="tractor") return !stock.lookup(1001,Body::none);
    if (n=="no_self") return std::all_of(stock.postings().begin(),stock.postings().end(),[](const auto& p){return !p || p->code/100!=p->target;});
    if (n=="early") return stock.progress()==0 && stock.preview(m,truck,1001).has_value();
    if (n=="late") return stock.progress()==progress && stock.preview(m,truck,1001).has_value();
    if (n=="inspect") return !illicit_cost(offer.goods) && offer.goods.mafia && !offer.goods.disguised();
    if (n=="receiver") return !stock.preview(m,truck,1000);
    if (n=="elsewhere") return stock.take_at(m,{20,0,0},truck,1001,ticket).result==DepotResult::wrong_gate;
    if (n=="display") return stock.preview(m,car,1001,true)->post.goods.shown_id(true,1)==1;
    if (n=="stale") return stock.take_at(m,{0,0,0},truck,1001,ticket+2).result==DepotResult::stale;
    if (n=="height") return !depot_at(m,{0,0,3});
    if (n=="missing") { m.metres[10][1][offer.target]=0; return !stock.preview(m,truck,1001); }
    if (n=="same_money") return stock.preview(m,truck,1001)->terms.lot.rate==depot_quote(m,truck,offer)->lot.rate;
    if (n=="purchase") return stock.take_at(m,{0,0,0},truck,1001,ticket).result==DepotResult::loaded && stock.cargo().front().post.target<10;
    if (n=="rotate") return stock.advance(520*hz) && stock.lookup(1001,Body::truck)->ticket!=ticket;
    return false;
}

bool check_room(Name n) {
    formats::B3dNode node;
    node.kind=13; node.action=27; node.argument=3;
    formats::B3dNode root;
    root.kind=19; root.children={node};
    RoadAccess route;
    if (n=="bad") root.children[0].argument=0;
    if (n=="multiple") root.children.push_back(node);
    if (n=="title") root.children[0].name="irrelevant";
    if (n=="unrelated") root.children[0].action=26;
    if (n=="wrong_type") root.children[0].kind=12;
    if (n=="tunnel") {
        auto& t=root.children.emplace_back(); t.kind=13; t.action=22; t.name="tunnel";
    }
    try { assets::detail::access(root,route,"road"); }
    catch (const base::Diagnostic&) { return n=="bad" || n=="multiple"; }
    if (n=="unrelated" || n=="wrong_type") return !route.marker;
    if (n=="tunnel") return route.marker==3 && route.tunnel;
    if (n=="title") return route.marker==3;
    RoadCell c;
    c.id=3; c.entry=3;
    c.exits.push_back({"next",{0,4,-2},{0,-4,4},2});
    if (n=="portal") return transit(c,{-1,0,0},{1,0,0})==2;
    if (n=="bridge") return transit(c,{-1,0,5},{1,0,5})==3;
    if (n=="outside") return transit(c,{-1,5,0},{1,5,0})==3;
    if (n=="reverse") return transit(c,{1,0,0},{-1,0,0})==3;
    if (n=="dry") return !c.submerged({0,0,-1});
    c.water.emplace_back().level=447;
    if (n=="level") return !c.submerged({0,0,447});
    if (n=="water") return c.submerged({0,0,446.9999});
    if (n=="bank") return !c.submerged({0,0,450});
    c.water.front().bound=SignalPlane{1,0,0,2};
    if (n=="edge") return c.submerged({-2,0,446}) && !c.submerged({-2.01,0,446});
    c.water.front().negative=true;
    if (n=="other_bank") return !c.submerged({-2,0,446}) && c.submerged({-2.01,0,446});
    return false;
}

bool check_panel(Name n) {
    using namespace presentation;
    Scene scene;
    const auto b=append_road_panel(scene);
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    auto frame=follow(scene,rig,s,s,0,16.f/9,false);
    unsigned id=n=="sign" ? 31u : 32u;
    show_road_panel(frame,b,{40000,0,87,id,23,0,11,n!="hidden"},16.f/9);
    auto has=[&](std::size_t mesh) {
        const auto& cmds=frame.frame.commands;
        return std::any_of(cmds.begin(),cmds.end(),[&](const auto& cmd){return cmd.mesh==mesh && cmd.unlit;});
    };
    if (n=="hidden") return !has(b.title+id);
    if (n=="hint") return has(b.hint+23) && !has(b.hint+17);
    if (n=="police") return has(b.role) && !has(b.role+1);
    if (n=="attack" || n=="sign") return has(b.title+id) && !has(b.title+24);
    return false;
}

bool check_grid(Name n) {
    using namespace assets;
    std::array<Bytes,3> raw;
    std::array<base::ByteView,3> src{};
    for (unsigned i=0;i<3;++i) {
        raw[i].assign(257*257*2,static_cast<std::uint8_t>(i*100));
        src[i]={raw[i].data(),raw[i].size()};
    }
    if (n=="truncated") { --src[0].size; return std::holds_alternative<base::Diagnostic>(terrain(src)); }
    if (n=="excess") { ++src[1].size; return std::holds_alternative<base::Diagnostic>(terrain(src)); }
    if (n=="absent") { src[2].data=nullptr; return std::holds_alternative<base::Diagnostic>(terrain(src)); }
    if (n=="endian") { raw[0][(3*257+7)*2+1]=128; raw[0][(3*257+7)*2]=0; }
    auto map=std::get<TerrainPtr>(terrain(src));
    const auto& g=*map;
    if (n=="endian") return std::abs(g.at(65,66)-474.90076)<.0001;
    if (n=="middle") return std::abs(g.at(96,96)-424.9)<.001;
    if (n=="corner") return g.at(6,140)>460 && g.at(6,140)<465;
    if (n=="split") return g.at(18,130)<425 && g.at(130,18)<425 && g.at(145,5)>460;
    if (n=="edge") return g.at(0,0)>500 && g.at(192,192)>500;
    if (n=="seam") return g.at(64,100)>500 && g.at(65,100)<425;
    if (n=="north") return !g.height(4000,-2999.999) && g.height(4000,-3000);
    if (n=="west") return !g.height(2049.999,-4000) && g.height(2050,-4000);
    if (n=="south") return !g.height(4000,-6000.001) && g.height(4000,-6000);
    if (n=="east") return !g.height(5050.001,-4000) && g.height(5050,-4000);
    if (n=="nan") return !g.height(std::numeric_limits<double>::quiet_NaN(),-4000);
    if (n=="point") return g.height(2050,-3000).value()==g.at(0,192);
    if (n=="budget") return sizeof(g)<150000;
    auto lattice=std::make_shared<Terrain>();
    lattice->heights[Terrain::stride+1]=20;
    auto sample=[&](double u,double v) {
        return lattice->height(2050+Terrain::spacing*u,-6000+Terrain::spacing*v).value();
    };
    if (n=="vertex") return sample(1,1)==20;
    if (n=="diagonal") return sample(.5,.5)==10 && sample(1.5,.5)==10;
    if (n=="lower") return sample(.75,.25)==5 && sample(1.25,.25)==5;
    if (n=="upper") return sample(.25,.75)==5 && sample(1.75,.75)==5;
    if (n=="continuity") return std::abs(sample(.999999,.8)-sample(1.000001,.8))<.0001;
    if (n=="support" || n=="bridge") {
        RoadWindow w;
        auto& cell=w.cells.emplace_back();
        cell.id=1; cell.terrain=map;
        auto z=g.height(2500,-3200).value();
        if (n=="bridge") { cell.levels.push_back(z+6); cell.level_material.push_back(4); }
        const auto tyre=footing(w,1,{2500,-3200,z+(n=="bridge" ? 6. : 0.)});
        return tyre && tyre->material==(n=="bridge" ? 4u : 1u);
    }
    Scene scene;
    scene.origin={2050,-6000,400};
    const auto triangles=append_terrain(scene,g,formats::Room{},447.);
    const auto& land=scene.meshes.front();
    if (n=="mesh") return triangles==73730 && land.vertices.size()==37249 && land.indices.size()==221184;
    if (n=="origin") return land.vertices[0].position[0]==0 && land.vertices[193].position[1]==15.625f;
    if (n=="lake") return scene.meshes.size()==2 && scene.meshes.back().vertices.front().position[2]==47;
    if (n=="indices") return *std::max_element(land.indices.begin(),land.indices.end())==37248 &&
                              land.indices[2]==194 && land.indices[8]==194;
    if (n=="atlas") return scene.materials.front().rgba.size()==512*512*4 && scene.materials.back().rgba.size()==4;
    return false;
}

bool check_live(Name n) {
    Yard y;
    auto desk=y.desk();
    const auto ticket=desk.board.lookup(101,Body::truck)->ticket;
    auto d=y.sale(y.base,desk.board);
    auto truck=y.truck();
    auto road=y.bind(y.base,d,desk);
    const bool bare=n=="empty_sink" || n=="empty_funds" || n=="dry";
    CHECK(road.join(d,truck,nullptr,bare ? 0 : ticket));
    auto drive=[&](unsigned marker,double level,bool cover=false) {
        auto w=std::make_shared<RoadWindow>();
        auto& room=w->cells.emplace_back();
        room.id=1; room.name="road"; room.entry=marker; room.tunnel=cover;
        room.levels={0}; room.level_material={1}; room.water.emplace_back().level=level;
        CHECK(truck.replace(w));
        return road.drive(d,truck,stop,d.state().phase==Phase::offered ? load : DepotAction::none,0);
    };
    if (!bare) CHECK(drive(0,-1));
    CHECK(drive(3,-1));
    if (n=="dry") return !d.finished() && d.empty_run();
    if (n=="sink" || n=="empty_sink" || n=="funds" || n=="empty_funds" || n=="release" || n=="once") {
        CHECK(drive(0,1));
        if (n=="sink" || n=="empty_sink") return d.finished() && d.events().back().name=="submerged" && !d.state().cargo;
        if (n=="release") return road.desk()->board.cargo().empty();
        auto recorded=road.checkpoint(d);
        CHECK(recorded);
        if (n=="once") return owner(*recorded).cash==owner(road.checkpoint(d).value()).cash;
        return owner(*recorded).cash==owner(y.base).cash+d.transaction_micro() &&
               (bare ? d.transaction_micro()==0 : d.transaction_micro()<0);
    }
    const bool legal=d.entry_permit();
    CHECK(drive(2,-1));
    if (n=="notice") return d.race()->access().notice()!=legal;
    if (n=="double") { CHECK(drive(2,-1)); return d.race()->access().warnings()==unsigned(!legal); }
    CHECK(drive(1,-1,n=="tunnel"));
    const auto& r=*d.race();
    if (n=="tunnel") return !r.pursuit().air.flying() && r.pursuit().shelter;
    if (n=="warning") return r.patrols().restricted()!=legal && r.pursuit().air.flying()!=legal;
    if (n=="clock") return r.access().since()==r.tick() && r.tick()==d.state().tick;
    CHECK(drive(2,-1));
    if (n=="turn") return !r.patrols().warning && !r.pursuit().air.sight;
    if (n=="offer") return d.state().cargo && d.transaction_micro()==0 && d.state().phase==Phase::driving;
    return false;
}

bool test(Name key) {
    const auto cut=key.find('.');
    if (cut==Name::npos) return false;
    auto group=key.substr(0,cut),n=key.substr(cut+1);
    if (group=="post") return check_post(n);
    if (group=="air") return check_air(n);
    if (group=="cargo") return check_cargo(n);
    if (group=="manifest") return check_manifest(n);
    if (group=="yard") return check_yard(n);
    if (group=="room") return check_room(n);
    if (group=="panel") return check_panel(n);
    if (group=="live") return check_live(n);
    if (group=="grid") return check_grid(n);
    return false;
}

template<class T> T checked(base::Result<T> v) {
    if (auto* error=std::get_if<base::Diagnostic>(&v)) throw *error;
    return std::get<T>(std::move(v));
}

void approach(Trail& trail,const Location& target) {
    const auto node=trail.path.back();
    const double dx=target[0]-node.x,dy=target[1]-node.y;
    const auto steps=unsigned(std::ceil(std::hypot(dx,dy)/2));
    for (unsigned i=1;i<=steps;++i) {
        const double t=double(i)/steps;
        trail.path.push_back({node.x+t*dx,node.y+t*dy,node.z+t*(target[2]-node.z)});
    }
}

// Exercise the last approach, receipt and next posting using one live cab.
// Only the time of the trip before the driveway is omitted.
void reload(const Trail& path,const VehicleSpec& truck,const Passage& road,const DepotMap& map,
            const DepotBoard& opening,const DepotSite& next,bool behind) {
    const auto source=std::find_if(map.sites.begin(),map.sites.end(),[](const auto& p){
        return p.action==17 && p.code==102 && p.has_way;
    });
    CHECK(source!=map.sites.end());
    auto board=opening;
    const auto* row=board.lookup(102,truck.body);
    CHECK(row && row->target==Access::town);
    CHECK(board.take_at(map,source->area.centre,truck,102,row->ticket).result==DepotResult::loaded);
    auto book=Manifest::start(std::move(board),map,truck,source->area.centre).value();
    CHECK(Access::permits(book,0));
    auto vehicle=truck;
    vehicle.mass_kg+=float(book.kilograms());
    auto state=sim::spawn(vehicle,road,path.start).value();
    unsigned tick=0;
    auto drive=[&](const Trail& route) {
        Cruise pilot;
        while (!pilot.arrived(route,state) && tick<45*hz) {
            const TruckPose before{state.x,state.y,state.z,state.yaw};
            CHECK(book.advance(++tick));
            CHECK(sim::step_trip(vehicle,road,pilot.command(route,state),state));
            CHECK(state.contacts==4 && !(state.events&model::impact));
            const TruckPose after{state.x,state.y,state.z,state.yaw};
            if (book.receive(before,after,behind)) {
                CHECK(!Access::permits(book,tick) && !book.kilograms());
                vehicle.mass_kg=truck.mass_kg;
            }
        }
        CHECK(pilot.arrived(route,state));
        const auto* at=depot_at(map,{state.x,state.y,state.z});
        CHECK(at);
        return at->code;
    };
    const auto receiver=drive(path);
    CHECK(receiver==1000);
    CHECK(book.received()==6800 && book.posted()>0 && book.cargo().empty());
    const auto paid=book.posted();
    CHECK(book.pickup({state.x,state.y,state.z})==DepotResult::wrong_gate);
    Trail outbound;
    outbound.path.push_back({state.x,state.y,state.z});
    approach(outbound,next.area.centre);
    const auto gate=drive(outbound);
    CHECK(gate==next.code);
    CHECK(book.pickup({state.x,state.y,state.z})==DepotResult::loaded);
    CHECK(book.receipts().size()==1 && book.posted()==paid && !Access::permits(book,tick));
    const auto& receipt=book.receipts().front();
    const auto& cargo=book.cargo().front();
    CHECK(receipt.outcome==Outcome::delivered && receipt.amount_micro==paid && receipt.premium!=behind);
    std::cout << "L " << next.code << ' ' << behind << ' ' << receipt.card.post.goods.key
              << ' ' << receipt.tick << ' ' << paid << ' ' << tick << ' ' << cargo.post.goods.key
              << ' ' << cargo.post.target << ' ' << book.kilograms() << '\n';
}

// Compare the archived WAY survey with continuous, free-running contact.
// The final target is the actual B3D action volume, not the offset WAY node.
void yard(const assets::Catalog& data,const formats::Room& room,const DepotMap& map,
          const Passage& road,const DepotBoard& opening) {
    const auto& line=room.segments.at(10);
    const auto& area=road.world->cells.front();
    const auto width=std::clamp((line.width[0]+line.width[1])*.125,0.,6.);
    std::cout << 'D';
    for (int j=-1;j<=1;++j) {
        const auto p=assets::lane(line,.5,j*width);
        const auto at=footing(*road.world,area.id,p);
        CHECK(at);
        std::cout << ' ' << std::llround(1000*(at->z-p.z));
    }
    std::cout << '\n';
    for (const auto& dest:map.sites) if (dest.action==17 && dest.has_way && dest.code/100==Access::town) {
        Trail trail;
        for (int i=0;i<=30;++i) trail.path.push_back(assets::lane(line,double(i)/30.));
        approach(trail,dest.area.centre);
        const auto& first=trail.path.front();
        const auto& next=trail.path[1];
        trail.start={first.x,first.y,first.z,std::atan2(next.y-first.y,next.x-first.x)};
        if (dest.code==1000) {
            // Turn from the approach into the gate before reaching the offset node.
            auto inbound=trail;
            inbound.path.resize(26);
            approach(inbound,dest.area.centre);
            for (const auto& bay:map.sites) if (bay.action==17 && bay.has_way && bay.code/100==Access::town && bay.code%100)
                for (bool behind:{false,true}) reload(inbound,data.vehicles.at(21),road,map,opening,bay,behind);
        }
        for (const auto& vehicle:data.vehicles) {
            if (vehicle.trailer_type_raw) continue;
            auto trip=session::Trip::create(vehicle,road,trail.start);
            CHECK(trip);
            Cruise pilot;
            unsigned ticks=0,least=4,unseated=0,hits=0;
            while (!pilot.arrived(trail,trip->state()) && ticks<30*hz) {
                CHECK(trip->step(pilot.command(trail,trip->state()))==session::Step::advanced);
                const auto& s=trip->state();
                ++ticks;
                hits+=bool(s.events&model::impact);
                unseated+=s.contacts==0;
                least=std::min(least,s.contacts);
            }
            const auto& s=trip->state();
            const auto* at=depot_at(map,{s.x,s.y,s.z});
            std::cout << "A " << dest.code << ' ' << vehicle.slot << ' ' << (at ? at->code : 0)
                      << ' ' << pilot.arrived(trail,s) << ' ' << least << ' ' << unseated
                      << ' ' << hits << ' ' << ticks << '\n';
        }
    }
}

int survey(const char* root,const char* product_path,const char* stock) {
    auto bytes=adapters::read_file(std::filesystem::u8path(product_path),formats::goods_limit);
    assets::Fingerprint products_key;
    for (auto v:bytes) products_key.byte(v);
    auto products=checked(assets::load_goods(product_path,{bytes.data(),bytes.size()}));
    bytes=adapters::read_file(std::filesystem::u8path(stock),formats::supply_limit);
    auto table=checked(formats::supply_table(stock,{bytes.data(),bytes.size()}));
    CHECK(table.count==products.size() && table.catalogue==products_key.value());
    const auto opening=DepotBoard::create(std::move(products),std::move(table.stock),38).value();
    using namespace assets;
    auto store=checked(adapters::open_directory(std::filesystem::u8path(root)));
    const auto c=checked(load_catalog(*store));
    const auto m=checked(depot_map(*store,c));
    AccessMap markers;
    std::vector<std::string> requested;
    for (const auto& map:c.maps) for (const auto& r:map.way.rooms)
        if (!r.name.compare(0,8,"room_db_") || r.name=="room_aa_000" || r.name=="room_da_190") requested.push_back(r.name);
    checked(route_fences(*store,c,{},nullptr,requested,nullptr,nullptr,nullptr,nullptr,&markers));
    WorldStream view(*store,c);
    for (const auto& [key,mark]:markers) if (mark.marker || key=="room_da_190") {
        auto scene=checked(view.load(key,{2,0,1}));
        const auto& cell=scene.road->cells.front();
        CHECK(cell.entry==mark.marker && cell.tunnel==mark.tunnel);
        std::cout << "B " << key << ' ' << cell.entry << ' ' << cell.tunnel;
        for (const auto& portal:cell.exits) std::cout << ' ' << portal.destination;
        std::cout << '\n';
    }
    auto scene=checked(view.load("room_aa_000",{2,0,1}));
    const auto& area=scene.road->cells.front();
    CHECK(area.terrain && !area.guide_surface);
    for (unsigned i=0;i<Terrain::stride;++i) {
        std::cout << 'H';
        for (unsigned j=0;j<Terrain::stride;++j)
            std::cout << ' ' << std::llround((area.terrain->at(i,j)-424.9)*65535./100.);
        std::cout << '\n';
    }
    std::cout << "T " << area.terrain->heights.size() << ' ' << area.bytes() << '\n';
    std::cout << "V " << area.name << ' ' << area.faces.size() << ' ' << area.walls.size()
              << ' ' << area.water.size() << ' ' << area.water.at(0).level
              << ' ' << area.submerged({0,0,446.999}) << ' ' << area.submerged({0,0,447});
    for (const auto& p:area.exits) std::cout << ' ' << p.destination;
    std::cout << '\n';
    for (const auto& p:m.sites) if (p.action==17 && p.has_way && p.code/100==Access::town) {
        const auto& xyz=p.area.centre;
        const auto* at=depot_at(m,xyz);
        std::cout << "G " << p.code << ' ' << (at ? at->code : 0);
        for (auto v:xyz) std::cout << ' ' << std::llround(v*1000);
        std::cout << '\n';
    }
    for (const auto& map:c.maps) for (const auto& room:map.way.rooms) if (room.name==area.name) {
        Passage road;
        road.world=scene.road;
        yard(c,room,m,road,opening);
        for (const auto& node:room.nodes) if (!node.name.compare(0,11,"pos_hidden_") || !node.name.compare(0,11,"node_store_")) {
            auto xyz=node.position;
            auto hit=footing(*scene.road,area.id,{xyz[0],xyz[1],xyz[2]});
            auto driver=sim::spawn(c.vehicles.at(21),road,{xyz[0],xyz[1],xyz[2],0});
            std::cout << "P " << node.name << ' ' << (driver ? driver->contacts : 0) << ' '
                      << bool(hit && area.submerged({xyz[0],xyz[1],hit->z})) << ' ' << (hit ? std::llround(1000*hit->z) : -1)
                      << ' ' << (hit ? hit->material : 0) << '\n';
        }
    }
    // Exhaust the short histories in one process. The permit bit is
    // independent on each step (e.g. expiry in the middle of a crossing).
    for (unsigned code=0;code<4096;++code) {
        Access zone;
        PatrolLog log;
        for (unsigned i=0;i<4;++i) {
            const auto v=(code>>(3*i))&7u;
            zone.visit(v&3u,(v&4u)!=0,false,log,i+1);
        }
        std::cout << "S " << zone.earlier() << zone.previous() << zone.current() << zone.latched()
                  << zone.warnings() << zone.violations() << zone.admitted() << zone.cleared()
                  << log.restricted() << '\n';
    }
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==5 && std::string_view(argv[1])=="--survey") {
        try { return survey(argv[2],argv[3],argv[4]); }
        catch (const reht2::base::Diagnostic& d) {
            std::cerr << d.path << " offset " << d.offset << '\n'; return 3;
        }
    }
    return atomic_main(argc,argv,test);
}
