#include "atomic.hpp"
#include <reht2/presentation/truck.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/film.hpp>
#include <reht2/session/menu.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using Ctrl=Transport;
using K=Key;
using Name=std::string_view;
using Bytes=std::vector<std::uint8_t>;
void require(bool ok) { if (!ok) throw std::runtime_error("bad fixture"); }

FilmFrame frame(unsigned tick) {
    FilmFrame f;
    f.tick=tick; f.room="room_db_018"; f.slot=21; f.state.free_drive=true;
    f.state.x=4567.25+.125*tick; f.state.y=-5467.375; f.state.z=451.5;
    f.state.drive.tick=7000000000ull+tick;
    f.state.drive.gear=3; f.state.drive.rpm=1400; f.state.contacts=4;
    f.state.wheels[1]={.5,450,true};
    f.state.tip.angle=.125; f.sight={-.25,1.25,4.75,2};
    f.state.dents[2]=tick>=4 ? 2 : 0;
    f.state.events=tick==4 ? unsigned(model::impact) : 0u;
    f.parked=tick==0; f.cabin=tick==8; f.event=6;
    f.job=true; f.balance=-39999999995ll;
    f.panel={-987,550,4,32,12,5,11,true};
    f.order=tick<32; f.from="0104"; f.to="1000"; f.kg=6800;
    f.bill={Phase::driving,1,2,tick,4800,12000,.5,.75,.625};
    f.climate=true; f.sky.tick=10000000000ull+tick; f.sky.day=8;
    f.sky.color.sky[2]=.75; f.sky.rain=.125; f.sky.swipe=tick==4; f.sky.night=true; f.sky.lights=Beam::high;
    f.sound.impact=f.state.events ? 18 : 0; f.sound.horn={Horn::heavy,200,.5};
    f.sound.shot=tick==8; f.sound.bullet=tick==12; f.sound.reply=Cue::mafia;
    f.sound.nearby.push_back({1234,Cue::siren,.125,-.5,1.5});
    f.cast.push_back({FilmActor::Kind::vehicle,41,4,{20.,30.,-5.,1.5},151.5});
    if (tick>=4) f.cast.push_back({FilmActor::Kind::helicopter,0,0,{0,1,35,0},14.25});
    if (tick%12==8) f.cast.push_back({FilmActor::Kind::object,57,0,{1,2,3},0});
    return f;
}
Bytes bytes(const Film& v) { return {v.bytes().data,v.bytes().data+v.bytes().size}; }
Film sample(unsigned last=12) {
    Film movie(777,123);
    for (unsigned i=0;i<last;i+=4) require(movie.append(frame(i)));
    require(movie.append(frame(last)) && movie.finish());
    return movie;
}
bool playback(Name n) {
    Projector p(301);
    if (n=="start") return p.speed()==10 && p.position()==0 && p.running();
    if (n=="empty") return Projector(0).closed() && !Projector(0).running();
    if (n=="still") return !Projector(1).closed() && !Projector(1).running();
    if (n=="short") { p.elapse(33333); return !p.position(); }
    if (n=="carry") { p.elapse(33333); p.elapse(1); return p.position()==1; }
    if (n=="frame") { p.command(Ctrl::next); return p.position()==1 && !p.speed(); }
    if (n=="clamp") { p.command(Ctrl::previous); return p.position()==0 && !p.speed(); }
    if (n=="jump") { p.seek(99999); return p.position()==300 && !p.running(); }
    if (n=="long") { p.elapse(0xffffffffu); return p.position()==300 && !p.speed(); }
    if (n=="max") { Projector v(Film::max_frames); v.elapse(0xffffffffu); return v.position()==128849; }
    if (n=="focus") { p.focus(false); p.elapse(1000000); return !p.running() && p.speed()==10 && !p.position(); }
    if (n=="recover") { p.focus(false); p.elapse(500000); p.focus(true); p.elapse(500000); return p.position()==15; }
    if (n=="micro") { for (unsigned i=0;i<1000;++i) p.elapse(100); return p.position()==3; }
    p.elapse(2000000);
    if (n=="normal") return p.position()==60;
    if (n=="stop") { p.command(Ctrl::pause); p.elapse(2000000); return p.position()==60 && !p.speed(); }
    if (n=="step") { p.command(Ctrl::previous); p.elapse(3000000); return p.position()==59 && !p.speed(); }
    if (n=="home") { p.command(Ctrl::home); return p.position()==0 && !p.speed(); }
    if (n=="faster") { p.command(Ctrl::faster); p.elapse(1000000); return p.position()==99 && p.speed()==13; }
    if (n=="slower") { p.command(Ctrl::slower); p.elapse(1000000); return p.position()==84 && p.speed()==8; }
    if (n=="fraction") { p.elapse(30000);p.command(Ctrl::pause);p.command(Ctrl::play);p.elapse(4000);return p.position()==60; }
    if (n=="end") { p.seek(300); p.command(Ctrl::next); return p.position()==300 && !p.speed(); }
    if (n=="exit") { p.command(Ctrl::exit); p.command(Ctrl::next); p.seek(1); p.elapse(3000000); return p.position()==60 && !p.speed() && p.closed(); }
    p.command(Ctrl::reverse);
    if (n=="back") { p.elapse(1000000); return p.position()==30 && p.speed()==-10; }
    if (n=="rewind") { p.elapse(2500000); return p.position()==0 && p.speed()==0; }
    if (n=="pivot") { p.elapse(500000);p.command(Ctrl::play);p.elapse(500000);return p.position()==60; }
    if (n=="backstep") { p.command(Ctrl::next); return p.position()==61 && !p.running(); }
    if (n=="negative") { p.command(Ctrl::slower); p.elapse(1000000); return p.position()==21 && p.speed()==-13; }
    if (n=="negative_slow") { p.command(Ctrl::faster); p.elapse(1000000); return p.position()==36 && p.speed()==-8; }
    return false;
}
bool roundtrip(Name n) {
    auto film=sample(253);
    auto loaded=Film::open(bytes(film),777,123);
    require(loaded && loaded->ready() && loaded->ticks()==253 && loaded->count()==65);
    const auto& v=*loaded;
    if (n=="tail") return v.at(64)->tick==253;
    if (n=="bounds") return !v.at(65) && !v.at(9999999);
    if (n=="seek") {
        for (auto k:{31,1,63,59,32,29,60,30,0,61,24,64,2}) {
            if (v.at(unsigned(k))->state.x!=frame(std::min(4u*unsigned(k),253u)).state.x) return false;
        }
        return true;
    }
    if (n=="reverse") {
        for (unsigned i=v.count();i--;) if (v.at(i)->tick!=std::min(4*i,253u)) return false;
        return true;
    }
    if (n=="packed") return v.bytes().size<9000;
    if (n=="copy") return bytes(v)==bytes(film);
    const auto a=v.at(0).value(),b=v.at(1).value(),c=v.at(2).value();
    if (n=="actor") return b.cast.size()==2 && b.cast[0].slot==41 && b.cast[0].travel==151.5;
    if (n=="air") return b.cast[1].kind==FilmActor::Kind::helicopter && b.cast[1].cab.z==35;
    if (n=="spawn") return a.cast.size()==1 && c.cast.size()==3 && c.cast.back().slot==57;
    if (n=="despawn") return v.at(3)->cast.size()==2 && c.cast.size()==3;
    if (n=="camera") return c.cabin && !b.cabin && c.sight.orbit==1.25 && c.sight.glance==-.25;
    if (n=="money") return a.balance==-39999999995ll && c.panel.cash==-987;
    if (n=="hud") return a.panel.title==32 && a.panel.value==4 && a.panel.amount==550;
    if (n=="bill") return c.order && c.from=="0104" && c.to=="1000" && c.kg==6800 && c.bill.integrity==.75;
    if (n=="remove") return !v.at(8)->order && v.at(8)->from.empty() && v.at(7)->order;
    if (n=="sky") return a.sky.night && a.sky.day==8 && a.sky.color.sky[2]==.75 && a.sky.lights==Beam::high;
    if (n=="rain") return b.sky.swipe && !c.sky.swipe && c.sky.rain==.125;
    if (n=="impact") return b.state.events==model::impact && !c.state.events && b.sound.impact==18;
    if (n=="dent") return !a.state.dents[2] && b.state.dents[2]==2 && c.state.dents[2]==2;
    if (n=="turn") return a.state.tip.angle==.125 && c.state.wheels[1].compression==.5;
    if (n=="clock") return b.state.drive.tick==7000000004ull && b.sky.tick==10000000004ull;
    if (n=="engine") return b.state.drive.rpm==1400 && b.state.drive.gear==3;
    if (n=="handbrake") return a.parked && !b.parked;
    if (n=="room") return b.room=="room_db_018" && b.event==6 && b.state.free_drive;
    if (n=="voice") return b.sound.nearby.at(0).pan==-.5 && b.sound.reply==Cue::mafia;
    if (n=="shot") return !c.sound.bullet && c.sound.shot && v.at(3)->sound.bullet;
    if (n=="horn") return a.sound.horn.sound==Horn::heavy && a.sound.horn.volume==.5;
    return false;
}
bool safety(Name n) {
    auto film=sample();
    auto data=bytes(film);
    if (n=="seal") {
        Film clipped(777,123,data.size());
        for (unsigned tick=0;tick<=12;tick+=4) require(clipped.append(frame(tick)));
        require(!clipped.append(frame(16)) && clipped.finish() && bytes(clipped)==data);
        auto opened=Film::open(bytes(clipped),777,123);
        return opened && opened->ticks()==12 && opened->count()==4 &&
               !film.finish() && !film.append(frame(16)) && bytes(film)==data;
    }
    if (n=="empty") return !Film(1,1).finish();
    if (n=="zero") return Film::open(bytes(sample(0)),777,123)->count()==1;
    if (n=="short") return sample(1).ticks()==1;
    if (n=="dataset") return !Film::open(data,778,123);
    if (n=="edition") return !Film::open(data,777,124);
    if (n=="truncate") {
        for (std::size_t i=0;i<data.size();++i)
            if (Film::open({data.data(),data.data()+i},777,123)) return false;
        return true;
    }
    if (n=="corrupt") {
        for (std::size_t i=0;i<data.size();i+=17) {
            data[i]^=7;
            if (Film::open(data,777,123)) return false;
            data[i]^=7;
        }
        return true;
    }
    data.resize(data.size()-4);
    if (n=="magic") data[0]='A';
    else if (n=="version") data[4]=2;
    else if (n=="count") data[24]=0;
    else if (n=="extra") data.push_back(1);
    else if (n=="shorter") data.pop_back();
    else if (n=="long") data[31]=255;
    else if (n=="packed") data[32]=129;
    else if (n=="slots") data[37]=255;
    else if (n=="tick") data[33]=4;
    else if (n=="missing") data[24]=2;
    else return false;
    auto sum=session::detail::checksum({data.data(),data.size()});
    for (unsigned i=0;i<4;++i) data.push_back(static_cast<std::uint8_t>(sum>>(8*i)));
    return !Film::open(data,777,123);
}
bool reject(Name n) {
    Film v(11,14);
    auto f=frame(0);
    if (n=="duplicate") { require(v.append(f)); }
    else if (n=="gap") { require(v.append(f));f.tick=5; }
    else if (n=="partial") { require(v.append(f) && v.append(frame(2)));f.tick=8; }
    else if (n=="start") f.tick=1;
    else if (n=="nan") f.state.x=std::numeric_limits<double>::quiet_NaN();
    else if (n=="inf") f.cast[0].cab.z=std::numeric_limits<double>::infinity();
    else if (n=="room") f.room="room_../../";
    else if (n=="label") f.room=std::string(66,'z');
    else if (n=="path") f.from="../";
    else if (n=="world") f.room.clear();
    else if (n=="contact") f.state.contacts=5;
    else if (n=="gear") f.state.drive.gear=15;
    else if (n=="slot") f.slot=256;
    else if (n=="dent") f.state.dents[1]=5;
    else if (n=="speed") f.state.drive.speed_m_s=5000;
    else if (n=="zoom") f.sight.zoom=0;
    else if (n=="panel") f.panel.title=93;
    else if (n=="deadline") f.bill.deadline=0;
    else if (n=="place") f.bill.total=0;
    else if (n=="wallet") f.balance=std::numeric_limits<std::int64_t>::min();
    else if (n=="sound") f.sound.nearby.resize(7);
    else if (n=="gain") f.sound.nearby.front().gain=-1;
    else if (n=="pan") f.sound.nearby.front().pan=1.1;
    else if (n=="actor") f.cast.resize(257);
    else if (n=="air") f.cast[0].kind=FilmActor::Kind::helicopter;
    else if (n=="object") { f.cast[0].kind=FilmActor::Kind::object; f.cast[0].slot=58; }
    else if (n=="lamps") f.cast[0].lamps=8;
    else if (n=="zone") f.sky.zone=9;
    else if (n=="clock") f.sky.second=86401;
    else if (n=="stray") f.job=false;
    else return false;
    const auto before=bytes(v);
    return !v.append(f) && bytes(v)==before;
}
bool library(Name n) {
    Menu m({},{{21,1,1,"ZIL"}},false,false);
    m.library({"Home","Wall"});
    m.elapse(1100);
    auto key=[&](K k){m.key(k);};
    key(K::f9);
    if (n=="open") return m.screen().section==7 && m.screen().inside && m.screen().rows.size()==5;
    if (n=="next") { key(K::down);key(K::enter);return m.recording().empty(); }
    if (n=="back") { key(K::esc);return !m.screen().inside; }
    if (n=="empty") { m.library({},true); key(K::up);key(K::enter);return m.launch()==Launch::waiting; }
    if (n=="demo") { key(K::down);key(K::down);key(K::enter);return m.pending()=="Home" && m.launch()==Launch::demo; }
    if (n=="mouse") { m.pointer(400,248,960,540,true);return m.pending()=="Home" && m.launch()==Launch::play; }
    if (n=="scroll") { key(K::up);return m.screen().cursor==4; }
    if (n=="wheel") { m.wheel(-1); return m.screen().cursor==1; }
    if (n=="play" || n=="del" || n=="cancel" || n=="erase" || n=="replace" || n=="reject") {
        key(K::up);
        if (n=="play") { key(K::enter);return m.pending()=="Wall" && m.launch()==Launch::play; }
        key(K::del);
        if (n=="del") return m.launch()==Launch::waiting && m.screen().capture && m.pending()=="Wall";
        if (n=="cancel") { key(K::esc); return m.launch()==Launch::waiting && m.pending().empty(); }
        key(K::down); key(K::enter);
        if (n=="erase") return m.launch()==Launch::remove && m.pending()=="Wall";
        if (n=="reject") { m.returned({"Home","Wall"},false); return m.launch()==Launch::waiting && m.screen().rows.size()==5; }
        m.returned({"Home"},true);
        key(K::enter);
        return m.pending()=="Home" && m.launch()==Launch::play;
    }
    key(K::enter);
    if (n=="edit") return m.editing();
    if (n=="blank") { key(K::enter); return m.editing(); }
    if (n=="invalid") { m.text("A/B"); key(K::enter);return m.editing(); }
    if (n=="existing") { m.text("Home"); key(K::enter);key(K::enter); return m.recording().empty(); }
    m.text("Гора"); key(K::back); m.text("ный"); key(K::enter);
    if (n=="utf") return m.screen().rows[0].value=="Горный" && m.screen().cursor==1;
    key(K::enter);
    if (n=="toggle") { key(K::enter);return m.recording().empty() && !m.screen().recording; }
    if (n=="armed") return m.screen().recording && m.recording()=="Горный";
    if (n=="decline") { key(K::up);key(K::enter);m.text("B");key(K::esc);return m.recording()=="Горный"; }
    if (n=="rename") { key(K::up);key(K::enter);m.text("B");key(K::enter);return m.recording().empty(); }
    if (n=="launch") {
        key(K::tab); key(K::down); key(K::enter); key(K::enter);
        return m.launch()==Launch::start && m.recording()=="Горный";
    }
    if (n=="geometry") {
        Scene scene;
        auto view=presentation::menu_frame(scene,m.screen(),16.f/9);
        return presentation::validate(scene,view.frame);
    }
    return false;
}
bool ui(Name n) {
    if (n=="latin") return film_name("Road 01");
    if (n=="cyrillic") return film_name("ЗИЛ в Горном");
    if (n=="empty") return !film_name("");
    if (n=="dot") return !film_name("..");
    if (n=="space") return !film_name("ABC ");
    if (n=="colon") return !film_name("C:drive");
    if (n=="slash") return !film_name("foo/bar");
    if (n=="backslash") return !film_name("foo\\bar");
    if (n=="limit") return film_name(std::string(22,'a')) && !film_name(std::string(23,'a'));
    if (n=="truncated") return !film_name("\xd0");
    if (n=="badutf") return !film_name("\xd1\xab");
    if (n=="zero") return !Projector::button(0,0,0,0);
    if (n=="letterbox") return !Projector::button(126,337,640,360) && Projector::button(161,337,640,360)==Ctrl::home;
    if (n=="aspect") return Projector::button(250,710,960,960)==Ctrl::home;
    if (n=="edge") return !Projector::button(741,490,960,540) && !Projector::button(400,522,960,540);
    if (n=="unknown") return !transport("drop");
    if (n=="bar") {
        Scene scene;
        const auto bar=presentation::append_transport(scene);
        auto f=presentation::TruckFrame{presentation::collect(scene,{},{1,0,0}),{}};
        f.transforms.resize(scene.meshes.size());
        require(presentation::validate(scene,f.frame));
        presentation::show_transport(f,bar,760,800,-10,16.f/9);
        const auto& m=f.transforms.at(bar.cursor);
        return f.frame.commands.size()==18 && m[12]+220*m[0]>0;
    }
    if (n=="record") {
        Scene scene;
        const auto mesh=presentation::append_rec(scene);
        presentation::TruckFrame f{presentation::collect(scene,{},{1,0,0}),{}};
        f.transforms.resize(scene.meshes.size());
        presentation::show_rec(f,mesh,16.f/9);
        return f.frame.commands.front().unlit && f.transforms.at(mesh)[12]>.5f;
    }
    return false;
}
bool test(Name key) {
    const auto dot=key.find('.');
    if (dot==key.npos) return false;
    const auto group=key.substr(0,dot),n=key.substr(dot+1);
    if (group=="clock") return playback(n);
    if (group=="codec") return roundtrip(n);
    if (group=="file") return safety(n);
    if (group=="invalid") return reject(n);
    if (group=="menu") return library(n);
    if (group=="ui") return ui(n);
    if (group=="rate") {
        for (int sign:{1,-1}) {
            Projector p(301);
            if (sign<0) p.command(Ctrl::reverse);
            constexpr int down[]={8,6,4,2,1,0,-1,-2,-3,-5,-7,-9,-11,-14,-17,-20,-23,-23};
            constexpr int up[]={13,16,19,22,22};
            const bool increasing=n.front()=='p';
            const auto idx=unsigned(std::stoul(std::string(n.substr(1))));
            if (!idx || idx>(increasing ? 5u : 18u)) return false;
            for (unsigned i=0;i<idx;++i) p.command(increasing==(sign>0) ? Ctrl::faster : Ctrl::slower);
            if (p.speed()!=sign*(increasing ? up[idx-1] : down[idx-1])) return false;
        }
        return true;
    }
    if (group=="button") {
        constexpr Ctrl order[]={Ctrl::home,Ctrl::previous,Ctrl::slower,Ctrl::reverse,Ctrl::pause,
                                Ctrl::play,Ctrl::faster,Ctrl::next,Ctrl::exit};
        const auto cmd=transport(n);
        for (unsigned i=0;i<9;++i) if (order[i]==cmd)
            return Projector::button(248+58*i,505,960,540)==cmd;
    }
    return false;
}
}
int main(int argc,char** argv) {
    if (argc==2 && Name(argv[1])=="--rates") {
        for (auto initial:{Ctrl::reverse,Ctrl::pause,Ctrl::play}) for (auto action:{Ctrl::faster,Ctrl::slower}) {
            Projector p(8); p.command(initial);
            std::cout << unsigned(initial) << ' ' << unsigned(action);
            for (int i=0;i<32;++i) { p.command(action); std::cout << ' ' << p.speed(); }
            std::cout << '\n';
        }
        return 0;
    }
    try { return atomic_main(argc,argv,test); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
