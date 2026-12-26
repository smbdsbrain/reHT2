#include "dispatch_stand.hpp"

namespace {
using namespace dispatch_stand;

bool position(Name n) {
    auto r=pw::road();
    RoadPosition p{13};
    TruckPose cab{1540,3,0};
    if (n=="window") return !project(r,cab,p) && p.mm==13;
    if (n=="past") cab.x=2400;
    if (n=="before") cab.x=-100;
    if (n=="slope") r.marks.back().xyz[2]=70;
    if (n=="bridge") {
        r.marks={{{0,0,0},0},{{100,0,0},100000},{{100,0,9},110000},{{0,0,9},210000}};
        return nearest_station(r,{40,0,9},p) && p.mm==170000 && p.height==9;
    }
    if (n=="bad_pose") cab.x=std::numeric_limits<double>::quiet_NaN();
    if (n=="bad_marks") r.marks[2].mm=10;
    if (n=="bad_root") r.marks[0].mm=1;
    if (n=="empty_map") r.marks.clear();
    if (n=="bad_last") r.marks.back().mm=100000001;
    if (n=="vertical") r.marks={{{0,0,0},0},{{0,0,15},15000}};
    const auto ok=nearest_station(r,cab,p);
    if (n.substr(0,4)=="bad_" || n=="empty_map" || n=="vertical") return !ok && p.mm==13;
    if (n=="past") return ok && p.mm==2000000;
    if (n=="before") return ok && !p.mm;
    if (n=="slope") return ok && close(p.grade,.1) && close(p.height,24.);
    if (n=="long") return ok && p.mm==1540000 && p.offset==3;
    return false;
}
bool pilot(Name n) {
    TripState s;
    auto target=site(103,45);
    if (n=="no_target") return yard_command(s,nullptr).pedals.brake==1000;
    if (n=="receiver") target.code=100;
    if (n=="desk") target.action=19;
    if (n=="orphan") target.has_way=false;
    if (n=="fuel") target.code=1101;
    if (n=="away") s.x=-200;
    if (n=="level") s.z=9;
    if (n=="stop") s.x=43;
    if (n=="reverse") s.x=55;
    if (n=="braking") s.drive.speed_m_s=12;
    if (n=="wrong_way") s.drive.speed_m_s=-1;
    if (n=="dock") s.y=-3.6;
    if (n=="left") s.y=-4.5;
    if (n=="right") s.y=4.5;
    if (n=="north") {
        s.yaw=pi/2;
        target.area.centre={0,42,0};
        target.area.c=0; target.area.s=1;
    }
    const auto k=yard_command(s,&target);
    if (n=="reverse") return k.pedals.selector==Selector::reverse && k.pedals.throttle;
    if (n=="left" || n=="right") return (n=="left" ? k.steer>0 : k.steer<0) && std::abs(k.steer)<=1000;
    if (n=="dock" || n=="north" || n=="forward")
        return !k.steer && k.pedals.throttle && k.pedals.selector==Selector::drive;
    return k.pedals.brake>0 && !k.pedals.throttle;
}

bool gate(Name n) {
    Yard y;
    auto desk=y.desk();
    auto& b=desk.board;
    const auto ticket=b.lookup(101,Body::truck)->ticket;
    if (n=="release_none") return !b.finish_one(ticket);
    if (n=="release_stale" || n=="release_twice" || n=="release_ok") {
        CHECK(b.take_at(y.map,{},y.specs[0],101,ticket).card);
        if (n=="release_stale") return !b.finish_one(ticket+1) && b.cargo().size()==1;
        CHECK(b.finish_one(ticket));
        return n=="release_ok" ? b.cargo().empty() : !b.finish_one(ticket);
    }
    auto d=y.sale(y.base,b,n=="wrong_code" ? 102 : 101,n=="empty_rival",false,n=="wrong_price");
    auto trip=y.truck(n=="outside" ? 8. : n=="next" ? 15. : 0.,n=="off" ? 5.1 : 0.);
    if (n=="occupied") CHECK(b.take(y.map,y.specs[0],101,ticket).card);
    auto road=y.bind(y.base,d,desk);
    if (n=="other") { auto copy=d; return !road.join(copy,trip,nullptr,ticket); }
    if (n=="unbound") return !road.drive(d,trip,gas,load,0.);
    if (n=="unbound_save") return !road.checkpoint(d);
    if (n=="stale") {
        CHECK(!road.join(d,trip,nullptr,ticket+1) && road.desk()->board.cargo().empty());
        return road.join(d,trip,nullptr,ticket);
    }
    const auto ok=road.join(d,trip,nullptr,n=="empty_rival" ? 0 : ticket);
    if (n=="empty_rival" || n=="wrong_code" || n=="wrong_price" || n=="outside" || n=="next" ||
        n=="off" || n=="occupied") return !ok && !trip.state().drive.tick && d.state().phase==Phase::offered;
    CHECK(ok);
    if (n=="bound") return road.ticket()==ticket && road.desk()->board.cargo().size()==1 && b.cargo().empty();
    if (n=="double") return !road.join(d,trip,nullptr,ticket);
    if (n=="mixed") return !road.step(d,load) && !d.step_world(trip,gas,load);
    if (n=="early") return !road.checkpoint(d);
    if (n=="idle") return road.drive(d,trip,gas,DepotAction::none,0.) && !road.current().now() && !d.state().tick;
    if (n=="bad_input") return !road.drive(d,trip,{{},1500},load,0.) && !road.checkpoint(d);
    if (n=="bad_wet") return !road.drive(d,trip,gas,load,1.1) && !road.checkpoint(d);
    CHECK(road.drive(d,trip,gas,load,.2));
    if (n=="cargo") return d.state().cargo>0 && d.state().cargo==d.order().kilograms && !d.empty_run();
    if (n=="weight") return d.loaded().mass_kg==y.specs[0].mass_kg+static_cast<float>(d.state().cargo);
    if (n=="time") return d.state().tick==1 && road.current().now()==1 && road.desk()->board.now()==1;
    if (n=="locked") return !road.checkpoint(d) && !road.commit(y.base,d);
    if (n=="repeated") return road.drive(d,trip,gas,load,0.) && d.events().size()==3 && d.events().back().name=="loaded";
    return false;
}

bool empty(Name n) {
    Yard y;
    auto desk=y.desk();
    auto d=y.sale(y.base,desk.board);
    auto road=y.bind(y.base,d,desk);
    auto trip=y.truck(n=="far" ? 1540. : 0.);
    CHECK(road.join(d,trip,nullptr,0));
    if (n=="far") return d.state().cab.x==1540. && d.progress()==200000;
    if (n=="mass") return !d.order().kilograms && !d.carrying() && d.loaded().mass_kg==y.specs[0].mass_kg;
    if (n=="receipt") return !d.transaction_micro() && !d.state().cargo && !d.success() &&
        !d.fee() && !d.gross() && !d.charge() && !d.paid_cents();
    if (n=="initial") return d.empty_run() && d.state().phase==Phase::driving && d.events().back().name=="empty";
    if (n=="stationary") return road.checkpoint(d) && road.checkpoint(d)->condition()==d.initial_condition();
    if (n=="sos" || n=="sos_cash") {
        RoadDesk radio;
        CHECK(radio.press(d,trip,Rescue{}));
        const auto cost=d.service_spent_micro();
        const auto g=road.checkpoint(d).value();
        return n=="sos" ? d.calls().size()==1 && cost>0 : owner(g).cash==capital-cost && d.company_balance()==owner(g).cash;
    }
    unsigned count=(n=="past_gate" || n=="past_cash") ? 3000u : 100u;
    for (unsigned i=0;i<count;++i) CHECK(road.drive(d,trip,gas,i%2 ? drop : load,0.));
    const auto g=road.checkpoint(d).value();
    if (n=="throttle") return d.state().drive.speed_m_s>0 && trip.state().x>0.;
    if (n=="clock") return g.now()==count && trip.state().drive.tick==count && d.race()->tick()==count;
    if (n=="fuel") return g.condition()->fuel_ppb<650000000;
    if (n=="distance") return g.condition()->odometer_mm>0;
    if (n=="station") return !d.navigating() && d.vehicle_use() && d.progress()>0;
    if (n=="no_load") return !d.state().cargo && !d.finished() && !road.ticket();
    if (n=="no_debt") return g.debt().checks.empty() && owner(g).cash==capital;
    if (n=="repeat") return road.checkpoint(d)->save({})==g.save({});
    if (n=="past_gate") return trip.state().x>210 && !d.finished() && !d.state().received;
    if (n=="past_cash") return trip.state().x>210 && !owner(g).licences.count() && owner(g).cash==capital && !d.fee();
    if (n=="save") {
        auto buf=g.save({});
        auto after=std::get<Employment>(Employment::load({buf.data(),buf.size()},{},y.f));
        return after.condition()==g.condition() && after.now()==count && after.supply()==514;
    }
    return false;
}
bool change(Name n,bool paid,bool flow) {
    Yard y;
    auto desk=y.desk();
    auto d=y.sale(y.base,desk.board,101,paid,flow);
    auto road=y.bind(y.base,d,desk);
    auto trip=y.truck();
    const auto id=desk.board.lookup(101,Body::truck)->ticket;
    CHECK(road.join(d,trip,nullptr,id));
    CHECK(road.drive(d,trip,gas,load,0.));
    const auto until=paid ? 5000u : 100u;
    for (unsigned i=1;i<until && !d.finished();++i)
        CHECK(road.drive(d,trip,gas,!paid && i+1==until ? drop : DepotAction::none,0.));
    CHECK(d.finished() && d.success()==paid);
    const auto& b=road.desk()->board;
    const auto g=road.checkpoint(d).value();
    const auto after=owner(g).cash;
    const auto t=trip.state();
    const auto tick=d.state().tick;
    const auto& race=*d.race();
    if (n=="clock") return g.now()==tick && t.drive.tick==tick && tick==b.now();
    if (n=="paid") return after>capital && after==capital+d.transaction_micro();
    if (n=="lost") return after<capital && after==capital+d.transaction_micro();
    if (n=="licence") return owner(g).licences.count()==(paid ? 1u : 0u);
    if (n=="streak") return g.consecutive_wins()==unsigned(paid);
    if (n=="reason") return d.events().back().name==(paid ? "paid" : "forfeited");
    if (n=="closed") return b.cargo().empty() && road.ticket()==id;
    if (n=="exact") return road.checkpoint(d)->save({})==g.save({}) && !road.drive(d,trip,gas,load,0.);
    if (n=="source") return owner(y.base).cash==capital && !y.base.now() && !y.base.condition();
    if (n=="restore") {
        const auto bytes=g.save({});
        auto restored=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},y.f));
        return restored.now()==tick && restored.save({})==bytes && restored.condition()==g.condition();
    }
    auto empty_leg=y.sale(g,b,101,false,flow);
    auto next=y.bind(g,empty_leg,*road.desk());
    if (n=="moved") {
        auto wrong=y.truck(77);
        return !next.join(empty_leg,wrong,&d,0);
    }
    CHECK(next.join(empty_leg,trip,&d,0));
    const auto& last=empty_leg.state();
    if (n=="position") return last.cab.x==t.x && last.cab.y==t.y && last.cab.yaw==t.yaw;
    if (n=="engine") return last.drive.gear==t.drive.gear && last.drive.rpm==t.drive.rpm;
    if (n=="speed") return last.drive.speed_m_s==t.drive.speed_m_s && t.drive.speed_m_s>0;
    if (n=="odometer") return t.drive.position_m==last.drive.position_m && t.drive.position_m>0;
    if (n=="steer") return trip.state().steering==t.steering && last.cab.wheel==t.steering;
    if (n=="tyres") return trip.state().contacts==t.contacts && trip.state().wheels[0].height==t.wheels[0].height;
    if (n=="fuel") return d.vehicle_use()->condition()==empty_leg.initial_condition();
    if (n=="light") return empty_leg.mass_kg()<d.mass_kg() && !empty_leg.carrying();
    if (n=="cash") return empty_leg.opening_micro()==after && empty_leg.company_balance()==after;
    if (n=="projection") return last.road.mm==d.progress();
    if (flow) {
        const auto& before=race.flow();
        const auto& now=empty_leg.race()->flow();
        const auto& old=*race.stream();
        const auto& cur=*empty_leg.race()->stream();
        CHECK(before.size()==now.size() && before.size()>TrafficStream::capacity && before.back().patrol);
        if (n=="born") return before.back().born==now.back().born && before.back().revision==now.back().revision;
        if (n=="actor") return now.back().slot==before.back().slot && now.back().variant==before.back().variant;
        if (n=="patrol") return now.back().cab.x==before.back().cab.x && now.back().speed==before.back().speed;
        if (n=="stream") return old.elapsed()==cur.elapsed() && cur.elapsed()==tick;
        if (n=="population") return old.counts().created==cur.counts().created && cur.counts().created>0;
        if (n=="graph") return cur.network()->links.size()==old.network()->links.size() && cur.lights();
        if (n=="local") return !empty_leg.race()->tick() && empty_leg.race()->road_tick(1)==tick+1;
    }
    CHECK(next.drive(empty_leg,trip,stop,DepotAction::none,0.));
    if (n=="tick") return next.current().now()==tick+1 && last.tick==1;
    if (n=="road") return empty_leg.race()->stream()->elapsed()==tick+1 &&
                           race.stream()->elapsed()==tick && next.desk()->board.now()==tick+1;
    if (n=="move") return trip.state().x>t.x;
    if (n=="empty_balance") return owner(*next.checkpoint(empty_leg)).cash==after;
    if (paid) return false;
    const auto company=next.checkpoint(empty_leg).value();
    auto again=y.sale(company,next.desk()->board,101,false,flow);
    auto third=y.bind(company,again,*next.desk());
    CHECK(third.join(again,trip,&empty_leg,id));
    CHECK(third.drive(again,trip,gas,load,0.));
    if (n=="reload") return again.state().cargo>0 && again.order().kilograms==d.order().kilograms;
    if (n=="retry_time") return again.state().tick==1 && third.current().now()==tick+2 && !again.finished();
    if (n=="retry_cash") return again.balance_micro()==after && !again.transaction_micro();
    if (n=="retry_flow") return again.race()->stream()->elapsed()==tick+2 && third.desk()->board.now()==tick+2;
    return false;
}

bool work(Name n) {
    Yard y;
    auto g=Employment::start(y.f[0],capital).value();
    if (n!="licence") earn(g);
    if (n!="absent") CHECK(g.open_competition(y.f,42));
    if (n=="market") return g.recruit({},y.f,y.map,5)==HireStatus::busy;
    CHECK(g.populate(y.stands,y.f,42,{1,0,0,1}));
    const auto stand=g.market()->stands().back();
    const auto site=stand.site.position;
    auto here=site;
    y.map.sites={::site(200,site[0]+100.),::site(100,site[0]+5.)};
    if (n=="no_depot") y.map.sites.clear();
    if (n=="no_receiver") y.map.sites={::site(101,site[0])};
    if (n=="bad_way") for (auto& s:y.map.sites) s.has_way=false;
    if (n=="far") here[1]=12.1;
    if (n=="border") here[1]=12.;
    if (n=="sale") here=g.market()->stands().front().site.position;
    if (n=="funds") CHECK(g.post(-owner(g).cash));
    const auto before=g.save({});
    const auto prior=owner(g).cash;
    const auto time=g.now();
    const auto price=g.table(y.f)->advance(y.f.at(stand.variant)).value();
    const auto result=g.recruit(here,y.f,y.map,77);
    if (n=="absent") return result==HireStatus::busy && g.save({})==before;
    if (n=="licence") return result==HireStatus::no_licence && g.save({})==before;
    if (n=="funds") return result==HireStatus::funds && g.save({})==before;
    if (n=="far" || n=="no_receiver" || n=="no_depot" || n=="bad_way" || n=="sale")
        return result==HireStatus::unknown && g.save({})==before;
    CHECK(result==HireStatus::hired && g.haulers().size()==1);
    const auto& h=g.haulers().begin()->second;
    if (n=="border") return g.roster().employees(1)==1;
    if (n=="advance") return prior-owner(g).cash==price+money*y.f.at(stand.variant).price && price>0;
    if (n=="licence_used") return !owner(g).licences.count();
    if (n=="account") return g.roster().find(2)->terms.vehicle.id==stand.variant && g.roster().find(2)->employer==1;
    if (n=="available") return g.market()->stands().size()==1 && !g.market()->nearest(site,g.now());
    if (n=="address") return h.town==1;
    if (n=="timer") return h.ready==time+1 && h.seed==77 && !h.run;
    if (n=="duplicate") return g.recruit(site,y.f,y.map,77)==HireStatus::unknown && g.roster().employees(1)==1;
    if (n=="roster") return g.control()->crew.begin()->second.account==2;
    auto desk=y.desk();
    CHECK(desk.board.advance(time));
    auto d=y.sale(g,desk.board);
    auto truck=y.truck();
    auto road=y.bind(g,d,desk);
    CHECK(road.join(d,truck,nullptr,0));
    const auto span=n=="income" || n=="second" ? 2400u : 45u;
    for (unsigned i=0;i<span;++i) CHECK(road.drive(d,truck,stop,DepotAction::none,0));
    auto after=road.checkpoint(d).value();
    const auto& driver=after.haulers().begin()->second;
    if (n=="income") return driver.delivered && owner(after).cash>owner(g).cash;
    if (n=="second") return driver.delivered && driver.run && driver.town!=h.town;
    if (n=="wages") return after.roster().find(2)->used_mm>0 && after.roster().find(2)->credit<g.roster().find(2)->credit;
    if (n=="driver") return driver.run && driver.run->metres()>0 && !driver.ready;
    if (n=="busy") return after.dismiss(2).status==ReleaseStatus::declined;
    if (n=="time") return after.now()==time+span && road.desk()->board.now()==after.now();
    if (n=="supply") return driver.run && driver.run->ticket==desk.board.lookup(driver.run->code,Body::truck)->ticket;
    if (n=="snapshot") {
        const auto bytes=after.save({});
        const auto saved=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},y.f,y.stands));
        return saved.save({})==bytes && saved.haulers().begin()->second.run->progress==driver.run->progress;
    }
    return false;
}

bool debt(Name n) {
    Yard y;
    auto g=y.base;
    CHECK(g.post(-capital-100));
    auto desk=y.desk();
    auto fake=y.base;
    CHECK(fake.post(-capital));
    auto d=y.sale(fake,desk.board);
    auto road=y.bind(g,d,desk);
    auto trip=y.truck();
    if (n=="blocked") return !road.join(d,trip,nullptr,desk.board.lookup(101,Body::truck)->ticket);
    if (n=="idle") return !road.step(d,load);
    CHECK(road.join(d,trip,nullptr,0));
    if (n=="loan_limit") return d.company_balance()==-100 && d.opening_micro()==0;
    if (n=="credit") return owner(*road.checkpoint(d)).cash==-100;
    if (n=="rescue") {
        RoadDesk radio;
        return radio.press(d,trip,Rescue{}) && !d.service_spent_micro() && d.company_balance()==-100;
    }
    for (unsigned i=0;i<Debt::delay;++i) CHECK(road.drive(d,trip,stop,DepotAction::none,0.));
    const auto middle=road.checkpoint(d).value();
    if (n=="time") return middle.now()==Debt::delay;
    if (n=="due") return middle.debt().checks==std::vector<std::uint64_t>{Debt::delay};
    if (n=="hold") return !middle.debt().bankrupt && owner(middle).cash<0;
    if (n=="save") {
        const auto bytes=middle.save({});
        const auto again=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},y.f));
        return again.debt().checks==middle.debt().checks && !again.debt().bankrupt;
    }
    CHECK(road.drive(d,trip,stop,DepotAction::none,0.));
    const auto terminal=road.checkpoint(d).value();
    if (n=="missed") return terminal.debt().bankrupt && terminal.debt().checks.empty();
    if (n=="clock") return terminal.now()==Debt::delay+1 && road.desk()->board.now()==terminal.now();
    if (n=="closed") return !road.drive(d,trip,gas,load,0.);
    if (n=="exact") return owner(terminal).cash==-100 && !owner(terminal).licences.count();
    if (n=="restore") {
        const auto bytes=terminal.save({});
        const auto after=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},y.f));
        return after.debt().bankrupt && after.debt().checks.empty() && owner(after).cash==-100;
    }
    return false;
}

bool overlay(Name n) {
    using namespace presentation;
    Scene scene;
    const auto b=append_road_panel(scene);
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    auto f=follow(scene,rig,s,s,0,16.f/9,false);
    const auto id=n=="bay" ? 14u : n=="seller" ? 15u : n=="hire" ? 16u : 13u;
    const auto hint=std::min(id,15u);
    const auto role=std::min(id+3,18u);
    show_road_panel(f,b,{500,77,5,id,hint,role,11,true},16.f/9);
    const auto has=[&](std::size_t i) {
        return std::any_of(f.frame.commands.begin(),f.frame.commands.end(),[&](const auto& c){return c.mesh==i && c.unlit;});
    };
    return has(b.title+id) && has(b.hint+hint) && has(b.role+role) && !has(b.title+7);
}

bool test(Name test_name) {
    const auto group=test_name.substr(0,test_name.find('_'));
    const auto n=test_name.substr(group.size()+1);
    if (group=="map") return position(n);
    if (group=="yard") return pilot(n);
    if (group=="gate") return gate(n);
    if (group=="empty") return empty(n);
    if (group=="work") return work(n);
    if (group=="debt") return debt(n);
    if (group=="hud") return overlay(n);
    if (group=="paid" || group=="loss" || group=="flow") return change(n,group=="paid",group=="flow");
    return false;
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
