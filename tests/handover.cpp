#include "handover_stand.hpp"

namespace {
using namespace handover_stand;

bool board(Name n,const Yard& y) {
    auto desk=y.desk();
    auto& b=desk.board;
    auto spec=y.specs[1];
    const auto post=*b.lookup(101,spec.body);
    auto card=*b.take(y.map,spec,101,post.ticket).card;
    if (n=="occupied") return !b.inherit(y.map,spec,card) && b.cargo().size()==1;
    CHECK(b.finish_one(post.ticket) && b.advance(post.due+DepotBoard::period));
    const auto next=b.lookup(101,spec.body)->ticket;
    CHECK(next!=post.ticket);
    if (n=="anonymous") {
        auto fresh=DepotBoard::create(goods,y.stock,42).value();
        return !fresh.inherit(y.map,spec,card);
    }
    if (n=="future") card.accepted=b.now()+1;
    if (n=="after") card.accepted=post.due;
    if (n=="before") card.post.issued=1;
    if (n=="missing") card.post.ticket=0;
    if (n=="tanker") card.post.goods.fuel=true;
    if (n=="unknown") card.post.goods.id=88;
    if (n=="alias") card.post.goods.key="UNKNOWN";
    if (n=="column") card.post.column=Body::none;
    if (n=="target") card.post.target=freight_towns;
    if (n=="body") spec.body=Body::none;
    if (n=="capacity") spec.capacity.kg=10;
    if (n=="mass") ++card.terms.lot.kg;
    if (n=="volume") ++card.terms.lot.m3;
    if (n=="amount") ++card.terms.lot.quantity;
    if (n=="rate") ++card.terms.lot.rate;
    if (n=="price") ++card.terms.lot.full_value;
    if (n=="duration") ++card.terms.seconds;
    if (n=="lost") card.integrity=0;
    if (n=="nan") card.integrity=std::numeric_limits<double>::quiet_NaN();
    if (n=="high") card.integrity=1.01;
    if (n=="low") card.integrity=.009;
    if (n=="damage") card.integrity=.5;
    if (n=="limit") card.integrity=.01;
    const auto ok=b.inherit(y.map,spec,card);
    if (n=="renewed") return ok && b.lookup(101,spec.body)->ticket==next && b.cargo().front().post.ticket==post.ticket;
    if (n=="damage" || n=="limit") return ok && card.integrity==b.cargo().front().integrity;
    if (n=="release") return ok && !b.finish_one(next) && b.finish_one(post.ticket) && b.cargo().empty();
    if (n=="accepted") return ok && !b.cargo().front().accepted && b.now()==post.due+DepotBoard::period;
    return !ok && b.cargo().empty() && b.lookup(101,Body::truck)->ticket==next;
}

bool tape(Name n,const Yard& y) {
    auto journal=CareerTape::begin(y.base.save({})).value();
    if (n=="overflow") return !journal.event("exchange",0x100000000ull);
    if (n=="maximum") return journal.event("exchange",0xffffffffu);
    if (n=="name") return !journal.event("swap",worker);
    if (n=="aim_missing") return !journal.event("aim",0);
    if (n=="aim_gate") return !journal.event("aim",301+4);
    if (n=="aim_town") return !journal.event("aim",1101);
    CHECK(journal.event("exchange",0) && journal.sample(gas,idle,false,true) &&
          journal.event("aim",301) && journal.event("exchange",worker) && journal.event("exchange",worker) &&
          journal.sample(gas,idle,false,true));
    const auto bytes=journal.save({17,23});
    const auto saved=CareerTape::read({bytes.data(),bytes.size()}).value();
    const auto& events=saved.commands();
    if (n=="same_tick") return events.size()==4 && events[2].tick==1 && events[3].tick==1;
    if (n=="contract") return events[2].value==worker && events[3].name=="exchange";
    if (n=="pending") return events[1].name=="aim" && events[1].value==301;
    if (n=="zero") return !events.front().value && !events.front().tick;
    if (n=="compressed") return saved.runs().size()==1 && saved.ticks()==2;
    if (n=="bytes") return saved.save(saved.mark())==bytes;
    return false;
}

bool gears(Name n,const Yard& y) {
    const auto& v=y.specs[1];
    if (n=="bad_gear") return !resume_drive(v,v.num_gear_raw+1,0);
    if (n=="too_fast") return !resume_drive(v,1,200.1);
    if (n=="nan") return !resume_drive(v,1,std::numeric_limits<double>::quiet_NaN());
    if (n=="reverse") return resume_drive(v,0,-1)->gear==0;
    if (n=="idle") return resume_drive(v,1,0)->gear==1;
    if (n=="preserve") return resume_drive(v,2,10)->gear==2;
    const auto state=resume_drive(v,1,50./3.6).value();
    if (n=="automatic") return state.gear>=2 && state.gear<=v.num_gear_raw;
    if (n=="rpm") return state.rpm>0 && std::isfinite(state.rpm);
    if (n=="no_step") return !state.tick && !state.position_m && state.speed_m_s==50./3.6;
    return false;
}

bool road(Name group,Name n,Yard& y) {
    const auto empty=group=="empty";
    if (empty && n=="yard") y.map.sites.push_back({17,302,{{30,0,0},1,0,7.5,5,2,302},0,true});
    const auto g=y.start(route,false);
    auto desk=y.desk(route);
    CHECK(desk.board.advance(g.now()));
    const auto post=*desk.board.lookup(301,Body::truck);
    auto driver=y.sale(g,post);
    auto car=y.truck(0);
    auto live=y.bind(g,driver,desk.board);
    const auto change=[&](DriverId id=worker) { return live.exchange(driver,id,*y.area); };
    if (n=="unbound") return !change();
    CHECK(live.join(driver,car,nullptr,empty ? 0 : post.ticket));
    if (n=="offered") return !change();
    for (unsigned i=0;i<16;++i)
        CHECK(live.drive(driver,car,gas,i || empty ? idle : DepotAction::load,0));
    const auto& old=live.current();
    const auto& job=other(old);
    if (n=="outsider") return !change(99);
    if (n=="self") return !change(Employment::player);
    if (n=="world_id") return !change(actor);
    if (n=="zero") return !change(0);
    if (n=="copy") { auto d=driver; return !live.exchange(d,worker,*y.area); }
    if (n=="closed") return live.drive(driver,car,gas,DepotAction::drop,0) && driver.finished() && !change();
    const auto snapshot=old.save({});
    auto h=change().value();
    const auto& home=h.owner;
    const auto& outgoing=home.haulers().at(actor);
    const auto& pose=*h.seat.parked;
    if (empty) {
        if (n=="yard") return outgoing.transfer && outgoing.transfer->code==302 && !seat(home).cab.parked;
        CHECK(!outgoing.transfer && !outgoing.run && !outgoing.ready);
        if (n=="park") return seat(home).cab.parked && !seat(home).cab.speed && outgoing.town==3;
        if (n=="save") return y.read(home.save({})).haulers().at(actor).ready==0;
        if (n=="wait") {
            auto a=y.read(home.save({}));
            auto b=y.desk(route);
            return a.wait(DepotBoard::period+1,y.f,&b) && !a.haulers().at(actor).run &&
                seat(a).cab.parked->x==driver.state().cab.x;
        }
    }
    if (group=="take") {
        const auto& sent=*outgoing.run;
        if (n=="untouched") return !snapshot.empty() && old.save({})==snapshot && live.desk()->board.cargo().size()==1;
        if (n=="twice") return home.save({})==change()->owner.save({}) && h.due==change()->due;
        if (n=="independent") return h.board.cargo().empty() && h.board.now()==old.now() && home.now()==old.now();
        if (n=="account") return seat(home).account==worker && hired(home).used_mm==hired(old).used_mm;
        if (n=="employee") return hired(home).cash==hired(old).cash && hired(home).credit==hired(old).credit;
        if (n=="money") return owner(home).cash==owner(old).cash+driver.balance_micro()-driver.opening_micro();
        if (n=="garage") return home.garage()->owned.slot==1 && hired(home).terms.vehicle.slot==0;
        if (n=="licence") return owner(home).licences.count()==owner(old).licences.count();
        if (n=="incoming") return h.load && h.load->post.ticket==job.ticket && h.due==job.due;
        if (n=="contract") return h.load->post.code==job.code && h.load->post.target==job.target;
        if (n=="terms") return h.load->terms.lot.rate==job.rate && h.load->terms.lot.quantity==job.quantity;
        if (n=="pose") return pose.x==job.cab.x && pose.y==job.cab.y && pose.yaw==job.cab.yaw;
        if (n=="speed") return h.seat.speed==job.speed && sent.speed==driver.state().drive.speed_m_s;
        if (n=="outgoing") return sent.ticket==post.ticket && sent.code==301 && sent.target==post.target;
        if (n=="deadline") return sent.due==g.now()+driver.deadline();
        if (n=="distance") return !sent.travel && sent.progress>0 && sent.motion.local();
        if (n=="fuel") return seat(home).condition==driver.vehicle_use()->condition();
        if (n=="wear") return home.condition()->tyres_ppb<Condition::full && home.condition()->odometer_mm>0;
        if (n=="saved") return other(y.read(home.save({}))).ticket==post.ticket;
        if (n=="resume") return live.drive(driver,car,gas,idle,0) && live.current().now()==home.now()+1;
    }
    auto next=y.sale(home,h.load->post);
    auto truck=y.truck(1,pose);
    auto road=y.bind(home,next,h.board);
    const auto ticket=h.load->post.ticket;
    if (group=="reject") {
        auto wrong=h;
        auto& p=*wrong.seat.parked;
        if (n=="x") ++p.x;
        if (n=="y") ++p.y;
        if (n=="level") p.z+=3;
        if (n=="heading") p.yaw+=.01;
        if (n=="wheel") p.wheel=1;
        if (n=="yaw_rate") p.yaw_rate=4;
        if (n=="gear") wrong.seat.gear=15;
        if (n=="speed") wrong.seat.speed=250.;
        if (n=="missing") wrong.seat.parked.reset();
        if (n=="past") wrong.due=wrong.load->post.due=home.now();
        if (n=="later") ++wrong.due;
        if (n=="far") wrong.due=wrong.load->post.due=home.now()+std::uint64_t(max_seconds)*hz+1;
        if (n=="rate") ++wrong.load->terms.lot.rate;
        if (n=="origin") wrong.load->post.code=401;
        if (n=="target") ++wrong.load->post.target;
        if (n=="product") ++wrong.load->post.goods.id;
        if (n=="mass") ++wrong.load->terms.lot.kg;
        if (n=="damage") wrong.load->integrity=0;
        if (n=="unloaded") wrong.load.reset();
        if (n=="clock") CHECK(wrong.owner.wait(1,y.f));
        if (road.join(next,truck,n=="prior" ? nullptr : &driver,n=="stale" ? ticket+1 : ticket,&wrong))
            return false;
        return next.state().phase==Phase::offered && !truck.state().drive.tick && road.desk()->board.cargo().empty() &&
               road.join(next,truck,&driver,ticket,&h);
    }
    const auto broken=n=="damage" || n=="penalty";
    if (broken) h.load->integrity=.72;
    CHECK(road.join(next,truck,&driver,ticket,&h));
    const auto& t=truck.state();
    const auto& s=next.state();
    if (group=="join") {
        if (n=="ticket") return road.ticket()==ticket && road.desk()->board.cargo().size()==1;
        if (n=="receipt") return !road.checkpoint(next) && !next.transaction_micro();
        if (n=="damage") return next.integrity()==.72 && road.desk()->board.cargo().front().integrity==.72;
        if (n=="clock") return !s.tick && road.current().now()==old.now() && next.race()->road_tick(1)==17;
        if (n=="deadline") return next.deadline()+home.now()==job.due;
        if (n=="engine") return s.drive.gear==t.drive.gear && t.drive.gear>=2 && t.drive.rpm>0;
        if (n=="moving") return s.drive.speed_m_s==job.speed && s.cab.x==pose.x && s.cab.y==pose.y;
        if (n=="position") return s.road.mm>0 && s.road.mm<next.route().length();
        if (n=="load") return !next.empty_run() && s.phase==Phase::driving && s.cargo==next.order().kilograms;
        if (n=="weight") return next.loaded().mass_kg==y.specs[1].mass_kg+static_cast<float>(s.cargo);
        if (n=="rate") return next.rate()==job.rate && next.gross()==job.rate;
        if (n=="account") return next.opening_micro()==owner(home).cash && !next.transaction_micro();
        if (n=="event") return next.events().back().name=="exchange" && next.events().size()==2;
        if (n=="duplicate") return !road.join(next,truck,&driver,ticket,&h);
        if (n=="reload") return road.drive(next,truck,gas,DepotAction::load,0) && next.events().size()==2;
    }
    if (group=="back" || empty) {
        const auto ticks=n=="immediate" ? 0u : 43u;
        for (unsigned i=0;i<ticks;++i) CHECK(road.drive(next,truck,gas,idle,0));
        auto back=road.exchange(next,worker,*y.area).value();
        if (empty) {
            CHECK(!back.load && !back.due && back.seat.parked && !back.seat.speed);
            if (n=="return") return back.seat.parked->x==driver.state().cab.x && other(back.owner).ticket==ticket;
            auto unladen=y.sale(back.owner,post);
            auto first=y.truck(0,*back.seat.parked);
            auto fleet=y.bind(back.owner,unladen,back.board);
            return n=="drive" && fleet.join(unladen,first,&next,0,&back) && unladen.empty_run() &&
                fleet.drive(unladen,first,gas,idle,0) && fleet.checkpoint(unladen).has_value();
        }
        const auto& sent=other(road.current());
        const auto& assigned=other(back.owner);
        if (n=="before") return sent.speed>driver.state().drive.speed_m_s && sent.speed<2.;
        if (n=="accel") return close(sent.speed,driver.state().drive.speed_m_s+1.5*ticks/hz);
        if (n=="travel") return sent.travel>0 && sent.metres()<1.;
        if (n=="credit") {
            const auto unit=home.table(y.f)->advance(hired(home).terms.vehicle).value();
            const auto mm=std::llround(sent.metres()*1000);
            return hired(home).credit-hired(back.owner).credit==static_cast<std::uint64_t>(unit*mm);
        }
        if (n=="odometer") return back.owner.condition()->odometer_mm==
            seat(home).condition->odometer_mm+static_cast<std::uint64_t>(std::llround(sent.metres()*1000));
        if (n=="tyres") return back.owner.condition()->tyres_ppb<seat(home).condition->tyres_ppb;
        if (n=="fuel") return back.owner.condition()->fuel_ppb==seat(home).condition->fuel_ppb;
        if (n=="reassign") return assigned.ticket==ticket && assigned.due==h.due;
        if (n=="pose") return assigned.cab.x==s.cab.x && assigned.cab.y==s.cab.y && assigned.speed==t.drive.speed_m_s;
        if (n=="immediate") return back.seat.parked->x==driver.state().cab.x && owner(back.owner).cash==owner(home).cash;
        if (n=="depot") return back.load->post.ticket==post.ticket && back.due==g.now()+driver.deadline();
        if (n=="condition") return seat(back.owner).condition==next.vehicle_use()->condition();
        if (n=="integrity") return back.load->integrity==driver.integrity() && assigned.integrity==next.integrity();
        auto returned=y.sale(back.owner,back.load->post);
        auto first=y.truck(0,*back.seat.parked);
        auto fleet=y.bind(back.owner,returned,back.board);
        CHECK(fleet.join(returned,first,&next,post.ticket,&back));
        if (n=="clock") return returned.race()->road_tick(1)==60 && returned.deadline()+59==driver.deadline();
        if (n=="no_bonus") return returned.gross()==driver.rate() && !returned.transaction_micro();
        if (n=="continue") return fleet.drive(returned,first,gas,idle,0) && first.state().x>back.seat.parked->x;
        return false;
    }
    if (group!="end") return false;
    const auto drop=n=="drop" || n=="loss";
    for (unsigned i=0;i<1500 && !next.finished();++i)
        CHECK(road.drive(next,truck,gas,drop ? DepotAction::drop : idle,0));
    CHECK(next.finished() && next.success()!=drop);
    auto result=road.checkpoint(next).value();
    if (n=="drop") return next.events().back().name=="forfeited" && !s.cargo;
    if (n=="loss") return next.transaction_micro()<0 && owner(result).cash<owner(home).cash;
    if (n=="paid") return next.transaction_micro()==std::llround(job.rate*1.e6);
    if (n=="penalty") return next.transaction_micro()==std::llround(forecast(h.load->terms.lot,.72,true).net()*1.e6);
    if (n=="licence") return !next.race()->first_delivery()->grants && owner(result).licences.count()==owner(home).licences.count();
    if (n=="released") return road.desk()->board.cargo().empty() && next.events().back().name=="paid";
    if (n=="ledger") return owner(result).cash==owner(road.current()).cash+next.balance_micro()-next.opening_micro();
    if (n=="worker") return other(result).ticket==post.ticket && other(result).travel>0 && !result.haulers().at(actor).delivered;
    if (n=="once") return road.checkpoint(next)->save({})==result.save({}) && !road.drive(next,truck,gas,idle,0);
    if (n=="save") return y.read(result.save({})).now()==home.now()+s.tick;
    if (n=="terminal") return !road.exchange(next,worker,*y.area);
    return false;
}

bool test(Name id) {
    const auto cut=id.find('_');
    const auto group=id.substr(0,cut),n=id.substr(cut+1);
    static const Yard base;
    if (group=="board") return board(n,base);
    if (group=="tape") return tape(n,base);
    if (group=="gear") return gears(n,base);
    auto y=base;
    return road(group,n,y);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
