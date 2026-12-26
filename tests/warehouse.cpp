#include "atomic.hpp"
#include "store.hpp"
#include <reht2/assets/itinerary.hpp>
#include <reht2/formats/scene.hpp>
#include <string_view>

namespace {
using namespace reht2;
using namespace fixture;

void add(Bytes& b, std::uint32_t value) { append(b,word(value)); }
void real(Bytes& b, float value) {
    add(b,0);
    put_float(b,b.size()-4,value);
}
void label(Bytes& b,std::string_view text) {
    CHECK(text.size()<32);
    b.insert(b.end(),text.begin(),text.end());
    b.resize(b.size()+32-text.size());
}
void node(Bytes& b,std::string_view name, unsigned type) {
    add(b,333); label(b,name); add(b,type);
}

// A 15 by 10 metre rectangle. The fourth plane has a missing positive
// child. The entire object is rotated by 90 degrees about its origin.
Bytes scene(std::string_view mode) {
    Bytes b{'b','3','d',0};
    for (unsigned v:{0u,6u,1u,7u,0u,0u,111u}) add(b,v);
    node(b,"yard",24);
    for (float v:{0.f,1.f,0.f,-1.f,0.f,0.f,0.f,0.f,1.f,100.f,50.f,10.f}) real(b,v);
    if (mode=="scaled") put_float(b,b.size()-44,2.f);
    add(b,0); add(b,0); add(b,555);
    for (int i=0;i<(mode=="duplicate" ? 2 : 1);++i) {
        node(b,"link",18); append(b,Bytes(16));
        label(b,mode=="unbound" ? "missing" : "yard"); label(b,"building"); add(b,555);
    }
    node(b,"building",5); append(b,Bytes(48)); add(b,1);
    auto plane=[&](float x,float y,float d) {
        node(b,"",9);
        append(b,Bytes(16)); real(b,x); real(b,y); real(b,0); real(b,d); add(b,1);
    };
    plane(0,1,5);
    plane(0,-1,5);
    plane(-1,0,5);
    plane(-1,mode=="oblique" ? 1.f : 0.f,-10);
    if (mode!="wrong_side") add(b,444);
    node(b,"event",13); append(b,Bytes(16)); add(b,17);
    add(b,mode=="other" ? 201 : 200);
    add(b,mode=="truncated" ? 0xffffffffu : 0);
    for (unsigned i=0;i<6;++i) add(b,555);
    add(b,222);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size); put(b,20,size-7);
    return b;
}
} // namespace

static bool run_case(std::string_view mode) {
    const auto b=scene(mode);
    Store store({{"env/aa.b3d",b}});
    model::Itinerary route;
    route.to="0200";
    route.marks.push_back({{105,47.5,10},10000});
    formats::Room room{"port",{},{}};
    room.nodes.push_back({"node_store_0200",route.marks.back().xyz,{},0});
    assets::Catalog catalog{};
    catalog.maps.push_back({"env/aa.way",1,{"aa",{room},{}}});
    const auto result=assets::warehouse(store,catalog,route);
    if (mode=="transform") {
        CHECK(std::holds_alternative<model::ReceivingArea>(result));
        const auto& a=std::get<model::ReceivingArea>(result);
        CHECK(a.centre[0]==100 && a.centre[1]==47.5 && a.centre[2]==10);
        CHECK(a.c==0 && a.s==1 && a.half_x==7.5 && a.half_y==5 && a.store==200 && a.map_key);
    } else {
        const auto* error=std::get_if<base::Diagnostic>(&result);
        CHECK(error);
        if (mode=="scaled") CHECK(error->reason=="unsupported_transform");
        else if (mode=="other") CHECK(error->reason=="missing_action");
        else if (mode=="unbound") CHECK(error->reason=="missing_space");
        else if (mode=="wrong_side") CHECK(error->reason=="invalid_extent");
        else if (mode=="duplicate") CHECK(error->reason=="multiple_instances");
        else if (mode=="truncated") CHECK(error->reason=="truncated");
        else if (mode=="oblique") CHECK(error->reason=="unsupported_planes");
        else CHECK(false);
    }
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
