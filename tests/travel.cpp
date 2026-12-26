#include "atomic.hpp"
#include "check.hpp"
#include <reht2/assets/map.hpp>
#include <reht2/formats/messages.hpp>
#include <reht2/presentation/map.hpp>
#include <reht2/presentation/pager.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
using namespace reht2;
using namespace presentation;

void geography(std::string_view key) {
    assets::Catalog catalog{};
    catalog.maps.emplace_back();
    auto& room=catalog.maps.back().way.rooms.emplace_back();
    room.nodes={{"node_store_1234",{-100.,-40.,50.},{},0},{"sto_000",{50.,0.,0.},{},0},
                {"mapSto_X",{100.,40.,1.},{},0},{"mapPark_L",{100.,40.,20.},{},0},
                {"map_gasholder_h",{0.,0.,20.},{},0}};
    if (key=="invalid") room.nodes[2].name="mapSto_<";
    if (key=="empty") room.nodes.clear();
    auto read=assets::road_atlas(catalog);
    if (key=="invalid" || key=="empty") {
        CHECK(std::holds_alternative<base::Diagnostic>(read));
        return;
    }
    const auto& atlas=std::get<model::RoadAtlas>(read);
    CHECK(atlas.points.size()==4 && atlas.points[1].node==2 && atlas.points.back().type==model::Place::oil);
    const model::TruckPose p{100.,40.,40.};
    TravelMap m;
    const auto frame=[&] { return m.frame(atlas,p,800,600); };
    CHECK(!frame().zoom && !m.shown(model::Place::park));
    m.tab();
    auto world=frame();
    if (key=="scale") {
        CHECK(world.zoom==4. && m.frame(atlas,p,100,100).zoom==.5 && !m.frame(atlas,p,0,500).zoom);
        m.tab();
        CHECK(frame().zoom==8. && frame().cx==p.x && frame().cy==p.y);
        m.tab(); CHECK(m.view()==MapView::hidden);
    } else if (key=="north") {
        CHECK(world.heading(0.)==0 && world.heading(1.57079633)==12 && world.heading(-1.57079633)==4);
        CHECK(world.heading(3.14159265)==8 && world.heading(6.28318530718)==0);
    } else if (key=="levels") {
        const auto a=world.project(atlas.points[1].at),b=world.project(atlas.points[2].at);
        CHECK(a.x==b.x && a.y==b.y && a.z!=b.z && a.visible && b.visible);
    } else if (key=="edge") {
        const auto t=world.project({100.,40.,1.});
        CHECK(t.visible && t.x==800 && t.y==140 && !world.project({101.,40.,1.}).visible);
        m.tab(); CHECK(!frame().project({-100.,-40.,1.}).visible);
    } else if (key=="filter") {
        m.filter(4);
        CHECK(m.shown(model::Place::park) && !m.shown(model::Place::store) && !m.shown(model::Place::repair));
    } else if (key=="blink") {
        CHECK(!m.pulse(0)); m.destination(atlas.points[0]);
        CHECK(m.pulse(59) && !m.pulse(60) && m.pulse(120));
        m.destination(atlas.points[3]); CHECK(m.target()->node==4);
        m.destination({}); CHECK(!m.pulse(120));
    } else if (key=="drivers") {
        m.tab();
        CHECK(!m.focus(3) && m.locate({3,6,9,{-40.,0.,0.}}) && m.locate({4,19,2,{30.,0.,0.}}));
        CHECK(m.focus(3) && frame().cx==-40. && m.fleet().at(3).color==9);
        CHECK(m.locate({3,6,9,{-44.,0.,0.}}) && frame().cx==-44. && m.fleet().size()==2);
        m.dismiss(3);
        CHECK(!m.focus() && !m.focus(3) && frame().cx==100. && m.focus(4));
    } else if (key=="unknown") {
        CHECK(!m.locate({0,0,0,{}}) && !m.locate({1,1,1,{INFINITY,0.,0.}}) && m.fleet().empty());
    } else CHECK(false);
}

void text(std::string_view key) {
    std::string body=R"(((ONE . "x\n%s") (TWO . "%g%%") (EXPIRE . "%d")))";
    if (key=="duplicate") body=R"(((X . "a") (X . "b")))";
    if (key=="unsafe") body=R"(((X . "%n")))";
    if (key=="two") body=R"(((X . "%s%d")))";
    if (key=="escape") body=R"(((X . "\x")))";
    if (key=="empty") body="()";
    if (key=="trailing") body+="more";
    if (key=="truncated") body.pop_back();
    if (key=="utf8") body[9]=static_cast<char>(0xff);
    if (key=="large") body.insert(9,513,'!');
    const auto table=formats::parse_messages("x",{reinterpret_cast<const std::uint8_t*>(body.data()),body.size()});
    if (key=="value") {
        const auto& data=std::get<formats::Messages>(table);
        CHECK(substitute(data.at("ONE"),std::string{"a%b"})=="x\na%b");
        CHECK(substitute(data.at("TWO"),42.5)=="42.5%");
        CHECK(substitute(data.at("EXPIRE"),std::int64_t{3})=="3");
    } else if (key=="missing") {
        CHECK(!substitute("%s") && !substitute("%d",2.5) && !substitute("done",1.) && !substitute("%n",3.));
        CHECK(substitute("name %s",std::string{})=="name ");
    } else if (key=="money") {
        CHECK(substitute("test %g",123.125)=="test 123.125" && substitute("%g",-200.)=="-200");
        CHECK(!substitute("%g",std::numeric_limits<double>::quiet_NaN()));
    } else CHECK(std::holds_alternative<base::Diagnostic>(table));
}

bool sound(Pager& p) {
    const auto block=p.audio();
    return std::any_of(block.begin(),block.end(),[](auto n){return n!=0;});
}

void events(std::string_view key) {
    Pager p;
    if (key=="empty") {
        CHECK(!p.browse() && !p.current() && !p.signals() && !sound(p));
        return;
    }
    if (key=="mute") p.volume(0);
    CHECK(p.advance(12) && p.post("a","first"));
    if (key=="order" || key=="pause") {
        CHECK(p.post("b","sale",Urgency::order) && p.post("c","fine",Urgency::hazard) &&
              p.post("d","second",Urgency::order));
        if (key=="pause") {
            CHECK(p.advance(5000,true)); p.present();
            CHECK(!p.current() && !sound(p) && !p.browse() && p.time()==12 && p.advance(5001));
            p.present();
            CHECK(p.current()->key=="c" && p.time()==13 && p.signals()==1);
        } else {
            for (const auto* expected:{"c","b","d","a"}) {
                p.present(); CHECK(p.current()->key==expected);
                CHECK(p.advance(p.time()+Pager::duration));
            }
            CHECK(!p.current() && p.signals()==4 && !p.queued() && p.history().front().key=="d");
        }
        return;
    }
    p.present();
    CHECK(p.current() && p.current()->time==12);
    if (key=="interrupt") {
        CHECK(p.advance(22) && p.post("warning","closed",Urgency::hazard));
        p.present();
        CHECK(p.signals()==2 && p.current()->key=="warning" && p.history().back().time==12);
        CHECK(p.browse() && p.browse() && p.current()->key=="a" && p.signals()==2);
    } else if (key=="history") {
        for (unsigned i=1;i<=12;++i) CHECK(p.post("msg",std::to_string(i)));
        CHECK(p.history().size()==Pager::capacity && p.unread()==8);
        for (unsigned i=12;i>=5;--i) CHECK(p.browse() && p.current()->text==std::to_string(i));
        CHECK(!p.unread() && p.browse() && p.current()->text=="12" && p.signals()==1);
    } else if (key=="expiry") {
        CHECK(p.advance(491) && p.current() && !p.advance(490));
        CHECK(p.advance(492) && !p.current() && p.unread()==1);
        CHECK(p.browse() && !p.unread() && p.current()->read);
    } else if (key=="overflow") {
        for (unsigned i=0;i<Pager::queue_limit;++i) CHECK(p.post("msg","wait"));
        CHECK(!p.post("lost","new") && p.post("priority","ok",Urgency::hazard) && p.dropped()==2);
        CHECK(p.advance(500)); p.present();
        CHECK(p.current()->key=="priority");
    } else if (key=="mute") {
        CHECK(!p.signals() && !sound(p)); p.volume(100);
        CHECK(!sound(p) && p.browse() && !p.signals());
    } else if (key=="audio") {
        for (unsigned i=0;i<12;++i) CHECK(sound(p));
        p.present(); CHECK(!sound(p) && p.signals()==1 && p.browse() && !sound(p));
    } else if (key=="hold") {
        CHECK(p.advance(1200,true) && p.current() && !sound(p));
        CHECK(p.advance(1201) && p.current() && sound(p) && p.time()==13);
    } else if (key=="bad") CHECK(!p.post("","") && !p.post("a",std::string(641,'x')));
    else CHECK(false);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        const auto group=name.substr(0,name.find('.')),key=name.substr(name.find('.')+1);
        if (group=="map") geography(key);
        else if (group=="text") text(key);
        else if (group=="pager") events(key);
        else CHECK(false);
        return true;
    });
}
