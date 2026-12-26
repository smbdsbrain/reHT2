#include "loaded_stand.hpp"
#include <reht2/session/player.hpp>
#include <reht2/session/detail/record.hpp>

namespace {
using namespace reht2;
using namespace loaded_stand;
using Name=std::string_view;
using A=DepotAction;
using K=DriveKey;

bool input(Name n) {
    if (n=="key") return parse_player("B\r")->action==A::parking && parse_player("B")->ticks==1;
    if (n=="repeat") return !parse_player("BB") && !parse_player("B B");
    if (n=="count") return !parse_player("3 B Centre") && !parse_player("B 3");
    if (n=="output") return player_line({1,A::parking})=="B";
    if (n=="normal") return player_line(*parse_player("T"))=="T" && player_line(*parse_player("X"))=="X";
    Player p;
    p.press(CabKey::parking);
    if (n=="pause") { p.press(CabKey::pause); p.press(CabKey::parking); return p.parked() && p.paused(); }
    if (n=="locked") { p.press(CabKey::restart); p.press(CabKey::parking); return p.parked() && p.confirming(); }
    if (n=="focus") { p.focus(false); p.press(CabKey::parking); return p.parked() && p.suspended(); }
    if (n=="reset") { p.reset(); return !p.parked(); }
    p.press(CabKey::parking,true);
    if (n=="press") { CHECK(p.parked()); p.press(CabKey::parking); return !p.parked(); }
    const auto keys=p.apply({{Selector::reverse,1000,0},-300,true});
    if (n=="reverse") return keys.pedals.selector==Selector::reverse && keys.steer==-300 && keys.horn;
    return n=="physical" && keys.pedals.brake==1000 && !keys.pedals.throttle;
}

void advance(Delivery& d,unsigned ticks,K pedal=K::up) {
    for (unsigned i=0;i<ticks;++i) {
        d.step(A::none,pedal);
        CHECK(!d.finished());
    }
}

bool cab(Name n) {
    Rig rig;
    if (n=="loss") {
        auto trailer=rig.pair();
        TruckPose cab{};
        double speed=0;
        CHECK(trailer.step(cab,speed,15,0,nullptr,.79));
        return trailer.last()==HitchResult::broken && trailer.indicator(15)==2 &&
            !trailer.indicator(16+HitchLimits::lamp_ms*hz/1000);
    }
    const auto waiting=n=="ready" || n=="trigger" || n=="empty";
    auto d=rig.start(waiting);
    auto h=[&] {return dashboard(d);};
    auto key=[&](A a) {d.step(a,K::release);CHECK(!d.finished());};
    if (n=="ready") return !h().parking_brake && h().hitch==0u && !d.carrying();
    if (waiting) {
        key(A::parking);
        if (n=="empty") return d.waiting_for_tractor() && h().parking_brake && h().hitch==0u;
        advance(d,120);
        key(A::hitch);
        return n=="trigger" && d.state().tick==122 && h().parking_brake && h().hitch==1u &&
            d.manifest()->cargo().front().accepted==122;
    }
    key(A::load);
    if (n=="loaded") return !h().parking_brake && h().hitch==1u && h().order;
    if (n=="service") { advance(d,50,K::down); return !h().parking_brake && !d.reversing(); }
    if (n=="stop") {
        advance(d,250);
        CHECK(d.state().drive.speed_m_s>0);
        const auto at=d.state().cab.x;
        key(A::parking);
        advance(d,500);
        return h().parking_brake && h().hitch==1u && !d.state().drive.speed_m_s && d.state().cab.x>at;
    }
    const auto left=h().order->left_ticks;
    const auto deadline=d.deadline();
    key(A::parking);
    if (n=="attached") return h().parking_brake && h().hitch==1u && d.state().cargo==10625;
    if (n=="held" || n=="backward" || n=="wear") {
        if (n=="backward") key(A::reverse);
        const auto at=d.state().cab.x;
        advance(d,360);
        if (n=="held") return !d.state().drive.speed_m_s && d.state().cab.x==at && d.state().tick==362;
        if (n=="wear") return d.integrity()==1. && !d.train()->contacts() && !d.train()->speed();
        CHECK(d.reversing() && d.state().cab.x==at);
        key(A::parking);
        advance(d,240);
        return d.state().drive.speed_m_s<0 && !h().parking_brake && h().hitch==1u;
    }
    key(A::hitch);
    if (n=="together") return h().parking_brake && h().hitch==2u && !h().order && !d.carrying();
    if (n=="loose") {
        key(A::parking);
        return !h().parking_brake && h().hitch==2u && !d.train()->attached();
    }
    if (n=="lamp" || n=="edge" || n=="clear") {
        advance(d,HitchLimits::lamp_ms*hz/1000-1);
        if (n=="lamp") return h().hitch==2u && h().parking_brake;
        advance(d,1);
        if (n=="edge") return h().hitch==2u && h().parking_brake;
        advance(d,1);
        return h().hitch==0u && h().parking_brake;
    }
    key(A::hitch);
    if (n=="recouple") return h().hitch==1u && h().parking_brake && h().order && d.state().cargo==10625;
    if (n=="deadline") return d.deadline()==deadline && h().order->left_ticks+3==left;
    key(A::parking);
    if (n=="release") return !h().parking_brake && h().hitch==1u && d.events().back().name=="parking_off";
    advance(d,180);
    return n=="drive" && d.state().drive.speed_m_s>0 && d.state().cab.x>0;
}

bool tape(Name n) {
    Rig rig;
    const bool trailer=n!="truck";
    const bool pickup=n=="first";
    auto start=[&] {return rig.start(pickup,0,90,trailer);};
    auto d=start();
    auto journal=FreightJournal::begin(d).value();
    auto press=[&](A a,K k=K::release){
        CHECK(journal.append(a,k,Turn::centre));
        d.step(a,k);
        CHECK(!d.finished());
    };
    if (!pickup) press(A::load);
    if (n=="old" || n=="version") press(A::reverse);
    else press(A::parking);
    if (n=="repeat" || n=="off") press(A::parking);
    if (n=="gear") press(A::reverse);
    if (n=="badge" || pickup) press(A::hitch);
    for (unsigned i=0;i<180;++i) press(A::none,K::up);
    auto bytes=journal.save(d);
    CHECK(bytes.size()>=44);
    const auto file=FreightJournal::read({bytes.data(),bytes.size()});
    CHECK(file && file->matches(d));
    if (n=="old") return bytes[4]==1 && file->commands()[1].action==A::reverse;
    if (n=="train") return bytes[3]=='T' && bytes[4]==2 && file->commands()[1].action==A::parking;
    if (n=="truck") return bytes[3]=='J' && bytes[4]==2 && d.parking_brake() && !dashboard(d).hitch;
    if (n=="start") return !file->starts(rig.start(true));
    if (n=="repeat") return file->commands()[1].ticks==2 && !d.parking_brake();
    if (n=="corrupt") { bytes[31]^=4; return !valid_freight_save({bytes.data(),bytes.size()}); }
    if (n=="trailing") { bytes.push_back(0); return !valid_freight_save({bytes.data(),bytes.size()}); }
    if (n=="version") bytes[4]=2; // v1 input disguised as v2
    else if (n=="bad") bytes[4]=1;
    else if (n=="unknown") bytes[4]=3;
    else if (n=="pedal") bytes[34]|=64;
    else if (n=="turn") bytes[35]|=1;
    else if (n=="reserved") bytes[35]|=16;
    else if (n=="mixed") bytes[34]|=16;
    else {
        auto e=start();
        CHECK(file->starts(e));
        for (auto k:file->commands()) for (unsigned i=0;i<k.ticks;++i) e.step(k.action,k.pedal,k.turn);
        CHECK(file->matches(e) && file->save(e)==bytes);
        if (n=="reload") return dashboard(e).parking_brake && dashboard(e).hitch==1u;
        if (n=="first") return e.carrying() && e.parking_brake() && e.manifest()->cargo().front().accepted==2;
        if (n=="speed") { advance(e,60); return !e.state().drive.speed_m_s; }
        if (n=="off") return !e.parking_brake() && bytes[4]==2 && e.state().drive.speed_m_s>0;
        if (n=="badge") return dashboard(e).hitch==2u && e.parking_brake();
        return n=="gear" && e.reversing() && e.parking_brake();
    }
    const auto sum=session::detail::checksum({bytes.data(),bytes.size()-4});
    for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=static_cast<std::uint8_t>(sum>>(8*i));
    return !valid_freight_save({bytes.data(),bytes.size()});
}

bool run(Name id) {
    const auto p=id.find('_');
    const auto name=id.substr(p+1);
    return id.substr(0,p)=="input" ? input(name) : id.substr(0,p)=="tape" ? tape(name) : cab(name);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,run); }
