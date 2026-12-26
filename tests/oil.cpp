#include "train_stand.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/oil.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/formats/supply.hpp>
#include <reht2/session/freight_save.hpp>
#include <algorithm>
#include <iostream>
#include <set>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using namespace session;
using A=DepotAction;
using K=DriveKey;
using R=DepotResult;
using Name=std::string_view;
bool near(double a,double b) { return std::abs(a-b)<1.e-7; }
auto micro(double a) { return std::llround(a*1e6); }
struct Yard:train_stand::Rig {
    Product fuel{"FUEL",1,Body::truck,1000,.8,800,.89,.89,true};
    Product gravel{"STONE",0,Body::truck,10,.001,100,.8,.75};
    DepotMap map;
    unsigned buyer=0;
    DepotBoard board=market();
    DepotBoard market() {
        Supply supply;
        for (auto& town:supply) town={0};
        auto result=DepotBoard::create({gravel,fuel},supply,42);
        CHECK(result);
        return *result;
    }
    Yard() {
        b.slot=rear.slot=41; b.trailer_type_raw=3;
        buyer=row().target;
        map.sites={{17,1101,{{},1,0,10,10,10,1101},10,true}};
        map.pumps={{14,buyer*100,{{100,0,0},1,0,10,7,4,buyer*100},0,true},
                   {14,buyer*100,{{100,39,0},1,0,10,7,4,buyer*100},0,false}};
        map.oil_metres[0].fill(900);
    }
    const Posting& row() const { return *board.lookup(1101,Body::truck); }
    VehicleSpec cab() const { return ready().combined(); }
    R take(VehicleSpec v,Location p={}) {
        return board.take_at(map,p,v,1101,row().ticket).result;
    }
    Itinerary road() const {
        Itinerary r;
        r.from="1101"; r.to=depot_code(buyer*100);
        r.marks={{{0,0,0},0},{{100,0,0},100000}};
        r.legs={{"lane",100000,false}};
        r.pricing=FreightDistances{900,900};
        return r;
    }
    Manifest book() {
        CHECK(take(cab())==R::loaded);
        auto m=Manifest::start(board,map,cab(),{});
        CHECK(m);
        return *m;
    }
    Delivery start(bool pickup=false,double gap=0,bool take_now=true) {
        auto r=road();
        CHECK(connect_depots(r,map));
        Order o;
        o.from=r.from; o.to=r.to;
        o.bill=Waybill{"FUEL",a.slot,0,1000000000,40000000000ull,0,0,fuel};
        CHECK(take(cab())==R::loaded);
        auto result=Delivery::create(o,r,cab());
        CHECK(result.index()==0);
        auto d=std::get<Delivery>(std::move(result));
        CHECK(d.enable_manifest(board,map) && d.enable_train(ready(),pickup,gap));
        if (!pickup && take_now) d.step(A::load,K::release);
        return d;
    }
};

bool sites(Name n) {
    Yard y;
    auto r=y.road();
    auto& p=y.map.pumps.front();
    if (n=="four") {
        for (auto id:{1101u,1201u,1301u,1401u}) for (auto b:{Body::truck,Body::car}) {
            auto* post=y.board.lookup(id,b);
            CHECK(post && post->goods.fuel && fuel_target(post->target) && post->column==b);
        }
    } else if (n=="distinct") {
        CHECK(y.row().ticket!=y.board.lookup(1101,Body::car)->ticket);
    } else if (n=="numbers") {
        for (unsigned i=15;i<=27;++i) CHECK(pump_number(i)==i+6);
        CHECK(pump_number(28)==35 && !pump_number(14) && !pump_number(29));
    } else if (n=="codes") {
        CHECK(!oil_gate(1100) && !oil_gate(1102) && !oil_gate(1001) && !oil_gate(1501));
    } else if (n=="column") {
        CHECK(!y.board.lookup(1202,Body::truck) && !y.board.lookup(1501,Body::car));
    } else if (n=="unpriced") {
        CHECK(!y.map.leg(1201,15) && !y.map.leg(1101,14) && !y.map.leg(1101,29));
    } else if (n=="short") {
        y.map.oil_metres[0].fill(99.99); CHECK(y.take(y.cab())==R::unreachable);
    } else if (n=="infinite") {
        y.map.oil_metres[0].fill(INFINITY); CHECK(!y.map.leg(1101,20));
    } else if (n=="sphere") {
        CHECK(y.take(y.cab(),{6,8,0})==R::loaded);
    } else if (n=="outside") {
        CHECK(y.take(y.cab(),{6,8,.01})==R::wrong_gate && y.board.cargo().empty());
    } else if (n=="driveway") {
        r.marks.front().xyz[0]=56;
        CHECK(connect_depots(r,y.map) && r.length()==156000 && r.pricing->town_m==900 && r.receiver->store==p.code);
    } else if (n=="apron") {
        r.marks.front().xyz[0]=7; CHECK(connect_depots(r,y.map) && r.length()==100000);
    } else if (n=="remote") {
        r.marks.front().xyz[0]=60.01; CHECK(!connect_depots(r,y.map));
    } else if (n=="deck") {
        r.marks.front().xyz[2]=2.01; CHECK(!connect_depots(r,y.map));
    } else if (n=="no_event") {
        p.action=17; CHECK(!connect_depots(r,y.map));
    } else if (n=="no_way") {
        p.has_way=false;
        CHECK(!connect_depots(r,y.map) && y.take(y.cab())==R::loaded && !Manifest::start(y.board,y.map,y.cab(),{}));
    } else if (n=="wrong_end") {
        r.marks.back().xyz[1]=7.1; CHECK(!connect_depots(r,y.map));
    } else if (n=="other_town") {
        r.to="0100"; CHECK(!connect_depots(r,y.map));
    } else return false;
    return true;
}

bool load(Name n) {
    Yard y;
    auto v=y.cab();
    auto q=depot_quote(y.map,v,y.row());
    CHECK(q);
    const auto& lot=q->lot;
    if (n=="tractor") { CHECK(y.take(y.a)==R::wrong_vehicle); }
    else if (n=="orphan") { CHECK(y.take(y.b)==R::wrong_vehicle); }
    else if (n=="single") {
        v.attached=TrailerBody::none;
        CHECK(y.take(v)==R::tanker && !offer(v,y.fuel,900));
        // A regular truck already on a delivery reaches an oil terminal.
        // Its ordinary depot map has no forecourts or oil route prices.
        const auto* dry=y.board.lookup(1,v.body);
        CHECK(dry);
        const auto town=dry->target;
        y.map.pumps.clear();
        y.map.oil_metres={};
        y.map.sites.push_back({17,1,{{50,0,0},1,0,4,4,2,1},0,true});
        y.map.sites.push_back({17,100*town,{{200,0,0},1,0,5,5,2,100*town},0,true});
        y.map.metres[0][0][town]=y.map.metres[0][1][town]=900;
        CHECK(y.board.take(y.map,v,1,dry->ticket).result==R::loaded);
        auto m=Manifest::start(y.board,y.map,v,{50,0,0});
        CHECK(m && m->pickup({},0)==R::stale && m->pickup({})==R::tanker && m->cargo().size()==1);
    }
    else if (n=="van") { v.attached=TrailerBody::general; CHECK(y.take(v)==R::tanker); }
    else if (n=="car") { v.body=Body::car; CHECK(!offer(v,y.fuel,900)); }
    else if (n=="tanker") { CHECK(v.attached==TrailerBody::tanker && y.take(v)==R::loaded); }
    else if (n=="dry") { CHECK(y.board.take(y.map,v,1,y.board.lookup(1,v.body)->ticket).result==R::wrong_vehicle); }
    else if (n=="mixed") { auto p=y.row(); p.goods=y.gravel; CHECK(!depot_quote(y.map,v,p)); }
    else if (n=="illegal") { y.fuel.illegal=true; CHECK(!offer(v,y.fuel,900)); }
    else if (n=="stale") { CHECK(y.board.take(y.map,v,1101,y.row().ticket+1).result==R::stale); }
    else if (n=="duplicate") { auto m=y.book(); CHECK(m.pickup({})==R::busy && m.cargo().size()==1); }
    else if (n=="mass") { CHECK(lot.limit==Limit::mass && lot.kg==10625 && near(lot.m3,8.5)); }
    else if (n=="volume") {
        v.capacity.m3=4;
        auto limited=offer(v,y.fuel,900);
        CHECK(limited && limited->limit==Limit::volume && near(limited->kg,4250));
    } else if (n=="partial") {
        auto part=offer(v,y.fuel,900,{2500,1});
        CHECK(part && near(part->kg,8500));
    } else if (n=="time") { CHECK(near(q->seconds,117)); }
    else if (n=="tariff") { CHECK(near(lot.rate,4.5*(103.5+.31*std::sqrt(8500.)))); }
    else if (n=="value") { CHECK(near(lot.full_value,10*std::sqrt(8500.))); }
    else if (n=="gross_mass") { CHECK(y.pair().mass(lot.kg).total()==18625); }
    else if (n=="dry_rate") {
        v.attached=TrailerBody::general;
        auto semi=warehouse_quote(v,y.gravel,{1000,1200});
        v.attached=TrailerBody::none;
        auto solo=warehouse_quote(v,y.gravel,{1000,1200});
        CHECK(semi && solo && near(semi->lot.rate,1.5*solo->lot.rate) && near(semi->seconds,156) && solo->seconds==120);
    } else return false;
    return true;
}

bool receive(Name n) {
    Yard y;
    auto m=y.book();
    auto& b=y.board;
    TruckPose p{100,0,0},q{100,39,0};
    const auto card=m.cargo()[0];
    const auto rate=card.terms.lot.rate;
    if (n=="primary") { CHECK(m.receive(p,p,false)==1 && m.received()==10625); }
    else if (n=="opposite") { CHECK(m.receive(q,q,false)==1 && m.receipts().front().card.post.target==y.buyer); }
    else if (n=="sweep") { CHECK(m.receive({80,0,0},{120,0,0},false)==1); }
    else if (n=="wrong_lane") { CHECK(!m.receive({80,8,0},{120,8,0},false) && m.receipts().empty()); }
    else if (n=="bridge") { CHECK(!m.receive({80,0,5},{120,0,5},false) && !m.posted()); }
    else if (n=="wrong_pump") {
        y.map.pumps[1].code=3000;
        CHECK(!b.unload_at(y.map,{100,39,0}) && b.cargo().size()==1);
    } else if (n=="local") { CHECK(b.unload_at(y.map,{100,39,0}) && !b.unload_at(y.map,{100,0,0})); }
    else if (n=="terminal") { CHECK(!b.unload_at(y.map,{}) && !m.receive({},{},false)); }
    else if (n=="once") {
        CHECK(m.receive(p,p,false) && !m.receive(q,q,false) && m.receipts().size()==1);
    } else if (n=="first") { CHECK(m.receive(p,p,false) && m.posted()==micro(rate*1.5) && m.receipts()[0].premium); }
    else if (n=="behind") { CHECK(m.receive(p,p,true) && m.posted()==micro(rate) && !m.receipts()[0].premium); }
    else if (n=="loss") {
        CHECK(m.impact(11) && m.receive(q,q,false) && near(m.settled().damage,card.terms.lot.full_value*.0242));
    } else if (n=="total") {
        CHECK(m.impact(500) && !m.receive(p,p,false) && m.receipts()[0].outcome==Outcome::lost && m.posted()<0);
    } else if (n=="deadline") {
        CHECK(m.advance(14040) && m.receive(p,p,false) && m.posted()>0);
    } else if (n=="late") {
        CHECK(m.advance(14041) && !m.receive(p,p,false) && m.receipts()[0].outcome==Outcome::expired);
    } else if (n=="parked") {
        CHECK(m.advance(14041,true) && !m.posted() && m.receipts()[0].outcome==Outcome::abandoned);
    } else if (n=="cancel") {
        CHECK(m.cancel()==1 && m.posted()==-micro(card.terms.lot.full_value) && !m.cancel());
    } else if (n=="stable") {
        CHECK(m.advance(12000) && m.cargo()[0].post.ticket==card.post.ticket && m.deadline(card)==14040);
    } else return false;
    return true;
}

bool fire(Name n) {
    Yard y;
    auto t=y.pair();
    if (n=="normal_edge") { CHECK(!t.strike(1,10.5)); }
    else if (n=="normal_hit") { CHECK(t.strike(1,10.51)); }
    else if (n=="tilt_edge") { CHECK(!t.strike(1,7,.3)); }
    else if (n=="tilt_hit") { CHECK(t.strike(1,6.01,.299)); }
    else if (n=="tilt_low") { CHECK(!t.strike(1,6,-1)); }
    else if (n=="invalid") { CHECK(!t.strike(1,NAN) && !t.strike(2,INFINITY) && !t.strike(3,30,1.1)); }
    else if (n=="dry_hit") { y.b.trailer_type_raw=1; CHECK(!y.pair().strike(1,40)); }
    else if (n=="heat") {
        CHECK(near(t.heat_distance2({}),36) && near(t.heat_distance2({-5,0,0}),1));
    } else if (n=="heat_offset") {
        y.rear.heat[1]=5; y.front.heat[2]=1;
        CHECK(near(y.pair().heat_distance2({}),2));
    } else if (n=="barrier" || n=="empty_barrier") {
        Fences f;
        CHECK(f.build({{{-11.28,-4,0},{-11.28,4,0}}}));
        TruckPose p{-.1,0,0};
        double v=-16;
        CHECK(t.step(p,v,1,n=="barrier" ? 10625 : 0,&f) && t.contacts()==1 && t.fire().lit);
    } else {
        TankFire f;
        CHECK(f.ignite(50,11,1));
        if (n=="repeat") { CHECK(!f.ignite(70,80,0) && f.start==50); }
        else if (n=="clock") {
            for (unsigned j=0;j<14;++j) CHECK(std::abs(f.at[j]/120.-j*1.5)<=.239);
        } else if (n=="deterministic") {
            auto g=TankFire{};
            CHECK(g.ignite(50,40,-1) && g.at==f.at);
        } else if (n=="lag") {
            f.advance(50+f.at[0]+3);
            CHECK(f.flashes==1 && !f.kicks);
            f.advance(50+f.at[0]+4);
            CHECK(f.kicks==1);
        } else if (n=="fires") {
            f.advance(410); CHECK(!f.cluster);
            f.advance(411); CHECK(f.cluster);
        } else if (n=="all") {
            f.advance(50+f.at.back()+4); CHECK(f.flashes==14 && f.kicks==14 && f.lit);
        } else if (n=="tail") {
            f.advance(50+f.at.back()+239); CHECK(f.lit);
            f.advance(50+f.at.back()+240); CHECK(!f.lit && !f.cluster && f.spent && !f.ignite(4000,20,1));
        } else if (n=="skip") {
            auto g=f;
            f.advance(1521);
            for (unsigned i=50;i<=1521;++i) g.advance(i);
            CHECK(f.kicks==g.kicks && f.flashes==g.flashes && f.cluster==g.cluster);
        } else return false;
    }
    return true;
}

bool trip(Name n) {
    Yard y;
    auto d=y.start(n.substr(0,5)=="take_",n=="take_far" ? 14 : 0);
    auto toggle=[&] { d.step(A::hitch,K::release); };
    auto wait=[&](unsigned ticks,K key=K::release) {
        while (ticks-- && !d.finished()) d.step(A::none,key);
    };
    if (n=="take_wait") { CHECK(!d.carrying() && d.waiting_for_tractor() && d.mass_kg()==6000); }
    else if (n=="take_far") { toggle(); CHECK(!d.carrying() && d.waiting_for_tractor()); }
    else if (n=="take_clock") {
        wait(360); toggle();
        CHECK(d.deadline()==14401 && d.manifest()->cargo()[0].accepted==361 && d.state().cargo==10625);
    } else if (n=="turn") {
        for (unsigned i=0;i<450;++i) d.step(A::none,K::up,Turn::left);
        CHECK(d.train()->attached() && d.train()->angle()>0 && d.state().cab.y>0);
    } else if (n=="park") { toggle(); CHECK(!d.carrying() && d.manifest()->kilograms()==10625 && d.mass_kg()==6000); }
    else if (n=="recover") { toggle(); wait(80); toggle(); CHECK(d.carrying() && d.mass_kg()==18625 && d.deadline()==14040); }
    else if (n=="loose") { toggle(); CHECK(!d.impact(30) && !d.train()->fire().lit); }
    else if (n=="below") { CHECK(d.impact(10) && !d.train()->fire().lit && near(d.integrity(),.978)); }
    else if (n=="ignite") { CHECK(d.impact(11) && d.train()->fire().lit && near(d.integrity(),.9758)); }
    else if (n=="detach_fire") { CHECK(d.impact(12)); toggle(); wait(365); CHECK(!d.carrying() && d.train()->fire().cluster); }
    else if (n=="cool") { CHECK(d.impact(15)); wait(2650); CHECK(d.train()->fire().spent && d.carrying()); }
    else if (n=="arrive" || n=="take_arrive" || n=="damaged_arrive") {
        if (n=="take_arrive") toggle();
        if (n=="damaged_arrive") CHECK(d.impact(8));
        const auto amount=d.manifest()->outstanding(false).net();
        wait(9000,K::up);
        CHECK(d.success() && d.state().received==10625 && d.mass_kg()==8000 &&
              d.transaction_micro()==micro(amount) && d.manifest()->receipts().size()==1);
    } else return false;
    return true;
}
bool pump(Name n) {
    if (n.substr(0,5)!="pump_") return false;
    Yard y;
    const bool manual=n=="pump_manual" || n=="pump_sweep" || n=="pump_once";
    const bool full=n=="pump_full";
    auto d=y.start(false,0,false);
    auto stations=service_stand::catalog();
    stations.sites[0].centre={100,0,0};
    stations.sites[0].c=1; stations.sites[0].s=0;
    if (n=="pump_other") stations.sites[0].centre={40,0,0};
    CHECK(d.enable_race({},{}) && d.enable_fuel(full ? 1 : .5));
    CHECK(d.enable_stations(stations,manual ? ShopMode::manual : ShopMode::arcade));
    d.step(A::load,K::release);
    const auto estimate=micro(d.manifest()->outstanding(false).net());
    const auto opening=d.balance_micro();
    bool paid_early=false;
    for (unsigned i=0;i<9000 && !d.finished();++i) {
        d.step(A::none,K::up);
        if (!d.finished() && d.service_spent_micro()) {
            paid_early=true;
            CHECK(d.manifest()->kilograms()==10625 && d.manifest()->receipts().empty());
        }
    }
    CHECK(d.success() && d.state().received==10625 && d.transaction_micro()==estimate);
    const auto& v=d.stations()->visit();
    const auto level=d.vehicle_use()->fuel();
    if (n=="pump_manual") { CHECK(level>0 && level<.5 && !v.receipts() && !d.service_spent_micro()); }
    else if (n=="pump_sweep") { CHECK(d.state().drive.speed_m_s>.5 && d.state().cab.x>=90 && d.state().cab.x<91); }
    else if (n=="pump_once") {
        CHECK(std::count_if(d.events().begin(),d.events().end(),[](const auto& e){ return e.name=="fuel_unloaded"; })==1);
    } else if (n=="pump_arcade") { CHECK(level==1 && v.receipts()==1 && d.service_spent_micro()>0); }
    else if (n=="pump_balance") { CHECK(d.balance_micro()==opening+estimate-d.service_spent_micro() && d.service_spent_micro()>0); }
    else if (n=="pump_full") { CHECK(level>.95 && !v.receipts() && !d.service_spent_micro()); }
    else if (n=="pump_other") { CHECK(paid_early && level>.95 && level<1 && d.service_spent_micro()>0); }
    else return false;
    return true;
}

bool spread(Name n) {
    if (n.substr(0,5)!="heat_") return false;
    Yard y;
    auto t=y.pair();
    auto use=VehicleUse::create(y.a,.5);
    CHECK(use && t.strike(1,11));
    auto expose=[&](TruckPose cab,unsigned count) {
        for (unsigned i=0;i<count;++i) use->near_fire(t.heat_distance2(cab));
    };
    TruckPose close{-5,0,0};
    if (n=="heat_delay") { expose(close,600); CHECK(!use->burning()); }
    else if (n=="heat_inside") { expose(close,601); CHECK(use->fire()==Fire::heating); }
    else if (n=="heat_safe") { expose({},720); CHECK(!use->burning()); }
    else if (n=="heat_reset") { expose(close,599); expose({},1); expose(close,599); CHECK(!use->burning()); }
    else if (n=="heat_high") { expose({-5,0,3.01},720); CHECK(!use->burning()); }
    else return false;
    return true;
}

bool run(Name n) {
    return pump(n) || spread(n) || sites(n) || load(n) || receive(n) || fire(n) || trip(n);
}

// One data load. For every directed leg, exercise all compatible power
// units and every physical forecourt. The cab only crosses the last metres.
int fleet(const char* root,const char* path,const char* supply) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto map=std::get<DepotMap>(assets::oil_map(dir,c));
    auto rigs=std::get<std::vector<WheelRig>>(assets::wheel_rigs(dir,c));
    auto data=adapters::read_file(std::filesystem::u8path(path),formats::goods_limit);
    auto goods=std::get<std::vector<Product>>(assets::load_goods(path,{data.data(),data.size()}));
    auto bin=adapters::read_file(std::filesystem::u8path(supply),formats::supply_limit);
    auto table=std::get<formats::SupplyTable>(formats::supply_table(supply,{bin.data(),bin.size()}));
    std::cout<<"l";
    for (double v:{trailer_rate,trailer_time,TankFire::normal,TankFire::tipped,TankFire::tilt,
                   TankFire::scatter,TankFire::spacing,TankFire::tail}) std::cout<<' '<<micro(v);
    std::cout<<'\n';
    for (auto& site:map.pumps) {
        std::cout<<"p "<<site.code/100<<' '<<site.has_way;
        for (double v:site.area.centre) std::cout<<' '<<std::llround(v*1000);
        std::cout<<'\n';
    }
    std::set<std::pair<unsigned,unsigned>> seen;
    for (unsigned seed=1;seed<=1000 && seen.size()<56;++seed) {
        auto board=DepotBoard::create(goods,table.stock,seed);
        CHECK(board);
        for (const auto& gate:map.sites) {
            if (gate.action!=17 || !oil_gate(gate.code)) continue;
            const auto* row=board->lookup(gate.code,Body::truck);
            CHECK(row && row->goods.id==35 && row->goods.fuel && fuel_target(row->target));
            const auto to=row->target;
            if (!seen.emplace(gate.code,to).second) continue;
            Order o;
            o.from=depot_code(gate.code); o.to=depot_code(100*to);
            o.bill=Waybill{"FUEL",26,0,1000000000,40000000000ull,0,0,row->goods};
            auto route=std::get<Itinerary>(assets::plan(c,o,1));
            CHECK(connect_depots(route,map) && route.pricing && route.receiver && route.receiver->store==100*to);
            const auto m=map.leg(gate.code,to);
            CHECK(m && near(m->load_m,route.pricing->load_m) && near(m->load_m,m->town_m));
            std::cout<<"r "<<gate.code<<' '<<to<<' '<<pump_number(to)<<' '<<seed<<' '<<micro(m->load_m)<<' '<<route.length()<<'\n';
            for (unsigned i=26;i<39;++i) {
                auto t=Train::make(c.vehicles.at(i),c.vehicles.at(41),rigs.at(i),rigs.at(41));
                CHECK(t);
                if (i==37) {
                    CHECK(hitch_check(t->link(),{},t->aligned({}))==HitchResult::height);
                    continue;
                }
                auto v=t->combined();
                const auto p=gate.area.centre;
                TruckPose pose{p[0],p[1],p[2]};
                CHECK(t->park(t->aligned(pose)) && t->connect(1,pose)==HitchResult::connected);
                auto copy=*board;
                CHECK(copy.take_at(map,p,v,gate.code,row->ticket).result==R::loaded);
                auto book=Manifest::start(copy,map,v,p);
                CHECK(book);
                const auto& line=book->cargo()[0].terms;
                unsigned count=0;
                for (auto& pump:map.pumps) if (pump.code==to*100) {
                    const auto& a=pump.area.centre;
                    const TruckPose end{a[0],a[1],a[2]},begin{a[0]+30,a[1],a[2]};
                    auto trial=*book;
                    CHECK(!trial.receive(begin,begin,false) && trial.advance(600));
                    CHECK(trial.receive(begin,end,false)==1 && !trial.receive(end,end,false) &&
                          trial.posted()==micro(line.lot.rate*1.5) && trial.receipts().size()==1);
                    ++count;
                }
                CHECK(count && book->advance(600));
                auto end=route.marks.back().xyz;
                const TruckPose stop{end[0],end[1],end[2]};
                CHECK(book->receive(stop,stop,true) && book->posted()==micro(copy.cargo()[0].terms.lot.rate));
                const auto& terms=copy.cargo()[0].terms;
                std::cout<<"v "<<gate.code<<' '<<to<<' '<<i<<' '<<micro(terms.lot.quantity)<<' '<<micro(terms.seconds)
                         <<' '<<book->posted()<<' '<<micro(terms.lot.rate*1.5)<<' '<<count<<'\n';
            }
        }
    }
    CHECK(seen.size()==56);
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==5 && Name{argv[1]}=="--fleet") return fleet(argv[2],argv[3],argv[4]);
    return atomic_main(argc,argv,run);
}
