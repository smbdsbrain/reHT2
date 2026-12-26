#include "atomic.hpp"
#include "check.hpp"

#include <reht2/session/map_save.hpp>
#include <reht2/sim/traffic_path.hpp>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using Map=sim::Shortcuts;
using A=Map::Access;

TrafficLink road(std::uint32_t a,std::uint32_t b,Location from,Location to,unsigned flags=98) {
    TrafficLink r;
    r.a=a; r.b=b; r.flags=flags; r.width=8;
    const auto length=std::sqrt(std::pow(to[0]-from[0],2)+std::pow(to[1]-from[1],2)+std::pow(to[2]-from[2],2));
    r.marks={{from,0},{to,length}};
    return r;
}

RoadSurvey streets() {
    // Two hidden links form a single straight branch. A longer public
    // road goes around it. The road directly above must never reveal it.
    RoadSurvey s;
    s.dataset=42;
    s.links={
        road(0,1,{0,0,0},{60,0,0}),road(2,1,{120,0,0},{60,0,0}),
        road(0,3,{0,0,0},{60,80,0},2),road(3,2,{60,80,0},{120,0,0},2),
        road(4,5,{0,0,9},{120,0,9},2),road(6,7,{0,30,0},{120,30,0},50),
        road(8,9,{0,-30,0},{120,-30,0},34)
    };
    return s;
}

void reveal(Map& map) {
    CHECK(!map.observe(1,{5,0,0}));
    CHECK(map.observe(1,{106,0,0})==0u);
}

void visits(std::string_view key) {
    Map map(streets());
    if (key=="threshold") {
        CHECK(!map.observe(1,{5,0,0}) && !map.observe(1,{105,0,0}));
        CHECK(!map.visible(1) && map.observe(1,{105.001,0,0})==0u && map.visible(1));
    } else if (key=="reverse") {
        CHECK(!map.observe(0,{119,0,0}) && map.observe(0,{18,0,0})==0u);
    } else if (key=="backtrack") {
        for (auto x:{3.,82.,11.,90.,4.}) CHECK(!map.observe(3,{x,0,0}));
        CHECK(!map.visible(0));
    } else if (key=="repeat") {
        reveal(map);
        CHECK(!map.observe(1,{1,0,0}) && !map.observe(1,{119,0,0}) && map.memory().opened.size()==1u);
    } else if (key=="handover") {
        CHECK(!map.observe(1,{1,0,0}) && !map.observe(2,{119,0,0}));
        CHECK(!map.visible(0) && map.memory().visits.size()==2);
    } else if (key=="shared") {
        map.observe(2,{2,0,0});
        reveal(map);
        CHECK(map.visible(1) && map.memory().visits.empty() && !map.observe(2,{115,0,0}));
    } else if (key=="exit") {
        map.observe(1,{5,0,0});
        map.observe(1,{60,80,0});
        CHECK(map.memory().visits.empty() && !map.observe(1,{110,0,0}));
    } else if (key=="unbound") {
        map.observe(1,{5,0,0});
        CHECK(!map.observe(1,{5000,300,0}) && map.observe(1,{106,0,0})==0u);
    } else if (key=="height") {
        CHECK(map.locate({20,0,4}) && !map.locate({20,0,4.2}));
    } else if (key=="diagonal") {
        map.observe(1,{1,0,-2});
        CHECK(map.observe(1,{101,0,2})==0u);
    } else if (key=="width") {
        CHECK(map.locate({60,-5,0}) && !map.locate({60,-5.01,0}));
    } else if (key=="nan") {
        CHECK(!map.locate({0,std::numeric_limits<double>::quiet_NaN(),0}));
    } else if (key=="service") {
        map.observe(1,{2,30,0}); map.observe(1,{118,30,0});
        CHECK(!map.visible(5) && map.memory().opened.empty());
    } else if (key=="ordinary") {
        CHECK(map.visible(2) && !map.visible(6));
        map.observe(1,{1,-30,0});
        CHECK(map.observe(1,{115,-30,0})==6u && map.visible(6));
    } else if (key=="deck") {
        map.observe(2,{1,0,9}); map.observe(2,{119,0,9});
        CHECK(map.locate({60,0,8})->link==4 && !map.visible(0));
    } else CHECK(false);
}

void graph(std::string_view key) {
    auto s=streets();
    if (key=="branch") {
        Map map(s);
        CHECK(map.branch(0)==map.branch(1) && map.branches().at(0).bounds.span()==120.);
    } else if (key=="junction") {
        s.links.push_back(road(1,10,{60,0,0},{60,-60,0}));
        Map map(s);
        CHECK(map.branch(0)!=map.branch(1) && map.branch(7)==7);
    } else if (key=="anchor") {
        s.anchors={1};
        Map map(s);
        CHECK(map.branch(1)==1 && !map.observe(1,{5,0,0}) && !map.observe(1,{110,0,0}));
    } else if (key=="loop") {
        s.links.resize(2);
        s.links.push_back(road(2,0,{120,0,0},{0,0,0}));
        CHECK(Map(s).branches().at(0).links.size()==3);
    } else if (key=="seam") {
        s.links.push_back(road(10,11,{120.01,0,0},{180,0,0},2));
        s.seams.emplace_back(2,10);
        auto path=Map(s).route(0,11,A::ordinary);
        CHECK(path && path->steps.size()==3 && std::abs(path->metres-259.99)<1e-6);
    } else if (key=="bad" || key=="limit") {
        if (key=="bad") s.links.front().marks.clear();
        else s.links.front().a=Map::none;
        try { Map m(s); CHECK(false); } catch (const std::invalid_argument&) {}
    } else CHECK(false);
}

void routes(std::string_view key) {
    Map map(streets());
    if (key=="visible") {
        CHECK(map.route(0,2,A::known)->metres==200.);
        reveal(map);
        CHECK(map.route(0,2,A::known)->metres==120. && map.route(2,0,A::known)->metres==120.);
    } else if (key=="hidden") {
        const auto path=map.route(0,2,A::explore);
        CHECK(path && path->steps.size()==2 && !path->steps[1].forward && !map.visible(1));
    } else if (key=="blocked") {
        CHECK(!map.route(0,2,A::restricted,1) && map.route(0,2,A::explore,1)->metres==200.);
    } else if (key=="dead") {
        CHECK(!map.route(1,6,A::explore) && !map.route(0,1,A::ordinary));
    } else if (key=="oneway") {
        auto s=streets(); s.links[0].flags|=8;
        Map directed(s);
        CHECK(!directed.route(0,2,A::restricted) && directed.route(2,0,A::restricted));
    } else if (key=="ai") {
        reveal(map);
        CHECK(map.route(0,2,A::ordinary)->metres==200. && !map.survey().links[0].legal(true));
    } else if (key=="guide") {
        auto g=map.guide({5,1.5,0},2);
        CHECK(g && g->remaining_mm==115000 && g->offset_mm==1500 && g->exit[0]==60 && g->next[0]==120);
    } else if (key=="cost") {
        auto s=streets(); s.links[0].road_class=3;
        const auto path=Map(s).route(0,2,A::explore);
        CHECK(path && path->metres==120. && path->weighted==180.);
    } else if (key=="distance") {
        auto g=map.guide({90,0,0},2);
        CHECK(g && g->direct && g->remaining_mm==30000);
    } else if (key=="closed") {
        CHECK(!map.guide({30,0,0},2,0) && map.guide({30,0,0},2,1)->exit[0]==0);
    } else if (key=="illegal") {
        CHECK(!map.route(0,20,A::explore) && !map.visible(Map::none) && !map.guide({0,0,0},20));
    } else if (key=="zero") {
        CHECK(map.route(2,2,A::ordinary)->steps.empty() && map.vertex({60,80,0})==3u);
    } else if (key=="far") CHECK(!map.guide({6000,0,0},1) && !map.vertex({1,1,1}));
    else CHECK(false);
}

void memory(std::string_view key) {
    Map map(streets()),other(streets());
    const auto save=[&]{return session::save_map(map,17);};
    auto data=save();
    const auto load=[&]{return session::load_map(other,17,{data.data(),data.size()});};
    if (key=="empty") {
        CHECK(data.size()==36 && load() && other.memory().visits.empty());
    } else if (key=="partial" || key=="multi") {
        map.observe(1,{5,0,0});
        if (key=="multi") map.observe(2,{118,-30,0});
        data=save();
        CHECK(load() && other.observe(1,{106,0,0})==0u);
        if (key=="multi") CHECK(other.observe(2,{3,-30,0})==6u);
    } else if (key=="revealed") {
        reveal(map);
        data=save();
        CHECK(load() && other.visible(0) && other.visible(1) && data==session::save_map(other,17));
    } else if (key=="reset") {
        reveal(other);
        CHECK(load() && !other.visible(0));
    } else if (key=="invalid" || key=="duplicate" || key=="bounds") {
        reveal(other);
        Map::Memory m;
        if (key=="invalid") m.opened={5};
        else if (key=="duplicate") m.opened={0,0};
        else m.visits[1]={0,{{-1,0,0},{112,0,0}}};
        CHECK(!other.restore(m) && other.visible(1));
    } else if (key=="edition") {
        CHECK(!session::load_map(other,18,{data.data(),data.size()}));
    } else if (key=="dataset") {
        auto s=streets(); s.dataset=0; Map foreign(s);
        CHECK(!session::load_map(foreign,17,{data.data(),data.size()}));
    } else {
        reveal(other);
        if (key=="corrupt") data[12]^=1;
        else if (key=="truncated") data.pop_back();
        else if (key=="trailing") data.push_back(0);
        else if (key=="count") data[24]=1;
        else CHECK(false);
        CHECK(!load() && other.visible(0));
    }
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        const auto at=name.find('.');
        const auto group=name.substr(0,at),key=name.substr(at+1);
        if (group=="visit") visits(key);
        else if (group=="graph") graph(key);
        else if (group=="path") routes(key);
        else if (group=="save") memory(key);
        else CHECK(false);
        return true;
    });
}
