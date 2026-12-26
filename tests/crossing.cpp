#include "atomic.hpp"
#include "check.hpp"
#include "patrol_world.hpp"
#include "../apps/trip_diary.hpp"
#include <reht2/session/freight_world.hpp>
#include <reht2/session/map_save.hpp>
#include <reht2/sim/roam.hpp>
#include <iostream>
#include <sstream>
#include <reht2/presentation/truck.hpp>
#include <reht2/session/film.hpp>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace sim;
using trip::RoadDiary;
namespace pw=patrol_world;
using Name=std::string_view;
constexpr TripInput gas{{Selector::drive,1000,0}};
constexpr TripInput brake{{Selector::drive,0,1000}};
constexpr std::int64_t opening=40000000000LL;
constexpr unsigned length=360;

VehicleSpec lorry() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    v.tank_l=255;
    v.full_load_s=800;
    return v;
}

Weather sky(bool storm=true) {
    Climate c;
    c.settings={0,80,storm?0u:100u,468000,1};
    c.key=15;
    for (auto& z:c.zones) for (auto& r:z.range)
        r={SkyRange{10.,200.,.5},SkyRange{20.,400.,1.}};
    return Weather::create(c).value();
}

double bend(double x) {
    if (x<=40 || x>=320) return 0;
    const auto t=std::sin((x-40)*3.141592653589793/280.);
    return 40.*t*t;
}

RoadSurvey roads() {
    RoadSurvey map;
    map.dataset=827;
    const auto segment=[&](unsigned a,unsigned b,int x,int end,bool hidden) {
        TrafficLink road;
        road.a=a; road.b=b;
        road.flags=hidden ? 98 : 2;
        road.width=8.;
        double distance=0;
        for (auto i=x;i<=end;i+=2) {
            const auto y=hidden ? 0. : bend(i);
            if (i>x) distance+=std::hypot(2.,y-road.marks.back().xyz[1]);
            road.marks.push_back({{double(i),y,0},distance});
        }
        map.links.push_back(std::move(road));
    };
    segment(0,1,0,40,false);
    segment(1,2,40,180,true);
    segment(2,3,180,320,true);
    segment(1,3,40,320,false);
    segment(3,4,320,360,false);
    return map;
}

Itinerary route(bool curved) {
    Itinerary r;
    r.from="0101"; r.to="0200";
    double dist=0;
    for (unsigned i=0;i<=length;i+=2) {
        const auto y=curved ? bend(i) : 0.;
        if (i) dist+=std::hypot(2.,y-r.marks.back().xyz[1]);
        const auto mm=static_cast<unsigned>(std::llround(dist*1000));
        r.marks.push_back({{double(i),y,0},mm,14});
        if (i==90 || i==180 || i==270 || i==360)
            r.legs.push_back({std::string(1,"ABCD"[i/90-1]),mm,!curved && i>90,0,true});
    }
    r.pricing=FreightDistances{dist,1000};
    r.receiver=ReceivingArea{{length,0,0},1,0,7.5,2,2,200};
    return r;
}

Trip start() {
    auto w=std::make_shared<RoadWindow>();
    for (unsigned i=1;i<=4;++i) {
        RoadCell c;
        c.id=i; c.name=std::string(1,"ABCD"[i-1]);
        c.levels={0}; c.level_material={1};
        if (i<4) c.exits.push_back({std::string(1,"ABCD"[i]),{90.*i,90.,-1.},{90.*i,-90.,4.},i+1});
        w->cells.push_back(c);
    }
    Passage p; p.world=w;
    return Trip::create(lorry(),std::move(p),freight_trail(route(false))->start).value();
}

Delivery job(bool chase,bool rival=true) {
    Order o;
    if (chase) o.seed=719;
    o.from="0101"; o.to="0200";
    const auto v=lorry();
    Product cargo{"VEG",0,Body::truck,5.,.25,100,.8,.75};
    o.bill=Waybill{cargo.key,v.slot,0,1000000000,opening,0,0,cargo};
    auto d=std::get<Delivery>(Delivery::create(o,route(!chase),v));
    std::vector<Entrant> pack;
    if (rival) pack.push_back({v,chase ? 2u : 1u,Location{60.,chase ? 0. : bend(60),0}});
    CHECK(d.enable_race({},pack) && d.enable_fuel());
    if (chase) {
        auto net=pw::network();
        net.links[0].room="A";
        auto& light=net.signals.rooms["A"][0];
        light.line=light.distance={1.,0.,0.,-.5};
        light.distance.offset=-500.5;
        light.code=0;
        CHECK(d.enable_traffic({pw::car()},{pw::variant()},0,net));
        CHECK(d.enable_patrols({pw::car()},{pw::variant()},{{0,0,26.,0.,160}}));
    }
    return d;
}

struct World {
    Delivery d;
    Trip t=start();
    Weather weather;
    RoadDiary log;
    RoadDesk desk;
    double peak=0.,metres=0.;
    std::uint64_t clock=0;
    explicit World(bool chase=false,bool rival=true,bool storm=true)
        :d(job(chase,rival)),weather(sky(storm)) {log.start(roads());}
    void step(TripInput keys,DepotAction cmd=DepotAction::none) {
        const auto before=d.position();
        const auto& sky_frame=weather.frame();
        CHECK(d.step_world(t,keys,d.state().tick ? cmd : DepotAction::load,sky_frame.wet));
        ++clock;
        CHECK(d.state().tick==t.state().drive.tick);
        log.sample(clock,d,t.state(),&sky_frame);
        weather.step(t.state().drive.speed_m_s);
        peak=std::max(peak,std::abs(t.state().y));
        metres+=std::hypot(before[0]-t.state().x,before[1]-t.state().y);
    }
    Name key(RadioKey k) {
        CHECK(desk.press(d,t,k));
        const auto& reply=desk.log().back();
        log.command(clock,reply);
        return reply.result;
    }
    void call() {
        CHECK(key(RadioKey::toggle)=="ok");
        for (auto i=d.radio().count();i>0;--i) {
            if (d.radio().selected()->id==2) {
                CHECK(key(RadioKey::call)=="ok");
                const auto reply=key(RadioKey::yield);
                CHECK(reply=="refused");
                return;
            }
            CHECK(key(RadioKey::next)=="ok");
        }
        CHECK(false);
    }
    void drive(bool bypass) {
        const auto course=freight_trail(route(!bypass)).value();
        Cruise pilot;
        while (!d.finished() && clock<12000) step(pilot.command(course,t.state()));
    }
    void police(bool radio=true) {
        step(gas); step(gas);
        if (radio) call();
        while (!d.finished() && clock<600 && !d.race()->stream()->law().pending().amount()) step(gas);
        CHECK(!d.finished() && d.race()->stream()->law().pending().amount());
        while (!d.finished() && clock<1400 && !d.police_spent_micro()) step(brake);
        CHECK(d.police_spent_micro());
    }
    void finish(unsigned idle,bool cancel=false) {
        for (unsigned i=0;i<idle && !d.finished();++i) step(brake);
        while (!d.finished() && t.state().x<351.55) step(gas);
        if (!d.finished() && cancel) step(gas,DepotAction::drop);
        while (!d.finished()) step(gas);
    }
    std::size_t count(Name key) const {
        return static_cast<std::size_t>(std::count_if(log.entries().begin(),log.entries().end(),[&](const auto& e){return e.key==key;}));
    }
    const RoadDiary::Entry& event(Name key,unsigned index=0) const {
        for (const auto& e:log.entries()) if (e.key==key && !index--) return e;
        throw std::logic_error(std::string("missing ")+std::string(key));
    }
    void print() const {
        std::cout << "{\"tick\":" << clock << ",\"x\":" << t.state().x << ",\"peak\":" << peak << ",\"m\":" << metres
                  << ",\"limit\":" << d.deadline() << ",\"goal\":" << int(d.success()) << ",\"cash\":" << d.balance_micro()
                  << ",\"integrity\":" << std::llround(d.integrity()*1000000)
                  << ",\"police\":" << d.police_spent_micro() << ",\"rank\":" << d.place() << ",\"score\":" << d.transaction_micro();
        log.report(std::cout);
        std::cout << "}\n";
    }
};

// One frozen result per route in batch mode. CTest can build any result
// from scratch by name. No check can influence the next simulation.
const World& journey(bool bypass) {
    if (bypass) {
        static const auto a=[] { World w; w.drive(true); return w; }();
        return a;
    }
    static const auto b=[] { World w; w.drive(false); return w; }();
    return b;
}

const World& stop() {
    static const auto early=[] { World w(true); w.police(); return w; }();
    return early;
}

enum class FinishCase { now,second,exact,late,cancel };
World onward(FinishCase mode) {
    auto w=stop();
    unsigned idle=0;
    if (mode!=FinishCase::now) {
        // Obtain the driving duration after the rival leaves from a clean
        // earlier delivery. Only the time waiting at the stop is changed.
        constexpr unsigned pause=3800;
        idle=pause;
        if (mode!=FinishCase::second) {
            static const auto arrival=onward(FinishCase::second).d.state().tick;
            CHECK(arrival<w.d.deadline());
            idle+=w.d.deadline()-arrival+unsigned(mode==FinishCase::late);
        }
    }
    w.finish(idle,mode==FinishCase::cancel);
    return w;
}

const World& outcome(FinishCase mode) {
    if (mode==FinishCase::now) {static const auto w=onward(mode); return w;}
    if (mode==FinishCase::second) {static const auto w=onward(mode); return w;}
    if (mode==FinishCase::exact) {static const auto w=onward(mode); return w;}
    if (mode==FinishCase::late) {static const auto w=onward(mode); return w;}
    static const auto w=onward(FinishCase::cancel); return w;
}

bool trip_check(Name n,bool cut) {
    const auto& w=journey(cut);
    const auto& d=w.d;
    const auto& m=w.log;
    if (n=="paid") return d.success() && w.count("paid")==1 && d.transaction_micro()>0;
    if (n=="towns") return m.regions()==4 && w.count("region")==4 && w.event("region",3).value==4;
    if (n=="order") return w.event("region").tick<w.event("region",1).tick &&
        w.event("region",1).tick<w.event("region",2).tick && w.event("region",2).tick<w.event("region",3).tick;
    if (n=="storm") return m.dark_rain()==w.clock && w.count("night_rain")==1 && w.event("night_rain").value==1;
    if (n=="weather") return w.weather.frame().night && w.weather.frame().rain>0 && w.weather.frame().wet>.9;
    if (n=="time") return m.pager().time()==w.clock && w.weather.frame().tick==w.clock && w.t.state().drive.tick==w.clock;
    if (n=="target") return w.t.state().x>=352.5 && w.t.state().x<353. && std::abs(w.t.state().y)<2.;
    if (n=="bend") return cut ? w.peak<.2 : w.peak>39.;
    if (n=="place") return w.event("rank").value==2 && d.place()==2 && d.ahead();
    if (n=="rival") return w.count("rival_arrived")==1 && w.event("rival_arrived").tick<w.clock;
    if (n=="receiver") return w.event("arrived").tick==w.clock && w.event("delivered").tick==w.clock &&
        w.event("paid").tick==w.clock;
    if (n=="receipt") return w.event("paid").value==d.transaction_micro() && d.balance_micro()==opening+d.transaction_micro();
    if (n=="load") return !d.state().cargo && d.state().received==d.order().kilograms && w.count("loaded")==1;
    if (n=="branch") return m.roads().memory().opened.size()==unsigned(cut) && m.roads().memory().visits.empty();
    if (n=="notice") return w.count("shortcut")==unsigned(cut) && (!cut || w.event("shortcut").tick<w.clock);
    if (n=="roads") return m.roads().visible(0) && m.roads().visible(1)==cut && m.roads().visible(2)==cut && m.roads().visible(3);
    if (n=="panel") return m.pager().history().front().key=="paid" && m.pager().history().front().time==w.clock;
    if (n=="chart" || n=="pin") {
        RoadChart page;
        page.lines.push_back({{0,0,0},{1,0,0}});
        m.reveal(page);
        if (n=="chart") return page.lines.front().size()==2 && page.lines.size()==(cut ? 3u : 1u);
        return page.lines.front().front().x==0 && page.lines.back().back().x==(cut ? 320. : 1.);
    }
    if (n=="contact") return m.contacts()==unsigned(cut) && w.count("contact")==unsigned(cut);
    if (n=="loss") return cut ? d.integrity()<1 && w.event("contact").tick==w.event("integrity").tick :
                                 d.integrity()==1. && !w.count("integrity");
    if (n=="lag") return w.count("pending")==0 && !w.count("fine") && !d.police_spent_micro();
    if (n=="odometer") return std::abs(w.metres-std::round(w.d.vehicle_use()->distance_m()*1000)*.001)<.01;
    if (n=="reveal" || n=="edition" || n=="tamper") {
        auto data=save_map(m.roads(),729);
        Shortcuts next(roads());
        if (n=="edition") return !load_map(next,728,{data.data(),data.size()});
        if (n=="tamper") {data.back()^=4; return !load_map(next,729,{data.data(),data.size()});}
        return load_map(next,729,{data.data(),data.size()}) && next.visible(1)==cut && next.visible(2)==cut;
    }
    return false;
}

bool compare(Name n) {
    const auto& a=journey(true);
    const auto& b=journey(false);
    if (n=="seed") return a.d.order().seed==b.d.order().seed && a.d.order().kilograms==b.d.order().kilograms;
    if (n=="gate") return a.d.order().from==b.d.order().from && a.d.order().to==b.d.order().to;
    if (n=="clock") return a.clock<b.clock && b.clock-a.clock>100;
    if (n=="distance") return a.metres+12.<b.metres && b.metres<a.metres+16;
    if (n=="tariff") return a.d.shipment().rate==b.d.shipment().rate && a.d.route().length()==b.d.route().length();
    if (n=="due") return a.d.deadline()==b.d.deadline();
    if (n=="pay") return a.d.transaction_micro()<b.d.transaction_micro();
    if (n=="route" || n=="ordinary") {
        const auto which=n=="route" ? Shortcuts::Access::known : Shortcuts::Access::ordinary;
        const auto p=a.log.roads().route(0,4,which),q=b.log.roads().route(0,4,which);
        return p && q && (n=="route" ? p->metres<q->metres : p->metres==q->metres);
    }
    return false;
}

bool conflict(Name n) {
    const auto& w=stop();
    const auto& d=w.d;
    constexpr auto penalty=830000000ll;
    if (n=="rank") return w.count("rank")==2 && w.event("rank").value==1 && w.event("rank",1).value==2;
    if (n=="call") return w.event("cb_call").value==2 && w.event("cb_call").tick==w.event("rank",1).tick;
    if (n=="refused") return w.event("cb_refused").value==2 && w.count("cb_refused")==1 && !d.pending_offer();
    if (n=="free") return !w.count("cb_cost") && !d.radio_spent_micro() && d.race()->drivers().front().running(w.d.state().tick);
    if (n=="sequence") return w.event("cb_refused").tick<w.event("pending").tick &&
        w.event("pending").tick==w.event("pursuit").tick && w.event("pursuit").tick<w.event("fine").tick;
    if (n=="pending") return w.event("pending").value==penalty && w.event("pending",1).value==0;
    if (n=="warn") return w.event("pursuit").value==1 && w.event("pursuit",1).value==2;
    if (n=="air") return d.race()->pursuit().air.sorties==1 && !d.race()->pursuit().hits;
    if (n=="stop") return w.event("released").tick==w.event("fine").tick && d.race()->patrols().complied==1;
    if (n=="amount") return w.event("fine").value==penalty && d.police_spent_micro()==penalty;
    if (n=="account") return d.balance_micro()==opening-penalty && !d.transaction_micro();
    if (n=="once") return w.count("fine")==1 && !d.race()->stream()->law().pending().amount();
    if (n=="signals") return w.log.pager().signals()==2 && w.log.pager().unread()==4;
    if (n=="hazard") return w.log.pager().current() && w.log.pager().current()->key=="pursuit";
    if (n=="history") return w.log.pager().history().front().key=="fine" && w.log.pager().history().back().key=="cb_refused";
    if (n=="repeat") {
        auto twice=w.log;
        return !twice.sample(w.clock,d,w.t.state(),nullptr) && twice.entries().size()==w.log.entries().size() &&
            twice.pager().signals()==w.log.pager().signals();
    }
    if (n=="silent") {
        World g(true);
        g.police(false);
        return g.d.balance_micro()==d.balance_micro() && g.clock==w.clock && !g.count("cb_refused");
    }
    if (n=="first") return outcome(FinishCase::now).d.place()==1 && outcome(FinishCase::now).event("rank",2).value==1;
    if (n=="second") return outcome(FinishCase::second).d.place()==2 && outcome(FinishCase::second).count("rival_arrived")==1;
    if (n=="prize") return outcome(FinishCase::now).d.transaction_micro()>outcome(FinishCase::second).d.transaction_micro();
    if (n=="deadline") return outcome(FinishCase::exact).d.transaction_micro()==outcome(FinishCase::second).d.transaction_micro();
    return false;
}

bool end(Name n,FinishCase mode) {
    const auto& w=outcome(mode);
    const auto& d=w.d;
    const bool late=mode==FinishCase::late,cancel=mode==FinishCase::cancel,paid=mode==FinishCase::exact;
    const auto event=paid ? "paid" : late ? "expired" : "forfeited";
    if (n=="due") return w.clock==(paid ? d.deadline() : late ? d.deadline()+1 : d.deadline()-3);
    if (n=="phase") return d.finished() && d.success()==paid && !d.state().cargo;
    if (n=="end") return w.count(event)==1 && w.event(event).tick==w.clock && w.event(event).value==d.transaction_micro();
    if (n=="position") return paid ? w.t.state().x>=352.5 : w.t.state().x>351.5 && w.t.state().x<352.5;
    if (n=="rival") return w.event("rival_arrived").tick<w.clock && d.ahead() && d.place()==2;
    if (n=="fine") return w.count("fine")==1 && d.police_spent_micro()==830000000ll && w.event("fine").tick<w.event("rival_arrived").tick;
    if (n=="net") return d.balance_micro()==opening-830000000ll+d.transaction_micro() && !d.radio_spent_micro();
    if (n=="cargo") return d.state().received==(paid ? d.order().kilograms : 0u) && d.integrity()==1.;
    if (n=="cost") return paid ? d.transaction_micro()>0 : d.transaction_micro()==-std::llround(d.shipment().full_value*1.e6);
    if (n=="once") return w.count("paid")==unsigned(paid) && w.count("expired")==unsigned(late) && w.count("forfeited")==unsigned(cancel);
    if (n=="arrival") return w.count("arrived")==unsigned(paid) && w.count("delivered")==unsigned(paid);
    if (n=="message") return w.log.pager().history().front().key==event && w.log.pager().history().front().time==w.clock;
    if (n=="refusal") return w.count("cb_refused")==1 && w.event("cb_refused").tick<w.event("pending").tick;
    if (n=="weather") return w.log.dark_rain()==w.clock && w.log.regions()==4 && w.count("shortcut")==1;
    if (n=="again") {
        auto x=w;
        return !x.d.step_world(x.t,gas,DepotAction::drop) && x.d.balance_micro()==d.balance_micro() && x.d.events().size()==d.events().size();
    }
    RoadReading r;
    r.cash=opening/1000000;
    if (n=="hud") return w.log.panel(r,d)==!paid && (paid || (r.visible && r.title==(late ? 35u:36u) &&
        r.amount==-d.transaction_micro()/1000000 && r.cash==opening/1000000));
    return false;
}

bool overlay(Name n) {
    unsigned id=n.substr(0,3)=="cut" ? 34 : n.substr(0,3)=="end" ? 35 : 36;
    const auto action=n.substr(4);
    RoadReading r;
    if (id==34) {
        World w(true);
        w.police(false);
        while (w.clock<3000 && !w.count("shortcut")) w.step(gas);
        CHECK(w.count("shortcut") && w.log.panel(r,w.d));
        if (action=="blocks") return !w.log.panel(r,w.d);
    } else {
        const auto& w=outcome(id==35 ? FinishCase::late : FinishCase::cancel);
        r.visible=true;
        CHECK(w.log.panel(r,w.d));
    }
    if (action=="film") {
        FilmFrame f;
        f.job=true; f.room="room_A"; f.slot=21; f.state.free_drive=true;
        f.panel=r;
        Film movie(777,123);
        CHECK(movie.append(f));
        f.tick=4;
        CHECK(movie.append(f) && movie.finish());
        const auto bytes=movie.bytes();
        const auto shown=Film::open({bytes.data,bytes.data+bytes.size},777,123);
        return shown && shown->at(1)->panel.title==id && shown->at(1)->panel.amount==r.amount;
    }
    using namespace presentation;
    Scene scene;
    const auto b=append_road_panel(scene);
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    auto f=follow(scene,rig,s,s,0,16.f/9,false);
    show_road_panel(f,b,r,16.f/9);
    const auto has=[&](std::size_t i) {
        return std::any_of(f.frame.commands.begin(),f.frame.commands.end(),[&](const auto& cmd){return cmd.mesh==i && cmd.unlit;});
    };
    if (action=="title") return has(b.title+id) && !has(b.title+1);
    if (action=="hint") return has(b.hint+(id==34 ? 24 : 16)) && !has(b.hint+1);
    if (action=="role") return has(b.role+(id==34 ? 20 : 16));
    if (action=="amount") return has(b.base+4)==(id!=34);
    return false;
}

bool memory(Name n) {
    if (n=="clear") {World w(false,false,false); w.step(gas); return !w.log.dark_rain() && !w.count("night_rain");}
    if (n=="back") {
        World w;
        w.step(gas); w.step(gas);
        try { w.log.sample(1,w.d,w.t.state(),nullptr); } catch (const std::logic_error&) {return true;}
        return false;
    }
    RoadDiary diary;
    diary.start(roads());
    auto& m=diary.roads();
    if (n=="partial" || n=="jump" || n=="others" || n=="wet" || n=="two" || n=="leg") {
        World w;
        w.step(gas);
        diary.sample(1,w.d,w.t.state(),&w.weather.frame());
        m.observe(1,{48,0,0}); m.observe(9,{51,0,0});
        if (n=="partial") return m.memory().visits.size()==2 && !m.visible(2);
        if (n=="wet") {
            w.step(gas);
            auto dry=w.weather.frame(); dry.shelter=true;
            diary.sample(2,w.d,w.t.state(),&dry);
            return diary.dark_rain()==1 && !diary.entries().back().value;
        }
        if (n=="leg" || n=="two") {
            World next;
            next.step(gas);
            diary.sample(2,next.d,next.t.state(),nullptr);
            return n=="two" ? diary.pager().time()==2 && diary.entries().back().key=="loaded" :
                m.memory().visits.count(9) && !m.memory().visits.count(1);
        }
        RoadReply move;
        move.moved=true;
        diary.command(1,move);
        m.observe(1,{315,0,0});
        return n=="jump" ? !m.visible(2) : m.memory().visits.count(9)==1;
    }
    RoadReply reply;
    reply.key=RadioKey::confirm;
    reply.result=n=="funds" ? "funds" : n=="lost" ? "lost" : "refused";
    reply.quote=47000000;
    if (n=="paid") {reply.result="ok"; reply.debit=reply.quote;}
    diary.command(1,reply);
    if (n=="funds") return diary.entries().back().value==reply.quote && diary.pager().current()->key=="cb_funds";
    if (n=="lost") return diary.pager().current()->key=="cb_lost";
    if (n=="paid") return diary.entries().back().key=="cb_cost" && diary.entries().back().value==reply.debit;
    for (unsigned i=1;i<=RoadDiary::limit;++i) diary.command(i+1,reply);
    if (n=="cap") return diary.entries().size()==RoadDiary::limit && diary.missed()==1;
    if (n=="retain") return diary.entries().front().tick==2 && diary.entries().back().tick==RoadDiary::limit+1;
    if (n=="queue") return diary.pager().history().size()==presentation::Pager::capacity && diary.pager().dropped()>0;
    if (n=="reset") { diary.start(roads()); return !diary.missed() && diary.entries().empty() && !diary.pager().time();}
    return false;
}

bool run(Name n) {
    const auto del=n.find('.');
    if (del==Name::npos) return false;
    const auto group=n.substr(0,del),check=n.substr(del+1);
    if (group=="via" || group=="normal") return trip_check(check,group=="via");
    if (group=="compare") return compare(check);
    if (group=="police") return conflict(check);
    if (group=="exact") return end(check,FinishCase::exact);
    if (group=="late") return end(check,FinishCase::late);
    if (group=="cancel") return end(check,FinishCase::cancel);
    if (group=="panel") return overlay(check);
    if (group=="memory") return memory(check);
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==2 && Name(argv[1])=="--show") {
        journey(true).print(); journey(false).print();
        for (auto mode:{FinishCase::now,FinishCase::second,FinishCase::exact,FinishCase::late,FinishCase::cancel}) outcome(mode).print();
        return 0;
    }
    return atomic_main(argc,argv,run);
}
