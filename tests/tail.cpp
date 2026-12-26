#include "relay_stand.hpp"

#include <reht2/assets/wheels.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/sim/encounter.hpp>

namespace {
using namespace relay_stand;
constexpr double pi=3.141592653589793;
bool close(double a,double b) { return std::abs(a-b)<eps; }

Motion car(TruckPose p,double speed=0,double mass=5000) {
    auto q=p;
    q.x+=std::cos(p.yaw)*speed/hz;
    q.y+=std::sin(p.yaw)*speed/hz;
    return {p,q,mass,speed};
}

Motion rig(TruckPose p={},double speed=0,double angle=0,double mass=10000) {
    auto train=train_stand::Rig{}.pair();
    CHECK(train.seat(p,speed,angle));
    auto m=car(p,speed,mass);
    m.rear=train.sweep(m);
    CHECK(m.rear);
    return m;
}

bool shape(Name n) {
    auto t=train_stand::Rig{}.pair();
    auto a=car({},12);
    const auto p=t.pose();
    a.rear=t.sweep(a);
    const auto& r=a.rear;
    const auto axle=r.axle(a.from);
    if (n=="start") return close(r.from.x,-2.) && !r.from.y && !r.from.yaw;
    if (n=="span") return close(r.span,8.);
    if (n=="end") return close(r.to.x,r.from.x) && close(r.to.y,0.);
    if (n=="axle") return close(axle.x,-10.) && !axle.y;
    if (n=="broad") return close(a.reach(),11.23) && car({}).reach()==8.;
    if (n=="pure") return t.pose().x==p.x && t.pose().y==p.y && !t.angle() && t.owner()==1;
    if (n=="same") return close(rear_gap({-19,0},{{},0,{},true,r}).value(),9.);
    if (n=="free") return !car({}).rear && !rear_gap({-19,0},{{},0});
    if (n=="height") return !rear_gap({-19,0,3.01},{{},0,{},true,r});
    if (n=="lane") return !rear_gap({-19,3.21},{{},0,{},true,r});
    if (n=="behind") return !rear_gap({2,0},{{},0,{},true,r});
    if (n=="range") return !rear_gap({-66,0},{{},0,{},true,r});
    if (n=="stop") return !trailer_limit({-13,0},5,{{},15,{},true,r});
    if (n=="follow") return close(trailer_limit({-21,0},4,{{},6,{},true,r}),following_limit(6,11,4,8));
    if (n=="reverse") return close(trailer_limit({-21,0},4,{{},-6,{},true,r}),following_limit(0,11,4,8));
    if (n=="empty") return trailer_limit({-13,0},5,{{},0})>1.e6;
    if (n=="cross" || n=="middle" || n=="across") {
        auto m=rig({14,4},0,-pi/2);
        RoadUser u{m.from,0,{},true,m.rear};
        if (n=="cross") return close(rear_gap({},u).value(),12);
        if (n=="middle") return !traffic_sight({},m.from).lead && !traffic_sight({},m.rear.axle(m.from)).lead;
        return close(trailer_limit({},12,u),stopping_limit(12,4,5));
    }
    if (n=="tilt" || n=="turn" || n=="anchor" || n=="change") {
        CHECK(t.seat({},12,.45));
        a.to.yaw=.016;
        const auto curved=t.sweep(a);
        CHECK(curved && t.step(a.to,a.speed,1,1000));
        if (n=="tilt") return close(curved.from.yaw,-.45);
        if (n=="turn") return close(curved.to.yaw,t.pose().yaw);
        if (n=="anchor") return close(a.to.x+curved.to.x,hitch_point(t.pose(),t.link().pin)[0]);
        return curved.to.yaw!=curved.from.yaw && t.angle()>.45;
    }
    if (n=="wrap") {
        auto m=rig({0,0,0,3.14},12,-.1);
        return m.rear.from.yaw<0 && m.rear.to.yaw<0 && m.rear.axle(m.from).x>9.;
    }
    if (n=="transfer") return t.transfer(43) && t.owner()==43 && t.transfer(1) && t.pose().x==p.x;
    if (n=="zero") return !t.transfer(0) && t.owner()==1;
    if (n=="gap") { a.to.x=4; return !t.sweep(a) && t.attached(); }
    if (n=="invalid") { a.to.yaw=NAN; return !t.sweep(a) && t.attached(); }
    CHECK(t.disconnect(1,1)==HitchResult::released);
    if (n=="dropped") return !t.sweep(a) && !t.transfer(2);
    if (n=="restore") return t.connect(1,{})==HitchResult::connected && bool(t.sweep(a));
    return false;
}

bool hit(Name n) {
    auto a=car({-12.56,0},30),b=rig({},6);
    if (n=="bridge") a.from.z=a.to.z=2.501;
    if (n=="low") a.from.z=a.to.z=-2.5;
    if (n=="lane") a.from.y=a.to.y=2.461;
    if (n=="bare") b.rear={};
    if (n=="no_energy") a.speed=b.speed;
    if (n=="separate") a=car({-12.45,0},-10);
    if (n=="still") a=car({-12.46,0});
    if (n=="bad") b.rear.span=61;
    if (n=="nan") b.rear.to.yaw=NAN;
    if (n=="forward") b=rig({},-6);
    if (n=="flank" || n=="lateral" || n=="glance") {
        a=car({n=="glance" ? -10.6 : -10.,-2.51,0,pi/2},24);
        b=rig();
    }
    if (n=="front" || n=="cab") { a=car({2.56,0,0,pi},30); b=rig(); }
    if (n=="tail_tail" || n=="tail_distance" || n=="tail_pair") {
        a=rig({-22.56,0,0,pi},-12);
        b=rig({},-12);
    }
    if (n=="folded") { a=car({-2.,10.56,0,-pi/2},24); b=rig({},0,pi/2); }
    if (n=="rotated" || n=="mirror") std::swap(a,b);
    auto h=collide(a,b);
    if (!h) return n=="bridge" || n=="lane" || n=="bare" || n=="no_energy" || n=="separate" ||
        n=="still" || n=="bad" || n=="nan";
    if (n=="low" || n=="forward") return h.rear_b;
    if (n=="time") return close(h.time,.5);
    if (n=="point") return close(h.x,-11.205) && !h.y;
    if (n=="normal") return close(h.nx,-1.) && !h.ny;
    if (n=="part") return !h.rear_a && h.rear_b;
    if (n=="impulse") return close(h.impulse,80000.);
    if (n=="velocity") return close(a.speed,14.) && close(b.speed,14.);
    if (n=="momentum") return close(a.mass*a.speed+b.mass*b.speed,210000.);
    if (n=="energy") return a.mass*a.speed*a.speed+b.mass*b.speed*b.speed<5000*900+10000*36;
    if (n=="touch") return close(b.to.x-a.to.x,12.46);
    if (n=="mirror") return close(h.nx,1.) && close(h.x,-11.205);
    if (n=="rotated") return h.rear_a && !h.rear_b && close(h.impulse,80000.);
    if (n=="front") return !h.rear_a && !h.rear_b;
    if (n=="cab") return close(h.x,1.23);
    if (n=="flank") return h.rear_b && close(h.ny,-1.);
    if (n=="lateral") return close(b.speed,0) && b.to.y>0;
    if (n=="glance") {
        const auto stable=[](double v) { return v==std::round(v*1.e9)/1.e9; };
        return h.rear_b && h.nx<0 && h.ny<0 && stable(a.speed) && stable(b.speed);
    }
    if (n=="folded") return h.rear_b && close(h.ny,1.);
    if (n=="tail_tail") return h.rear_a && h.rear_b;
    if (n=="tail_distance") return close(b.to.x-a.to.x,22.46);
    if (n=="tail_pair") return close(h.impulse,120000.) && close(a.speed,0.) && close(b.speed,0.);
    return false;
}

// Obtain an actual job, then put its route across the player's lane.
// The rig moves north, human east. Only the rear axle reaches the crossing.
struct Crossing : Road {
    std::vector<WheelRig> rigs{{},kit.front,kit.rear,kit.rear};
    Crossing() {
        rigs[3].slot=3;
        specs[0].mass_kg=14000;
    }
    Employment start(bool oil,double side=2.56,bool chain=false) const {
        auto g=ready(oil ? 48 : 28);
        auto d=desk();
        auto probe=g;
        CHECK(probe.wait(2,f,&d));
        const auto code=worker(probe).run.value().code;
        auto book=desk();
        book.plan=[=](unsigned source,unsigned target) {
            auto r=path(source,target);
            if (!chain && source==301) {
                for (auto& m:r.marks) m.xyz[1]+=1000.;
                r.receiver->centre=r.marks.back().xyz;
            }
            if (source==code) {
                r.marks={{{side,12050.,0},0},{{side,12250.,0},200000}};
                r.receiver->centre=r.marks.back().xyz;
            }
            return r;
        };
        CHECK(g.wait(2,f,&book) && worker(g).run->code==code);
        book.plan=path;
        CHECK(g.collect(301,book) && close(pilot(g).cab.y,12040.));
        return g;
    }
};

bool crossing(Name n,bool oil) {
    Crossing w;
    const auto g=w.start(oil,n=="miss" ? 9. : 2.56,n=="chain" || n=="chain_cargo" || n=="chain_firm");
    const auto id=driver(g);
    auto table=w.desk();
    CHECK(table.board.advance(g.now()));
    auto hand=RoadFleet::reopen(g,table,w.goods);
    CHECK(hand && hand->load);
    // Initial speeds are input to a normal resumed trip, no impact,
    // fire, damage, charge or position after the start is supplied.
    hand->seat.speed=n=="soft" ? 16. : 32.;
    auto d=w.sale(hand->owner,hand->load->post);
    auto trip=w.truck(0,*hand->seat.parked);
    auto desk=w.desk();
    desk.board=hand->board;
    auto world=RoadFleet::begin(hand->owner,d,w.f,w.specs,w.goods,&desk,w.rigs).value();
    CHECK(world.join(d,trip,nullptr,hand->load->post.ticket,&*hand));
    const auto& c=world.current();
    CHECK(world.drive(d,trip,{},DepotAction::none,0.));
    const auto& h=worker(c).run.value();
    const auto& contacts=c.contacts();
    const auto& log=world.road_contacts();
    const auto& train=world.trailers().at(id);
    if (n=="miss") return !contacts.count && !log.rears && h.integrity==1 && d.integrity()==1;
    if (n=="chain") return contacts.count==2 && log.rears==1 && contacts.last.a!=1 && contacts.last.b==id;
    if (n=="chain_cargo") return contacts.count==2 && h.integrity<1 && d.integrity()<1 &&
        c.haulers().at(contacts.last.a).run->integrity<1;
    if (n=="chain_firm") return !c.control()->crew.count(contacts.last.a) && contacts.touching.size()==2;
    CHECK(contacts.count==1 && log.rears==1 && contacts.last.b==id);
    const auto& result=contacts.last;
    if (n=="worker") return result.hit.rear_b && !result.hit.rear_a && train.owner()==id;
    if (n=="soft") return !train.fire().lit && !h.ignition && !log.tanks;
    if (n=="mass") return close(result.first*d.loaded().mass_kg,result.hit.impulse);
    if (n=="cargo") return h.integrity<1 && d.integrity()<1;
    if (n=="hot") return train.fire().lit==oil && log.tanks==unsigned(oil);
    if (n=="clock") return h.ignition==(oil ? c.now() : 0u) && h.burning(c.now())==oil;
    if (n=="owner") return c.control()->crew.at(id).condition->damage_ppb[0]==0;
    if (n=="angle") return std::abs(h.rear_angle-train.angle())<1.e-9 && std::abs(train.angle())>1.e-6;
    if (n=="hud") return dashboard(d,&c).order->integrity==d.integrity();
    if (n=="swap") return bool(world.exchange(d,account,*w.area))==!oil;
    if (n=="follow") return world.drive(d,trip,{},DepotAction::none,0.) && c.contacts().count==1;
    auto saved=world.working_copy(d);
    CHECK(saved);
    const auto bytes=saved->save({});
    CHECK(!bytes.empty() && bytes.at(4)==17);
    auto again=w.copy(*saved);
    if (n=="save") return again.contacts().last.hit.rear_b && !again.contacts().last.hit.rear_a;
    if (n=="touch") return again.contacts().touching.size()==1;
    if (n=="hinge") return worker(again).run->rear_angle==h.rear_angle;
    if (n=="restore") return worker(again).run->ignition==h.ignition;
    if (n=="keep") return again.exchange(account,w.f)==!oil;
    if (n=="transfer") {
        CHECK(again.wait(3600,w.f));
        return again.exchange(account,w.f);
    }
    if (n=="next") return w.push(again,1,{}) && again.contacts().count==1;
    if (n=="retry") {
        auto bad=w.rigs;
        bad[1].empty_kg=0;
        return !again.drive({},1,w.f,w.specs,w.goods,&bad) && again.save({})==bytes;
    }
    if (n=="record" || n=="no_body" || n=="unknown" || n=="oversize" || n=="bad_angle" ||
        n=="fire_time" || n=="phantom" || n=="broken" || n=="short_file" || n=="empty_file") {
        auto corrupt=bytes;
        CHECK(bytes.size()>64 && bytes[36]==2 && bytes[40]==1 && bytes[44]==id);
        if (n=="record") return true;
        if (n=="no_body") corrupt[44]=1;
        if (n=="unknown") corrupt[44]=255;
        if (n=="oversize") corrupt[40]=255;
        if (n=="bad_angle") std::fill(corrupt.begin()+48,corrupt.begin()+56,std::uint8_t{255});
        if (n=="fire_time") std::fill(corrupt.begin()+56,corrupt.begin()+64,std::uint8_t{255});
        if (n=="phantom") corrupt[36]=4;
        if (n=="broken") std::fill(corrupt.begin()+48,corrupt.begin()+64,std::uint8_t{0});
        if (n=="short_file") corrupt.resize(60);
        if (n=="empty_file") { corrupt[36]=0; corrupt[40]=0; }
        const auto v=session::detail::checksum({corrupt.data(),corrupt.size()-4});
        for (unsigned i=0;i<4;++i) corrupt[corrupt.size()-4+i]=std::uint8_t(v>>(8*i));
        return Employment::load({corrupt.data(),corrupt.size()},{},w.f,w.places).index()!=0;
    }
    auto finished=h;
    CHECK(finished.advance(2000) && finished.arrived && !h.arrived && h.payment()==0);
    const auto payout=finished.payment();
    if (n=="debit") {
        auto clear=finished;
        clear.integrity=1.;
        return payout<clear.payment();
    }
    if (n=="pay" || n=="receipt" || n=="net" || n=="cost") {
        const auto before=owner(again).cash;
        const auto old=worker(again).delivered;
        CHECK(again.wait(2000,w.f) && worker(again).delivered==old+1);
        const auto cash=owner(again).cash;
        const auto cost=[](double metres){return std::llround(40.*metres);};
        const auto expense=cost(finished.metres())-cost(h.metres());
        if (n=="net") return cash==before+payout-expense;
        if (n=="cost") return expense>0 && cash<before+payout;
        if (n=="receipt") return again.wait(1,w.f) && owner(again).cash==cash;
        return !worker(again).run && w.copy(again).contacts().last.hit.rear_b;
    }
    return false;
}

bool barrier(Name n) {
    auto m=rig({},-12.);
    Fences wall;
    const auto z=n=="bridge" ? -2.501 : 0.;
    const auto x=n=="cab" ? 1.28 : -11.28;
    if (n=="cab" || n=="moving_away") m=rig({},12.);
    if (n=="drop") m.rear={};
    if (n=="swing") m=rig({},-12.,.1);
    CHECK(wall.build({{{x,-8.,z},{x,8.,z}}}));
    const auto h=wall.resolve(m);
    if (!h) return n=="bridge" || n=="moving_away" || n=="drop";
    if (n=="cab") return !h.rear_a && !h.rear_b && close(h.x,1.28);
    if (n=="swing") return h.rear_a && h.y>.5;
    if (n=="tail") return h.rear_a && !h.rear_b;
    if (n=="time") return close(h.time,.5);
    if (n=="position") return close(m.to.x,-.05) && close(h.x,-11.28);
    if (n=="normal") return close(h.nx,1.) && close(h.ny,0.);
    if (n=="mass") return close(h.impulse,120000.);
    if (n=="stop") return !m.speed;
    if (n=="clear") return !wall.clear(m.rear.axle(m.to),1.31) && wall.clear(m.to,1.3);
    return false;
}

bool mixed(Name n) {
    const bool civilian=n=="car" || n=="replace" || n=="slot" || n=="repeat" || n=="law";
    const bool player=n=="player" || n=="both" || n=="again" || n=="second" || n=="end";
    const auto other=civilian ? RoadContacts::traffic+5 : player ? 7u : RoadContacts::racers+1;
    const auto first=player ? 1u : 4u;
    std::vector<MovingTruck> trucks{{first,rig({},-12.)},{other,rig({-22.56,0,0,pi},-12.)}};
    Contacts book;
    RoadContacts log;
    RoadFrame frame{trucks,book,3,log};
    const auto fresh=trucks;
    CHECK(resolve_road(frame) && frame.hits.size()==1 && frame.hits[0].begin);
    if (n=="player") return book.count==1 && book.last.a==first && book.last.b==other;
    if (n=="car") return log.traffic_hit==1 && !log.racers_hit;
    if (n=="slot") return log.mixed.last.b==other && !book.count;
    if (n=="rival") return !log.traffic_hit && log.racers_hit==1 && log.mixed.count==1;
    if (n=="both") return log.both==1 && log.rears==1 && book.count==1;
    if (n=="law") return frame.hits[0].before_a==-12 && frame.hits[0].before_b==-12;
    if (n=="damage") return trucks[0].street_peak && trucks[0].rear_peak && trucks[1].rear_peak;
    if (n=="order") return frame.hits[0].a==0 && frame.hits[0].b==1;
    if (n=="strength") return close(trucks[0].strength(),12.) && close(trucks[1].strength(),12.);
    if (n=="one") return log.mixed.touching.size()==1 && log.both==1;
    if (n=="replace") log.occupant(5,2);
    if (n=="second") book.remove(7);
    trucks=fresh;
    ++frame.tick;
    if (n=="end") trucks.pop_back();
    CHECK(resolve_road(frame));
    if (n=="replace") return log.mixed.count==2 && log.rears==2 && frame.hits[0].begin;
    if (n=="second") return book.count==2 && log.both==2;
    if (n=="again") return book.count==1 && !trucks.front().peak && !frame.hits[0].begin;
    if (n=="repeat") return log.traffic_hit==1 && log.rears==1 && !trucks[0].rear_peak;
    if (n=="end") return book.touching.empty() && frame.hits.empty() && book.count==1;
    return false;
}

bool race_hit(Name n) {
    const bool player=n=="player" || n=="human" || n=="hud" || n=="traffic" || n=="posted";
    const bool alone=n=="human" || n=="traffic";
    const bool wall=n=="wall" || n=="stop" || n=="miss";
    const bool civilian=n=="car" || n=="traffic" || n=="flow" || n=="queue" || n=="posted";
    const std::vector<Entrant> empty;
    const auto spec=service_stand::truck();
    auto request=firm_stand::job(spec,capital,0,item,&empty);
    const auto& road=request.route();
    Race race;
    std::array<TrafficCar,3> cars{};
    std::vector<Entrant> grid;
    std::vector<Fence> walls;
    if (wall) walls.push_back({{50,10,0},{50,25,0}});
    else if (civilian) cars[0]={50000,150000,0};
    else grid.push_back({spec,1,Location{50,0,0}});
    CHECK(race.prepare(road,item,request.shipment(),walls,grid,cars,request.deadline()));
    const auto p=wall ? TruckPose{50,17} : civilian ? race.flow()[0].cab : race.drivers()[0].cab;
    const auto tail=rig({p.x+10.+(wall?1.28:civilian?2.23:2.51),p.y,n=="miss"?4.:0.},-24.);
    auto human=player ? tail : car({});
    std::vector<MovingTruck> trucks{{1,human},{2,player ? car({120,0}) : tail}};
    Contacts book;
    RoadContacts log;
    RoadFrame frame{trucks,book,2,log};
    CHECK(race.step(road,1,&human,0,false,alone ? nullptr : &frame));
    if (n=="miss") return !log.walls_hit && !log.rears && !trucks[1].peak;
    if (n=="wall") return log.walls_hit==1 && log.rears==1 && trucks[1].rear_peak;
    if (n=="stop") return !trucks[1].motion.speed && close(trucks[1].motion.to.x,61.23);
    if (n=="traffic" || n=="posted") return race.damage_contact().rear_a && race.damage_speed()>0 && race.collisions()==1;
    if (n=="car") return log.traffic_hit==1 && !log.racers_hit && log.rears==1;
    if (n=="flow") return log.mixed.last.hit.rear_a && !log.mixed.last.hit.rear_b;
    if (n=="queue") return race.flow()[0].cab.x<50. && trucks[1].motion.speed>-24.;
    if (n=="player" || n=="human") return race.damage_contact().rear_a && race.collisions()==1 && !book.count;
    if (n=="hud") return race.impacts().size()==1 && race.damage_speed()>0;
    if (n=="grid") return log.racers_hit==1 && !log.traffic_hit && !race.collisions();
    if (n=="loads") return race.drivers()[0].integrity<1 && trucks[1].rear_peak && trucks[1].strength()>0;
    if (n=="separate") return !book.count && !race.damage_speed() && log.mixed.count==1;
    if (n=="brake") return trucks[1].motion.speed>-24. && trucks[1].motion.to.x>p.x+12.31;
    if (n=="one") return frame.hits.size()==1 && log.rears==1 && log.both==0;
    return false;
}

bool fire(Name n) {
    const Pool w;
    auto t=w.pair(true);
    if (n=="dry") return !w.pair(false).strike(12,40.);
    if (n=="edge") return !t.strike(12,10.5);
    if (n=="tip") return t.strike(12,6.1,.2);
    if (n=="vertical") return !t.strike(12,6.1,.3);
    const auto at=0xffffff50u;
    CHECK(t.strike(at,12.));
    if (n=="change") return !t.transfer(30);
    if (n=="again") return !t.strike(at+7,42.) && t.fire().start==at;
    auto other=w.pair(true);
    auto restored=w.pair(true);
    const auto now=std::uint64_t{at}+451;
    other.restore_fire(at,now);
    restored.restore_fire(at,now,true);
    auto direct=t.fire();
    direct.advance(static_cast<unsigned>(now));
    if (n=="clock") return other.fire().at==direct.at && direct.start==other.fire().start;
    if (n=="wrap") return other.fire().flashes==direct.flashes && direct.flashes>0;
    if (n=="heat") return direct.cluster && other.fire().cluster && other.fire().lit;
    if (n=="kicks") return direct.kicks && other.fire().kicks==direct.kicks;
    if (n=="local") return restored.fire().lit && restored.fire().flashes==direct.flashes;
    if (n=="reload") {
        auto body=restored.fire();
        for (unsigned i=1;i<=3600;++i) {
            direct.advance(static_cast<unsigned>(now+i));
            body.advance(i);
            CHECK(body.flashes==direct.flashes && body.kicks==direct.kicks && body.spent==direct.spent);
        }
        return body.spent;
    }
    Haul h;
    h.ignition=at;
    if (n=="ledger") return !h.burning(at-1) && h.burning(now) && !h.burning(now+3600);
    if (n=="cold") { other.restore_fire(at,now+12000); return !other.fire().lit && other.fire().spent; }
    if (n=="spent") { other.restore_fire(at,now+3600); return !other.strike(23,31.) && other.transfer(23); }
    return false;
}

int catalogue(const char* root) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto rigs=std::get<std::vector<WheelRig>>(assets::wheel_rigs(dir,c));
    const auto fixed=[](double x){return std::llround(x*1.e6);};
    for (const auto& a:c.vehicles) for (const auto& b:c.vehicles) {
        auto t=Train::make(a,b,rigs.at(a.slot),rigs.at(b.slot));
        if (!t) continue;
        CHECK(t->park(t->aligned({})));
        const auto status=t->connect(17,{});
        std::cout << a.slot << ' ' << b.slot << ' ' << unsigned(status);
        if (!t->attached()) {
            CHECK(status==HitchResult::height && !t->sweep(car({})));
            std::cout << '\n';
            continue;
        }
        // Target is stationary. A ZIL approaches it with a clearance of
        // 10 cm, at 24 m/s. Its cab travels 20 cm per tick.
        const auto mass=t->combined().mass_kg+std::round(a.capacity.kg*.85);
        auto tow=car({},0,mass);
        tow.rear=t->sweep(tow);
        CHECK(tow.rear);
        const auto p=tow.rear.axle({});
        const auto zil=c.vehicles.at(21).mass_kg;
        auto human=car({p.x-2.56,p.y,p.z},24,zil);
        auto bare=car({},0,mass);
        CHECK(!collide(human,bare));
        const auto hit=collide(human,tow);
        CHECK(hit && hit.rear_b && !hit.rear_a && close(hit.time,.5));
        auto bridge=car({p.x-2.56,p.y,p.z+2.55},24,zil);
        auto twin=car({},0,mass);
        twin.rear=tow.rear;
        CHECK(!collide(bridge,twin));
        auto rear=car({2*p.x-2.56,0,0,pi},-24,mass);
        auto sibling=*t;
        CHECK(sibling.seat(rear.from,-24.));
        rear.rear=sibling.sweep(rear);
        auto both=collide(twin,rear);
        CHECK(both && both.rear_a && both.rear_b && close(both.time,.5));
        auto moving=car({},-24,mass);
        moving.rear=t->sweep(moving);
        Fences line;
        CHECK(line.build({{{p.x-1.33,-5.,p.z},{p.x-1.33,5.,p.z}}}));
        const auto wall=line.resolve(moving);
        CHECK(wall.rear_a && close(wall.time,.5) && !moving.speed);
        CHECK(t->seat({},0,pi/2));
        auto turned=car({},0,mass);
        turned.rear=t->sweep(turned);
        const auto corner=turned.rear.axle({});
        auto cross=car({corner.x,corner.y+2.56,corner.z,-pi/2},24,zil);
        const auto side=collide(cross,turned);
        CHECK(side && side.rear_b && close(side.time,.5));
        CHECK(t->transfer(2));
        const auto fire=t->strike(24,wall.impulse/mass);
        CHECK(fire==t->tanker());
        std::cout << ' ' << fixed(-p.x) << ' ' << fixed(corner.y) << ' ' << std::llround(mass)
                  << ' ' << fixed(hit.x) << ' ' << fixed(hit.impulse)
                  << ' ' << fixed(human.speed) << ' ' << fixed(tow.speed)
                  << ' ' << fixed(both.impulse) << ' ' << fixed(side.impulse)
                  << ' ' << fixed(wall.impulse) << ' ' << fire << '\n';
    }
    return 0;
}

bool rolling(Name n) {
    Crossing w;
    auto g=w.haul();
    auto desk=w.desk();
    CHECK(desk.board.advance(g.now()));
    const auto anchor=*desk.board.lookup(301,Body::truck);
    const auto speed=n=="idle" ? 0 : 12000;
    auto d=w.sale(g,anchor,true);
    Passage way;
    way.world=w.area;
    auto trip=Trip::create(w.specs[0],way,{30.,12040.,0.,0.,0.,speed}).value();
    auto live=w.bind(g,d,desk.board);
    CHECK(live.join(d,trip,nullptr,0));
    if (n=="idle") return !live.checkpoint(d,true)->rolling();
    for (unsigned i=0;i<4;++i)
        CHECK(live.drive(d,trip,{{Selector::drive,1000,0},1000},DepotAction::none,0.));
    const auto& s=d.state();
    const auto checkpoint=live.checkpoint(d,true);
    CHECK(checkpoint && checkpoint->rolling());
    if (n=="capture") return !live.current().rolling() && !live.checkpoint(d)->rolling();
    if (n=="v17") return checkpoint->save({}).at(4)==17;
    auto saved=w.copy(*checkpoint);
    const auto& cab=saved.control()->human;
    CHECK(cab.parked && saved.rolling());
    if (n=="speed") return close(cab.speed,s.drive.speed_m_s) && cab.speed>11.;
    if (n=="gear") return cab.gear==s.drive.gear;
    if (n=="position") return close(cab.parked->x,s.cab.x) && cab.parked->x>30.;
    if (n=="steer") return cab.parked->wheel==s.cab.wheel && s.cab.wheel>0;
    if (n=="clock") return saved.now()==g.now()+4;
    if (n=="bill") return !saved.control()->order && !saved.player_trailer();
    if (n=="old_board") return !RoadFleet::reopen(saved,desk,w.goods);
    CHECK(desk.board.advance(saved.now()));
    if (n=="collect") return saved.collect(301,desk) && !saved.rolling() && w.copy(saved).control()->order;
    if (n=="exchange") return saved.exchange(account,w.f) && !saved.rolling() && saved.player_trailer();
    auto change=RoadFleet::reopen(saved,desk,w.goods);
    CHECK(change && change->from_file && !change->load && change->seat.parked);
    auto next=w.sale(change->owner,anchor,true);
    auto q=*change->seat.parked;
    if (n=="elsewhere") q.x+=2.;
    if (n=="wrong_yaw") q.yaw+=.5;
    auto road=w.truck(0,q);
    auto fresh=w.bind(change->owner,next,change->board);
    if (!fresh.join(next,road,nullptr,n=="ticket" ? 1 : 0,&*change))
        return n=="elsewhere" || n=="wrong_yaw" || n=="ticket";
    if (n=="clear") return !fresh.current().rolling() && !fresh.ticket() && next.empty_run();
    if (n=="balance") return owner(fresh.current()).cash==owner(saved).cash;
    if (n=="resume") return close(next.state().drive.speed_m_s,cab.speed) && next.state().drive.gear==cab.gear;
    if (n=="direction") return close(next.state().cab.wheel,s.cab.wheel) && close(next.state().cab.yaw,s.cab.yaw);
    CHECK(fresh.drive(next,road,{},DepotAction::none,0.));
    if (n=="continue") return next.state().cab.x>q.x && next.state().cab.x<q.x+.2;
    if (n=="repeat") return w.copy(*fresh.checkpoint(next,true)).now()==saved.now()+1;
    return false;
}

bool reverse(Name n,bool tanker) {
    Road w;
    const auto g=w.take(tanker);
    auto desk=w.desk();
    CHECK(desk.board.advance(g.now()));
    auto hand=RoadFleet::reopen(g,desk,w.goods).value();
    hand.seat.speed=n=="gentle" ? -9. : -16.;
    const auto cab=*hand.seat.parked;
    const auto& post=hand.load->post;
    auto train=w.pair(tanker);
    auto route=path(post.code,post.target);
    route.pricing=w.map.leg(post.code,post.target);
    Order o;
    o.from=route.from;
    o.to=route.to;
    o.bill=Waybill{post.goods.label(),1,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,post.goods};
    auto d=std::get<Delivery>(Delivery::create(o,route,train.combined()));
    const auto x=cab.x-11.28,z=n=="overpass" ? 4. : 0.;
    CHECK(d.tow_world(train) && d.enable_race({{{x,cab.y-3.,z},{x,cab.y+3.,z}}},{},{},g.consecutive_wins()));
    CHECK(g.condition() ? d.resume_fuel(*g.condition()) : d.enable_fuel(.65));
    auto trip=w.truck(1,cab);
    auto live=w.bind(hand.owner,d,hand.board);
    CHECK(live.join(d,trip,nullptr,post.ticket,&hand));
    const auto initial=d.integrity();
    CHECK(live.drive(d,trip,{},DepotAction::none,0.));
    const auto count=[&](Name event) {
        return std::count_if(d.events().begin(),d.events().end(),[&](const auto& e){return e.name==event;});
    };
    if (n=="overpass") return !count("trailer_contact") && !d.race()->collisions() && d.integrity()==initial;
    const auto& rear=*d.train();
    const auto& h=d.race()->damage_contact();
    CHECK(h.rear_a && d.race()->collisions()==1 && count("trailer_contact")==1);
    if (n=="gentle") return !rear.fire().lit && !count("tank_ignited");
    if (n=="flame") return rear.fire().lit==tanker && count("tank_ignited")==int(tanker);
    if (n=="joint") return rear.attached() && close(rear.pose().x,d.state().cab.x-6.);
    if (n=="position") return close(d.state().cab.x,cab.x-.05);
    if (n=="speed") return close(d.state().drive.speed_m_s,0.);
    if (n=="damage") return d.integrity()<initial && count("damaged")==1;
    if (n=="value") return close(d.integrity(),after_impact(initial,post.goods.resistance,h.impulse/d.loaded().mass_kg));
    if (n=="engine") return !d.vehicle_use()->condition().damage_ppb[0];
    if (n=="cab") return !d.vehicle_use()->condition().damage_ppb[VehicleUse::cab_job];
    if (n=="reload") return bool(live.working_copy(d))==!tanker;
    if (n=="order") return live.ticket()==post.ticket && d.state().cargo>0;
    if (n=="hud") return dashboard(d,&live.current()).order->integrity==d.integrity();
    const auto after=d.integrity();
    CHECK(live.drive(d,trip,{},DepotAction::none,0.));
    if (n=="rest") return count("trailer_contact")==1 && d.integrity()==after;
    if (n=="once") return count("tank_ignited")==int(tanker) && (!tanker || rear.fire().start==1);
    return false;
}

bool run(Name n) {
    const auto dot=n.find('.');
    if (dot==Name::npos) return false;
    const auto id=n.substr(dot+1),group=n.substr(0,dot);
    if (group=="barrier") return barrier(id);
    if (group=="mixed") return mixed(id);
    if (group=="race") return race_hit(id);
    if (group=="fire") return fire(id);
    if (group=="rolling") return rolling(id);
    if (group=="tank" || group=="box") return reverse(id,group=="tank");
    if (group=="shape") return shape(id);
    if (group=="hit") return hit(id);
    if (group=="dry" || group=="oil") return crossing(id,group=="oil");
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==3 && Name(argv[1])=="--catalogue") return catalogue(argv[2]);
    return atomic_main(argc,argv,run);
}
