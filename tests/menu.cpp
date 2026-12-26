#include "firm_stand.hpp"
#include <reht2/session/menu.hpp>
#include <reht2/session/trip_tape.hpp>
#include <reht2/session/career_tape.hpp>
#include <reht2/presentation/truck.hpp>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using K=Key;
using A=Action;
using N=std::string_view;
const std::vector<Choice> pool={{21,33,1,"ZIL"},{21,34,2,"ZIL"},{2,9,0,"VAN"}};
Menu main_menu(bool resume=false,bool career=true) {
    Menu m({},pool,resume,career);
    m.key(K::enter);
    return m;
}
void repeat(Menu& m,K k,int n=1) { while (n-->0) m.key(k); }
void select(Menu& m,unsigned i) { repeat(m,K::down,static_cast<int>(i)); m.key(K::enter); }
void game(Menu& m,int i) { m.key(K::enter); repeat(m,K::down,i); }
bool entry(N n) {
    Menu m({},pool,false,true);
    if (n=="logo") return m.screen().splash && !m.screen().inside;
    if (n=="timeout") { m.elapse(1099); CHECK(m.splash()); m.elapse(1); return !m.splash(); }
    if (n=="skip") { m.key(K::esc); return !m.splash() && m.launch()==Launch::waiting; }
    if (n=="click") { m.pointer(400,130,960,540,true); return !m.splash() && !m.screen().inside; }
    if (n=="repeat") { m.key(K::space,true); return m.splash(); }
    if (n=="reset") { m.elapse(~0u); return !m.splash() && Menu({},pool,false,true).splash(); }
    m.key(K::enter);
    if (n=="disabled") return !m.screen().nav[1].enabled;
    if (n=="empty") return !Menu({},{},false,true).screen().nav[0].enabled;
    if (n=="resume") { m=main_menu(true); select(m,1); return m.launch()==Launch::resume; }
    if (n=="skipload") { m.key(K::down); return m.screen().section==2; }
    if (n=="wrap") { m.key(K::up); return m.screen().section==6; }
    if (n=="cycle") { repeat(m,K::down,6); return !m.screen().section; }
    if (n=="exit") { m.key(K::esc); select(m,1); return m.launch()==Launch::quit; }
    if (n=="cancel") { repeat(m,K::esc,2); return !m.screen().inside && m.launch()==Launch::waiting; }
    if (n=="back") { m.key(K::esc); m.key(K::enter); return !m.screen().section; }
    if (n=="close") { m.close(); return m.launch()==Launch::quit; }
    if (n=="focus") { select(m,2); m.key(K::esc); return m.screen().section==3 && !m.screen().inside; }
    if (n=="help") { select(m,3); return m.screen().rows.size()==12; }
    if (n=="scroll") { select(m,3); repeat(m,K::down,10); return m.screen().offset==2; }
    if (n=="wheel") { select(m,3); m.wheel(1); return m.screen().cursor==11 && m.screen().offset==3; }
    if (n=="credits") { select(m,4); return m.screen().rows.size()==4 && m.screen().section==5; }
    if (n=="tab") { repeat(m,K::tab,2); return !m.screen().inside; }
    if (n=="hint") { game(m,2); auto h=m.screen().hint; m.key(K::right); return h!=m.screen().hint; }
    if (n=="start") { repeat(m,K::enter,2); m.key(K::esc); return m.launch()==Launch::start; }
    return false;
}

bool pointer(N n) {
    auto m=main_menu();
    auto at=[&](double x,double y,bool click=true,unsigned count=1){ m.pointer(x,y,960,540,click,count); };
    if (n=="hover") { at(53,206,false); return m.screen().section==2 && !m.screen().inside; }
    if (n=="key") { at(53,206,false); repeat(m,K::enter,2); return m.result().manual; }
    if (n=="tab") { at(53,206); return m.screen().section==2 && m.screen().inside; }
    if (n=="disabled") { at(60,162); return !m.screen().section && !m.screen().inside; }
    if (n=="resume") { m=main_menu(true); at(60,162); return m.launch()==Launch::resume; }
    if (n=="start") { at(330,118); return m.launch()==Launch::start; }
    if (n=="gap") { at(330,152); return m.launch()==Launch::waiting; }
    if (n=="edge") { at(920,124); return !m.screen().inside; }
    if (n=="left") { at(831,162); return m.result().slot==2; }
    if (n=="right") { at(885,163); return m.result().variant==34; }
    if (n=="scale") { m.pointer(1700,330,1920,1080,true); return m.result().slot==2; }
    if (n=="tall") { m.pointer(884,395,960,1000,true); return m.result().variant==34; }
    if (n=="wide") { m.pointer(1044,165,1280,540,true); return m.result().variant==34; }
    if (n=="bar") { m.pointer(53,165,1280,540,true); return !m.screen().inside; }
    if (n=="nan") { at(std::numeric_limits<double>::quiet_NaN(),118); return !m.screen().inside; }
    if (n=="hidden") { m.pointer(0,0,0,0,true); return !m.screen().inside; }
    if (n=="double") { at(874,164); at(874,164,true,2); return m.result().variant==34; }
    if (n=="through") { at(330,130); at(880,170); return m.result().variant==33; }
    if (n=="blocked") { at(61,205); at(392,202); at(45,128); return m.capture() && m.screen().section==2; }
    if (n=="scrolled") { select(m,1); m.wheel(1); at(410,122,false); return m.screen().cursor==15 && m.screen().offset==15; }
    return false;
}

bool setup(N n) {
    auto m=main_menu();
    auto v=service_stand::truck();
    auto variants=firm_stand::fleet();
    if (n=="trailer") { v.trailer_type_raw=1; return starters({v},{}).empty(); }
    if (n=="passive") { v.num_gear_raw=1; return starters({v},{}).empty(); }
    if (n=="civilians") {
        variants[0].police=true; variants[1].mafia=true; variants[2].trucker=false;
        variants[3].kind=VehicleKind::semitrailer; variants[4].price=0;
        auto list=starters({v},variants);
        return list.size()==1 && list[0].variant==5;
    }
    if (n=="paint") { game(m,1); m.key(K::right); return m.result().slot==21 && m.result().variant==34; }
    if (n=="model") { game(m,1); m.key(K::left); return m.result().slot==2 && m.result().variant==9; }
    if (n=="last") { GameSettings p; p.variant=34; return Menu(p,pool,false,true).result().variant==34; }
    if (n=="missing") { GameSettings p; p.slot=79; return Menu(p,pool,false,true).result().slot==21; }
    if (n=="cancel") { game(m,1); m.key(K::right); m.key(K::esc); return m.result().variant==33; }
    if (n=="switch") { game(m,1); m.key(K::right); m.key(K::tab); select(m,1); return m.result().variant==34; }
    if (n=="traffic") { game(m,3); repeat(m,K::right,20); return m.result().traffic==14; }
    if (n=="low") { game(m,3); repeat(m,K::left,20); return m.result().traffic==1; }
    if (n=="fair") { game(m,4); repeat(m,K::right,22); return m.result().fair==100; }
    if (n=="day") { game(m,5); repeat(m,K::left,22); return m.result().days==0; }
    if (n=="locale") { game(m,6); m.key(K::right); return m.result().gog; }
    if (n=="undo") { game(m,2); m.key(K::right); m.key(K::esc); return !m.result().arcade; }
    if (n=="free") { m=main_menu(false,false); game(m,2); return !m.screen().cursor && !m.screen().rows[2].enabled; }
    if (n=="quality") { select(m,2); repeat(m,K::right,4); return m.result().quality==3; }
    if (n=="sound") { select(m,2); select(m,2); return m.result().mute; }
    if (n=="camera") { select(m,2); select(m,1); return m.result().bonnet; }
    if (n=="lite") { select(m,2); select(m,3); return m.result().lite; }
    if (n=="revert") { select(m,2); repeat(m,K::left,2); m.key(K::esc); return m.result().quality==2; }
    using namespace service_stand;
    game(m,2);
    m.key(K::right);
    if (n=="pump" || n=="shop" || n=="charge" || n=="debt" || n=="twice" || n=="manual") {
        if (n=="manual") m.key(K::left);
        Stand stand(.5,n=="debt" ? 9*unit : rich);
        if (n=="shop") stand.worn(10000000);
        const auto mode=m.result().arcade ? M::arcade : M::manual;
        auto r=stand.at(n=="shop" ? south : north,3,mode);
        if (n=="manual") return r==R::ok && !stand.v.spent() && stand.u.fuel()==.5;
        CHECK(r==R::paid);
        if (n=="shop") return stand.v.spent()>0 && stand.u.tyres()==1;
        if (n=="charge") return stand.v.spent()==100*unit;
        if (n=="debt") return stand.v.spent()==9*unit && stand.u.fuel()==.545;
        if (n=="twice") return stand.at(north,3,mode)==R::unchanged && stand.v.receipts()==1;
        return stand.u.fuel()==1 && stand.v.receipts()==1;
    }
    return false;
}
bool remap(N n) {
    auto m=main_menu();
    select(m,1);
    if (n=="manual") { m.key(K::enter); return m.result().manual; }
    if (n=="default") return m.result().bindings.get(A::gas)==K::up;
    select(m,2);
    if (n=="capture") return m.capture();
    if (n=="cancel") { m.key(K::esc); return !m.capture() && m.screen().inside; }
    if (n=="conflict") { m.key(K::down); return m.capture() && m.result().bindings.get(A::gas)==K::up; }
    if (n=="reserved") { m.key(K::f1); return m.capture(); }
    if (n=="repeat") { m.key(K::g,true); return m.capture(); }
    m.key(K::g);
    const auto& b=m.result().bindings;
    if (n=="gas") return b.translate(K::g)==K::up;
    if (n=="released") return b.translate(K::up)==K::none;
    if (n=="help") return b.help(true,false,true)[1].find("G GAS")==0;
    if (n=="reset") { m.key(K::up); m.key(K::enter); return b.translate(K::up)==K::up; }
    if (n=="undo") { m.key(K::esc); return b.translate(K::g)==K::none; }
    if (n=="unused") return b.translate(K::f6)==K::f6;
    if (n=="combination") { auto k=*Keys::parse("G,LEFT,CTRL",b); return k[K::left] && k[K::ctrl] && k[K::up]; }
    if (n=="empty") return !(*Keys::parse("-",b))[K::up];
    if (n=="bad") return !Keys::parse("UP,BAD",b) && !Keys::parse("UP,",b);
    if (n=="num") return b.translate(*parse_key("NUM+"))==K::plus && *parse_key("NUM-")==K::minus;
    if (n=="scancodes") return code(K::s)==22 && code(K::home)==74 && code(K::minus)==86;
    if (n=="inverse") {
        for (unsigned i=0;i<Bindings::count;++i) {
            const auto key=b.get(static_cast<A>(i));
            CHECK(parse_key(key_name(key))==key);
        }
        return true;
    }
    select(m,4);
    m.key(K::q);
    if (n=="confirm") return b.translate(K::q)==K::enter && b.translate(K::enter)==K::none;
    if (n=="prompt") return b.help(true,true,true)[3].find("Q CONFIRM")==0;
    if (n=="steam") return b.help(true,false,true)[7].find("HOME ZOOM OUT")==0;
    if (n=="gog") return b.help(true,true,true)[7].find("HOME ZOOM IN")==0;
    return false;
}

void patch(std::vector<std::uint8_t>& bytes,unsigned at,unsigned value) {
    for (unsigned i=0;i<4;++i) bytes.at(at+i)=static_cast<std::uint8_t>(value>>(i*8));
    auto sum=session::detail::checksum({bytes.data(),bytes.size()-4});
    for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=static_cast<std::uint8_t>(sum>>(8*i));
}
bool prefs(N n) {
    GameSettings p;
    p.manual=p.arcade=p.bonnet=p.lite=p.mute=p.gog=true;
    p.slot=0; p.variant=150; p.fair=0; p.days=100; p.traffic=14; p.quality=3;
    CHECK(p.bindings.assign(A::gas,K::g) && p.bindings.assign(A::accept,K::up));
    auto bytes=p.save();
    auto read=[&] {return GameSettings::read({bytes.data(),bytes.size()});};
    auto next=read();
    CHECK(next);
    if (n=="fixed") return bytes.size()==128 && bytes[0]=='R' && bytes[3]=='I';
    if (n=="order") return bytes[12]==150 && !bytes[13] && !bytes[14] && !bytes[15];
    if (n=="save") return next->save()==bytes;
    if (n=="keys") return next->bindings.translate(K::g)==K::up && next->bindings.translate(K::up)==K::enter;
    if (n=="quality") return next->bonnet && next->mute && next->lite && next->quality==3;
    if (n=="rules") return next->manual && next->arcade && next->gog && !next->fair && next->days==100;
    if (n=="null") return !GameSettings::read({nullptr,bytes.size()});
    if (n=="short") { while (!bytes.empty()) { bytes.pop_back(); CHECK(!read()); } return true; }
    if (n=="long") bytes.push_back(1);
    else if (n=="corrupt") bytes[16]^=1;
    else if (n=="version") patch(bytes,4,0);
    else if (n=="magic") patch(bytes,0,1);
    else if (n=="slot") patch(bytes,8,80);
    else if (n=="variant") patch(bytes,12,10001);
    else if (n=="flow") patch(bytes,16,15);
    else if (n=="empty") patch(bytes,16,0);
    else if (n=="day") patch(bytes,20,101);
    else if (n=="rain") patch(bytes,24,101);
    else if (n=="lod") patch(bytes,28,4);
    else if (n=="flags") patch(bytes,32,64);
    else if (n=="duplicate") patch(bytes,36,code(K::down));
    else if (n=="invalid") patch(bytes,36,~0u);
    else if (n=="reserved") patch(bytes,36,code(K::pause));
    else if (n=="refuse") { p.traffic=15; return p.save().empty(); }
    else return false;
    return !read();
}

bool shift(N n) {
    const auto v=synthetic_vehicle();
    Shifter s;
    auto press=[&](K key,double speed=0) {return s.press(key,true,false,v,speed);};
    if (n=="neutral") return s.gear()==1 && s.couple({},true).pedals.manual==1;
    if (n=="automatic") return !s.press(K::a,false,false,v,0) && !s.couple({},false).pedals.manual;
    if (n=="bottom") return !press(K::z) && s.gear()==1;
    if (n=="up") return press(K::a) && s.gear()==2;
    if (n=="down") return press(K::a) && press(K::z) && s.gear()==1;
    if (n=="all") {
        while (press(K::a)) CHECK(s.gear()<=v.num_gear_raw);
        CHECK(s.gear()==4);
        while (press(K::z)) CHECK(s.gear()>0);
        return s.gear()==1;
    }
    if (n=="top") return press(K::a) && press(K::a) && press(K::a) && !press(K::a) && s.gear()==4;
    if (n=="s") return !press(K::s) && s.gear()==1;
    if (n=="first") return press(K::a) && press(K::a) && s.press(K::s,true,true,v,1) && s.gear()==2;
    if (n=="x") return press(K::x) && s.couple({},true).pedals.selector==Selector::reverse;
    if (n=="exit") return press(K::x) && press(K::x) && s.gear()==2;
    if (n=="moving") return !press(K::x,1) && !press(K::x,-1);
    if (n=="off") return press(K::space) && s.couple({{Selector::drive,300,0}},false).pedals.throttle==0;
    if (n=="dry") return press(K::space) && !s.press(K::space,true,false,v,0,false) && s.off();
    if (n=="restart") return press(K::space) && press(K::space) && !s.off();
    if (n=="reset") { press(K::x); press(K::space); s.reset({}); return !s.off() && s.gear()==1; }
    KeyPedals filter;
    auto step=[&](N chord,double speed=0) { return s.pedals(filter,*Keys::parse(chord,Bindings{}),speed); };
    if (n=="both") return step("LEFT,RIGHT").steer==0 && step("LEFT,CTRL,RIGHT").steer==0;
    if (n=="sharp") return step("CTRL,LEFT",30).steer==1000 && step("RIGHT,CTRL",30).steer==-1000;
    if (n=="speed") return step("LEFT",2).steer>step("LEFT",20).steer;
    if (n=="release") return step("H").horn && !step("-").horn;
    if (n=="horn") return step("H").horn && step("H").horn;
    if (n=="brake") { for (int i=0;i<40;++i) step("UP,DOWN",3); return step("DOWN",3).pedals.brake>0; }
    if (n=="back") { press(K::x); for (int i=0;i<60;++i) step("UP",-3); return step("UP",-3).pedals.throttle>0; }
    if (n=="load") { auto cmd=s.couple({{Selector::drive,100,50},0,true},true); return cmd.horn && cmd.pedals.brake==50; }
    return false;
}
bool physics(N n) {
    const auto v=service_stand::truck();
    DriveState s=*sim::initial_drive(v,{},0);
    DriverInput p{Selector::drive,1000,0,2};
    auto tick=[&](unsigned rate=120) { CHECK(sim::step_loaded(v,{1,rate},p,{},s)); };
    if (n=="max") { p.manual=5; return !sim::step_drive(v,{},p,s) && !s.tick; }
    if (n=="invalid") { p.manual=15; return !p.valid() && !sim::step_loaded(v,{},p,{},s); }
    if (n=="free") { for (unsigned i=0;i<19;++i) CHECK(sim::step_drive(v,{},p,s)); return s.speed_m_s>0 && s.gear==2; }
    if (n=="locked") { s.speed_m_s=40; s.gear=2; tick(); return s.gear==2 && !s.target; }
    if (n=="opposite") { s.speed_m_s=-1; tick(); return s.gear==1 && !s.target; }
    if (n=="coast") { s.speed_m_s=20; p.ignition_off=true; tick(); return s.speed_m_s<20 && s.speed_m_s>0 && !s.rpm; }
    if (n=="tach") { p.ignition_off=true; return !sim::tachometer(v,s,p); }
    if (n=="fuel") {
        auto u=*sim::VehicleUse::create(v,1);
        p.ignition_off=true; tick();
        return u.step(s,p,0) && u.fuel()==1 && !s.rpm && s.ignition_off;
    }
    if (n=="gear60" || n=="gear120" || n=="gear240") {
        const auto rate=n=="gear60" ? 60u : n=="gear120" ? 120u : 240u;
        for (unsigned i=0;i<rate*3/20;++i) { tick(rate); CHECK(!s.speed_m_s && s.gear==1 && s.target==2); }
        tick(rate);
        return s.gear==2 && s.speed_m_s>0 && (s.events&model::shifted);
    }
    tick();
    if (n=="begin") return s.shift_left==17 && s.target==2 && s.gear==1;
    if (n=="continue") { tick(); return s.shift_left==16 && s.target==2; }
    if (n=="interrupt") { p.manual=4; tick(); return s.shift_left==17 && s.target==4; }
    if (n=="reset") { p.manual=1; tick(); return !s.shift_left && !s.target && s.gear==1; }
    if (n=="restore") { Shifter lever; lever.reset(s); return lever.gear()==2; }
    for (unsigned i=0;i<120;++i) tick();
    if (n=="speed") return s.speed_m_s>0 && s.rpm>0 && s.gear==2;
    if (n=="rpm") return s.rpm==sim::tachometer(v,s,p);
    if (n=="cut") { p.ignition_off=true; tick(); return s.ignition_off && !s.rpm && s.gear==1; }
    if (n=="release") { p.manual=3; const auto before=s.speed_m_s; tick(); return s.speed_m_s<before && s.gear==1; }
    return false;
}
bool tape(N n) {
    TripInput keys{{Selector::drive,890,41,4,false},-370,true};
    if (n=="old" || n=="careerold") keys.pedals.manual=0;
    if (n=="off" || n=="careeroff") { keys.pedals.ignition_off=true; keys.pedals.manual=0; }
    if (n.substr(0,6)=="career") {
        auto data=Employment::start(firm_stand::fleet()[0],firm_stand::capital)->save({});
        auto t=CareerTape::begin(data).value();
        CHECK(t.sample(keys,DepotAction::load,true,false));
        auto b=t.save({});
        auto restored=CareerTape::read({b.data(),b.size()});
        CHECK(restored && restored->save({})==b);
        auto& run=restored->runs().front();
        if (n=="careerold") return b[4]==1 && !run.input.pedals.manual;
        if (n=="careergear") return b[4]==2 && run.input.pedals.manual==4;
        if (n=="careeroff") return b[4]==2 && run.input.pedals.ignition_off;
        if (n=="careerflags") return run.parked && !run.pilot && run.action==DepotAction::load && run.input.horn;
        if (n=="careerv1") { patch(b,4,1); return !valid_career_tape({b.data(),b.size()}); }
        return false;
    }
    TripTape t;
    CHECK(t.sample(keys,true));
    auto b=t.save(15,20,{},0);
    auto restored=TripTape::read({b.data(),b.size()});
    CHECK(restored && restored->save(15,20,{},0)==b);
    const auto& input=restored->runs()[0].input;
    if (n=="old") return b[4]==1 && !input.pedals.manual;
    if (n=="gear") return b[4]==2 && input.pedals.manual==4;
    if (n=="off") return b[4]==2 && input.pedals.ignition_off;
    if (n=="flags") return input.horn && input.steer==-370 && input.pedals.brake==41 && restored->runs()[0].parked;
    if (n=="v1") { patch(b,4,1); return !valid_trip_tape({b.data(),b.size()}); }
    if (n=="reserved") { patch(b,48,1u<<24 | 1u<<31); return !valid_trip_tape({b.data(),b.size()}); }
    if (n=="invalid") { patch(b,48,15u<<27); return !valid_trip_tape({b.data(),b.size()}); }
    if (n=="rle") return t.sample(keys,true) && t.runs().size()==1 && t.runs()[0].count==2;
    keys.pedals.manual=2;
    if (n=="split") return t.sample(keys,true) && t.runs().size()==2;
    keys.pedals.ignition_off=true;
    if (n=="cut") return t.sample(keys,true) && t.runs().size()==2;
    return false;
}

bool render(N n) {
    auto m=main_menu();
    if (n=="logo") m=Menu({},pool,false,true);
    else if (n=="help") select(m,3);
    else if (n=="keyboard") { select(m,1); select(m,2); }
    else if (n=="bottom") { select(m,1); m.key(K::up); }
    else if (n=="about") select(m,4);
    else if (n=="active") game(m,3);
    else if (n=="wide" || n=="tall" || n=="start") {}
    else return false;
    Scene s;
    float aspect=n=="wide" ? 4.f : n=="tall" ? .75f : 16.f/9;
    auto f=presentation::menu_frame(s,m.screen(),aspect);
    CHECK(presentation::validate(s,f.frame) && f.transforms.size()==1 && f.frame.commands.size()==1 && f.frame.commands.front().unlit);
    auto& mat=f.transforms[0];
    CHECK(std::abs(mat[0]*aspect-mat[5])<.000001 && mat[0]*960<2.00001 && mat[5]*540<2.00001);
    const auto& mesh=s.meshes[0];
    return mesh.vertices.size()>500 && mesh.vertices.size()<=65535;
}

bool terminal(N n) {
    auto base=service_stand::trip();
    auto route=base.route();
    RoadField field;
    field.to=route.to;
    field.goal=route.marks.back().xyz;
    field.links.emplace_back();
    auto point=field.goal;
    point[0]+=n=="far" ? 11 : n=="limit" ? 10 : 5;
    if (n=="height") point[2]+=3;
    route.marks.push_back({point,route.length()+unsigned(std::lround(1000*std::hypot(
        point[0]-field.goal[0],point[2]-field.goal[2])))});
    route.legs.push_back({"gate",route.length(),n!="plain"});
    route.receiver->centre=point;
    if (n=="other") route.receiver->centre[0]-=1;
    auto d=std::get<Delivery>(Delivery::create(base.order(),route,service_stand::truck()));
    CHECK(d.enable_race({},{}));
    if (n=="wrong") field.goal[1]+=.01;
    if (n=="town") field.to="0300";
    if (n=="key") ++field.dataset;
    const bool joined=d.enable_navigation(field,true);
    if (n=="offset" || n=="limit") return joined && !d.navigating() && d.route().marks.back().xyz==point;
    if (n=="once") return joined && !d.enable_navigation(field,true);
    return !joined;
}

bool run(N id) {
    auto prefix=id.substr(0,id.find('_'));
    auto n=id.substr(prefix.size()+1);
    if (prefix=="entry") return entry(n);
    if (prefix=="pointer") return pointer(n);
    if (prefix=="setup") return setup(n);
    if (prefix=="remap") return remap(n);
    if (prefix=="prefs") return prefs(n);
    if (prefix=="shift") return shift(n);
    if (prefix=="physics") return physics(n);
    if (prefix=="tape") return tape(n);
    if (prefix=="terminal") return terminal(n);
    return prefix=="render" && render(n);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,run); }
