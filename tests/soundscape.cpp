#include "atomic.hpp"
#include <reht2/session/audio_profile.hpp>
#include "fixtures.hpp"
#include <reht2/formats/wave.hpp>
#include <reht2/presentation/soundscape.hpp>
#include <reht2/presentation/truck.hpp>

#include <cmath>

namespace {
using namespace reht2;
using namespace model;
using namespace presentation;
using namespace fixture;
using N=std::string_view;

bool riff(N n) {
    Bytes b{'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',18,0,0,0,
            1,0,1,0,0x80,0x3e,0,0,0x80,0x3e,0,0,1,0,8,0,0,0,
            'f','a','c','t',4,0,0,0,3,0,0,0,'d','a','t','a',3,0,0,0,130,129,127};
    auto parse=[&] {
        put(b,4,static_cast<unsigned>(b.size()-8));
        auto r=formats::parse_wave("probe",{b.data(),b.size()});
        auto* wave=std::get_if<formats::Wave>(&r);
        return wave && wave->rate==16000 && wave->mono==std::vector<std::int16_t>{512,256,-256};
    };
    if (n=="short") {
        for (std::size_t i=8;i<b.size();++i)
            if (!std::holds_alternative<base::Diagnostic>(formats::parse_wave("x",{b.data(),i}))) return false;
        return parse();
    }
    if (n=="extended") return parse();
    if (n=="extbytes") { b[36]=1; return !parse(); }
    if (n=="format") { b[16]=17; return !parse(); }
    if (n=="fact") { b[46]=6; return !parse(); }
    if (n=="frames") { b[42]=8; return !parse(); }
    if (n=="toolong") { put(b,54,0xffffffffu); return !parse(); }
    if (n=="pad") { b.push_back(0); return parse(); }
    if (n=="unknown") { b.push_back(1); return !parse(); }
    const Bytes pad{'P','A','D',' ',2,0,0,0,0,0};
    append(b,pad);
    if (n=="unaligned") return parse();
    if (n=="padcut") { b.pop_back(); return !parse(); }
    if (n=="padding") { b.insert(b.begin()+61,0); return parse(); }
    if (n=="extra") { b.push_back(0); return !parse(); }
    if (n=="repeat") { append(b,pad); return !parse(); }
    if (n=="tag") { b[61]='X'; return !parse(); }
    std::copy_n("LIST",4,b.begin()+61);
    if (n=="list") return parse();
    if (n=="outside") { put(b,65,1234567); return !parse(); }
    if (n=="odd") { b[65]=1; return parse(); }
    if (n=="oddcut") { b[65]=1; b.pop_back(); return !parse(); }
    return false;
}

bool deck(N n) {
    Console c;
    auto cmd=[&](N word){return c.command(word);};
    if (n=="empty") return cmd("play") && !c.playing() && !c.track() && !c.sample();
    if (n=="unavailable") return c.append({}) && cmd("next") && cmd("toggle") && !c.playing();
    if (n=="limit") { for (unsigned i=0;i<32;++i) CHECK(c.append({})); return !c.append({}); }
    if (n=="rate") return !c.append({4000,{1}}) && !c.append({96001,{1}});
    if (n=="duration") return !c.append({8000,std::vector<std::int16_t>(262145)});
    if (n=="invalid") return !cmd("player=101") && !cmd("master=-1") && !cmd("bad=7") && !cmd("engine=2z");
    if (n=="typo") return !cmd("else") && !cmd("force=") && !cmd("") && !cmd("MASTER=1");
    if (n=="closed") return !cmd("apply") && !cmd("cancel") && !cmd("left");
    CHECK(c.append({}) && c.append({24000,{1,2}}) && c.append({}) && c.append({12000,{3,4}}));
    if (n=="index") return c.count()==4 && c.track()==2 && c.available()==2;
    if (n=="prev") return cmd("prev") && c.track()==4 && !c.playing();
    if (n=="next") return cmd("next") && c.track()==4 && cmd("next") && c.track()==2;
    CHECK(cmd("play") && c.sample()==1);
    if (n=="pause") return cmd("pause") && !c.sample() && cmd("play") && c.sample()==2;
    if (n=="resume") return cmd("toggle") && !c.playing() && cmd("toggle") && c.sample()==2;
    if (n=="position") return c.position()==24000 && cmd("play") && c.position()==24000;
    if (n=="clear") return cmd("stop") && !c.playing() && !c.position() && c.track()==2;
    if (n=="skip") return c.sample()==2 && c.track()==4 && !c.position();
    if (n=="ratehalf") return c.sample()==2 && c.sample()==3 && c.sample()==3 && c.sample()==4;
    if (n=="loop") { for (int v:{2,3,3,4,4,1}) CHECK(c.sample()==v); return c.track()==2; }
    if (n=="boundary") return cmd("forward") && c.track()==4 && !c.position() && c.playing();
    if (n=="rewind") return cmd("rewind") && !c.position() && c.sample()==1;
    if (n=="seek") {
        CHECK(c.append({8000,std::vector<std::int16_t>(16000,1)}) && cmd("prev") && cmd("forward"));
        return c.track()==5 && c.position()==8000ull*sample_rate && cmd("rewind") && c.position()==0;
    }
    if (n=="zero") return cmd("engine=0") && !c.level(Channel::engine) && c.level(Channel::master)==90;
    if (n=="full") return cmd("player=100") && c.level(Channel::player)==100 && c.level(Channel::feedback)==60;
    if (n=="leading") return cmd("skid=035") && c.level(Channel::skid)==35;
    if (n=="large") return !cmd("force=429496729600");
    CHECK(cmd("open"));
    if (n=="freeze") return !c.sample() && c.position()==24000 && c.playing();
    if (n=="nested") return !cmd("open") && !c.append({});
    if (n=="nav") return cmd("up") && c.screen().cursor==7 && cmd("down") && c.screen().cursor==0;
    if (n=="cancel") return cmd("left") && cmd("next") && cmd("cancel") && c.level(Channel::master)==90 && c.sample()==2;
    if (n=="apply") return cmd("right") && c.level(Channel::master)==90 && cmd("apply") && c.level(Channel::master)==95;
    if (n=="low") return cmd("master=3") && cmd("left") && cmd("apply") && !c.level(Channel::master);
    if (n=="high") return cmd("master=99") && cmd("right") && cmd("apply") && c.level(Channel::master)==100;
    if (n=="list") return cmd("up") && cmd("up") && cmd("up") && cmd("left") && cmd("apply") && c.track()==4;
    if (n=="switch") return cmd("up") && cmd("left") && cmd("apply") && !c.playing();
    if (n=="cursor") return cmd("up") && cmd("up") && cmd("left") && cmd("apply") && c.position()==0;
    if (n=="panel") return c.screen().rows.size()==8 && c.screen().nav.size()==3 && c.screen().inside && c.screen().adjust;
    if (n=="mouse") return c.pointer(820,120,960,540,true) && cmd("apply") && c.level(Channel::master)==85;
    if (n=="plus") return c.pointer(880,160,960,540,true) && cmd("apply") && c.level(Channel::engine)==80;
    if (n=="scale") return c.pointer(1760,320,1920,1080,true) && cmd("apply") && c.level(Channel::engine)==80;
    if (n=="gap") return !c.pointer(880,154,960,540,true) && !c.pointer(100,111,960,540,true);
    if (n=="hover") return c.pointer(870,200,960,540,false) && c.screen().cursor==2 &&
        cmd("apply") && c.level(Channel::skid)==60;
    if (n=="render") {
        Scene scene;
        auto frame=menu_frame(scene,c.screen(),16.f/9);
        return !scene.meshes.empty() && !frame.frame.commands.empty();
    }
    return false;
}

using Profile=session::AudioProfile;
bool restore(Console& c,base::ByteView bytes) {
    auto state=Profile::load(bytes);
    return state && c.restore(*state);
}
bool profile(N n) {
    Console c;
    CHECK(c.append({12000,{7,9}}) && c.command("force=14") && c.command("play") && c.sample()==7);
    auto file=Profile::save(c.state());
    auto load=[&]{return restore(c,{file.data(),file.size()});};
    if (n=="width") return file.size()==52 && Profile::valid_file({file.data(),file.size()});
    if (n=="empty") return !restore(c,{nullptr,file.size()}) && !restore(c,{});
    if (n=="truncated") { while (!file.empty()) { file.pop_back(); CHECK(!load()); } return true; }
    if (n=="flipped") { for (auto& b:file) { b^=1; CHECK(!load()); b^=1; } return true; }
    if (n=="long") { file.push_back(0); return !load(); }
    if (n=="reject") { file[12]^=1; return !load() && Profile::save(c.state())!=file && c.sample()==7; }
    if (n=="position") return c.sample()==7 && c.sample()==9 && load() && c.sample()==7 && c.sample()==9;
    if (n=="paused") return c.command("pause") && load() && c.playing();
    if (n=="levels") return c.command("force=99") && load() && c.level(Channel::feedback)==14;
    if (n=="editing") return c.command("open") && !load();
    if (n=="draft") return c.command("open") && c.command("next") && c.command("force=0") && Profile::save(c.state())==file;
    if (n=="changed") return c.append({8000,{5}}) && load() && !c.playing() && !c.position();
    if (n=="missing") { Console d; return restore(d,{file.data(),file.size()}) && !d.track() && d.level(Channel::feedback)==14; }
    if (n=="content") { Console d; return d.append({12000,{7,8}}) && restore(d,{file.data(),file.size()}) && !d.playing(); }
    if (n=="same") { Console d; return d.append({12000,{7,9}}) && restore(d,{file.data(),file.size()}) && Profile::save(d.state())==file; }
    return false;
}

struct Bench {
    RoadBank bank{};
    SoundFrame f{};
    Soundscape sound;
    VehicleSpec spec{};
    TripState old{},s{};
    TripInput input{};
    Console console;
    PcmBlock weather{};
    Bench() {
        for (auto& v:bank) v={24000,{1200}};
        spec.peak_rev_s=50;
        spec.body=Body::truck;
        old.drive.ignition_off=s.drive.ignition_off=true;
        console.command("master=100");
    }
    Stereo run() { ++f.clock; return sound.mix(bank,f,spec,old,s,input,weather,console); }
    int value() { return run()[0]; }
    void engine() { old.drive.ignition_off=s.drive.ignition_off=false; }
    unsigned starts(Cue c) const { return sound.log().samples(c); }
    void only(Cue c) { for (auto& v:bank) v={}; bank[index(c)]={24000,{1200}}; }
    void listen(double y=8,Cue cue=Cue::pass,unsigned i=1,double speed=0,double dx=0) {
        f.listen(s,cue,i,{dx,y,0},speed,0);
    }
};
bool motor(N n) {
    Bench b;
    auto& d=b.s.drive;
    if (n=="off") return b.run()==Stereo{};
    if (n=="start") { d.ignition_off=false; b.run(); b.old=b.s; b.run(); return b.starts(Cue::start)==1; }
    if (n=="stop") { b.old.drive.ignition_off=false; return b.value()>0 && b.starts(Cue::stop); }
    if (n=="spin") { b.input.pedals.throttle=1000; return b.value()==0; }
    b.engine();
    if (n=="truck") return b.value() && b.starts(Cue::idle) && !b.starts(Cue::car_idle);
    if (n=="car") { b.spec.body=Body::car; return b.value() && b.starts(Cue::car_idle) && !b.starts(Cue::idle); }
    if (n=="loop") { const auto v=b.run(); return v[0]==v.back() && v==b.run() && b.starts(Cue::idle)==1; }
    if (n=="idle") { b.run(); return !b.starts(Cue::power); }
    if (n=="load") { b.only(Cue::power); const int x=b.value(); b.input.pedals.throttle=500; return b.value()>x; }
    if (n=="gas") { b.only(Cue::idle); const int x=b.value(); b.input.pedals.throttle=1000; return b.value()<x; }
    if (n=="jeep") { b.spec.body=Body::car; b.input.pedals.throttle=900; return b.value() && b.starts(Cue::car_power); }
    if (n=="pitch") {
        b.bank[index(Cue::idle)]={24000,{100,1000,2000}};
        auto v=b.run(); d.rpm=2500;
        auto w=b.run(); return v[0]==v[2] && w[0]!=w[2];
    }
    if (n=="cabin") { auto x=b.value(); b.f.cabin=true; return b.value()<x; }
    if (n=="mute") { b.console.command("engine=0"); return b.value()==0; }
    if (n=="shift") { b.s.events=shifted; b.run(); b.s.events=0; b.run(); return b.starts(Cue::shift)==1; }
    if (n=="repeat") { b.run(); --b.f.clock; return b.run()==Stereo{} && b.sound.log().frames==1; }
    if (n=="switch") { b.run(); b.spec.body=Body::car; b.only(Cue::idle); return !b.value(); }
    if (n=="reset") { b.run(); b.sound.reset(); b.f.clock=0; return b.value() && b.starts(Cue::idle)==2; }
    if (n=="inactive") { b.console.command("open"); return !b.value() && !b.sound.log().frames; }
    if (n=="cutoff") { b.f.fire=Fire::burnt; b.run(); return !b.starts(Cue::idle); }
    return false;
}

bool tyre(N n) {
    Bench b;
    auto& s=b.s;
    s.contacts=4; s.drive.speed_m_s=12; s.braking=true;
    b.input.pedals.brake=1000;
    if (n=="unsupported") { b.f.measured=true; return b.value()==0; }
    if (n=="abs") { b.f.measured=b.f.supported=true; b.run(); return !b.starts(Cue::skid); }
    if (n=="locked") { b.f.measured=b.f.supported=b.f.locked=true; b.input.pedals.brake=0; b.run(); return b.starts(Cue::skid); }
    if (n=="spinning") { b.f.measured=b.f.supported=b.f.spinning=true; s.drive.speed_m_s=0; return b.value()>0; }
    if (n=="loose") { b.f.measured=b.f.supported=true; b.only(Cue::gravel); auto v=b.value(); b.f.loose=true; return b.value()>v; }
    if (n=="air") { s.contacts=0; return !b.value() && !b.starts(Cue::brake); }
    if (n=="contact") { s.contacts=1; return b.value() && b.starts(Cue::skid) && b.starts(Cue::brake); }
    if (n=="stationary") { s.drive.speed_m_s=0; return !b.value(); }
    if (n=="edge") { s.drive.speed_m_s=2; b.run(); return !b.starts(Cue::skid); }
    if (n=="threshold") { b.input.pedals.brake=500; b.run(); return !b.starts(Cue::skid); }
    if (n=="over") { b.input.pedals.brake=501; b.run(); return b.starts(Cue::skid)==1; }
    if (n=="off") { b.only(Cue::skid); CHECK(b.value()); b.input.pedals.brake=0; return !b.value(); }
    if (n=="mix") { b.only(Cue::brake); b.console.command("skid=0"); return !b.value(); }
    if (n=="hard") { b.only(Cue::brake); auto x=b.value(); b.input.pedals.brake=750; return b.value()<x; }
    if (n=="surface") { b.only(Cue::gravel); auto x=b.value(); s.surface=5; return b.value()>x; }
    if (n=="dirt") { b.only(Cue::skid); auto x=b.value(); s.surface=3; return b.value()<x; }
    if (n=="lift") { CHECK(b.value()); s.contacts=0; return !b.value(); }
    if (n=="reverse") { auto x=b.value(); s.drive.speed_m_s=-12; return b.value()==x; }
    if (n=="lateral") { b.input.pedals.brake=0; s.steering=.9; b.run(); return b.starts(Cue::skid); }
    if (n=="kerb") { s.wheels[0]={0,.08,true}; b.old.wheels[0].contact=true; b.run(); return b.starts(Cue::bump); }
    b.engine(); s.drive.gear=2; s.drive.speed_m_s=0;
    b.input.pedals={Selector::drive,1000}; b.only(Cue::skid);
    if (n=="wet") { b.f.wet=.45; return b.value()>0; }
    if (n=="dry") return !b.value();
    if (n=="neutral") { s.drive.gear=1; s.surface=3; return !b.value(); }
    if (n=="spin") { s.surface=2; return b.value()>0; }
    return false;
}

bool hit(N n) {
    Bench b;
    auto& f=b.f;
    if (n=="soft") { f.hit(6.99,0); return b.value() && b.starts(Cue::strike) && !b.starts(Cue::crash); }
    if (n=="hard") { f.hit(7,0); return b.value() && b.starts(Cue::crash); }
    if (n=="left") { f.hit(3,-1); auto v=b.run(); return v[0] && !v[1]; }
    if (n=="right") { f.hit(3,3); auto v=b.run(); return v[1] && !v[0]; }
    if (n=="wall") { b.s.events=impact; b.old.drive.speed_m_s=12; b.run(); return b.starts(Cue::crash); }
    if (n=="land") { b.s.events=landed; b.old.vz=-3; b.run(); return b.starts(Cue::land); }
    if (n=="gentle") { b.s.events=landed; b.old.vz=-.1; return !b.value(); }
    if (n=="ignore") { f.hit(-1,0); f.hit(0,0); return !f.contacts && !b.value(); }
    if (n=="peak") { f.hit(2,-1); f.hit(10,1); f.hit(3,-1); return f.impact==10 && f.side==1 && f.contacts==3; }
    if (n=="combine") {
        for (int i=0;i<60;++i) f.hit(8,1);
        b.run(); return b.sound.log().overlaps==59 && b.starts(Cue::crash)==1;
    }
    if (n=="equal") { f.hit(4,1); f.hit(4,-1); return f.side==1; }
    if (n=="hold") { f.hit(2,0); b.run(); return !b.value() && b.sound.log().skipped==1; }
    if (n=="replace") { f.hit(2,0); int x=b.value(); f.hit(9,0); return b.value()>x; }
    if (n=="release") { f.hit(3,0); for (int i=0;i<8;++i) b.run(); return b.starts(Cue::strike)==2; }
    if (n=="burn") { f.fire=Fire::burning; return b.value() && b.value() && b.starts(Cue::fire)==1; }
    if (n=="out") { f.fire=Fire::burning; b.run(); f.fire=Fire::cooling; return !b.value(); }
    if (n=="blast") { f.fire=Fire::burnt; return b.value() && !b.value() && b.starts(Cue::explode)==1; }
    if (n=="again") { f.fire=Fire::burnt; b.run(); f.fire=Fire::clear; b.run(); f.fire=Fire::burnt;
        return b.value() && b.starts(Cue::explode)==2; }
    return false;
}

bool space(N n) {
    Bench b; auto& f=b.f;
    if (n=="rear") { b.listen(0,Cue::pass,1,0,-12); auto v=b.run(); return v[0] && v[0]==v[1]; }
    if (n=="right") { b.listen(-3); auto v=b.run(); return !v[0] && v[1]; }
    if (n=="left") { b.listen(3); auto v=b.run(); return v[0] && !v[1]; }
    if (n=="orbit") { f.look=3.14159265; b.listen(); auto v=b.run(); return !v[0] && v[1]; }
    if (n=="height") { f.listen(b.s,Cue::pass,1,{0,0,56},0,0); return !f.count; }
    if (n=="close") { b.listen(0); return f.count==1 && f.nearby[0].pan==0; }
    if (n=="range") { b.listen(55); return !f.count; }
    if (n=="faint") { b.listen(54.9); return f.count==1 && f.nearby[0].gain<.01; }
    if (n=="horn") { b.listen(15,Cue::light); return !f.count; }
    if (n=="patrol") { b.listen(124,Cue::siren); b.listen(125,Cue::siren,2); return f.count==1; }
    if (n=="rotor") { b.listen(199,Cue::rotor); b.listen(200,Cue::rotor,2); return f.count==1; }
    if (n=="roof") { f.shelter=true; b.listen(30,Cue::rotor); return !f.count; }
    if (n=="reject") { b.listen(1,Cue::photo); b.listen(1,Cue::pass,0); return !f.count; }
    if (n=="duplicate") { b.listen(); b.listen(); return f.count==1; }
    if (n=="near") { b.listen(9); b.listen(1,Cue::pass,2); return f.nearby[0].id==2 && f.nearby[0].gain>f.nearby[1].gain; }
    if (n=="order") { b.listen(9,Cue::pass,2); b.listen(9); return f.nearby[0].id==1; }
    if (n=="cross") { b.listen(0,Cue::pass,1,-20,10); b.listen(0,Cue::pass,2,20,10);
        return f.nearby[0].pitch>f.nearby[1].pitch; }
    if (n=="follow") { b.s.drive.speed_m_s=19; b.listen(0,Cue::siren,1,19,10); return f.nearby[0].pitch==1.; }
    if (n=="cabin") { b.listen(); f.cabin=true; b.listen(8,Cue::pass,2); return f.nearby[1].gain<f.nearby[0].gain; }
    if (n=="replace") { b.listen(); b.run(); f.count=0; b.listen(8,Cue::pass,2); b.run(); return b.starts(Cue::pass)==2; }
    if (n=="continuous") { b.listen(); b.run(); b.run(); return b.starts(Cue::pass)==1 && b.sound.log().spatial==2; }
    if (n=="away") { b.listen(); b.run(); f.count=0; return !b.value(); }
    if (n=="reflection") {
        f.shelter=true; f.hit(5,-1); b.run(); f.impact=0;
        for (int i=0;i<5;++i) CHECK(b.run()==Stereo{});
        auto v=b.run(); return !v[0] && v[1]>0;
    }
    if (n=="reverse") {
        f.shelter=true; f.hit(5,1); auto u=b.run(); f.impact=0;
        for (int i=0;i<5;++i) CHECK(b.run()==Stereo{});
        auto v=b.run(); return !u[0] && u[1] && v[0] && !v[1];
    }
    if (n=="exit") {
        f.shelter=true; f.hit(5,1); b.run(); f.impact=0; f.shelter=false; b.run();
        f.shelter=true; for (int i=0;i<7;++i) CHECK(b.run()==Stereo{});
        return true;
    }
    if (n=="outside") {
        f.hit(5,-1); b.run(); f.impact=0; for (int i=0;i<7;++i) CHECK(b.run()==Stereo{}); return true;
    }
    for (unsigned i=1;i<=32;++i) b.listen(i,Cue::pass,i);
    if (n=="bound") return f.count==6 && f.nearby[5].id==6;
    if (n=="priority") { b.listen(70,Cue::siren,72); return f.count==6 && f.nearby[0].id==72 && f.nearby[5].id==5; }
    if (n=="sort") { b.listen(10,Cue::rotor); b.listen(11,Cue::siren); b.listen(12,Cue::light);
        return f.nearby[0].cue==Cue::siren && f.nearby[1].cue==Cue::rotor && f.nearby[2].cue==Cue::light; }
    return false;
}

bool signal(N n) {
    Bench b; auto& f=b.f;
    if (n=="pager") { f.pager=true; auto v=b.run(); return v[0]>0 && v[1]==v[0] && !v[2] && b.sound.log().ducked==1; }
    if (n=="radar") { f.detector=true; b.run(); return b.starts(Cue::detector); }
    if (n=="camera") { f.photo=true; b.run(); return b.starts(Cue::photo); }
    if (n=="shop") { f.repair=true; b.run(); return b.starts(Cue::repair); }
    if (n=="fuel") { f.fill=true; b.run(); return b.starts(Cue::fill); }
    if (n=="heavy") { f.horn={Horn::heavy,15,1}; b.run(); b.run(); return b.starts(Cue::horn)==1; }
    if (n=="light") { f.horn={Horn::light,15,1}; b.run(); return b.starts(Cue::light); }
    if (n=="upgrade") { f.horn={Horn::enhanced,15,1}; b.run(); return b.starts(Cue::upgraded); }
    if (n=="lift") { f.horn={Horn::heavy,15,1}; b.run(); f.horn={}; return !b.value(); }
    if (n=="cab") { f.horn={Horn::light,15,1}; int x=b.value(); f.horn.volume=.5; return 2*b.value()==x; }
    if (n=="both") { f.horn={Horn::heavy,15,1}; f.reply=Cue::mafia; f.pager=true; b.listen(1,Cue::siren); b.listen(1,Cue::rotor);
        b.run(); return b.starts(Cue::horn) && b.starts(Cue::pager) && b.starts(Cue::mafia) && b.starts(Cue::rotor) && b.starts(Cue::siren); }
    if (n=="replace") {
        b.bank[index(Cue::driver)].pcm.resize(640,1200);
        f.reply=Cue::driver; b.run(); f.reply=Cue::police;
        auto v=b.run(); return v[0] && !v[2] && b.starts(Cue::police);
    }
    if (n=="duck") { b.only(Cue::horn); f.horn={Horn::heavy,15,1}; int x=b.value(); f.reply=Cue::rival;
        return b.value()<x && b.value()<x && b.starts(Cue::rival)==2; }
    if (n=="recover") { b.only(Cue::horn); f.horn={Horn::heavy,15,1}; f.pager=true; int x=b.value(); f.pager=false;
        return b.value()>x; }
    if (n=="water") { f.water=1; int x=b.value(); f.cabin=true; return b.value()<x && b.starts(Cue::water)==1; }
    if (n=="night") { f.water=1; int x=b.value(); f.night=true; return b.value()<x; }
    if (n=="inside") { f.water=1; f.shelter=true; return !b.value(); }
    if (n=="weather") { b.weather[0]=1000; auto v=b.run(); return v[0]==1000 && v[1]==v[0] && !v[2]; }
    if (n=="master") { b.engine(); b.weather[1]=1000; f.pager=true; b.console.command("master=0"); return b.run()==Stereo{}; }
    if (n=="track") { CHECK(b.console.append({24000,{1000}})); b.console.command("play");
        b.console.command("player=80"); return b.value()==800; }
    if (n=="player") { CHECK(b.console.append({24000,{1000}})); b.console.command("play");
        b.console.command("player=0"); b.engine(); return b.value()>0 && b.value()<1000; }
    if (n=="silence") { b.only(Cue::driver); b.engine(); f.pager=true; return b.run()==Stereo{}; }
    if (n=="clip") { b.engine(); b.weather[0]=32767; return b.value()==32767; }
    if (n=="negative") { b.bank[index(Cue::idle)].pcm[0]=-5000; b.weather[0]=-31000; b.engine(); return b.value()==-32768; }
    return false;
}

bool wheel(N n) {
    WheelPulse p;
    TripState a{},b{};
    auto step=[&](double hit=0,double side=0,unsigned power=100) { return p.step(a,b,hit,side,power); };
    if (n=="left") return step(12,1) && p.force<0;
    if (n=="right") return step(12,-1) && p.force>0;
    if (n=="cap") return step(1000) && p.force==1000 && p.ticks==24;
    if (n=="gain") return step(13,1,25) && p.force==-250;
    if (n=="disabled") return !step(13,1,0) && !p.force && !p.ticks;
    if (n=="discard") return step(10) && !step(0,0,0) && !p.force && !p.ticks;
    if (n=="ignore") return !step(.449) && !p.force;
    if (n=="short") return step(.45) && p.ticks==6;
    if (n=="hold") { CHECK(step(10)); int f=p.force; return !step(3,1) && p.force==f; }
    if (n=="override") return step(1) && step(7,1) && p.force<0;
    if (n=="expiry") { CHECK(step(5)); unsigned t=p.ticks; while (--t) { step(); CHECK(p.force); }
        return !step() && !p.ticks && !p.force; }
    if (n=="landing") { b.events=landed; a.vz=-9; return step() && p.ticks>10; }
    if (n=="wall") { a.drive.speed_m_s=12; b.events=impact; b.steering=.03; return step() && p.force<0; }
    if (n=="braking") { a.drive.speed_m_s=12; return !step(); }
    b.wheels[0].height=.1;
    if (n=="air") return !step();
    for (unsigned i=0;i<4;++i) b.wheels[i].contact=a.wheels[i].contact=true;
    if (n=="kerb") return step() && p.ticks==5 && p.force<0;
    if (n=="slope") { b.wheels[1].height=.1; return !step(); }
    if (n=="opposite") { b.wheels[3].height=.3; return step() && p.force>0; }
    if (n=="small") { b.wheels[0].height=.035; return !step(); }
    return false;
}
bool queue(N n) {
    StereoQueue q;
    Stereo a{},b{};
    for (unsigned i=0;i<a.size();++i) a[i]=std::int16_t(i+1);
    auto get=[&](std::size_t count=sizeof(Stereo)) {q.receive(reinterpret_cast<std::uint8_t*>(b.data()),count);};
    if (n=="empty") { b=a; get(); return b==Stereo{} && q.underruns()==1; }
    if (n=="wrap") { for (int i=0;i<80;++i) { CHECK(q.send(a)); get(); CHECK(a==b); } return !q.pending(); }
    if (n=="full") { for (int i=0;i<20;++i) CHECK(q.send(a)); return !q.send(a) && q.pending()==4000; }
    CHECK(q.send(a));
    if (n=="frames") return q.pending()==200;
    if (n=="odd") { get(3); return !b[0] && q.pending()==200 && q.underruns()==1; }
    if (n=="stereo") { get(4); return b[0]==1 && b[1]==2 && !b[2] && q.pending()==199; }
    if (n=="short") { get(4); get(); return b[0]==3 && b[397]==400 && !b[398] && !b[399] && q.underruns()==1; }
    return false;
}
bool run(N id) {
    auto part=id.find('_');
    if (part==id.npos) return false;
    auto prefix=id.substr(0,part),n=id.substr(part+1);
    if (prefix=="riff") return riff(n);
    if (prefix=="deck") return deck(n);
    if (prefix=="profile") return profile(n);
    if (prefix=="motor") return motor(n);
    if (prefix=="tyre") return tyre(n);
    if (prefix=="hit") return hit(n);
    if (prefix=="space") return space(n);
    if (prefix=="signal") return signal(n);
    if (prefix=="wheel") return wheel(n);
    return prefix=="queue" && queue(n);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,run); }
