#include "handover_stand.hpp"
#include <reht2/session/radio.hpp>
#include <algorithm>

namespace {
using namespace handover_stand;

constexpr TripInput brake{{Selector::drive,0,1000}};
constexpr DriverId independent=2;
constexpr unsigned drawing=719;
const auto& guest(const Employment& g) { return *g.competition()->firms.find(independent); }

struct Run {
    Delivery d;
    Trip cab;
    RoadFleet road;
    Run(const Yard& y,const Employment& g,const DepotBoard& b,const Posting& post,
        TruckPose p={},std::vector<Entrant> grid={},unsigned seed=42)
        :d(y.sale(g,post,std::move(grid),{},seed)),cab(y.truck(g.garage()->owned.slot,p)),road(y.bind(g,d,b)) {}
    // RoadFleet is bound to the address of the live delivery.
    Run(const Run&)=delete;
    bool step(TripInput keys=gas,DepotAction action=idle) {
        return road.drive(d,cab,keys,action,0.);
    }
    void drive(unsigned ticks,TripInput keys=gas) {
        for (unsigned i=0;i<ticks;++i) CHECK(!d.finished() && step(keys));
    }
    void finish() {
        for (unsigned i=0;i<4500 && !d.finished();++i) CHECK(step());
        CHECK(d.success());
    }
    const auto& remote() const { return road.races().at(actor); }
    const auto& game() const { return road.current(); }
    const auto& rival() const { return d.race()->drivers().at(0); }
};

std::vector<Entrant> entries(const Yard& y,Name group) {
    const auto& v=y.specs.front();
    if (group=="radio") return {{v,1,Location{30,0,0},{},0,independent},{v,60,Location{90,0,0}}};
    if (group=="anon") return {{v,1,Location{45,0,0}},{v,55,Location{13,0,0}}};
    if (group=="late") return {{v,60,Location{50,0,0},{},0,independent}};
    if (group=="victory" || group=="paid") return {{v,950,Location{12,0,0},{},0,independent}};
    if (group=="loss" || group=="remote" || group=="previous")
        return {{v,1,Location{180,0,0},{},0,independent}};
    if (group=="orders") return {{v,1,Location{30,0,0}}};
    return {{v,1,Location{50,0,0},{},0,independent},{v,60,Location{15,0,0}}};
}

bool stage(Name n,const Yard& y,Run& original,Handover& change) {
    const auto& course=change.away.at(actor);
    const auto& race=course.field;
    const auto& a=race.drivers().front();
    const auto& prior=original.rival();
    if (n=="ticket") return course.ticket==original.road.ticket() && course.ticket==other(change.owner).ticket;
    if (n=="seed") return course.seed==drawing && !course.ahead;
    if (n=="due") return course.due==other(change.owner).due;
    if (n=="identity") return !course.slot && !course.cargo && course.route.from=="0301";
    if (n=="course") return course.route.length()==original.d.route().length() &&
        course.route.to==original.d.route().to && course.route.receiver->store==original.d.route().receiver->store;
    if (n=="empty") return !change.returning && original.road.races().empty();
    if (n=="clock") return race.tick()==16 && original.d.race_tick()==16;
    if (n=="stream") return !race.stream() && race.flow().empty();
    if (n=="grid") return race.drivers().size()==2 && race.field()==2 && race.drivers().back().start==60;
    if (n=="entrant") return a.carrier==independent && a.variant==0u && a.start==1;
    if (n=="pose") return a.cab.x==prior.cab.x && a.cab.y==prior.cab.y && a.cab.yaw==prior.cab.yaw;
    if (n=="drive") return a.drive.speed_m_s==prior.drive.speed_m_s && a.drive.position_m==prior.drive.position_m;
    if (n=="load") return a.lot.rate==prior.lot.rate && a.lot.quantity==prior.lot.quantity && a.integrity==prior.integrity;
    if (n=="career") return a.career_metres==prior.career_metres && !change.owner.haulers().count(independent);
    if (n=="ledger") return guest(change.owner).cash==guest(original.game()).cash;
    if (n=="copy") {
        auto copy=course.field;
        return copy.step(course.route,17,nullptr) && copy.tick()==17 && original.d.race()->tick()==16 &&
            original.rival().drive.position_m==a.drive.position_m;
    }
    if (n=="hold") return original.step() && race.tick()==16 && original.d.race_tick()==17;
    if (n=="again") return original.road.exchange(original.d,worker,*y.area)->away.at(actor).field.tick()==16;
    return false;
}

bool reject(Name n,const Yard& y,Run& away,Handover change,Run& after,const Handover& correct) {
    auto& race=*change.returning;
    if (n=="ticket") ++race.ticket;
    if (n=="vehicle") ++race.slot;
    if (n=="cargo") ++race.cargo;
    if (n=="deadline") ++race.due;
    if (n=="origin") race.route.from="0901";
    if (n=="target") race.route.to="9999";
    if (n=="length") ++race.route.marks.back().mm;
    if (n=="time") {
        CHECK(race.field.step(race.route,race.field.tick()+1,nullptr));
        race.field.settle(false,drawing);
    }
    if (n=="unfinished") CHECK(race.field.step(race.route,race.field.tick()+1,nullptr));
    if (n=="duplicate") change.away.emplace(actor,race);
    if (n=="lost") change.away.emplace(66,race);
    if (n=="wrong_driver") change.away.emplace(independent,race);
    const auto ticket=correct.load->post.ticket;
    const auto bytes=away.game().save({});
    if (after.road.join(after.d,after.cab,&away.d,ticket,&change)) return false;
    return after.road.desk()->board.cargo().empty() && !after.d.race()->tick() &&
        after.d.state().phase==Phase::offered && away.game().save({})==bytes && !away.road.races().empty() &&
        after.road.join(after.d,after.cab,&away.d,ticket,&correct) && y.specs[0].slot==after.d.loaded().slot;
}

bool transfer(Name n,const Yard& y,Run& away) {
    const auto t=away.d.race_tick();
    const auto old=away.remote().field.tick();
    const auto account=guest(away.game()).cash;
    CHECK(away.step(brake,DepotAction::drop) && away.d.finished());
    auto owner=away.road.checkpoint(away.d).value();
    const auto& b=away.road.desk()->board;
    const auto post=*b.lookup(101,Body::truck);
    const auto p=away.d.state().cab;
    Run empty(y,owner,b,post,p);
    CHECK(empty.road.join(empty.d,empty.cab,&away.d,0,nullptr,&away.road));
    if (n=="drop") return !away.d.success() && empty.remote().field.tick()==old+1;
    if (n=="new") return !empty.d.race_tick() && empty.d.race()->road_tick(0)==t+17;
    if (n=="worker") return other(empty.game()).ticket==empty.remote().ticket;
    if (n=="wallet") return guest(empty.game()).cash==account && !empty.game().haulers().count(independent);
    if (n=="save") return !owner.save({}).empty() && empty.road.checkpoint(empty.d);
    empty.drive(20,brake);
    if (n=="tick") return empty.remote().field.tick()==old+21 && empty.d.race()->road_tick(20)==old+21;
    const auto rejoin=empty.road.exchange(empty.d,worker,*y.area).value();
    if (n=="return") return rejoin.returning && rejoin.returning->field.tick()==old+21 && rejoin.away.empty();
    Run returned(y,rejoin.owner,rejoin.board,rejoin.load->post,*rejoin.seat.parked);
    CHECK(returned.road.join(returned.d,returned.cab,&empty.d,rejoin.load->post.ticket,&rejoin));
    if (n=="grid") return returned.d.race_tick()==old+21 && returned.d.race()->drivers().size()==2;
    if (n=="second") return returned.step() && returned.d.race_tick()==old+22;
    return false;
}

bool payout(Name group,Name n,const Yard& y,Run& away) {
    const auto before=owner(away.game()).cash;
    const auto employee=hired(away.game()).cash;
    const auto start=seat(away.game()).condition->odometer_mm;
    const auto credit=other(away.game()).rate;
    const auto contract=other(away.game()).ticket;
    const auto now=away.game().now();
    for (unsigned i=0;i<4200 && !away.road.races().empty();++i) CHECK(away.step(brake));
    CHECK(!away.d.finished() && away.road.races().empty());
    const auto& g=away.game();
    const auto& h=g.haulers().at(actor);
    const auto bonus=group=="paid";
    const auto receipt=std::llround(credit*(bonus ? 1.5 : 1.)*1e6);
    if (n=="arrival") return !h.run && h.delivered==1 && !h.expired && h.ready==g.now()+1;
    if (n=="title") return !owner(g).licences.count() && !hired(g).licences.count();
    if (n=="charge") {
        const auto mm=seat(g).condition->odometer_mm-start;
        const auto cost=operating_cost(y.f.front().ai_cost_factor,static_cast<double>(mm)*.001,true).value();
        return owner(g).cash==before+receipt-cost-(hired(g).cash-employee);
    }
    if (n=="victor") return guest(g).licences.count()==(bonus ? 0u : 1u);
    if (n=="time") return g.now()>now && away.road.desk()->board.now()==g.now();
    if (n=="other") return away.road.ticket()!=contract && away.d.state().cargo>0;
    if (n=="free") return seat(g).cab.parked && seat(g).cab.parked->x>=192.49;
    if (n=="competitor") return bonus ? g.haulers().at(independent).run.has_value() :
        g.haulers().at(independent).delivered>=1;
    if (n=="history") return y.read(g.save({})).haulers().at(actor).delivered==1;
    if (n=="orders") return away.step(brake) && away.game().haulers().at(actor).run.has_value() &&
        away.game().haulers().at(actor).run->ticket!=contract;
    return false;
}

bool arrival(Name group,Name n,const Yard& y,const Employment& g,Run& after) {
    const bool victory=group=="victory";
    const auto& d=after.d;
    const auto& r=*d.race();
    const auto age=d.race_tick();
    const auto earlier=after.rival().finish;
    const auto total=age+d.deadline();
    if (n=="known") return victory ? !r.first_delivery() && !d.ahead() :
        d.ahead() && r.first_delivery() && r.first_delivery()->driver==1 && r.first_delivery()->tick==earlier;
    if (n=="forecast") return d.gross()==d.rate()*(victory ? 1.5 : 1.);
    if (n=="ledger") return guest(after.game()).licences.count()==(victory ? 0u : 1u);
    after.finish();
    CHECK(r.first_delivery());
    const auto& w=*r.first_delivery();
    if (n=="winner") return w.driver==(victory ? 0u : 1u) && w.tick==(victory ? d.race_tick() : earlier);
    if (n=="clock") return d.race_tick()==r.tick() && d.race_tick()==age+d.state().tick && r.tick()<=total;
    if (n=="award") return w.grants==1 && w.licence_until==w.tick+delivery_term(drawing);
    if (n=="payment") return d.transaction_micro()==std::llround(d.rate()*(victory ? 1.5 : 1.)*1e6);
    if (n=="rank") return d.place()==(victory ? 1u : 2u);
    if (n=="result") return d.ahead()!=victory && d.events().back().name=="paid";
    const auto result=after.road.checkpoint(d).value();
    if (n=="bonus") return owner(result).licences.count()==(victory ? w.grants : 0u);
    if (n=="valid") return (victory ? owner(result) : guest(result)).licences.last()==g.now()+w.licence_until;
    if (n=="streak") return result.consecutive_wins()==(victory ? g.consecutive_wins()+1 : 0);
    if (n=="history") return guest(result).licences.count()==(victory ? 0u : 1u);
    if (n=="save") return y.read(result.save({})).now()==g.now()+r.tick();
    if (n=="once") return after.road.checkpoint(d)->save({})==result.save({}) && !after.step();
    return false;
}

void call(Delivery& d) {
    CHECK(d.press_radio(RadioKey::toggle)==Reception::ok);
    for (auto i=d.radio().count();i>0;--i) {
        if (d.radio().selected()->id==2) {
            CHECK(d.press_radio(RadioKey::call)==Reception::ok);
            return;
        }
        CHECK(d.press_radio(RadioKey::next)==Reception::ok);
    }
    CHECK(false);
}

bool abort_run(Name n,Run& first,const Yard& y,const Employment& g) {
    if (n=="same" || n=="winner") {
        // Find the natural arrival once. Forfeit on exactly that step.
        auto race=first.d.race()->detached();
        for (unsigned i=0;i<1200 && !race.first_delivery();++i) {
            CHECK(race.step(first.d.route(),race.tick()+1,nullptr));
            race.settle(false,drawing);
        }
        CHECK(race.first_delivery());
        first.drive(race.tick()-first.d.race_tick()-1,brake);
    }
    const auto t=first.d.race_tick();
    CHECK(first.step(brake,DepotAction::drop) && first.d.finished() && !first.d.success());
    const auto result=first.road.checkpoint(first.d).value();
    const auto& r=first.rival();
    if (n=="same") return r.finish==t+1 && result.haulers().at(independent).delivered==1;
    if (n=="winner") return first.d.race()->first_delivery() && guest(result).licences.count()==1 &&
        guest(result).licences.last()==g.now()+t+1+delivery_term(drawing);
    if (n=="late") return !result.haulers().count(independent) && !result.carriers(y.f).front().occupied;
    const auto& h=result.haulers().at(independent);
    if (n=="close") return first.road.desk()->board.cargo().empty() && !first.road.exchange(first.d,worker,*y.area);
    if (n=="carry") return h.run && h.run->valid(result.now()) && !h.delivered;
    if (n=="elapsed") return h.run->due==g.now()+first.d.deadline() && result.now()==g.now()+t+1;
    if (n=="cab") return h.run->cab.x==r.cab.x && h.run->cab.y==r.cab.y && h.run->speed==r.drive.speed_m_s;
    if (n=="ready") return !h.ready && result.carriers(y.f).front().occupied;
    if (n=="ticket") return !h.run->ticket && other(result).ticket!=first.road.ticket();
    if (n=="charge") return first.d.transaction_micro()<0 && guest(result).cash==guest(g).cash-
        operating_cost(y.f.front().ai_cost_factor,r.career_metres,false).value();
    if (n=="history") return y.read(result.save({})).haulers().at(independent).run->due==h.run->due;
    if (n=="next") {
        auto copy=result;
        return copy.wait(10,y.f) && copy.haulers().at(independent).run->travel>0;
    }
    return false;
}

bool test(Name id) {
    const auto cut=id.find('_');
    const auto group=id.substr(0,cut),n=id.substr(cut+1);
    static const Yard y;
    const auto g=y.start(route,false);
    auto desk=y.desk(route);
    CHECK(desk.board.advance(g.now()));
    const auto post=*desk.board.lookup(301,Body::truck);
    const auto start=group!="abort" ? group : n=="late" ? Name("late") :
        n=="same" || n=="winner" ? Name("loss") : Name("back");
    Run first(y,g,desk.board,post,{},entries(y,start),drawing);
    CHECK(first.road.join(first.d,first.cab,nullptr,post.ticket) && first.step(gas,DepotAction::load));
    first.drive(15);
    if (group=="abort") return abort_run(n,first,y,g);
    const auto accepted=group=="radio" && n!="fresh" && n!="changed" && n!="retained" && n!="reset" && n!="retry";
    if (group=="radio") {
        call(first.d);
        CHECK(first.d.press_radio(RadioKey::yield)==Reception::refused);
        CHECK(first.d.press_radio(RadioKey::dump)==Reception::ok);
        if (accepted) CHECK(first.d.press_radio(RadioKey::confirm)==Reception::ok);
        if (n=="tick" || n=="duplicate") CHECK(first.step(brake));
    }
    if (group=="previous") {
        for (unsigned i=0;i<1200 && !first.rival().finish;++i) CHECK(first.step());
        CHECK(first.rival().finish && first.d.ahead());
    }
    auto out=first.road.exchange(first.d,worker,*y.area).value();
    if (group=="stage") return stage(n,y,first,out);
    const auto fare=first.d.radio_spent_micro();
    if (group=="radio") {
        const auto balance=guest(g).cash+first.rival().transaction_micro-
            operating_cost(y.f.front().ai_cost_factor,first.rival().career_metres,false).value();
        if (n=="paid") return fare>0 && owner(out.owner).cash==owner(first.game()).cash-fare;
        if (n=="cost") return guest(out.owner).cash==balance && balance<guest(g).cash;
        if (n=="rollback") return guest(first.game()).cash==guest(g).cash && guest(out.owner).cash==balance;
        if (n=="charged") return guest(first.road.exchange(first.d,worker,*y.area)->owner).cash==balance;
        if (n=="tick") return guest(first.game()).cash==balance;
        if (n=="duplicate") return guest(out.owner).cash==balance;
        if (n=="fresh") return fare==0 && first.d.pending_offer() && owner(out.owner).cash==owner(first.game()).cash;
        if (n=="changed") return out.away.at(actor).radio_seed!=drawing;
    }
    Run away(y,out.owner,out.board,out.load->post,*out.seat.parked);
    CHECK(away.road.join(away.d,away.cab,&first.d,out.load->post.ticket,&out));
    if (group=="paid" || group=="remote") return payout(group,n,y,away);
    if (group=="transfer") return transfer(n,y,away);
    if (group=="late") {
        away.drive(43,brake);
        const auto& field=away.remote().field;
        if (n=="wait") return field.tick()==59 && field.field()==1 && !field.quote(1,RivalRequest::yield);
        if (n=="reserved") return field.drivers().front().start==60 && !field.drivers().front().drive.speed_m_s;
        CHECK(away.step(brake));
        if (n=="launch") return field.tick()==60 && field.field()==2 && field.drivers().front().running(60);
        away.drive(36,brake);
    } else away.drive(80,brake);
    if (group=="loss") {
        for (unsigned i=0;i<1200 && !away.remote().field.first_delivery();++i) CHECK(away.step(brake));
        CHECK(away.remote().field.first_delivery());
    }
    const auto& left=away.remote().field;
    const auto& prev=left.drivers().front();
    if (group=="away") {
        if (n=="clock") return left.tick()==96 && away.d.race_tick()==80 && away.d.race()->road_tick(80)==96;
        if (n=="start") return left.field()==3 && left.drivers().back().running(96);
        if (n=="distance") return prev.career_metres>first.rival().career_metres && prev.cab.x>first.rival().cab.x;
        if (n=="rate") return prev.lot.rate==first.rival().lot.rate && !prev.transaction_micro;
        if (n=="separate") return away.d.ahead() && away.d.race()->drivers().empty() && !left.first_delivery();
        if (n=="single") return !away.game().haulers().count(independent) && other(away.game()).ticket==post.ticket;
        if (n=="traffic") return left.flow().empty() && !left.stream();
        if (n=="quiet") {
            Radio::Peers peers;
            radio_peers(peers,&away.d,nullptr,away.game().now());
            return std::none_of(peers.begin(),peers.end(),[](auto& p){return p.channel==Channel::rival;});
        }
        auto pool=away.game().carriers(y.f);
        if (n=="reserve") return !pool.front().occupied && away.road.reserve(pool) && pool.front().occupied;
        if (n=="occupied") return away.road.reserve(pool) && !away.road.reserve(pool);
        if (n=="unknown") { pool.clear(); return !away.road.reserve(pool); }
        if (n=="variant") { ++pool.front().variant; return !away.road.reserve(pool); }
        return false;
    }
    auto back=away.road.exchange(away.d,worker,*y.area).value();
    CHECK(back.returning && back.away.empty());
    const bool dump=n=="dump" || n=="cargo" || n=="absent" || n=="out";
    if (group=="orders") {
        auto& pending=back.returning->field;
        const auto price=pending.quote(1,dump ? RivalRequest::dump : RivalRequest::yield);
        CHECK(price && pending.accept(*price));
    }
    Run after(y,back.owner,back.board,back.load->post,*back.seat.parked);
    if (group=="reject") return reject(n,y,away,back,after,back);
    CHECK(after.road.join(after.d,after.cab,&away.d,back.load->post.ticket,&back));
    if (group=="victory" || group=="loss" || group=="previous") return arrival(group,n,y,g,after);
    const auto& d=after.d;
    const auto& field=*d.race();
    const auto& r=after.rival();
    Radio::Peers peers;
    radio_peers(peers,&d,nullptr,after.game().now());
    peers.erase(std::remove_if(peers.begin(),peers.end(),[](auto& p){return p.channel!=Channel::rival;}),peers.end());
    if (group=="orders") {
        if (n=="yield") return r.conceded==96 && !r.retired;
        if (n=="repeat") return !field.quote(1,RivalRequest::yield) && field.quote(1,RivalRequest::dump);
        if (n=="still") return peers.size()==1 && r.running(96);
        if (n=="dump") return r.retired==96 && r.discarded && r.transaction_micro<0;
        if (n=="cargo") return !r.lot.quantity && r.discarded->quantity==prev.lot.quantity;
        if (n=="absent") return peers.empty() && field.field()==1;
        if (n=="out") return after.step() && r.retired==96 && !r.running(97) && !field.quote(1,RivalRequest::yield);
        return false;
    }
    if (group=="radio") {
        if (n=="retired") return r.discarded && r.retired==16 && r.transaction_micro==first.rival().transaction_micro;
        if (n=="absent") return peers.size()==1 && peers.front().id==3 && !field.quote(1,RivalRequest::dump);
        if (n=="once") return after.step() && guest(after.game()).cash==guest(out.owner).cash;
        if (n=="closed") return !d.pending_offer() && !d.radio_spent_micro() && d.radio().mode()==RadioMode::off;
        if (n=="retained") return back.returning->radio_seed==out.away.at(actor).radio_seed;
        if (n=="reset") return !d.pending_offer() && after.d.press_radio(RadioKey::confirm)!=Reception::ok;
        call(after.d);
        return n=="retry" && after.d.press_radio(RadioKey::yield)==Reception::ok && d.pending_offer();
    }
    if (group=="late" || group=="anon") {
        if (n=="peer") return peers.size()==field.field()-1 && peers.front().id==2;
        if (n=="start") return r.start==prev.start && r.running(d.race_tick());
        if (n=="cab") return r.cab.x==prev.cab.x && r.cab.y==prev.cab.y;
        if (n=="ticket") return after.road.ticket()==post.ticket;
        if (n=="radio") return field.quote(1,RivalRequest::yield).has_value();
        if (n=="place") return after.step() && d.place()==field.field();
        if (n=="move") return after.step() && r.cab.x>prev.cab.x;
        return false;
    }
    if (group!="back") return false;
    if (n=="ticket") return after.road.ticket()==post.ticket && after.road.races().empty();
    if (n=="age") return !d.state().tick && d.race_tick()==96 && field.tick()==96;
    if (n=="time") return field.road_tick(d.race_tick())==96 && d.deadline()+96==first.d.deadline();
    if (n=="seed") return d.order().seed==drawing && field.previous_wins()==g.consecutive_wins();
    if (n=="board") return after.road.desk()->board.cargo().front().post.ticket==post.ticket;
    if (n=="grid") return field.drivers().size()==2 && field.field()==3 && field.drivers().back().start==60;
    if (n=="identity") return r.carrier==independent && r.variant==prev.variant;
    if (n=="licence") return !field.first_delivery() && !d.ahead() && !field.winner_licences().count();
    if (n=="pose") return r.cab.x==prev.cab.x && r.cab.yaw==prev.cab.yaw && r.drive.speed_m_s==prev.drive.speed_m_s;
    if (n=="local") return !after.cab.state().drive.tick && d.state().drive.speed_m_s==other(away.game()).speed;
    if (n=="radio") return peers.size()==2 && peers.back().id==3 && !d.transaction_micro();
    if (n=="price") return field.quote(1,RivalRequest::yield)->price_micro==left.quote(1,RivalRequest::yield)->price_micro;
    after.drive(5);
    if (n=="tick") return field.tick()==101 && d.state().tick==5 && after.game().now()==g.now()+101;
    if (n=="place") return d.place()==3 && field.drivers().back().running(101);
    if (n=="progress") return r.drive.position_m>prev.drive.position_m && r.career_metres>prev.career_metres;
    const auto again=after.road.exchange(d,worker,*y.area).value();
    const auto& second=again.away.at(actor);
    if (n=="again") return second.field.tick()==101 && !again.returning;
    if (n=="deadline") return second.due==out.away.at(actor).due && second.ticket==post.ticket;
    if (n=="repeat") return second.field.drivers().front().cab.x==r.cab.x && second.seed==drawing;
    return false;
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
