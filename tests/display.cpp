#include "atomic.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/terrain.hpp>
#include <reht2/model/roam.hpp>
#include <reht2/assets/font.hpp>
#include <reht2/session/menu.hpp>
#include <reht2/presentation/display.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace presentation;
using K=Key;
using N=std::string_view;
using Bytes=std::vector<std::uint8_t>;
base::ByteView view(const Bytes& b) { return {b.data(),b.size()}; }

bool settings(N n) {
    GameSettings s;
    auto& d=s.display;
    if (n=="base") return !d.extended() && d.valid() && d.size(false).width==1280 && d.size(false).height==720;
    if (n=="lite") return d.size(true).width==640 && d.size(true).height==360 && d.size(true).bits==32;
    if (n=="legacy") return s.save().size()==128 && s.save()[4]==1 && GameSettings::read(view(s.save()))->save()==s.save();
    if (n=="modes") {
        const unsigned w[]={640,800,1024,1600};
        for (d.mode=1;d.mode<5;++d.mode) {
            const auto v=d.size(true);
            if (v.width!=w[d.mode-1] || v.height*4!=3*v.width || v.bits!=16 || d.size(false).width!=v.width) return false;
        }
        return true;
    }
    if (n=="ranges") {
        for (float v:{115.f,210.f,320.f,480.f}) {
            if (v==115.f) d.distance=0;
            if (d.range()!=v) return false;
            ++d.distance;
        }
        return !d.valid() && d.range()==210.f;
    }
    d={4,2,3,1,4096};
    auto bytes=s.save();
    if (n=="size") return d.extended() && bytes.size()==148 && bytes[4]==2;
    if (n=="fields") return bytes.at(124)==4 && bytes[128]==2 && bytes[132]==3 && bytes[136]==1 && bytes[141]==16;
    if (n=="restore") return GameSettings::read(view(bytes))->save()==bytes;
    if (n=="mismatch") { bytes[4]=1; return !GameSettings::read(view(bytes)); }
    if (n=="short") { bytes.resize(128); return !GameSettings::read(view(bytes)); }
    if (n=="extra") { bytes.push_back(0); return !GameSettings::read(view(bytes)); }
    if (n=="corrupt") { bytes[140]^=2; return !GameSettings::read(view(bytes)); }
    if (n=="mode") d.mode=5;
    else if (n=="distance") d.distance=4;
    else if (n=="mirrors") d.mirrors=3;
    else if (n=="effects") d.effects=4;
    else if (n=="memory") d.budget=4097;
    else if (n=="tiny") d.budget=1;
    else return false;
    return s.save().empty();
}

Menu panel(unsigned row=4) {
    Menu m({},{{21,1,1,"ZIL"}},false,true);
    m.elapse(1100);
    m.key(K::down); m.key(K::down); m.key(K::enter);
    for (unsigned i=0;i<row;++i) m.key(K::down);
    return m;
}
bool video(N n) {
    auto m=panel();
    if (n=="rows") return m.screen().section==3 && m.screen().rows.size()==9 && m.screen().cursor==4;
    if (n=="same") { m.key(K::enter); return !m.preview(); }
    if (n=="forward") { m.key(K::right); return m.selected_mode()==1; }
    m.key(K::left);
    if (n=="candidate") return m.selected_mode()==4 && !m.live_mode() && !m.result().display.mode;
    if (n=="wrap") { m.key(K::right); return !m.selected_mode(); }
    m.key(K::enter);
    if (n=="prompt") return m.preview()==10000 && m.screen().rows.size()==2 && m.live_mode()==4;
    if (n=="draft") return !m.result().display.mode && m.result().save().size()==128;
    if (n=="enter") { m.key(K::enter); return !m.preview() && m.result().display.mode==4; }
    if (n=="late") { m.elapse(9999); m.key(K::pad_enter); m.elapse(1); return m.result().display.mode==4; }
    if (n=="counter") return !m.elapse(999) && m.elapse(1) && m.preview()==9000;
    if (n=="final") { m.elapse(9999); return m.preview()==1 && m.screen().hint.find(" 1 ")!=N::npos; }
    if (n=="escape") m.key(K::esc);
    else if (n=="fail") m.unavailable();
    else if (n=="expiry") m.elapse(10000);
    else if (n=="skip") m.elapse(0xffffffffu);
    else if (n=="no") m.pointer(400,165,960,540,true);
    else if (n=="yes") { m.pointer(400,130,960,540,true); return m.result().display.mode==4; }
    else if (n=="guard") { m.pointer(400,154,960,540,true); return m.preview()==10000; }
    else if (n=="repeat") { m.key(K::enter,true); return m.preview()==10000; }
    else if (n=="lock") {
        for (auto k:{K::up,K::tab,K::right,K::space,K::down}) m.key(k);
        m.wheel(1); return m.live_mode()==4 && m.preview()==10000;
    } else if (n=="reset") { m.key(K::enter); m.key(K::esc); return !m.result().display.mode && !m.selected_mode(); }
    else if (n=="widescreen") {
        m.key(K::enter); m.key(K::up); m.key(K::enter);
        return !m.live_mode() && m.result().lite;
    } else return false;
    return !m.preview() && m.selected_mode()==3 && m.result().display.mode==3 && m.screen().hint.find("1024")!=N::npos;
}
bool adjust(N n) {
    auto m=panel(5);
    const auto& d=m.result().display;
    m.key(K::left);
    if (n=="both") return d.mirrors==2;
    if (n=="single") { m.key(K::left); return d.mirrors==1; }
    if (n=="none") { m.key(K::right); return d.mirrors==0; }
    m.key(K::down); m.key(K::right);
    if (n=="range") return d.distance==2 && d.mirrors==2;
    m.key(K::down); m.key(K::right);
    if (n=="off") return !d.effects;
    if (n=="trails") { m.key(K::enter); return d.effects==1; }
    if (n=="shine") { m.key(K::right); m.key(K::right); return d.effects==2; }
    m.key(K::down); m.key(K::left);
    if (n=="high") return d.budget==64;
    if (n=="cycle") {
        for (unsigned value:{0u,2u,4u,8u,16u,32u,64u}) { m.key(K::right); if (d.budget!=value) return false; }
        return true;
    }
    if (n=="rollback") { m.key(K::esc); return !d.extended(); }
    if (n=="retain") { m.key(K::tab); return d.budget==64 && !d.effects && d.distance==2 && d.mirrors==2; }
    if (n=="plus") { m.pointer(875,430,960,540,true); return !d.budget; }
    if (n=="minus") { m.pointer(830,430,960,540,true); return d.budget==32; }
    return false;
}
bool hints(N n) {
    auto m=panel();
    if (n.size()==3 && (n.substr(0,2)=="en" || n.substr(0,2)=="ru") && n[2]>='0' && n[2]<='8') {
        const unsigned i=unsigned(n[2]-'0');
        const bool en=n[0]=='e';
        m.language(en);
        const char* english[]={"RES ","CAB","SOUND","WIDE","TEST","MIRRORS","METRES","PARTICLES","BYTES"};
        const char* russian[]={"RES","КАБИН","ЗВУК","16 К 9","ПРОБЫ","ЗЕРКАЛА","МЕТРАХ","ЧАСТИЦЫ","ОБЪЕМ"};
        m.pointer(430,130+i*38,960,540,false);
        m.elapse(650);
        return m.tip_visible() && m.screen().cursor==i && m.screen().hint.find(en ? english[i] : russian[i])!=N::npos;
    }
    m.pointer(440,280,960,540,false);
    if (n=="delay") return !m.elapse(649) && !m.tip_visible() && m.elapse(1) && m.tip_visible();
    if (n=="move") { m.elapse(610); m.pointer(700,278,960,540,false); return m.elapse(40) && m.tip_visible(); }
    if (n=="next") { m.elapse(610); m.pointer(440,321,960,540,false); return !m.elapse(40) && !m.tip_visible(); }
    m.elapse(650);
    if (n=="click") m.pointer(440,280,960,540,true);
    else if (n=="key") m.key(K::down);
    else if (n=="wheel") m.wheel(-1);
    else if (n=="leave") m.leave_pointer();
    else if (n=="bar") m.pointer(440,2,960,720,false);
    else if (n=="zero") m.pointer(440,280,0,540,false);
    else if (n=="gap") m.pointer(440,154,960,540,false);
    else if (n=="disabled") m.pointer(90,160,960,540,false);
    else if (n=="nav") {
        m.language(true); m.pointer(90,243,960,540,false);
        return m.elapse(650) && m.screen().hint=="SET DISPLAY AND AUDIO";
    } else if (n=="scale") {
        m.pointer(880,828,1920,1080,false); m.elapse(650);
        return m.tip_visible() && m.screen().cursor==7;
    } else return false;
    m.elapse(800);
    return !m.tip_visible();
}

Bytes bitmap(bool indexed,bool top) {
    constexpr unsigned w=64,h=48;
    const unsigned start=indexed ? 24 : 18,step=indexed ? 1 : 2;
    Bytes b(start+w*h*step);
    b[1]=indexed; b[2]=indexed ? 1 : 2;
    if (indexed) { b[5]=2; b[7]=24; }
    b[12]=w; b[14]=h; b[16]=indexed ? 8 : 16; b[17]=top ? 32 : 0;
    for (unsigned j=0;j<3;++j) {
        const auto row=top ? 12+j : h-13-j;
        const unsigned p=start+(row*w+4)*step+step-1;
        b[p+(j==0 ? 1 : j==1 ? 0 : 3)*step]=1;
        if (!j) b[p+2*step]=1;
    }
    return b;
}
bool glyph(N n) {
    const bool indexed=n!="rgb" && n!="footer" && n!="bad_footer" && n!="end" && n!="extra";
    auto b=bitmap(indexed,n!="flip");
    if (n=="truncated") b.pop_back();
    else if (n=="header") b.resize(16);
    else if (n=="empty") b.clear();
    else if (n=="origin") b[17]|=16;
    else if (n=="width") b[12]=65;
    else if (n=="height") b[14]=16;
    else if (n=="huge") b[15]=3;
    else if (n=="bits") b[16]=32;
    else if (n=="encoding") b[2]=9;
    else if (n=="palette") b[7]=16;
    else if (n=="index") b[24]=2;
    else if (n=="base") b[3]=3;
    else if (n=="id") b[0]=255;
    else if (n=="tail") b.push_back(1);
    else {
        if (!indexed && n!="rgb") {
            b.insert(b.end(),{'P','F','R','M',28,0,0,0});
            b.resize(b.size()+28);
            b.insert(b.end(),{'E','N','D','R',0,0,0,0});
            if (n=="bad_footer") b[b.size()-40]=27;
            if (n=="end") b.back()=1;
            if (n=="extra") b.push_back(0);
        }
        auto f=assets::font(view(b),n!="latin");
        if (n=="bad_footer" || n=="end" || n=="extra") return !f;
        if (!f || !f->valid()) return false;
        if (n=="shape") return f->width==4 && f->height==2 && f->ink.size()==512;
        if (n=="guide") return f->start['A']==1 && f->advance['A']==4 && f->advance['B']==5;
        if (n=="flip" || n=="rgb" || n=="footer") return f->ink[130]==1 && f->ink[131]==8;
        if (n=="lines") return f->measure("AB\nAAA")==12 && f->measure("AB\n")==9;
        if (n=="blank") return !f->measure("") && !f->measure("\n");
        if (n=="yo") return f->code(0x401)==168 && f->code(0x451)==184;
        if (n=="ru") return f->code(0x410)==192 && f->code(0x44f)==255 && f->code(0x430)==224;
        if (n=="latin") return f->code(0xe9)==233 && f->code(0x410)=='?';
        if (n=="ascii") return f->code(32)==32 && f->code('8')=='8' && f->code(126)==126;
        if (n=="unknown") return f->code(9)=='?' && f->code(0x1f601)=='?' && f->code(0x450)=='?';
        if (n=="mask") { f->ink.pop_back(); return !f->valid(); }
        return false;
    }
    return !formats::font(view(b)) && !formats::font({nullptr,18});
}
bool texture(N n) {
    struct Boundary { N id; std::uint64_t total,free,ram; bool full; unsigned mode,level; };
    const Boundary cases[]={
        {"reject",2*mib-1,0,0,true,0,0},{"low",2*mib,80*mib,80*mib,true,1,0},
        {"small",4*mib-1,4*mib,64*mib,true,1,0},{"minimum",4*mib,2*mib-1,64*mib,true,2,0},
        {"medium",8*mib-1,4*mib,64*mib,true,2,1},{"simple",64*mib,64*mib,64*mib,false,2,1},
        {"none",8*mib,2*mib-1,64*mib,true,3,0},{"two",8*mib,2*mib,64*mib,true,3,1},
        {"four",8*mib,4*mib,64*mib,true,3,2},{"sixteen",32*mib,16*mib,64*mib,true,3,3},
        {"thirty",32*mib,32*mib-1,64*mib,true,3,3},{"thirtytwo",32*mib,32*mib,64*mib,true,3,4},
        {"ram",32*mib,32*mib,60*mib-1,true,3,1},{"enough",32*mib,32*mib,60*mib,true,3,4}};
    for (auto c:cases) if (c.id==n) {
        auto plan=texture_plan(c.total,c.free,c.ram,c.full);
        return !c.mode ? !plan : plan && plan->detail==c.level && plan->mode==c.mode;
    }
    Scene a; a.materials.resize(2);
    auto& m=a.materials.front();
    m.height=m.width=16; m.rgba.assign(1024,0); m.rgba[0]=202; m.rgba[3]=255;
    if (n=="unlimited") return fit_textures(a,0)->after==1028 && m.width==16;
    if (n=="exact") return !fit_textures(a,1028)->reduced;
    if (n=="tiny") return !fit_textures(a,259) && m.width==16 && fit_textures(a,1028);
    if (n=="bound") return fit_textures(a,0,8)->after==260 && !fit_textures(a,0,7);
    if (n=="invalid") { m.rgba.pop_back(); return !fit_textures(a,0); }
    if (n=="zero") { m.width=0; return !fit_textures(a,0); }
    if (n=="odd") {
        m.width=m.height=17; m.rgba.resize(17*17*4); m.rgba.back()=255;
        return fit_textures(a,260) && m.rgba.back()==28;
    }
    auto r=fit_textures(a,1027);
    if (n=="scale") return r && r->before==1028 && r->after==260 && r->reduced==1 && m.height==8;
    if (n=="opacity") return m.rgba[0]==202 && m.rgba[3]==64;
    if (n=="clear") return !m.rgba[4] && !m.rgba[7];
    if (n=="palette") return a.materials[1].rgba==Bytes(4,255);
    if (n=="repeat") return fit_textures(a,260)->reduced==0;
    return false;
}
bool trail(N n) {
    TripState a{},s{};
    a.drive.tick=119;
    s.drive.tick=120; s.drive.rpm=1400; s.drive.speed_m_s=12; s.braking=true;
    s.x=.75; s.z=3; s.contacts=4;
    for (auto& q:s.wheels) { q.contact=true; q.height=2; }
    if (n=="reverse") { s.drive.speed_m_s=-12; s.x=-.75; }
    if (n=="idle") s.drive.speed_m_s=0;
    if (n=="off") s.drive.ignition_off=true;
    if (n=="slow") s.drive.rpm=400;
    if (n=="air") s.contacts=0;
    if (n=="one") s.wheels[2].contact=false;
    if (n=="time") s.drive.tick=121;
    if (n=="straight" || n=="turn") s.braking=false;
    if (n=="turn") s.steering=.31;
    if (n=="short" || n=="join") s.x=.35;
    if (n=="impact" || n=="back" || n=="gravity" || n=="expiry") s.events=impact;
    if (n=="back") s.blocked_direction=-1;
    if (n=="paused") a.drive.tick=s.drive.tick;
    WeatherFrame sky{};
    sky.wind=10; sky.shelter=n=="shelter";
    RoadEffects e;
    const auto& p=e.particles(); const auto& out=e.emitted();
    e.step(a,s,&sky,n!="dry",n=="wet" || n=="spray");
    if (n=="all") return out[0]==2 && out[1]==2 && out[2]==1 && e.live()==5;
    if (n=="paused") return !e.live();
    if (n=="idle" || n=="air") return e.live()==1 && out[2]==1;
    if (n=="off" || n=="slow") return !out[2] && e.live()==4;
    if (n=="one") return out[0]==1 && out[1]==1 && p[0].y<0;
    if (n=="time") return e.live()==2 && !out[1] && !out[2];
    if (n=="wet") return out[4]==2 && !out[1] && p[4].vz>2;
    if (n=="dry") return !out[4] && !out[1] && out[0]==2;
    if (n=="straight" || n=="short") return !out[0] && out[1]==2;
    if (n=="turn") return out[0]==2;
    if (n=="impact") return out[3]==12 && p[3].x>s.x && p[3].remaining==51;
    if (n=="back") return out[3]==12 && p[3].x<s.x;
    if (n=="height") return std::abs(p[0].z-2.032)<1e-6 && p[0].y*p[5].y<0;
    if (n=="reverse") return p[1].vx>0 && p[0].x>s.x-half_base;
    if (n=="forward") return p[1].vx<0 && p[0].x<s.x-half_base;
    if (n=="repeat") {
        RoadEffects twin; twin.step(a,s,&sky,true,false);
        return p[1].vx==twin.particles()[1].vx && p[2].vy==twin.particles()[2].vy;
    }
    if (n=="full") {
        for (unsigned i=0;i<800;++i) {
            a=s; ++s.drive.tick; s.x+=.7; s.events=impact;
            e.step(a,s,nullptr,true,(i/6)%2==1);
        }
        return e.live()<=240 && e.live()>100 && out[3]==9600 && out[0]>1000;
    }
    auto old=p;
    a=s; ++s.drive.tick; s.events=0; s.drive.ignition_off=true;
    if (n=="teleport") s.x+=10;
    if (n=="rewind") s.drive.tick=1;
    if (n=="join") s.x+=.35;
    if (n=="pause_live") s.drive.tick=a.drive.tick;
    e.step(a,s,&sky,false,false);
    if (n=="pause_live") return p[2].remaining==102 && p[2].x==old[2].x;
    if (n=="join") return out[0]==2 && p[0].length>.7f;
    if (n=="teleport" || n=="rewind") return e.live()==0 && !out[0];
    if (n=="rubber") return p[0].x==old[0].x && p[0].remaining==599;
    if (n=="wind") return p[2].vx>old[2].vx && p[2].z>old[2].z;
    if (n=="shelter") return p[2].vx==old[2].vx;
    if (n=="gravity") return p[3].vz<old[3].vz;
    if (n=="spray") return p[4].vz<old[4].vz;
    if (n=="expiry") {
        for (unsigned i=2;i<=600;++i) {
            a=s; ++s.drive.tick; e.step(a,s,nullptr,false,false);
            if ((i==51 && p[3].remaining) || (i==102 && p[2].remaining) ||
                (i==170 && p[1].remaining) || (i==599 && e.live()!=2)) return false;
        }
        return !e.live();
    }
    return false;
}

bool render(N n) {
    Scene scene;
    const auto mesh=[&](const char* name) {
        Mesh m{};
        m.material=unsigned(scene.materials.size());
        m.vertices={{{0,0,1},{0,0}},{{1,0,1},{1,0}},{{0,1,1},{0,1}}};
        m.indices={0,1,2};
        Material mat; mat.name=name;
        scene.meshes.push_back(m); scene.materials.push_back(mat);
    };
    mesh("Stone"); mesh("mat_REFL_water"); mesh("vitrin02"); mesh("ZiL_kabine");
    scene.origin={100,200,50};
    if (n=="slope") scene.meshes[1].vertices.back().position[2]=1.25f;
    RoadDisplay display;
    Display d;
    d.mirrors=n=="none" ? 0u : (n=="middle" || n=="exclude" ? 1u : 2u);
    d.effects=n=="off" ? 0u : (n=="pool" || n=="dust" ? 3u : 2u);
    display.prepare(scene,d);
    if (n=="materials") return display.count(Finish::water)==1 && display.count(Finish::paint)==1 &&
        display.count(Finish::glass)==1 && display.count(Finish::plain)==1;
    if (n=="names") return finish("lake")==Finish::water && finish("MAT_BUMP_WATER")==Finish::water &&
        finish("Zil_kapot")==Finish::paint && finish("wheels")==Finish::plain;
    if (n=="chrome") return finish("common_Chrome")==Finish::glass && finish("a_Window")==Finish::glass;
    if (n=="pool") return display.world_meshes()==4 && scene.meshes.size()==244 && scene.materials.size()==9;
    if (n=="off") return !display.plane() && scene.meshes.size()==4 && !display.count(Finish::glass);
    if (n=="slope") return !display.plane();
    const auto id=scene.meshes.size();
    mesh("HUD"); mesh("BUS"); mesh("wheel"); mesh("truck"); mesh("cockpit");
    TruckRig rig{},bus{};
    rig.width=2.6f; rig.height=3; rig.front=3; rig.radius=.55f;
    rig.outside.push_back({id+3,VisualModel::body,{}});
    bus.radius=.5;
    bus.outside={{id+1,VisualModel::body,{}},{id+2,0,{0,2,1}}};
    TripState s{}; s.x=105; s.y=205; s.z=n=="under" ? 50 : 53;
    if (n=="rotate") s.yaw=1.57079632679;
    s.drive.tick=120; s.drive.rpm=1800;
    TruckFrame f;
    f.frame=*project(scene,{{100,205,55},{120,205,50},55},16.f/9);
    f.transforms.assign(scene.meshes.size(),f.frame.clip);
    WeatherFrame sky{};
    sky.rain=.5; sky.lights=Beam::high;
    f.frame.weather=sky;
    f.frame.fog_end=90; f.frame.fog_start=70;
    f.record_instances=true;
    show_driver(f,scene,bus,{90,209,52,.1,.2},2.4,n!="hidden",0);
    if (n=="dust") { auto before=s; --before.drive.tick; display.effects.step(before,s,nullptr,false,false); }
    const auto pass=display.compose(f,scene,rig,s,n=="fog" ? &sky : nullptr,n=="tiny" ? 100 : 960,540,
                                    n!="outside",n=="overlay");
    const auto& rear=pass.mirrors;
    const auto has=[](const TruckFrame& v,std::size_t i){
        const auto& cmds=v.frame.commands;
        return std::any_of(cmds.begin(),cmds.end(),[&](auto& c){return c.mesh==i;});
    };
    if (n=="fog") return f.frame.fog_end==90 && f.frame.fog_start==70;
    if (n=="range") return f.frame.fog_end==210 && f.frame.phase==1;
    if (n=="tiny" || n=="overlay") return rear.empty() && !pass.reflection;
    if (n=="outside" || n=="none") return rear.empty() && pass.reflection;
    if (n=="under") return !pass.reflection && !f.frame.water_image && rear.size()==2;
    if (n=="middle") return rear.size()==1 && rear[0].left==320 && !rear[0].side && rear[0].width==320;
    if (n=="exclude") return !has(rear.at(0).view,id+3) && has(rear[0].view,id+1);
    if (!pass.reflection || rear.size()!=2) return false;
    const auto& water=*pass.reflection;
    const auto& l=rear[0]; const auto& r=rear[1];
    if (n=="reflect") return f.frame.water_image && water.frame.plane==1 && water.frame.reflected;
    if (n=="invert") return water.frame.clip[9]==-f.frame.clip[9] && water.frame.clip[9]!=0;
    if (n=="skip") return !has(water,1) && has(water,0) && has(water,2) && !has(l.view,1);
    if (n=="cockpit") return !has(l.view,id+4) && !has(water,id+4) && has(r.view,id+3);
    if (n=="hud") return !has(r.view,id) && !has(water,id) && has(f,id);
    if (n=="night") return l.view.frame.weather->lights==Beam::off && !water.frame.weather->rain && f.frame.weather->rain;
    if (n=="ports") return l.width==160 && r.height==90 && l.left==8 && r.left==792 && l.bottom==342;
    if (n=="side") return l.side==1 && r.side==-1 && l.camera.eye[1]>205 && r.camera.eye[1]<205;
    if (n=="behind") return l.camera.target[0]<s.x && r.camera.target[0]<s.x && l.camera.target[1]>r.camera.target[1];
    if (n=="rotate") return l.camera.target[1]<s.y && r.camera.target[1]<s.y && l.camera.eye[0]<r.camera.eye[0];
    if (n=="flip") return l.view.frame.reflected && l.view.frame.clip[4]==-project(scene,l.camera,160.f/90)->clip[4];
    if (n=="driver") return has(water,id+1) && has(r.view,id+1) && r.view.transforms[id+1]!=f.transforms[id+1];
    if (n=="steer") return has(l.view,id+2) && l.view.transforms[id+2]!=l.view.transforms[id+1];
    if (n=="hidden") return !has(water,id+1) && !has(l.view,id+2);
    if (n=="dust") return has(l.view,6) && has(water,6) && !has(f,7) && !has(f,4);
    if (n=="shader") {
        for (auto& c:f.frame.commands) if (c.mesh<4 && c.finish!=c.mesh) return false;
        return true;
    }
    return false;
}
bool grid(N n) {
    if (n=="shore" || n=="bonnet" || n=="flat" || n=="neighbour") {
        auto land=std::make_shared<Terrain>();
        land->heights.fill(440.f);
        if (n!="flat") for (unsigned j=0;j<Terrain::stride;++j) land->heights[95*Terrain::stride+j]=458.f;
        RoadWindow w;
        w.cells.resize(2);
        w.cells[n=="neighbour" ? 1 : 0].terrain=land;
        TripState s{}; s.x=3550; s.y=-4500; s.z=441;
        Viewpoint v; v.road=&w;
        auto camera=chase_camera({},s,n=="bonnet",v);
        if (n=="shore") return camera.eye[2]>*land->height(camera.eye[0],camera.eye[1])+.4 && camera.eye[2]<452;
        return camera.eye==chase_camera({},s,n=="bonnet",{}).eye;
    }
    Terrain t;
    for (unsigned i=0;i<Terrain::stride;++i) for (unsigned j=0;j<Terrain::stride;++j)
        t.heights[i*Terrain::stride+j]=float(400+((i*3+j*5)%13));
    Scene scene; scene.origin={3100,-4200,400};
    if (assets::append_terrain(scene,t,{},410)!=73730) return false;
    Display prefs;
    prefs.effects=0;
    prefs.distance=n=="near" ? 0u : n=="far" ? 3u : 1u;
    RoadDisplay d;
    d.prepare(scene,prefs);
    const auto& fine=scene.meshes[0]; const auto& far=scene.meshes[2];
    if (n=="count") return scene.meshes.size()==289 && scene.materials.size()==2;
    if (n=="full") return fine.vertices.size()==289 && fine.indices.size()==1536;
    if (n=="coarse") return far.vertices.size()==65 && far.indices.size()==192 && far.center==fine.center;
    if (n=="edge") {
        for (unsigned i=0;i<16;++i) if (fine.vertices[i+16*17].position!=far.vertices[49-i].position ||
            fine.vertices[i+16*17].uv!=far.vertices[49-i].uv) return false;
        return true;
    }
    if (n=="adjacent") {
        const auto& next=scene.meshes[3];
        for (unsigned i=0;i<=16;++i) if (next.vertices[i*17].position!=far.vertices[17+i].position) return false;
        return true;
    }
    if (n=="winding") {
        for (const auto& m:scene.meshes) for (unsigned i=0;i<m.indices.size();i+=3) {
            const auto v=[&](unsigned j){return m.vertices.at(m.indices[i+j]).position;};
            const auto a=v(0),b=v(1),c=v(2);
            if ((b[0]-a[0])*(c[1]-a[1])<=(b[1]-a[1])*(c[0]-a[0])) return false;
        }
        return true;
    }
    TripState s{};
    s.x=3550; s.y=-4500; s.z=430;
    if (n=="corner") { s.x=2050; s.y=-6000; }
    TruckFrame f;
    f.frame=collect(scene,{},{1,0,0});
    auto a=d.compose(f,scene,{},s,nullptr,640,360,false,false).ground;
    if (n=="near") return a[0]==4 && a[1]==8;
    if (n=="far") return a[0]==12 && a[1]>12;
    if (n=="corner") return a[0]==1 && a[1]>0 && f.frame.commands.size()==1+a[0]+a[1];
    if (n=="budget") return a[2]==a[0]*512+a[1]*64 && a[2]<73728/10;
    if (n=="collision") return *t.height(s.x,s.y)==t.at(96,96);
    return false;
}

bool sample(const char* root) {
    auto dir=adapters::open_directory(root);
    if (dir.index()) return false;
    for (const std::string folder:{"ENV","MTR"}) {
        std::array<ports::ByteBuffer,3> data;
        std::array<base::ByteView,3> src{};
        for (unsigned i=0;i<3;++i) {
            auto f=std::get<0>(dir)->open(folder+"/terrain"+std::to_string(i)+".raw");
            if (!f || ports::read_all(*f,132098,data[i])!=ports::IoError::none) return false;
            src[i]={data[i].data(),data[i].size()};
        }
        auto t=assets::terrain(src);
        if (t.index()) return false;
        std::cout << folder;
        for (auto h:std::get<0>(t)->heights) std::cout << ' ' << std::lround(1000.*h);
        std::cout << '\n';
    }
    return true;
}
bool run(N n) {
    const auto sep=n.find('.');
    if (sep==N::npos) return false;
    const auto name=n.substr(0,sep),id=n.substr(sep+1);
    if (name=="settings") return settings(id);
    if (name=="video") return video(id);
    if (name=="adjust") return adjust(id);
    if (name=="hints") return hints(id);
    if (name=="glyph") return glyph(id);
    if (name=="texture") return texture(id);
    if (name=="trail") return trail(id);
    if (name=="render") return render(id);
    if (name=="grid") return grid(id);
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==3 && N(argv[1])=="--sample") return sample(argv[2]) ? 0 : 1;
    return atomic_main(argc,argv,run);
}
