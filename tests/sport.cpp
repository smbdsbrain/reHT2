#include "atomic.hpp"
#include <reht2/session/sport.hpp>
#include <reht2/session/player.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/presentation/sport.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using namespace session;
using Name=std::string_view;

void need(bool yes) { if (!yes) throw std::runtime_error("fixture setup"); }
std::vector<VehicleSpec> vehicles() {
    auto v=synthetic_vehicle();
    v.body=Body::truck;
    auto t=v; t.trailer_type_raw=1;
    return {v,t};
}
Arena example(Sport type) {
    Arena a; a.sport=type; a.track.direction=1;
    for (unsigned i=0;i<5;++i) {
        const auto x=5.+10*i;
        a.track.gates[i]={"test",{x,0,0},1,0,-x,x,5,4};
    }
    for (unsigned i=0;i<seats;++i) a.track.grid[i].pose.y=-double(i)*14;
    a.boxes={TrialGate{1,3,-4,4},TrialGate{-3,-1,-24,-16},TrialGate{-13,-11,-4,4}};
    a.radius=2.5;
    a.centre={0,0,2.5};
    a.rink={{{{-30,-50,0},{30,-50,0}},50},{{{30,-50,0},{30,50,0}},400},
            {{{30,50,0},{-30,50,0}},200},{{{-30,50,0},{-30,-50,0}},100}};
    return a;
}
struct Match {
    Arena arena=example(Sport::circuit);
    Arena trial=example(Sport::trial);
    Arena ball=example(Sport::ball);
    std::vector<VehicleSpec> v=vehicles();
    Contest game{arena,v,{},123};
    const SportFrame& f=game.frame();
    Entry add(std::string name) { return game.join({name,0,0},123,1); }
    Match() { need(add("Пётр").id==1); }
    void both() { need(add("Kim").id==2); }
    void grid() { both(); need(game.load(1)); }
    void launch() {
        grid();
        need(game.ready(1,1) && game.ready(2,1) && game.start(1));
    }
    void run(unsigned ticks) {
        while (ticks--) need(game.step());
    }
};
bool lobby(Name n) {
    Match m;
    auto& g=m.game;
    auto& f=m.f;
    if (n=="host") return f.count()==1 && g.place(1)==0 && g.place(0)==8;
    if (n=="alone") return !g.load(1) && f.stage==Stage::lobby;
    if (n=="bad_host") return !g.cancel(0) && !g.load(3) && !g.start(0);
    if (n=="mode") return g.configure(1,m.trial,{Sport::trial}) && f.options.sport==Sport::trial && f.round==2;
    if (n=="stale") return g.configure(1,m.ball,{Sport::ball}) && m.add("Max").id && g.load(1) && !g.ready(1,1);
    if (n=="course") return !g.configure(1,m.ball,{Sport::trial});
    if (n=="direction") return !g.configure(1,m.trial,{Sport::trial,2});
    if (n=="traffic") return !g.configure(1,m.arena,{Sport::circuit,1,1,101});
    if (n=="level") return !g.configure(1,m.arena,{Sport::circuit,1,3});
    if (n=="weather") return g.configure(1,m.ball,{Sport::ball,1,2,75,true,true}) && f.options.night &&
                            f.options.wet && f.options.traffic==75 && f.options.difficulty==2;
    if (n=="bad_ip") return g.join({"Max",0,2},122,1).result==Admission::incompatible;
    if (n=="version") return g.join({"Max",0,2},123,2).result==Admission::incompatible;
    if (n=="trailer") return g.join({"Max",1,2},123,1).result==Admission::invalid;
    if (n=="slot") return g.join({"Max",2,2},123,1).result==Admission::invalid;
    if (n=="paint") return g.join({"Max",0,8},123,1).result==Admission::invalid;
    if (n=="palette") return g.join({"Max",0,7},123,1).id==2 && f.cars[1].player.paint==7;
    if (n=="duplicate") return m.add("пЁТР").result==Admission::duplicate && !f.cars[1].id;
    if (n=="ascii") return m.add("Steve").id && m.add("sTEVE").result==Admission::duplicate;
    if (n=="empty") return m.add("").result==Admission::invalid;
    if (n=="space") return !racer_name(" Ник") && !racer_name("Ник ") && racer_name("Ник 2");
    if (n=="utf") return !racer_name("\xd0") && !racer_name("\xc0\x80") && !racer_name("A\x01");
    if (n=="length") return racer_name("Абвгдежзийклмно") && !racer_name("Абвгдежзийклмноп");
    if (n=="punctuation") return racer_name("Игрок_2-A") && !racer_name("Игрок.2") && !racer_name("A/B");
    if (n=="capacity" || n=="ninth") {
        for (unsigned i=2;i<=8;++i) need(m.add(std::to_string(i)).id==i);
        if (n=="ninth") return m.add("9").result==Admission::full && f.count()==8;
        return g.load(1) && f.count()==8;
    }
    m.both();
    if (n=="reuse") return g.leave(2) && m.add("Kim").id==3 && g.place(3)==1 && !g.leave(2);
    if (n=="host_exit") return g.leave(1) && f.stage==Stage::closed && !g.cancel(1);
    if (n=="leave") return !g.leave(100) && g.leave(2) && !g.leave(2);
    if (n=="guest") return !g.configure(2,m.ball,{Sport::ball}) && !g.load(2) && !g.cancel(2);
    if (n=="early") return !g.ready(2,1) && !g.start(1) && !g.step();
    need(g.load(1));
    if (n=="late") return m.add("Too late").result==Admission::closed;
    if (n=="reload") return !g.load(1) && !g.configure(1,m.ball,{Sport::ball});
    if (n=="waiting") return g.ready(1,1) && !g.start(1) && !g.step() && !f.tick;
    if (n=="drop") return g.leave(2) && f.stage==Stage::lobby && f.round==2 && !g.ready(1,1);
    if (n=="repeat") return g.ready(2,1) && g.ready(2,1) && !g.start(1);
    if (n=="cancel") return g.ready(2,1) && g.cancel(1) && f.count()==2 && f.round==2 && !f.cars[1].ready;
    if (n=="barrier") return g.ready(2,1) && g.ready(1,1) && !g.start(2) && g.start(1) && !g.start(1);
    if (n=="input") return !g.control(2,1,1,{}) && f.cars[1].pose.y==-14;
    return false;
}
bool driving(Name n) {
    Match m;
    m.launch();
    auto& g=m.game;
    auto& f=m.f;
    const auto& c=f.cars[0];
    SportInput input{{Selector::drive,1000,0}};
    if (n=="tick") return g.step() && f.tick==1 && f.stage==Stage::countdown;
    if (n=="lights") {
        need(g.control(1,1,1,input));
        m.run(green_tick-1);
        return f.stage==Stage::countdown && !f.elapsed && !c.pose.x && !c.speed;
    }
    if (n=="old") return g.control(1,1,12,input) && !g.control(1,1,12,{}) && !g.control(1,1,11,{});
    if (n=="round") return !g.control(1,2,1,input);
    if (n=="stranger") return !g.control(0,1,1,input) && !g.control(6,1,1,input);
    if (n=="manual") { input.pedals.manual=6; return !g.control(1,1,1,input); }
    if (n=="power") { input.pedals.throttle=1001; return !g.control(1,1,1,input); }
    if (n=="turn") { input.turn=Turn(8); return !g.control(1,1,1,input); }
    if (n=="close") return g.leave(1) && !g.step() && f.stage==Stage::closed;
    if (n=="podium") return g.leave(2) && f.winner==1 && f.cars[1].out && f.stage==Stage::results && !g.step();
    if (n=="rematch") return g.leave(2) && g.cancel(1) && f.round==2 && !f.tick && m.add("Kim").id==3;
    if (n=="start") { m.run(green_tick); return f.stage==Stage::playing && f.elapsed==1; }
    if (n=="reverse") input.pedals.selector=Selector::reverse;
    if (n=="left") input.turn=Turn::left;
    if (n=="right") input.turn=Turn::right;
    m.run(green_tick-1);
    for (unsigned i=0;i<240;++i) {
        if (!i || n!="timeout") need(g.control(1,1,i+1,input));
        need(g.step());
    }
    if (n=="timeout") return c.speed>0 && c.speed<2;
    if (n=="left") return c.pose.y>0 && c.pose.yaw>0;
    if (n=="right") return c.pose.y<0 && c.pose.yaw<0;
    if (n=="reverse") return c.speed<0 && c.pose.x<0 && c.gear==0;
    if (n=="gas") return c.speed>2 && c.pose.x>0 && !f.cars[1].pose.x;
    if (n=="brake") {
        const auto old=c.speed;
        input.pedals={Selector::drive,0,1000};
        need(g.control(1,1,241,input)); m.run(30);
        return c.speed<old;
    }
    if (n=="reset") {
        input.recover=true;
        need(g.control(1,1,241,input)); m.run(2);
        return c.pose.x<1 && c.penalty==5*hz && c.event==SportEvent::recover;
    }
    if (n=="isolate") return g.cancel(1) && !c.pose.x && !c.speed && !c.finish && f.stage==Stage::lobby;
    return false;
}
bool lap(Name n) {
    auto field=example(Sport::circuit);
    Entrant car; car.id=1;
    Progress progress;
    unsigned clock=0;
    auto pass=[&](unsigned gate,double y=0,double z=0,bool reverse=false) {
        const auto x=field.track.gates[gate].centre[0];
        const double dir=reverse ? -1 : 1;
        car.pose={x+dir,y,z};
        return passage(field,car,progress,{x-dir,y,z},++clock);
    };
    if (n=="start") return pass(0)==SportEvent::gate && car.progress==1;
    if (n=="height") return pass(0,0,4.01)==SportEvent::none && pass(0,0,4)==SportEvent::gate;
    if (n=="left") return pass(0,5.1)==SportEvent::none && pass(0,5)==SportEvent::gate;
    if (n=="right") return pass(0,-4.1)==SportEvent::none && pass(0,-4)==SportEvent::gate;
    if (n=="reverse") return pass(0,0,0,true)==SportEvent::reverse && !car.progress;
    if (n=="skip") return pass(1)==SportEvent::miss && !car.progress && pass(0)==SportEvent::gate;
    if (n=="twice") return pass(0)==SportEvent::gate && pass(0)==SportEvent::miss && car.progress==1;
    if (n=="shortcut") return pass(4)==SportEvent::miss && !car.laps;
    if (n=="withdraw") { car.out=true;return pass(0)==SportEvent::none && !car.progress; }
    for (unsigned i=1;i<=3;++i) {
        for (unsigned j=0;j<4;++j) need(pass(j)==SportEvent::gate);
        const auto result=pass(4);
        if (n=="first" && i==1) return result==SportEvent::lap && !car.progress && !car.finish;
        if (n=="second" && i==2) return result==SportEvent::lap && car.laps==2 && !car.finish;
        if (n=="third" && i==3) return result==SportEvent::finish && car.finish==15 && car.laps==3;
    }
    if (n=="after") return pass(0)==SportEvent::none && pass(4)==SportEvent::none && car.finish==15;
    return false;
}
bool trial(Name n) {
    auto a=example(Sport::trial);
    Entrant car; car.id=1;
    Progress r;
    auto cross=[&](double x,double y,double sign,unsigned t) {
        car.pose={x+sign,y};
        return passage(a,car,r,{x-sign,y},t);
    };
    if (n=="behind") return cross(2,0,-1,1)==SportEvent::reverse && !car.progress;
    if (n=="past") return cross(2,5,1,1)==SportEvent::none;
    if (n=="edge") return cross(2,4,1,1)==SportEvent::gate;
    if (n=="park") return cross(-15,0,-1,4)==SportEvent::none;
    if (n=="check") return cross(-2,-20,-1,2)==SportEvent::miss && !car.progress;
    if (n=="skip") return cross(-12,0,-1,5)==SportEvent::miss && !car.finish;
    if (n=="before") return cross(2,0,1,0)==SportEvent::none;
    need(cross(2,0,1,1)==SportEvent::gate);
    if (n=="repeat") return cross(2,0,1,2)==SportEvent::none && car.progress==1;
    if (n=="detour") return cross(-2,-13,-1,2)==SportEvent::none && car.progress==1;
    if (n=="area") return cross(-2,-20,1,3)==SportEvent::reverse && car.progress==1;
    if (n=="stationary") return cross(-2,-20,0,3)==SportEvent::none && car.progress==1;
    need(cross(-2,-20,-1,3)==SportEvent::gate);
    if (n=="middle") return !car.finish && car.progress==2;
    if (n=="line") return cross(-12,0,-1,42)==SportEvent::finish && car.finish==42 && car.progress==3;
    if (n=="exit") { cross(-12,0,-1,42);return cross(-12,0,-1,43)==SportEvent::none && car.finish==42; }
    return false;
}
bool ball(Name n) {
    const auto a=example(Sport::ball);
    SportFrame f;
    f.options.sport=Sport::ball;
    auto& p=f.cars[0]; auto& q=f.cars[1];
    p.id=1; q.id=2; p.pose.x=-12; q.pose.x=12;
    f.stage=Stage::playing;
    std::array<double,seats> mass{}; mass.fill(6400);
    auto& b=f.ball;
    auto roll=[&]{play_ball(a,f,mass);};
    auto shoot=[&](unsigned i,unsigned owner=1){
        const auto& rail=a.rink[i].edge;
        const double x=(rail.a[0]+rail.b[0])/2,y=(rail.a[1]+rail.b[1])/2;
        const auto radius=std::hypot(x,y);
        b.x=x*(radius-2.51)/radius; b.y=y*(radius-2.51)/radius;
        b.vx=x/radius*10; b.vy=y/radius*10; b.owner=owner;
        roll();
    };
    if (n=="south" || n=="east" || n=="north" || n=="west") {
        const unsigned k=n=="south"?0u:n=="east"?1u:n=="north"?2u:3u;
        shoot(k);
        return p.score==a.rink[k].award && !q.score && b.goals==1 && b.wait==hz && p.event==SportEvent::goal;
    }
    if (n=="guest") { shoot(1,2); return q.score==400 && q.rank==1 && p.rank==2; }
    if (n=="no_touch") { shoot(1,0); return !b.goals && b.vx<0; }
    if (n=="quit") { p.out=true; shoot(1);return !b.goals && !p.score; }
    if (n=="invalid") { shoot(0,5);return !b.goals && !p.score; }
    if (n=="paused") { f.stage=Stage::countdown; shoot(0);return !b.goals && b.vy<0; }
    if (n=="block") { shoot(1); shoot(1);return b.goals==1 && p.score==400; }
    if (n=="wait") { shoot(1); for (unsigned i=1;i<hz;++i) roll();return b.wait==1 && b.x>25; }
    if (n=="restart") { shoot(1);for (unsigned i=0;i<hz;++i) roll();return !b.owner && !b.x && !b.y && !b.wait && p.score==400; }
    if (n=="below") { p.score=550;shoot(1);return p.score==950 && f.stage==Stage::playing && !f.winner; }
    if (n=="limit") { p.score=600;shoot(1);return p.score==1000 && f.stage==Stage::results && f.winner==1; }
    if (n=="over") { q.score=900;shoot(1,2);return q.score==1300 && f.winner==2; }
    if (n=="sealed") { p.score=800;shoot(2);auto x=b.x;roll();return f.winner==1 && b.x==x && b.wait==hz; }
    if (n=="post" || n=="corner") {
        b.x=n=="post" ? 27.5 : 28.; b.y=47.48; b.vy=9; b.owner=1;roll();
        return !b.goals && b.vy<0 && b.x<=27.5 && p.event==SportEvent::post;
    }
    if (n=="drag") { b.vx=2; roll(); return b.vx<2 && b.vx>0 && b.x>0 && b.spin>0; }
    if (n=="rest") { b.vx=.001;roll();return !b.vx && !b.x; }
    if (n=="speed") { b.vx=500;roll();return b.vx==50; }
    if (n=="none") { roll(); return !b.owner && !b.vx && !b.vy; }
    if (n=="door") { p.pose={0,-3.6};p.pose.yaw_rate=.5; b.x=-4; b.vy=-6;roll();return b.owner==1 && b.vy>0; }
    p.pose.x=-4.25; p.speed=10;
    if (n=="two") { q.pose.x=4.25;q.pose.yaw=3.14159265358979;q.speed=14;roll();return b.owner==2 && b.vx<0; }
    if (n=="tail") { p.pose.x=8.65;p.speed=-10;roll();return b.owner==1 && b.vx<0; }
    if (n=="away") { p.speed=-10;roll();return !b.owner && !b.vx; }
    if (n=="mass") { mass[0]=100;roll();return b.vx>0 && b.vx<5; }
    if (n=="centre") { roll();return b.owner==1 && b.vx>10 && p.speed<10 && p.event==SportEvent::kick; }
    if (n=="last") { b.owner=2;roll();return b.owner==1; }
    if (n=="cap") { p.speed=60;roll();return b.vx<=50 && b.vx>49.9; }
    return false;
}
bool table(Name n) {
    SportFrame f;
    auto& a=f.cars[0];auto& b=f.cars[1];auto& c=f.cars[2];
    a.id=1;b.id=2;c.id=3;
    if (n=="empty") return !roster_visible(f);
    if (n=="threshold") {a.finish=1200;return !roster_visible(f); }
    if (n=="time") {a.finish=1201;return roster_visible(f); }
    if (n=="laps") { b.laps=1; a.progress=4; classify(f);return b.rank==1 && a.rank==2; }
    if (n=="gates") { b.progress=3; a.station=100; classify(f);return b.rank==1; }
    if (n=="road") { b.station=10; classify(f);return b.rank==1 && a.rank==2; }
    a.finish=44;b.finish=45;c.finish=0;
    if (n=="sort") { classify(f);return a.rank==1 && b.rank==2 && c.rank==3; }
    if (n=="penalty") { a.penalty=2;classify(f);return b.rank==1 && a.rank==2; }
    if (n=="tie") { a.penalty=1;classify(f);return b.rank==1 && a.rank==1 && c.rank==3; }
    if (n=="quit") { a.out=true;classify(f);return b.rank==1 && c.rank==2 && a.rank==3; }
    f.options.sport=Sport::ball;
    if (n=="one") { c.score=1;return !roster_visible(f); }
    if (n=="two") { c.score=2;return roster_visible(f); }
    if (n=="points") { c.score=200;b.score=100;classify(f);return c.rank==1 && b.rank==2 && a.rank==3; }
    if (n=="equal") { c.score=b.score=100;classify(f);return c.rank==1 && b.rank==1 && a.rank==3; }
    return false;
}
base::ByteView view(const Packet& p) { return {p.data(),p.size()}; }
void seal(Packet& p) {
    const auto tag=detail::checksum({p.data(),p.size()-4});
    for (unsigned i=0;i<4;++i) p[p.size()-4+i]=std::uint8_t(tag>>(i*8));
}
bool wire(Name n) {
    ClientUpdate c;
    c.nonce=7; c.sequence=12;c.dataset=42;c.player={"Саша",0,7};
    auto join=encode(c);
    if (n=="hello") {auto v=command(view(join));return v && v->player.name=="Саша" && v->nonce==7 && v->player.paint==7;}
    if (n=="tag") { join[0]=0;seal(join);return !command(view(join)); }
    if (n=="version") { join[4]=2;seal(join);return !command(view(join)); }
    if (n=="cut") {
        for (auto i=0u;i<join.size();++i) if (command({join.data(),i})) return false;
        return true;
    }
    if (n=="bits") {
        for (auto& ch:join) { ch^=4; if (command(view(join))) return false; ch^=4; }
        return true;
    }
    if (n=="extra") {join.push_back(1); seal(join);return !command(view(join));}
    if (n=="name") {c.player.name=std::string(16,'a');return !command(view(encode(c)));}
    if (n=="role") return !snapshot(view(join));
    if (n=="large") return !command(view(Packet(packet_limit+1)));
    if (n=="ghost") {c.id=1;return !command(view(encode(c)));}
    if (n=="null") return !command({nullptr,100});
    c.id=2;c.request=Request::drive;c.input={{Selector::drive,704,111,3},Turn::right,true}; c.keys=43;
    if (n=="drive") {
        auto v=command(view(encode(c)));
        return v && v->input.pedals.throttle==704 && v->input.pedals.brake==111 &&
               v->input.pedals.manual==3 && v->input.turn==Turn::right && v->input.recover && v->keys==43;
    }
    if (n=="pedal") { c.input.pedals.brake=1001;return !command(view(encode(c))); }
    if (n=="key") { c.input.turn=Turn(9);return !command(view(encode(c))); }
    if (n=="zero") {c.sequence=0;return !command(view(encode(c)));}
    if (n=="leave" || n=="ack") {
        c.request=n=="leave" ? Request::leave : Request::ready;
        auto v=command(view(encode(c)));return v && v->request==c.request && v->id==2;
    }
    ServerUpdate s;
    s.nonce=7;s.id=1;s.sequence=41;s.dataset=42;
    auto& f=s.frame;
    f.options={Sport::trial,1,1,60,true,true};
    f.tick=721; f.elapsed=301;f.stage=Stage::playing;
    for (unsigned i=0;i<seats;++i) {
        auto& e=f.cars[i];
        e.id=i+1;e.player={"ПятнадцатьБукв"+std::to_string(i),21,i};
        e.pose={1.5,-52.25,4,.5};e.speed=2.;e.gear=2;
    }
    auto packet=encode(s);
    auto r=snapshot(view(packet));
    need(r && r->frame.count()==seats);
    if (n=="size") return packet.size()<=packet_limit && packet.size()>512;
    if (n=="race") return r->frame.tick==721 && r->frame.cars[7].pose.y==-52.25 && r->frame.cars[3].gear==2;
    if (n=="settings") return r->frame.options.night && r->frame.options.wet && r->frame.options.difficulty==1 &&
                               r->frame.options.traffic==60 && r->frame.options.sport==Sport::trial;
    if (n=="back") return !command(view(packet));
    if (n=="refused") {s.result=Admission::incompatible;s.id=0;auto v=snapshot(view(encode(s)));return v && v->result==s.result;}
    if (n=="corrupt") {packet.back()^=128;return !snapshot(view(packet));}
    if (n=="missing") {s.id=9;return !snapshot(view(encode(s)));}
    if (n=="repeat") {f.cars[4].id=1;return !snapshot(view(encode(s)));}
    if (n=="aliases") {f.cars[2].player.name=f.cars[3].player.name;return !snapshot(view(encode(s)));}
    if (n=="invalid") {f.cars[7].pose.x=1e9;return !snapshot(view(encode(s)));}
    if (n=="nan") {f.ball.vx=std::nan("");return !snapshot(view(encode(s)));}
    if (n=="winner") {f.winner=20;return !snapshot(view(encode(s)));}
    if (n=="owner") {f.ball.owner=9;return !snapshot(view(encode(s)));}
    if (n=="future") {f.cars[5].finish=500;return !snapshot(view(encode(s)));}
    if (n=="roster") {f.cars[0].id=0;s.id=3;return !snapshot(view(encode(s)));}
    if (n=="clip") {
        for (std::size_t i=28;i<packet.size();i+=19) {
            Packet p(packet.begin(),packet.begin()+static_cast<std::ptrdiff_t>(i));seal(p);
            if (snapshot(view(p))) return false;
        }
        return true;
    }
    Spectator peer(7,42);
    need(peer.accept(*r));
    if (n=="same") return !peer.accept(s);
    if (n=="late") {s.sequence=3;return !peer.accept(s);}
    s.sequence=50;
    if (n=="nonce") {s.nonce=8;return !peer.accept(s);}
    if (n=="dataset") {s.dataset=14;return !peer.accept(s);}
    if (n=="swap") {s.id=3;return !peer.accept(s);}
    if (n=="rewind") {f.tick=700;return !peer.accept(s);}
    if (n=="phase") {f.stage=Stage::loading;return !peer.accept(s);}
    if (n=="lost") {f.tick=751;return peer.accept(s) && peer.frame().tick==751;}
    if (n=="next") {f.round=2;f.tick=0;f.elapsed=0;f.stage=Stage::lobby;return peer.accept(s) && !peer.frame().tick;}
    if (n=="close") {s.final=true;need(peer.accept(s));s.sequence=51;return peer.final() && !peer.accept(s);}
    return false;
}
bool keys(Name n) {
    SportControls pedals;
    auto get=[&](unsigned mask,double speed=0.) { return pedals.sample({},mask,speed); };
    if (n=="left") return get(1).turn==Turn::left;
    if (n=="right") return get(2).turn==Turn::right;
    if (n=="both") return get(3).turn==Turn::centre;
    if (n=="gas") return get(32).pedals.throttle==1000;
    if (n=="back") return get(64).pedals.selector==Selector::reverse;
    if (n=="conflict") return get(96).pedals.brake==1000;
    if (n=="change") return get(64,5).pedals.brake==1000 && get(32,-1).pedals.brake==1000;
    if (n=="hand") return get(132).pedals.brake==1000;
    if (n=="analogue") return pedals.sample({{Selector::drive,340,0}},0,4).pedals.throttle==340;
    if (n=="delay") return !get(4).pedals.throttle;
    if (n=="kick") {
        SportControls regular;
        for (unsigned i=0;i<50;++i) {regular.sample({},4,4); get(20,4);}
        return regular.sample({},4,4).pedals.throttle<get(20,4).pedals.throttle;
    }
    if (n=="stop") {for (unsigned i=0;i<50;++i) get(8,4);return get(8,4).pedals.brake>0;}
    return false;
}
bool chart(Name n) {
    using namespace presentation;
    auto a=example(Sport::circuit);
    SportFrame f;
    auto& me=f.cars[0];
    auto& him=f.cars[1];
    me.id=1; me.player.name="Егор";
    him.id=2; him.player.name="Tom";
    a.track.lap.marks={{{0,0,0},0},{{80,0,0},80000},{{0,0,0},160000}};
    auto draw=[&]{return sport_radar(a,f,0);};
    auto near=[](float x,double y){return std::abs(x-y)<.001;};
    if (n=="front") return draw().trail[0].visible && near(draw().trail[0].y,3.12) && near(draw().target.y,1.95);
    if (n=="left") { him.pose.y=25;return near(draw().cars[1].x,-9.75); }
    if (n=="behind") { me.pose.yaw=3.14159265359;return near(draw().target.y,-1.95); }
    if (n=="wrap") { me.station=156000;return near(draw().trail[0].y,1.56); }
    if (n=="line") { me.progress=2;return near(draw().target.y,9.75); }
    if (n=="clamp") { me.pose.x=-8000;return draw().target.y==71 && !draw().trail[1].visible; }
    if (n=="trial") {
        a.sport=f.options.sport=Sport::trial;
        me.progress=1;
        a.routes[0].road.marks={{{0,0,0},0},{{0,8,0},8000}};
        const auto m=draw();
        return near(m.target.x,7.8) && near(m.target.y,-.78) && near(m.trail[0].x,-3.12) && !m.trail[1].visible;
    }
    if (n=="nearby") { him.pose.x=2000;return !draw().cars[1].visible && !draw().cars[2].visible; }
    if (n=="hidden") { him.out=true;return !draw().cars[1].visible && draw().cars[0].visible; }
    if (n=="empty") return !sport_radar(a,f,seats).target.visible && !sport_radar(a,f,2).target.visible;
    f.options.sport=Sport::ball;
    if (n=="wrong") return !draw().target.visible;
    a.sport=Sport::ball;
    me.pose.yaw=1.57079632679;
    f.ball.x=10; f.ball.owner=him.id;
    if (n=="owner") return near(draw().target.x,12.2) && !draw().trail[0].visible;
    f.stage=n=="waiting" ? Stage::loading : n=="result" ? Stage::results : Stage::playing;
    Scene scene;
    const auto panel=append_sport(scene,a,f,0);
    TruckFrame out;
    out.transforms.resize(scene.meshes.size());
    for (unsigned i=0;i<scene.meshes.size();++i)
        out.frame.commands.push_back({i,0,{},0});
    show_sport(out,panel,a,f,0,n=="switch",16.f/9);
    auto has=[&](std::size_t mesh) {
        for (auto cmd:out.frame.commands) if (cmd.mesh==mesh && cmd.unlit) return true;
        return false;
    };
    if (n=="waiting") return has(panel.table+1) && !has(panel.table+2) && has(panel.status+1);
    if (n=="drive") return has(panel.map) && has(panel.target) && !has(panel.trail) && !has(panel.table);
    if (n=="result") return !has(panel.map) && has(panel.table) && has(panel.table+2) && has(panel.status+21);
    if (n=="switch") return has(panel.map) && has(panel.pins+1) && has(panel.table) && !has(panel.table+1);
    return false;
}
bool test(Name value) {
    auto split=value.find('.');
    if (split==Name::npos) return false;
    auto g=value.substr(0,split),n=value.substr(split+1);
    if (g=="lobby") return lobby(n);
    if (g=="drive") return driving(n);
    if (g=="lap") return lap(n);
    if (g=="trial") return trial(n);
    if (g=="ball") return ball(n);
    if (g=="table") return table(n);
    if (g=="wire") return wire(n);
    if (g=="keys") return keys(n);
    if (g=="map") return chart(n);
    return false;
}
}
int main(int argc,char** argv) {
    try { return atomic_main(argc,argv,test); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n';return 1; }
}
