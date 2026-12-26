#include "service_stand.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/depot.hpp>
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
using Name=std::string_view;
using R=DepotResult;
using A=DepotAction;
using K=DriveKey;
using O=Outcome;
constexpr Location dock{12,0,0};
constexpr TruckPose near_bay{50},far_bay{100};
constexpr auto million=1000000.;
bool close_to(double a,double b) { return std::abs(a-b)<1e-8; }
std::int64_t micro(double v) { return std::llround(v*million); }
std::vector<Product> items() {
    return {{"ORE",0,Body::truck,10,.001,100,.8,.75},
            {"BOX",1,Body::truck,.1,1,25,.5,.5}};
}

// A 100 m lane with two loading points. Position a second receiver
// independently of the first contract. No changes to the driver's pose.
struct Lane {
    VehicleSpec v=service_stand::truck();
    DepotMap map;
    unsigned first=0,second=0,seed=0;
    std::optional<DepotBoard> b;
    Lane(bool joint=false,double one=90,double two=90,std::uint64_t time=0,
         std::uint64_t profile=77):Lane(items(),0,1,service_stand::truck(),joint,one,two,time,profile) {}
    Lane(const std::vector<Product>& goods,unsigned i,unsigned j,VehicleSpec truck,
         bool joint=false,double one=90,double two=90,std::uint64_t time=0,std::uint64_t profile=77)
        :v(std::move(truck)) {
        Supply s;
        for (auto& town:s) town={i};
        s[1]={j};
        for (;seed<256;++seed) {
            b=DepotBoard::create(goods,s,seed,0,profile);
            CHECK(b && b->advance(time));
            const auto* p=b->lookup(1,v.body);
            const auto* q=b->lookup(101,v.body);
            CHECK(p && q);
            first=p->target;
            second=q->target;
            if ((first==second)==joint) break;
        }
        CHECK(seed<256);
        auto add=[&](unsigned code,double x) {
            map.sites.push_back({17,code,{{x,0,0},1,0,3,3,2,code},0,true});
        };
        add(1,0); add(101,12); add(2,25);
        if (!joint) add(100*second,50);
        for (unsigned town=0;town<freight_towns;++town)
            if (town!=first && town!=second) add(town*100,200+10*town);
        add(100*first,100);
        for (auto& town:map.metres) for (auto& row:town) row.fill(100);
        map.metres[0][0].fill(one*10);
        map.metres[1][0].fill(two*10);
        map.metres[1][1].fill(200);
        CHECK(b->take(map,v,1,b->lookup(1,v.body)->ticket).result==R::loaded);
    }
    Manifest book() const {
        auto m=Manifest::start(*b,map,v,{});
        CHECK(m);
        return std::move(*m);
    }
    Manifest pair(unsigned tick=10) const {
        auto m=book();
        CHECK(m.advance(tick) && m.pickup(dock)==R::loaded && m.cargo().size()==2);
        return m;
    }
    Delivery start(bool race=false) const {
        Order o;
        o.seed=seed; o.from="0001"; o.to=depot_code(100*first);
        const auto& g=b->cargo().front().post.goods;
        o.bill=Waybill{g.label(),v.slot,0,1000000000,40000000000ull,0,0,g};
        Itinerary r;
        r.from=o.from; r.to=o.to;
        r.marks={{{0,0,0},0},{{100,0,0},100000}};
        r.legs={{"lane",100000,false}};
        r.pricing=map.leg(1,first);
        r.receiver=map.sites.back().area;
        auto created=Delivery::create(o,r,v);
        CHECK(created.index()==0);
        auto d=std::get<Delivery>(std::move(created));
        CHECK(d.enable_manifest(*b,map));
        if (race) CHECK(d.enable_race({},{}));
        return d;
    }
};

bool loading(Name n) {
    Lane lane;
    auto m=lane.book();
    if (n=="initial") CHECK(m.now()==0 && m.cargo().size()==1 && m.kilograms()==850 && !m.received());
    else if (n=="missing_destination") {
        lane.map.sites.pop_back();
        CHECK(!Manifest::start(*lane.b,lane.map,lane.v,{}));
    } else if (n=="secondary_unreachable") {
        lane.map.sites[3].has_way=false;
        CHECK(lane.book().pickup(dock)==R::unreachable);
    } else if (n=="copy_lifetime") {
        auto saved=m;
        m=Lane(true).book();
        CHECK(saved.receive(far_bay,far_bay,false)==1 && saved.received()==850 && m.cargo().size()==1);
    } else if (n=="wrong_start") CHECK(!Manifest::start(*lane.b,lane.map,lane.v,dock));
    else if (n=="wrong_vehicle") {
        ++lane.v.slot;
        CHECK(!Manifest::start(*lane.b,lane.map,lane.v,{}));
    } else if (n=="changed_price") {
        lane.map.metres[0][1].fill(210);
        CHECK(!Manifest::start(*lane.b,lane.map,lane.v,{}));
    } else if (n=="changed_time") {
        lane.map.metres[0][0].fill(210);
        CHECK(!Manifest::start(*lane.b,lane.map,lane.v,{}));
    } else if (n=="late_activation") {
        CHECK(lane.b->advance(1) && !Manifest::start(*lane.b,lane.map,lane.v,{}));
    } else if (n=="wrong_height") CHECK(m.pickup({12,0,2.1})==R::wrong_gate);
    else if (n=="receiver_pickup") CHECK(m.pickup({100,0,0})==R::wrong_gate);
    else if (n=="absent_bay") CHECK(m.pickup({160,0,0})==R::wrong_gate);
    else if (n=="duplicate") CHECK(m.pickup({})==R::busy && m.cargo().size()==1);
    else if (n=="stale") CHECK(m.pickup(dock,999)==R::stale && m.cargo().size()==1);
    else if (n=="overweight") CHECK(m.pickup({25,0,0})==R::full && m.kilograms()==850);
    else if (n=="disconnected") {
        lane.map.metres[1][1].fill(0);
        CHECK(lane.book().pickup(dock)==R::unreachable);
    } else if (n=="second_ticket") {
        const auto t=m.board().lookup(101,lane.v.body)->ticket;
        CHECK(m.pickup(dock,t)==R::loaded && m.cargo().back().post.ticket==t && m.pickup(dock,t)==R::busy);
    } else if (n=="only_two") {
        CHECK(m.pickup(dock)==R::loaded && m.pickup({25,0,0})==R::full && m.cargo().size()==2);
    } else if (n=="old_damage") {
        CHECK(m.impact(20) && m.pickup(dock)==R::loaded && close_to(m.cargo()[0].integrity,.9)
              && m.cargo()[1].integrity==1);
    } else return false;
    return true;
}

bool contracts(Name n) {
    const bool joint=n=="joint" || n=="joint_round" || n=="joint_damage" || n=="joint_late";
    Lane lane(joint);
    auto m=lane.pair();
    const auto a=m.cargo()[0].terms.lot,b=m.cargo()[1].terms.lot;
    const auto rate=a.rate+b.rate,value=a.full_value+b.full_value;
    const auto pay=[&](TruckPose p,bool behind=false) { return m.receive(p,p,behind); };
    if (n=="both_limits") CHECK(close_to(m.load().kg,850.85) && close_to(m.load().m3,8.585) && m.kilograms()==851);
    else if (n=="unshrunk") CHECK(close_to(a.quantity,85) && close_to(b.quantity,8.5));
    else if (n=="own_distances") CHECK(close_to(b.rate,3*(.115*200+.7*b.full_value/10)));
    else if (n=="clock_shift") CHECK(m.deadline(m.cargo()[0])==90*hz && m.deadline(m.cargo()[1])==90*hz+10);
    else if (n=="world_origin") {
        m=Lane(false,90,90,12345).pair();
        CHECK(m.origin()==12345 && m.cargo()[1].accepted==12355 && m.deadline(m.cargo()[1])==90*hz+10);
    } else if (n=="monotone") CHECK(!m.advance(9) && m.now()==10 && m.advance(10));
    else if (n=="repost") {
        m=Lane(false,800,800).pair();
        const auto ticket=m.cargo()[0].post.ticket;
        CHECK(m.advance(501*hz) && m.board().lookup(1,lane.v.body)->ticket!=ticket
              && m.cargo().size()==2 && m.cargo()[0].post.ticket==ticket);
    } else if (n=="deadline_equal") CHECK(m.advance(90*hz) && pay(far_bay)==1 && m.receipts()[0].outcome==O::delivered);
    else if (n=="expire_one") CHECK(m.advance(90*hz+1) && m.cargo().size()==1 && m.cargo()[0].post.code==101
              && m.posted()==-micro(a.full_value) && m.receipts()[0].tick==90*hz+1);
    else if (n=="expire_two") CHECK(m.advance(90*hz+11) && m.cargo().empty() && m.posted()==-micro(a.full_value)-micro(b.full_value)
              && m.receipts().size()==2 && m.receipts()[1].outcome==O::expired);
    else if (n=="deadline_skip") {
        m=Lane(false,90,10).pair();
        auto steps=m;
        CHECK(m.advance(12000));
        for (unsigned tick=11;tick<=12000;++tick) CHECK(steps.advance(tick));
        CHECK(m.posted()==steps.posted() && m.receipts().size()==2 && m.receipts()[0].tick==1211 &&
              m.receipts()[1].tick==10801 && m.receipts()[0].card.post.code==101);
        for (unsigned i=0;i<2;++i) CHECK(m.receipts()[i].amount_micro==steps.receipts()[i].amount_micro &&
                                        m.receipts()[i].tick==steps.receipts()[i].tick);
    } else if (n=="deadline_tie") {
        m=lane.pair(0);
        CHECK(m.advance(12000) && m.posted()==-micro(value) && m.receipts().size()==2 &&
              m.receipts()[0].tick==10801 && m.receipts()[1].tick==10801);
    }
    else if (n=="shorter_second") {
        m=Lane(false,90,10).pair();
        CHECK(m.advance(1211) && m.cargo().size()==1 && m.cargo()[0].post.code==1 && m.posted()==-micro(b.full_value));
    } else if (n=="late_after_hit") CHECK(m.impact(20) && m.advance(90*hz+1) && m.posted()==-micro(a.full_value));
    else if (n=="late_then_paid") CHECK(m.advance(90*hz+1) && pay(near_bay)==1 && m.posted()==micro(1.5*b.rate)-micro(a.full_value));
    else if (n=="tiny_impact") CHECK(!m.impact(2) && !m.impact(NAN) && !m.impact(-4) && !m.outstanding(false).damage);
    else if (n=="different_resistance") CHECK(m.impact(20) && close_to(m.cargo()[0].integrity,.9) && close_to(m.cargo()[1].integrity,.8));
    else if (n=="compound") CHECK(m.impact(20) && m.impact(20) && close_to(m.cargo()[0].integrity,.81) && close_to(m.cargo()[1].integrity,.64));
    else if (n=="lost_one") CHECK(m.impact(100) && m.cargo().size()==1 && m.cargo()[0].post.code==1
                && m.receipts()[0].outcome==O::lost && m.posted()==-micro(b.full_value));
    else if (n=="lost_near_zero") CHECK(m.impact(199) && m.cargo().empty() && m.posted()==-micro(a.full_value*.995+b.full_value));
    else if (n=="lost_final") CHECK(m.impact(200) && !m.impact(20) && !m.cancel() && !pay(near_bay) && m.posted()==-micro(value));
    else if (n=="estimate") CHECK(close_to(m.outstanding(false).net(),1.5*rate) && close_to(m.outstanding(true).net(),rate));
    else if (n=="estimate_damage") CHECK(m.impact(20) && close_to(m.outstanding(false).damage,a.full_value*.1+b.full_value*.2));
    else if (n=="all_forfeit") CHECK(m.cancel()==2 && m.cargo().empty() && m.posted()==-micro(value) && !m.received());
    else if (n=="forfeit_twice") CHECK(m.cancel()==2 && !m.cancel() && m.receipts().size()==2 && m.posted()==-micro(value));
    else if (n=="forfeit_damage") CHECK(m.impact(20) && m.cancel()==2 && close_to(m.settled().damage,value) && !m.settled().gross);
    else if (n=="crossing") CHECK(m.receive({40},{60},false)==1 && m.receipts()[0].card.post.code==101 && m.received()==1);
    else if (n=="vertical_miss") CHECK(!m.receive({40,0,3},{60,0,3},false) && !m.posted());
    else if (n=="loading_only") CHECK(!pay({12}) && m.receipts().empty());
    else if (n=="joint") CHECK(pay(far_bay)==2 && m.receipts().size()==2 && m.received()==851 && m.cargo().empty());
    else if (n=="joint_round") CHECK(pay(far_bay)==2 && m.posted()==micro(1.5*rate) && m.posted()==m.receipts()[0].amount_micro+m.receipts()[1].amount_micro);
    else if (n=="joint_damage") CHECK(m.impact(20) && pay(far_bay)==2 && m.posted()==micro(1.5*rate-.1*a.full_value-.2*b.full_value));
    else if (n=="joint_late") CHECK(pay(far_bay,true)==2 && m.posted()==micro(rate) && !m.receipts()[0].premium && !m.receipts()[1].premium);
    else if (n=="first_early") CHECK(pay(far_bay)==1 && m.received()==850 && m.kilograms()==1 && m.cargo()[0].post.code==101);
    else if (n=="no_double") CHECK(pay(near_bay)==1 && !pay(near_bay) && m.posted()==micro(1.5*b.rate));
    else if (n=="mixed_finish") CHECK(pay(near_bay)==1 && pay(far_bay,true)==1 && m.received()==851 && m.posted()==micro(1.5*b.rate)+micro(a.rate));
    else if (n=="partial_hit") CHECK(pay(near_bay)==1 && m.impact(20) && pay(far_bay)==1 && close_to(m.settled().damage,a.full_value*.1));
    else if (n=="partial_cancel") CHECK(pay(near_bay)==1 && m.cancel()==1 && m.posted()==micro(1.5*b.rate)-micro(a.full_value) && m.received()==1);
    else if (n=="partial_expire") CHECK(pay(near_bay)==1 && m.advance(90*hz+1) && m.received()==1 && m.receipts()[1].outcome==O::expired);
    else return false;
    return true;
}

struct Player {
    Delivery d;
    FreightJournal journal;
    explicit Player(const Lane& lane,bool race=false):d(lane.start(race)),journal(*FreightJournal::begin(d)) {}
    void tick(A action=A::none,K command=K::release,Turn turn=Turn::centre) {
        CHECK(!d.finished() && journal.append(action,command,turn));
        d.step(action,command,turn);
    }
    void drive(double x) {
        while (!d.finished() && d.state().cab.x<x && d.state().tick<5000) tick(A::none,K::up);
        CHECK(!d.finished() && d.state().cab.x>=x);
    }
    void pickup() {
        tick(A::load);
        CHECK(d.state().cargo==850);
        drive(10);
        tick(A::load);
        CHECK(d.state().cargo==851 && d.events().back().name=="loaded_more");
    }
    void finish() {
        while (!d.finished() && d.state().tick<5000) tick(A::none,K::up);
        CHECK(d.success());
    }
    void restore(const FreightJournal& file) {
        CHECK(file.starts(d));
        for (const auto& c:file.commands()) for (unsigned j=0;j<c.ticks;++j) tick(c.action,c.pedal,c.turn);
        CHECK(file.matches(d));
    }
};

bool driving(Name n) {
    if (n.substr(0,5)!="play_") return false;
    Lane lane(n=="play_joint");
    Player p(lane,n=="play_solo");
    auto& d=p.d;
    auto& m=*d.manifest();
    if (n=="play_prestart") {
        d.step(A::none,K::up);
        CHECK(!d.state().tick && d.state().phase==Phase::offered && !d.state().cargo && !m.now() && d.mass_kg()==lane.v.mass_kg);
        return true;
    }
    if (n=="play_duplicate") {
        p.tick(A::load); p.tick(A::load);
        CHECK(d.state().cargo==850 && d.events().back().name=="loaded");
        return true;
    }
    if (n=="play_speed") {
        p.tick(A::load); p.drive(10);
        const auto v=d.state().drive.speed_m_s;
        const auto x=d.state().cab.x;
        p.tick(A::load);
        CHECK(v>0 && d.state().cab.x>x && std::abs(d.state().drive.speed_m_s-v)<1);
        return true;
    }
    p.pickup();
    const auto a=m.cargo()[0].terms.lot,b=m.cargo()[1].terms.lot;
    if (n=="play_clock") CHECK(m.now()==d.state().tick && m.cargo()[1].accepted==d.state().tick);
    else if (n=="play_mass") CHECK(d.mass_kg()==lane.v.mass_kg+851);
    else if (n=="play_overload") {
        p.drive(24); p.tick(A::load);
        CHECK(d.events().back().name=="not_enough_space" && d.state().cargo==851);
    } else if (n=="play_drop") {
        d.step(A::drop);
        CHECK(d.finished() && !d.success() && !d.state().cargo && m.receipts().size()==2 &&
              d.transaction_micro()==-micro(a.full_value+b.full_value) && d.mass_kg()==lane.v.mass_kg);
    } else if (n=="play_impact") {
        CHECK(d.impact(100) && !d.finished() && d.state().cargo==850 && m.receipts().size()==1);
        p.finish();
        CHECK(d.state().received==850 && d.transaction_micro()==micro(1.5*a.rate-.5*a.full_value)-micro(b.full_value));
    } else if (n=="play_destroy") CHECK(d.impact(200) && d.finished() && !d.state().cargo && m.receipts().size()==2);
    else if (n=="play_partial") {
        p.drive(51);
        CHECK(d.state().received==1 && d.state().cargo==850 && !d.finished() && d.mass_kg()==lane.v.mass_kg+850 &&
              d.transaction_micro()==micro(1.5*b.rate) && d.events().back().name=="partial_payment");
    } else if (n=="play_partial_drop") {
        p.drive(51); d.step(A::drop);
        CHECK(d.state().received==1 && d.finished() && !d.success() && d.transaction_micro()==micro(1.5*b.rate)-micro(a.full_value));
    } else if (n=="play_rank_change") {
        p.drive(51); CHECK(d.rival_arrived()); p.finish();
        CHECK(m.receipts()[0].premium && !m.receipts()[1].premium && d.transaction_micro()==micro(1.5*b.rate)+micro(a.rate));
    } else if (n=="play_joint") {
        p.finish();
        CHECK(d.state().received==851 && d.transaction_micro()==micro(1.5*(a.rate+b.rate)) && m.receipts()[0].tick==m.receipts()[1].tick);
    } else if (n=="play_solo") {
        p.finish();
        CHECK(d.race()->tick()==d.state().tick && d.state().received==851 && m.receipts().size()==2);
    } else if (n=="play_expire") {
        Player q(Lane(false,10,90),true);
        q.pickup();
        while (q.d.state().tick<=1200) q.tick();
        CHECK(!q.d.finished() && q.d.state().cargo==1 && q.d.manifest()->receipts()[0].outcome==O::expired);
    } else if (n=="play_paid_once") {
        p.finish();
        const auto amount=d.transaction_micro();
        d.step(A::load); d.step(A::drop);
        CHECK(amount==micro(1.5*a.rate)+micro(1.5*b.rate) && d.transaction_micro()==amount && m.receipts().size()==2);
    } else return false;
    return true;
}

bool journal_case(Name n) {
    if (n.substr(0,5)!="save_") return false;
    Lane lane;
    Player p(lane);
    auto& j=p.journal;
    if (n=="save_empty") return !j.append(A::none,K::up,Turn::centre) && j.save(p.d).empty();
    if (n=="save_legacy") return !FreightJournal::begin(service_stand::trip());
    if (n=="save_command") return !j.append(A::load,K::up,Turn::centre) && !j.append(A::load,K::release,Turn::left);
    p.pickup();
    if (n=="save_partial") p.drive(51);
    if (n=="save_turn") {
        p.tick(A::none,K::kickdown,Turn::right);
        p.tick(A::none,K::down,Turn::left);
    }
    auto data=j.save(p.d);
    auto decode=[&] { return FreightJournal::read({data.data(),data.size()}); };
    const auto f=decode();
    CHECK(f && f->ticks()==p.d.state().tick && f->matches(p.d));
    if (n=="save_pair" || n=="save_partial" || n=="save_turn") {
        Player q(lane);
        q.restore(*f);
        CHECK(q.journal.save(q.d)==data && q.d.state().received==p.d.state().received);
        q.finish(); p.finish();
        CHECK(q.d.state().tick==p.d.state().tick && q.d.transaction_micro()==p.d.transaction_micro());
    } else if (n=="save_rle") CHECK(data.size()==44 && f->commands().size()==3 && f->commands()[1].ticks==f->ticks()-2);
    else if (n=="save_tick_mismatch") {
        p.d.step(A::none,K::down);
        CHECK(j.save(p.d).empty() && !f->matches(p.d));
    } else if (n=="save_wrong_world") CHECK(!f->starts(Lane(false,90,90,1).start()));
    else if (n=="save_wrong_table") CHECK(!f->starts(Lane(false,90,90,0,42).start()));
    else if (n=="save_wrong_race") CHECK(!f->starts(lane.start(true)));
    else if (n=="save_changed_state") CHECK(p.d.impact(20) && !f->matches(p.d));
    else if (n=="save_finished") {
        p.finish();
        CHECK(j.save(p.d).empty() && !FreightJournal::begin(p.d));
    } else if (n=="save_truncated") {
        for (std::size_t k=0;k<data.size();++k) CHECK(!valid_freight_save({data.data(),k}));
    } else if (n=="save_extended") {
        data.push_back(0);
        CHECK(!decode());
    } else if (n=="save_checksum") {
        for (auto& byte:data) { byte^=1; CHECK(!decode()); byte^=1; }
    } else {
        auto word=[&](unsigned i,std::uint32_t val) {
            for (unsigned k=0;k<4;++k,val>>=8) data[4*i+k]=static_cast<std::uint8_t>(val);
        };
        if (n=="save_version") word(1,2);
        else if (n=="save_frequency") word(2,60);
        else if (n=="save_size") word(6,99999999);
        else if (n=="save_total") word(5,f->ticks()+1);
        else if (n=="save_overflow") word(5,hz*max_seconds+1);
        else if (n=="save_no_first") word(7,1);
        else if (n=="save_poison_turn") word(8,0xff000000u+f->ticks()-2);
        else if (n=="save_cancel") word(9,(2<<20)+1);
        else if (n=="save_zero") word(8,0);
        else if (n=="save_split") word(9,(1<<22)+1);
        else return false;
        word(10,session::detail::checksum({data.data(),data.size()-4}));
        CHECK(!decode());
    }
    return true;
}


unsigned local_pair(const std::vector<Product>& goods,const Supply& stock,const DepotMap& map,
                    const VehicleSpec& v,unsigned a,unsigned b) {
    auto at=[&](unsigned gate) {
        for (const auto& site:map.sites)
            if (site.action==17 && site.has_way && site.code==gate) return site.area.centre;
        CHECK(false);
        return Location{};
    };
    unsigned towns=0;
    for (unsigned town=0;town<stock.size();++town) {
        const auto& ids=stock[town];
        if (!std::count(ids.begin(),ids.end(),a) || !std::count(ids.begin(),ids.end(),b)) continue;
        for (unsigned seed=0;seed<256;++seed) {
            auto board=DepotBoard::create(goods,stock,seed);
            CHECK(board);
            unsigned one=0,two=0;
            for (unsigned k=town*100+1;k<=town*100+4;++k) if (const auto* row=board->lookup(k,v.body)) {
                if (row->goods.id==a) one=k;
                if (row->goods.id==b) two=k;
            }
            if (!one || !two) continue;
            CHECK(board->take_at(map,at(one),v,one,board->lookup(one,v.body)->ticket).result==R::loaded);
            auto m=Manifest::start(std::move(*board),map,v,at(one));
            CHECK(m && m->advance(480) && m->pickup(at(two))==R::loaded);
            CHECK(m->cargo().front().post.goods.id==a && m->cargo().back().post.goods.id==b);
            for (unsigned count=0;count<2 && !m->cargo().empty();++count) {
                const auto p=at(100*m->cargo().back().post.target);
                const TruckPose cab{p[0],p[1],p[2]};
                CHECK(m->advance(600+count) && m->receive(cab,cab,false));
            }
            CHECK(m->receipts().size()==2 && m->cargo().empty() && m->posted()>0);
            towns|=1u<<town;
            break;
        }
    }
    return towns;
}

// Exhaust ordinary product pairs outside CTest. Only identifiers and
// quantised simulation results leave the process.
int pairs(const char* root,const char* path,const char* supply) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto catalog=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto map=std::get<DepotMap>(assets::depot_map(dir,catalog));
    const auto& vehicles=catalog.vehicles;
    const auto bytes=adapters::read_file(std::filesystem::u8path(path),formats::goods_limit);
    const auto goods=std::get<std::vector<Product>>(assets::load_goods(path,{bytes.data(),bytes.size()}));
    const auto bin=adapters::read_file(std::filesystem::u8path(supply),formats::supply_limit);
    const auto table=std::get<formats::SupplyTable>(formats::supply_table(supply,{bin.data(),bin.size()}));
    std::set<unsigned> ids;
    for (const auto& town:table.stock) ids.insert(town.begin(),town.end());
    unsigned checked=0,eligible=0;
    for (const auto& v:vehicles) if (v.slot<26) {
        for (auto i:ids) for (auto j:ids) if (i<j) {
            ++checked;
            auto a=offer(v,goods.at(i),100),b=offer(v,goods.at(j),200);
            if (!a || !b) continue;
            const auto fits=a->kg+b->kg<=v.capacity.kg && a->m3+b->m3<=v.capacity.m3;
            if (!fits) continue;
            ++eligible;
            auto m=Lane(goods,i,j,v).pair();
            auto reverse=Lane(goods,j,i,v).pair();
            CHECK(reverse.kilograms()==m.kilograms() && close_to(m.load().m3,reverse.load().m3));
            const auto kg=std::llround(m.load().kg*1000),litres=std::llround(m.load().m3*1000);
            m.impact(20);
            CHECK(m.cargo().size()==2);
            const auto intact_a=micro(m.cargo()[0].integrity),intact_b=micro(m.cargo()[1].integrity);
            CHECK(m.advance(20) && m.receive({40},{60},false)==1 && m.advance(30) && m.receive({90},{110},true)==1);
            CHECK(m.cargo().empty() && m.received()==reverse.kilograms() && m.receipts().size()==2);
            CHECK(m.receipts()[0].card.post.goods.id==j && m.receipts()[1].card.post.goods.id==i);
            CHECK(m.posted()==m.receipts()[0].amount_micro+m.receipts()[1].amount_micro);
            CHECK(reverse.cancel()==2);
            std::cout<<v.slot<<' '<<i<<' '<<j<<' '<<kg<<' '<<litres<<' '<<intact_a<<' '<<intact_b
                     <<' '<<m.receipts()[0].amount_micro<<' '<<m.receipts()[1].amount_micro<<' '<<reverse.posted()
                     <<' '<<local_pair(goods,table.stock,map,v,i,j)<<'\n';
        }
    }
    std::cout<<"checked "<<checked<<' '<<eligible<<'\n';
    return 0;
}
bool run(Name n) { return loading(n) || contracts(n) || driving(n) || journal_case(n); }
} // namespace
int main(int argc,char** argv) {
    if (argc==5 && Name{argv[1]}=="--pairs") return pairs(argv[2],argv[3],argv[4]);
    return atomic_main(argc,argv,run);
}
