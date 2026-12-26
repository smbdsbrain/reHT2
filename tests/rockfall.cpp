#include "atomic.hpp"
#include "check.hpp"
#include "fixtures.hpp"
#include <reht2/formats/scene.hpp>
#include <reht2/session/road_save.hpp>
#include <reht2/sim/rockfall.hpp>
#include <reht2/sim/traffic_path.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;

void decode(std::string_view key) {
    using namespace fixture;
    Bytes b{'b','3','d',0};
    const auto push=[&](std::uint32_t x){ append(b,word(x)); };
    const auto label=[&](std::string_view name) {
        b.insert(b.end(),name.begin(),name.end());
        b.resize(b.size()+32-name.size());
    };
    for (auto v:{0u,6u,1u,7u,0u,0u,111u,333u}) push(v);
    label("refer_FallTest");
    push(21);
    append(b,Bytes(16));
    push(2); push(0); push(2);
    for (unsigned frame=0;frame<2;++frame) {
        if (frame) push(444);
        push(333);
        label("hit");
        push(23);
        push(key=="surface" ? 2 : frame);
        push(key=="material" ? 3 : frame*10);
        push(key=="params" ? 1 : 0);
        push(key=="large" ? 5000 : 1);
        push(key=="corners" ? 2 : frame+3);
        for (unsigned i=0;i<9+3*frame;++i) {
            push(0);
            put_float(b,b.size()-4,key=="nan" && i==4 ? std::numeric_limits<float>::quiet_NaN() : float(i));
        }
        push(555);
    }
    push(555); push(222);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size);
    put(b,20,size-7);
    auto parsed=formats::parse_barriers("slide.b3d",{b.data(),b.size()},{"test"});
    if (key!="quad") {
        CHECK(std::holds_alternative<base::Diagnostic>(parsed));
        return;
    }
    CHECK(std::holds_alternative<formats::B3d>(parsed));
    const auto& scene=std::get<formats::B3d>(parsed);
    const auto& gate=scene.roots.at(0);
    CHECK(gate.children.size()==2 && scene.switch_faces.size()==3);
    const auto& cap=gate.children.back();
    CHECK(cap.frame==1 && cap.first_face==1 && cap.face_count==2 && cap.action==1 && cap.argument==10);
    CHECK(!gate.children.front().frame && scene.switch_faces[2][1][0]==6. && scene.switch_faces[2][2][2]==11.);
}

TrafficNetwork world() {
    TrafficNetwork map;
    map.dataset=77;
    const Location a{-150.,0.,0.},b{-50.,0.,0.},c{50.,0.,0.},d{0.,50.,0.};
    const auto add=[&](unsigned u,unsigned v,Location p,Location q) {
        TrafficLink link;
        link.a=u; link.b=v; link.width=16.;
        link.marks={{p,0.},{q,std::hypot(q[0]-p[0],q[1]-p[1])}};
        map.links.push_back(link);
    };
    add(0,1,a,b); add(1,2,b,c); add(1,3,b,d); add(3,2,d,c);
    TrafficGoal goal;
    goal.node=8; goal.point=c; goal.vertex=2;
    goal.next={{200.,0,true},{100.,1,true},{0.},{71.,3,true}};
    map.goals.push_back(goal);
    goal.next={{242.,0,true},{142.,2,true},{0.},{71.,3,true}};
    map.detours.push_back({1,{goal},{}});
    RoadSite site;
    site.id="slide";
    site.key="bank";
    site.dx=1.; site.half=50.;
    auto& fall=site.fall.emplace();
    fall.ends={b,c};
    fall.frames[0].rock.push_back({{{0.,-15.,5.},{0.,15.,5.},{0.,0.,20.}}});
    fall.frames[1].rock.push_back({{{0.,-15.,-5.},{0.,15.,-5.},{0.,0.,20.}}});
    auto& e=map.events.emplace();
    e.sites.push_back(site);
    site.fall.reset();
    site.id="water"; site.key="river";
    site.kind=Hazard::flood;
    site.focus={2000.,0.,0.};
    e.sites.push_back(site);
    return map;
}

void hit(std::string_view key) {
    auto map=world();
    auto& e=*map.events;
    auto& f=e.sites.front().fall->frames[1];
    e.active=1;
    RoadWorks w;
    Motion m{{-4.1,0.,0.},{5.,0.,0.},9000.,15.};
    if (key=="open") e.active=0;
    if (key=="back") {
        m.from.x=10.; m.to.x=2.; m.speed=-14.;
    } else if (key=="other") {
        m.from.x=4.; m.to.x=-5.; m.from.yaw=m.to.yaw=3.141592653589793;
    } else if (key=="edge") {
        f.rock[0]={{{0.,1.,-5.},{0.,1.,10.},{0.,12.,0.}}};
    } else if (key=="vertex") {
        f.rock[0]={{{0.,1.,1.23},{0.,6.,10.},{0.,6.,-5.}}};
    } else if (key=="skirt") {
        m.from.y=m.to.y=21.;
    } else if (key=="away" || key=="into") {
        m.from.x=-1.1;
        m.to.x=key=="away" ? -1.2 : -1.;
    } else if (key=="car" || key=="truck") {
        f.rock[0][0][2]=f.rock[0][1][2]=3.;
        if (key=="car") m.body=Body::car;
    } else if (key=="deck" || key=="lip") {
        f.road=f.rock;
        f.rock=e.sites.front().fall->frames[0].rock;
        if (key=="deck") f.road.front()={{{0.,-5.,0.},{10.,5.,0.},{-10.,5.,0.}}};
    } else if (key=="invalid") m.to.x=std::numeric_limits<double>::quiet_NaN();
    else if (key=="fast") { m.from.x=-48.; m.to.x=48.; }
    CHECK(w.prepare(map,5));
    if (key=="space") {
        CHECK(!slide_clear(e,{-.5,0.,0.},1.));
        CHECK(slide_clear(e,{-1.1,0.,0.},1.));
        CHECK(!slide_clear(e,{},-1.));
        return;
    }
    if (key=="clear") CHECK(w.select(map,0));
    const auto contact=resolve_slide(e,m);
    if (key=="open" || key=="clear" || key=="deck" || key=="away" || key=="invalid" ||
        key=="skirt" || key=="car") {
        CHECK(!contact && m.speed==15.);
        return;
    }
    CHECK(contact && contact.time>=0 && contact.time<1 && contact.impulse<=m.mass*15.);
    if (key=="back") CHECK(std::abs(m.to.x-7.63)<1e-8 && m.speed==0.);
    else if (key=="other") CHECK(std::abs(m.to.x-1.23)<1e-8 && contact.nx>0.);
    else if (key=="into") CHECK(!contact.time && m.to.x==m.from.x);
    else if (key=="edge" || key=="vertex" || key=="truck") CHECK(m.to.x> -1. && m.to.x<0.);
    else CHECK(std::abs(m.to.x+1.23)<1e-8 && m.speed==0. && contact.nx<0.);
}

void routing(std::string_view key) {
    auto map=world();
    RoadWorks w;
    auto& e=*map.events;
    auto& fall=*e.sites[0].fall;
    if (key=="ambiguous") map.links.push_back(map.links[1]);
    if (key=="nan") fall.frames[0].rock[0][0][0]=std::numeric_limits<double>::infinity();
    if (key=="empty") fall.frames[1].rock.clear();
    if (key=="many") fall.frames[0].rock.resize(2049);
    if (key=="index") map.detours[0].blocked=4;
    if (key=="size") map.detours[0].goals.clear();
    if (key=="ambiguous" || key=="nan" || key=="empty" || key=="many" || key=="index" || key=="size") {
        CHECK(!w.prepare(map,5));
        return;
    }
    if (key=="store") {
        map.parking.emplace().stores=map.goals;
        map.detours[0].stores=map.detours[0].goals;
    }
    if (key=="backtrack") map.detours[0].goals[0].next[1]={300.,0,false};
    if (key=="lost") map.detours[0].goals[0].next[1]={};
    if (key=="reverse") std::swap(fall.ends[0],fall.ends[1]);
    CHECK(w.prepare(map,5) && fall.link==1);
    TrafficPath p;
    if (key=="store") CHECK(p.depart(map,0,{-150.,0.,0.},map.parking->stores[0]));
    else CHECK(p.start(map,0,20.,0));
    CHECK(p.links()==2 && p.position(120.).link==1);
    if (key=="keep") map.links[1].flags=97;
    const auto exit=map.detours[0].goals[0].next[1];
    CHECK(w.select(map,1) && w.select(map,1));
    CHECK(!map.links[1].legal(true) && !map.links[1].legal(false));
    CHECK(map.goals[0].next[1].link==exit.link && map.goals[0].next[1].cost==exit.cost);
    if (key=="lost" || key=="backtrack") {
        CHECK(!p.divert(map,50.) && p.position(120.).link==1);
        CHECK(p.closure_limit(map,71.)==0. && std::abs(p.closure_limit(map,46.)-10.)<1e-8);
    } else if (key=="keep") {
        CHECK(w.select(map,0) && !map.links[1].legal(true) && map.links[1].flags==97);
        return;
    } else if (key=="new") {
        CHECK(!p.start(map,1,30.,0));
        CHECK(p.start(map,0,20.,0) && p.position(120.).link==2);
    } else {
        const auto start=p.position(15.);
        CHECK(p.divert(map,15.) && p.links()==3 && p.position(120.).link==2);
        CHECK(start.along==p.position(15.).along && !p.divert(map,15.));
    }
    CHECK(w.select(map,2) && map.links[1].legal(true) && p.closure_limit(map,71.)>1000.);
    CHECK(map.goals[0].next[1].link==1 && e.active==2);
    if (map.parking) CHECK(map.parking->stores[0].next[1].link==1);
}

void save(std::string_view key) {
    auto map=world();
    RoadWorks w;
    CHECK(w.prepare(map,5));
    constexpr std::uint64_t clock=3500000;
    w.update(map,clock,nullptr);
    CHECK(w.select(map,1));
    auto data=session::save_road(map,w,5,clock);
    CHECK(data.size()==session::road_save_size);
    if (key=="future") {
        CHECK(session::save_road(map,w,5,w.next()).empty());
        return;
    }
    auto target=world();
    auto& events=*target.events;
    events.active=2;
    RoadWorks copy;
    if (key=="resume") {
        events.resume=session::read_road(target,5,{data.data(),data.size()});
        CHECK(events.resume && copy.prepare(target,82) && !events.resume);
    } else {
        CHECK(copy.prepare(target,82));
        const auto before=copy.phase(0);
        if (key=="cursor" || key=="clock" || key=="tries" || key=="random" || key=="active") {
            auto bad=w.phase(clock);
            if (key=="cursor") bad.cursor=55;
            if (key=="clock") bad.clock=bad.next;
            if (key=="tries") bad.tries=0;
            if (key=="random") bad.random.fill(0);
            if (key=="active") bad.active=3;
            CHECK(!copy.restore(target,bad) && events.active==2 && !target.links[1].closed_by_slide);
            CHECK(target.water.frames.size()==1 && copy.phase(0).random==before.random);
            return;
        }
        if (key=="size") data.pop_back();
        if (key=="magic") data.front()^=1;
        if (key=="checksum") data[215]^=1;
        if (key=="version") data[4]=2;
        if (key=="map") target.dataset++;
        if (key=="layout") events.sites[0].fall->frames[1].rock[0][0][0]+=.01;
        const auto ok=session::load_road(target,copy,key=="edition" ? 6 : 5,{data.data(),data.size()});
        if (key!="repeat") {
            CHECK(!ok && events.active==2 && !target.links[1].closed_by_slide && target.water.frames.size()==1);
            CHECK(copy.phase(0).random==before.random);
            return;
        }
        CHECK(ok);
    }
    CHECK(target.links[1].closed_by_slide && target.water.frames.empty() && events.clock==clock);
    CHECK(data==session::save_road(target,copy,5,clock));
    for (unsigned i=0;i<64;++i) {
        const auto next=w.next();
        CHECK(w.update(map,next,nullptr)==copy.update(target,next,nullptr));
        CHECK(session::save_road(map,w,5,next)==session::save_road(target,copy,5,next));
        CHECK(map.links[1].closed_by_slide==target.links[1].closed_by_slide);
    }
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        const auto group=name.substr(0,name.find('.')),key=name.substr(name.find('.')+1);
        if (group=="data") decode(key);
        else if (group=="hit") hit(key);
        else if (group=="route") routing(key);
        else if (group=="save") save(key);
        else CHECK(false);
        return true;
    });
}
