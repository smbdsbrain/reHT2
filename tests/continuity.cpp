#include "encounter_stand.hpp"
#include <reht2/session/career_tape.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/session/detail/record.hpp>
#include <cmath>

namespace {
using namespace encounter_stand;
using A=DepotAction;
using T=CareerTape;
constexpr TripInput drive{{Selector::drive,421,36},777,true};
constexpr CareerMark mark{0x1122334455667788ull,234,1,3,101,A::load,true,true};
const Bytes opening=Employment::start(fleet()[0],capital)->save({});
T begin() {return T::begin(opening).value();}
T recorded() {
    auto t=begin();
    CHECK(t.event("load"));
    CHECK(t.sample(drive,A::load,true,true));
    CHECK(t.sample(drive,A::load,true,true));
    CHECK(t.event("road/cb-toggle"));
    CHECK(t.sample({},A::drop,false,false));
    CHECK(t.event("ticket",554433));
    return t;
}
bool intact(const Bytes& b) { return valid_career_tape({b.data(),b.size()}); }
bool journal(Name n) {
    auto first=recorded();
    auto b=first.save(mark);
    auto again=T::read({b.data(),b.size()}).value();
    if (n=="begin") return begin().opening()==opening;
    if (n=="save") return b.size()<opening.size()+200 && again.save(mark)==b;
    if (n=="load") return again.mark().start==mark.start && again.mark().end==mark.end;
    if (n=="parked") return again.runs()[0].parked && !again.runs()[1].parked;
    if (n=="pilot") return again.runs()[0].pilot && !again.runs()[1].pilot;
    if (n=="pending") return again.mark().pending==A::load && again.mark().parked;
    if (n=="initial") return again.mark().initial_load && again.opening()==opening;
    if (n=="boundary") return again.mark().aim==101 && again.mark().pickup==3 && again.mark().visited==1;
    if (n=="open_end") return intact(begin().save({}));
    if (n=="history") return again.commands().back().tick==3 && again.commands()[1].tick==2;
    if (n=="duplicate") return again.runs()[0].count==2 && again.runs().size()==2;
    if (n=="count") return again.ticks()==3;
    if (n=="continue") {
        CHECK(again.sample({},A::drop,false,false) && first.sample({},A::drop,false,false));
        return first.save(mark)==again.save(mark) && again.runs().back().count==2;
    }
    if (n=="noncanonical") return !T::begin({1,2}) && T{}.save(mark).empty();
    auto t=begin();
    if (n=="compression" || n=="overflow_ticks") {
        const auto repeats=n=="compression" ? 100000u : T::max_ticks;
        for (unsigned i=0;i<repeats;++i) CHECK(t.sample(drive,A::none,false,true));
        if (n=="compression") return t.save({}).size()==opening.size()+72 && t.runs().size()==1;
        return !t.sample({},A::drop,false,true) && t.ticks()==T::max_ticks && intact(t.save(mark));
    }
    if (n=="positive" || n=="negative" || n=="throttle" || n=="brake" || n=="selector") {
        auto wrong=drive;
        if (n=="positive") wrong.steer=1001;
        if (n=="negative") wrong.steer=-1001;
        if (n=="throttle") wrong.pedals.throttle=1001;
        if (n=="brake") wrong.pedals.brake=1001;
        if (n=="selector") wrong.pedals.selector=Selector(3);
        return !t.sample(wrong,A::none,false,false) && !t.ticks() && t.runs().empty();
    }
    if (n=="reverse" || n=="neutral" || n=="drive" || n=="both") {
        TripInput in{{n=="reverse" ? Selector::reverse : n=="neutral" ? Selector::neutral : Selector::drive,1000,1000},-1000};
        CHECK(t.sample(in,A::none,true,false));
        b=t.save({});
        auto out=T::read({b.data(),b.size()})->runs().front().input;
        return out.pedals.selector==in.pedals.selector && out.steer==-1000 &&
            out.pedals.throttle==1000 && out.pedals.brake==1000;
    }
    if (n=="horn") return again.runs().front().input.horn && !again.runs().back().input.horn;
    if (n=="load_edge") return again.runs()[0].action==A::load;
    if (n=="drop_edge") return again.runs()[1].action==A::drop;
    CHECK(t.sample(drive,A::none,false,false));
    auto x=drive;
    if (n=="steer_change") --x.steer;
    if (n=="horn_change") x.horn=false;
    CHECK(t.sample(x,n=="action_change" ? A::drop : A::none,n=="park_change",n=="pilot_change"));
    return t.runs().size()==2;
}
bool event(Name n) {
    auto t=begin();
    if (n=="business") {
        for (auto s:{"load","drop","hire","buy","inspect","depart"}) CHECK(t.event(s));
        return intact(t.save(mark));
    }
    if (n=="help") return t.event("road/rescue");
    if (n=="channel") return t.event("road/cb-next") && t.event("road/cb-previous");
    if (n=="shop") return t.event("road/Open") && t.event("road/Level 95") && t.event("road/Pay");
    if (n=="visit") return t.event("approach",291) && t.event("visited");
    if (n=="device") return t.event("device",unsigned(SkyAction::high)) && t.event("device",unsigned(SkyAction::off));
    if (n=="receipt") return t.event("order",71) && t.event("mafia",32) && t.event("dismiss",2);
    if (n=="newest") return t.event("load") && t.event("drop") && t.commands().back().name=="drop";
    if (n=="ticket_large") {
        CHECK(t.event("ticket",0xfedcba9876543210ull));
        const auto b=t.save({});
        return T::read({b.data(),b.size()})->commands()[0].value==0xfedcba9876543210ull;
    }
    if (n=="gate_big") return !t.event("approach",1ull<<32);
    if (n=="old_order") return !t.event("order",1ull<<32);
    if (n=="bad_option") return !t.event("road/Option 900");
    if (n=="bogus") return !t.event("road/cb-pretend");
    if (n=="negative") return !t.event("road/Level -1");
    if (n=="long") return !t.event(std::string(4096,'x'));
    if (n=="garbage") return !t.event("xyz",7);
    if (n=="empty") return !t.event("");
    if (n=="embedded") return !t.event(std::string("buy\0",4));
    if (n=="invalid_device") return !t.event("device",unsigned(SkyAction::lightning));
    if (n=="bad_cancel") return !t.event("drop",1);
    if (n=="bad_shop") return !t.event("road/Pay",2);
    if (n=="limit") {
        for (unsigned i=0;i<T::max_events;++i) CHECK(t.event("load"));
        return !t.event("hire") && intact(t.save(mark));
    }
    if (n=="at_zero") return t.event("buy") && t.commands().front().tick==0 && intact(t.save(mark));
    if (n=="at_end") return recorded().commands().back().tick==3;
    if (n=="while_parked") return t.sample({},A::none,true,false) && t.event("hire") && t.commands().back().tick==1;
    return false;
}
void write(Bytes& b,std::size_t p,std::uint32_t val) {
    for (unsigned j=0;j<4;++j) b.at(p+j)=static_cast<std::uint8_t>(val>>(j*8));
}
bool damage(Name n) {
    auto b=recorded().save(mark);
    const auto offset=56+opening.size(),event1=offset+24;
    if (n=="null") return !valid_career_tape({nullptr,b.size()});
    if (n=="short") return !valid_career_tape({b.data(),59});
    if (n=="truncate") {
        for (std::size_t i=0;i<b.size();++i) if (valid_career_tape({b.data(),i})) return false;
        return true;
    }
    if (n=="half") return !valid_career_tape({b.data(),b.size()/2});
    if (n=="trailer") b.push_back(1);
    else if (n=="orphan") b.resize(event1+4);
    else if (n=="crc") {b.back()^=1;return !intact(b);}
    else if (n=="opening") b[56]^=1;
    else if (n=="alias") {
        std::copy_n(b.begin()+static_cast<std::ptrdiff_t>(offset+4),8,b.begin()+static_cast<std::ptrdiff_t>(offset+16));
    } else if (n=="endianness") return b[0]=='R' && b[1]=='H' && b[2]=='T' && b[3]=='K' && b[8]==0x88 && b[15]==0x11;
    else {
        struct Change { Name name; std::size_t addr; unsigned val; };
        const Change edits[]={
            {"version",4,2},{"magic",0,0},{"flags",40,16},{"pending",40,3},{"visited",28,33},
            {"pickup",32,32},{"aim",36,100},{"far",36,1101},{"vehicle",56+8,1},
            {"company_size",44,0xffffffffu},{"runs",48,T::max_runs+1},{"events",52,T::max_events+1},
            {"ticks",24,T::max_ticks+1},{"no_ticks",24,0},{"no_runs",48,0},{"total",24,4},
            {"run_zero",offset,0},{"run_long",offset,4},{"steer",offset+8,2001},
            {"selector",offset+4,3u<<20},{"throttle",offset+4,1001},{"brake",offset+4,1002u<<10},
            {"action",offset+4,3u<<24},{"bits",offset+4,1u<<27},
            {"command_time",event1,4},{"command_order",event1,3},{"command_size",event1+12,41},
            {"command_name",event1+16,42},{"command_arg",event1+4,2},{"empty_data",event1+12,0}};
        const auto* change=std::find_if(std::begin(edits),std::end(edits),[&](const auto& e){return e.name==n;});
        if (change==std::end(edits)) return false;
        write(b,change->addr,change->val);
    }
    write(b,b.size()-4,session::detail::checksum({b.data(),b.size()-4}));
    return !intact(b);
}

bool drive_to(Name n) {
    constexpr double bad=std::numeric_limits<double>::quiet_NaN();
    TripState s{};
    Location p{50,0,0};
    if (n=="go_north") {p={0,42,0};s.yaw=pi/2;}
    if (n=="side") p={0,40,0};
    if (n=="left") p={30,7,0};
    if (n=="right") p={30,-7,0};
    if (n=="back") p={-30,0,0};
    if (n=="angled") p={-30,10,0};
    if (n=="tangent") p={-2,30,0};
    if (n=="close") p={4,0,0};
    if (n=="boundary") p={9,0,0};
    if (n=="outside") p={9.1,0,0};
    if (n=="level") p[2]=5.9;
    if (n=="upper") p[2]=6.;
    if (n=="lower") p[2]=-6.;
    if (n=="wrong_range") p[0]=201.;
    if (n=="nan_x") p[0]=bad;
    if (n=="nan_yaw") s.yaw=bad;
    if (n=="nan_speed") s.drive.speed_m_s=bad;
    if (n=="fast") s.drive.speed_m_s=12.;
    if (n=="backward_brake") s.drive.speed_m_s=-1.;
    if (n=="balance") s.drive.speed_m_s=5.;
    const auto a=parking_command(s,p);
    CHECK(a.pedals.valid() && std::abs(a.steer)<=1000);
    if (n=="left" || n=="right") return (n=="left" ? 1 : -1)*a.steer>0;
    if (n=="side" || n=="tangent") return a.pedals.selector==Selector::drive && a.steer>0;
    if (n=="back" || n=="angled") return a.pedals.selector==Selector::reverse && a.pedals.throttle>0;
    if (n=="level" || n=="outside" || n=="front" || n=="go_north") return a.pedals.throttle && !a.steer;
    if (n=="balance") return !a.pedals.throttle && !a.pedals.brake;
    if (n=="loop" || n=="alignment" || n=="reverse_approach") {
        RoadCell cell{};
        cell.id=1; cell.name="yard"; cell.levels={0}; cell.level_material={1};
        auto w=std::make_shared<RoadWindow>();
        w->cells={cell};
        Passage road; road.world=w;
        auto truck=Trip::create(service_stand::truck(),std::move(road),{0,0,0,0}).value();
        if (n=="loop") p={32,27,0};
        if (n=="reverse_approach") p={-30,1,0};
        for (int j=0;j<3900;++j) CHECK(truck.step(parking_command(truck.state(),p))==Step::advanced);
        const auto& t=truck.state();
        const auto distance=std::hypot(p[0]-t.x,p[1]-t.y);
        return distance<=12. && distance>6. && std::abs(t.drive.speed_m_s)<.05 && t.contacts==4;
    }
    return a.pedals.brake && !a.pedals.throttle;
}
struct LocalYard {
    Fleet f=fleet(8);
    std::vector<VehicleSpec> vehicles{service_stand::truck()};
    DepotMap map{};
    Supply stock{};
    ParkingSites stalls=sites();
    Employment g=Employment::start(f[0],capital).value();
    Location start;
    RoadWindow road;
    LocalYard() {
        for (auto& v:f) v.ai_cost_factor=3;
        for (auto& town:map.metres) {
            for (auto& row:town) row.fill(1000);
            town[0].fill(2500);
        }
        for (auto& row:stock) row={0};
        g=Employment::start(f[0],capital).value();
        earn(g);
        CHECK(g.open_competition(f,42) && g.populate(stalls,f,42,{1,0,0,1}));
        start=g.market()->stands().back().site.position;
        map.sites={{17,100,{{start[0]-50.,0,0},1,0,7.5,5,2,100},0,true},
                   {17,101,{{start[0]+50.,0,0},1,0,7.5,5,2,101},0,true}};
        RoadCell cell{};
        cell.id=1; cell.name="yard"; cell.levels={0}; cell.level_material={1};
        road.cells={cell};
    }
    FreightDesk desk() {
        FreightDesk d{DepotBoard::create(goods,stock,42,0,514).value(),map,vehicles,Road{800}};
        CHECK(d.board.advance(g.now()));
        return d;
    }
};
bool route(Name n) {
    YardTransfer t{101,500,{10,0,0},{60,0,0}};
    const auto mid=500+t.duration()/2;
    const auto end=t.finish();
    if (n=="short") {t.to={11,0,0};return t.duration()==240;}
    if (n=="high") {t.to[2]=5;return !t.duration();}
    if (n=="far") {t.to[0]=211;return !t.duration();}
    if (n=="start") return t.at(0).x==10 && !t.metres(499);
    if (n=="middle") return t.at(mid).x==35 && t.metres(mid)==25;
    if (n=="end") return t.at(end+300).x==60 && t.metres(end+300)==50;
    if (n=="stationary") return !t.speed(499) && !t.speed(end);
    if (n=="yaw") {t.to={10,45,0};return close(t.at(mid).yaw,pi/2);}
    if (n=="time") return t.duration()==15*hz && t.finish()==2300;
    if (n=="distance") {t.to={13,4,0};return close(t.metres(end),5);}
    if (n=="speed") return close(t.speed(mid),5);
    if (n=="cap") {t.to={210,0,0};return t.duration()==60*hz && t.speed(t.start+30*hz)<=5.;}
    if (n=="no_jump") {
        for (auto i=t.start;i<end;++i)
            if (!(t.metres(i+1)>t.metres(i) && t.at(i+1).x-t.at(i).x<=5./hz)) return false;
        return true;
    }
    if (n=="invalid_town") {t.code=1101;return !t.valid(11,500);}
    if (n=="bad_code") {t.code=105;return !t.valid(1,500);}
    if (n=="wrong_town") return !t.valid(2,500);
    if (n=="after_start") return !t.valid(1,499);
    if (n=="too_close") {t.to=t.from;return !t.valid(1,500);}
    if (n=="empty_grade") {t.from[2]=std::numeric_limits<double>::infinity();return !t.valid(1,500);}
    LocalYard lab;
    t.start=lab.g.now();
    t.from=lab.start; t.to=lab.map.sites.back().area.centre;
    auto d=lab.desk();
    auto v=lab.f.front();
    auto now=t.finish()-(n=="early");
    if (n=="updated") now+=60001;
    CHECK(d.board.advance(now));
    if (n=="missing_product") lab.vehicles[0].body=Body::none;
    if (n=="stale") ++now;
    if (n=="no_plan") d.plan={};
    if (n=="no_receiver") d.plan=[](unsigned a,unsigned b){auto r=Road{}(a,b); r.receiver.reset();return r;};
    if (n=="no_slot") v.slot=8;
    if (n=="bad_vehicle") v.trucker=false;
    const auto job=t.collect(d,v,now);
    if (n=="at_gate") return job && job->cab.x==t.to[0] && job->cab.y==t.to[1];
    if (n=="due") return job && job->due>now && job->ticket;
    if (n=="updated") return job && job->ticket==d.board.lookup(t.code,Body::truck)->ticket;
    return !job;
}
bool dispatch(Name n) {
    LocalYard lab;
    auto& g=lab.g;
    if (n=="alternate") lab.map.sites.push_back({17,102,{{lab.start[0],55,0},1,0,7.5,5,2,102},0,true});
    auto desk=lab.desk();
    if (n=="wall") {
        const auto x=lab.start[0]+10.;
        lab.road.cells[0].walls.push_back({RoadPoint{x,-6,0},RoadPoint{x,6,0}});
    }
    if (n=="incompatible") {
        CHECK(desk.board.advance(g.now()+1));
        const auto bytes=g.save({});
        return g.recruit(lab.start,lab.f,lab.map,20,&desk,&lab.road)==HireStatus::busy && g.save({})==bytes;
    }
    const TruckPose obstacle{lab.start[0]+22.,n=="trailer" ? 6. : 0.,n=="bridge" ? 6. : 0.,pi/2};
    const Motion parked{obstacle,obstacle,1.,0.,Body::truck};
    const bool present=n=="obstructed" || n=="alternate" || n=="bridge" || n=="trailer";
    CHECK(g.recruit(lab.start,lab.f,lab.map,20,&desk,&lab.road,present ? &parked : nullptr)==HireStatus::hired);
    const auto id=g.haulers().begin()->first;
    const auto contractor=g.control()->crew.at(id).account;
    const auto& h=g.haulers().at(id);
    if (n=="wall" || n=="obstructed" || n=="trailer") return !h.transfer && !h.run;
    if (n=="alternate") return h.transfer && h.transfer->code==102;
    if (n=="bridge") return h.transfer && h.transfer->code==101;
    CHECK(h.transfer && !h.run);
    const auto t=*h.transfer;
    const auto start=g.now();
    const auto money0=owner(g).cash;
    const auto used=g.roster().find(contractor)->used_mm;
    const auto credit=g.roster().find(contractor)->credit;
    if (n=="licence") return !owner(g).licences.count();
    if (n=="ready") return h.ready==t.finish() && h.ready>start;
    if (n=="departure") return g.markers(lab.f).back().pose->x==lab.start[0];
    if (n=="occupied") {for (const auto& c:g.carriers(lab.f)) if (c.id==id) return c.occupied;return false;}
    if (n=="available") return !g.market()->nearest(lab.start,start);
    if (n=="dismissal") return g.dismiss(contractor).status==ReleaseStatus::declined;
    if (n=="exchange") return !g.exchange(contractor,lab.f);
    if (n=="assign") return !g.send(contractor,1,lab.f,32);
    if (n=="overload") return !g.wait(std::numeric_limits<std::uint64_t>::max(),lab.f,&desk);
    if (n=="zero") {
        const auto bytes=g.save({});
        return g.wait(0,lab.f,&desk) && bytes==g.save({});
    }
    auto whole=g;
    auto full=desk;
    auto recent=desk;
    if (n=="no_desk") {
        CHECK(g.wait(t.duration()+10,lab.f));
        return !g.haulers().at(id).run && g.markers(lab.f).back().pose->x==t.to[0];
    }
    CHECK(g.wait(t.duration()/2,lab.f,&desk));
    const auto view=g.markers(lab.f).back();
    if (n=="marker") return view.pose && view.pose->x==t.at(g.now()).x;
    if (n=="speed") return view.speed>0 && view.speed<=5.;
    if (n=="moving") return view.pose->x>t.from[0] && view.pose->x<t.to[0];
    if (n=="wages") return g.roster().find(contractor)->credit<credit;
    if (n=="money") return owner(g).cash<money0;
    if (n=="distance") return g.roster().find(contractor)->used_mm>used;
    if (n=="parked") return !g.control()->crew.at(id).cab.parked;
    const auto bytes=g.save({});
    CHECK(!bytes.empty());
    const auto result=Employment::load({bytes.data(),bytes.size()},{},lab.f,lab.stalls);
    CHECK(std::holds_alternative<Employment>(result));
    auto loaded=std::get<Employment>(result);
    if (n=="snapshot") return loaded.haulers().at(id).transfer->finish()==t.finish();
    if (n=="restore") return loaded.markers(lab.f).back().pose->x==view.pose->x;
    if (n=="bytes") return loaded.save({})==bytes;
    if (n=="retry") desk.plan={};
    const auto left=t.finish()-g.now();
    CHECK(g.wait(left-1,lab.f,&desk));
    if (n=="waiting") return !g.haulers().at(id).run && g.now()+1==t.finish();
    CHECK(g.wait(1,lab.f,&desk));
    const auto& accepted=g.haulers().at(id);
    if (n=="retry") return !accepted.run && accepted.transfer && accepted.ready==g.now()+DepotBoard::period;
    CHECK(!accepted.transfer && accepted.run);
    const auto& bill=*accepted.run;
    if (n=="launch") return bill.travel==0 && !bill.arrived;
    if (n=="bill") return bill.ticket==desk.board.lookup(t.code,Body::truck)->ticket;
    if (n=="deadline") return bill.due>t.finish();
    if (n=="payment") return !accepted.delivered && !bill.payment();
    if (n=="loaded") return bill.code==t.code && bill.cargo==item.id;
    if (n=="linked") return bill.cab.x==t.at(g.now()).x;
    if (n=="retained") return g.roster().find(contractor)->employer==1 && t.from[0]==lab.start[0];
    CHECK(whole.wait(t.duration(),lab.f,&full));
    if (n=="split") return whole.save({})==g.save({});
    if (n=="resume") {
        return loaded.wait(left,lab.f,&recent) && loaded.save({})==whole.save({});
    }
    return false;
}
bool parking(Name n) {
    auto w=std::make_shared<RoadWindow>();
    auto& cell=w->cells.emplace_back();
    cell.id=1; cell.name="street"; cell.levels={0}; cell.level_material={1};
    Passage road; road.world=w;
    auto truck=Trip::create(service_stand::truck(),std::move(road),{0,0,0,0}).value();
    const auto s=truck.state();
    const Location goal{50,0,0};
    ParkingPilot nav;
    if (n=="unbound") return nav.command(s).pedals.brake==1000;
    if (n=="near") return nav.choose(*w,s,{5,0,0}) && nav.command(s).pedals.brake==1000;
    if (n=="straight") return nav.choose(*w,s,goal) && !nav.marks() && nav.command(s).pedals.throttle;
    if (n=="outside") return !nav.choose(*w,s,{201,0,0});
    if (n=="high") return !nav.choose(*w,s,{20,0,10});
    if (n=="reversed") return nav.choose(*w,s,{-40,0,0}) && nav.command(s).pedals.selector==Selector::reverse;
    if (n=="heading") {auto p=s;p.yaw=pi;return nav.choose(*w,p,goal) && nav.command(p).pedals.selector==Selector::reverse;}
    const double height=n=="floor" ? 9. : 0.;
    const double x=n=="blocked" ? 0. : 23.;
    cell.walls.push_back({RoadPoint{x,-6,height},RoadPoint{x,9,height}});
    const auto chosen=nav.choose(*w,s,goal);
    if (n=="blocked") return !chosen && !nav.marks() && nav.command(s).pedals.brake;
    if (n=="floor") return chosen && !nav.marks();
    CHECK(chosen && nav.marks());
    if (n=="obstacle") return nav.marks()>12;
    if (n=="reset") return !nav.choose(*w,s,{400,0,0}) && !nav.marks();
    if (n=="repeat") {auto count=nav.marks();return nav.choose(*w,s,goal) && count==nav.marks();}
    unsigned hits=0,turns=0;
    for (unsigned i=0;i<3800;++i) {
        const auto cmd=nav.command(truck.state());
        if (cmd.steer) ++turns;
        CHECK(truck.step(cmd)==Step::advanced);
        if (truck.state().events&model::impact) ++hits;
    }
    const auto& end=truck.state();
    if (n=="bypass") return !hits && end.x>35;
    if (n=="steering") return turns && nav.cursor()>8;
    if (n=="target") return std::hypot(end.x-goal[0],end.y-goal[1])<12 && std::abs(end.drive.speed_m_s)<.05;
    return false;
}
bool test(Name key) {
    const auto pos=key.find('_');
    if (pos==key.npos) return false;
    const auto k=key.substr(0,pos), n=key.substr(pos+1);
    if (k=="journal") return journal(n);
    if (k=="event") return event(n);
    if (k=="damage") return damage(n);
    if (k=="drive") return drive_to(n);
    if (k=="route") return route(n);
    if (k=="parking") return parking(n);
    if (k=="dispatch") return dispatch(n);
    return false;
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
