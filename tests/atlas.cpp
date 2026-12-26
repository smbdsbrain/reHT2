#include "atomic.hpp"
#include "check.hpp"
#include "scene_data.hpp"
#include <limits>
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/atlas.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/presentation/truck.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string_view>

namespace {
using namespace reht2;
using namespace formats;
using namespace assets;
using Name=std::string_view;

template<class T>T checked(base::Result<T> result) {
    if (auto* error=std::get_if<base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}
unsigned rgba(const std::vector<std::uint8_t>& v,std::size_t n) {
    unsigned code=0;
    for (unsigned i=0;i<4;++i) code=code*256+v.at(n*4+i);
    return code;
}
void materials(const std::string& key,const Package& p,const Library* lib) {
    const auto& res=p.res;
    std::size_t members=0;
    if (p.overlay) for (auto& pair:p.overlay->clusters) members+=pair.second.size();
    std::cout << "P " << key << ' ' << p.quality << ' ' << res.materials.size() << ' ' << res.textures.size()
              << ' ' << res.masks.size() << ' ' << res.colors.size() << ' ' << res.sounds.size()
              << ' ' << (p.overlay ? p.overlay->clusters.size() : 0) << ' ' << members
              << ' ' << (p.overlay ? p.overlay->groups.size() : 0) << '\n';
    for (const auto& f:res.textures) {
        auto image=checked(parse_texture(p.path,{p.bytes.data(),p.bytes.size()},f,false));
        std::cout << "T " << image.width << ' ' << image.height << ' ' << image.displacement
                  << ' ' << rgba(image.rgba,0) << ' ' << rgba(image.rgba,image.rgba.size()/8)
                  << ' ' << rgba(image.rgba,image.rgba.size()/4-1) << '\n';
    }
    if (!lib) { CHECK(res.materials.empty()); return; }
    CHECK(lib->model.materials.size()==res.materials.size());
    for (std::size_t i=0;i<res.materials.size();++i) {
        const auto m=checked(material_at({*lib,p},i));
        CHECK(m.name==lib->model.materials[i] && m.slot==i);
        const auto& a=m.rgba;
        std::cout << "M " << m.slot << ' ' << lib->uses[i] << ' ' << m.width << ' ' << m.height
            << ' ' << int(m.pass) << ' ' << int(m.repeat) << ' ' << rgba(a,0) << ' ' << rgba(a,a.size()/8)
            << ' ' << rgba(a,a.size()/4-1) << '\n';
    }
}
void verify(const model::VisualModel& visual) {
    CHECK(visual.triangles && visual.attachment.size()==visual.scene.meshes.size() && visual.states.size()==visual.attachment.size());
    for (unsigned i=0;i<3;++i) CHECK(visual.high[i]>=visual.low[i]);
    const auto& s=visual.scene;
    for (const auto& mesh:s.meshes) for (auto& v:mesh.vertices)
        for (auto u:v.uv) CHECK(std::isfinite(u));
    for (float side:{-1.f,1.f}) {
        auto frame=presentation::project(s,{{side*5,6,3},{0,0,0},55},16.f/9);
        CHECK(frame && presentation::validate(s,*frame));
        CHECK(presentation::costs(s,*frame).triangles==visual.triangles);
    }
}
void model_row(char type,std::size_t number,const Source& src,Selection select,const Source* common=nullptr) {
    const auto result=bake(src,select,common);
    if (const auto* e=std::get_if<base::Diagnostic>(&result)) {
        if (type=='R' && e->field=="geometry" && e->reason=="empty") {
            std::cout << "R " << number << " 0 0 0 0 0 0 0\n";
            return;
        }
        throw *e;
    }
    const auto& v=std::get<model::VisualModel>(result);
    verify(v);
    std::cout << type << ' ' << number << ' ' << v.triangles << ' ' << v.scene.materials.size()
              << ' ' << v.instances << ' ' << v.shared << ' ' << v.unresolved
              << ' ' << std::count(v.mounted.begin(),v.mounted.begin()+8,true) << ' ' << v.switches;
    if (type=='V') {
        for (auto x:v.low) std::cout << ' ' << std::llround(x*1000);
        for (auto x:v.high) std::cout << ' ' << std::llround(x*1000);
    }
    std::cout << '\n';
}
void drive_row(const ports::IReadStore& store,const model::VehicleSpec& v,const Source& body,const Source& cab) {
    auto title=cockpit_name(store,v.slot);
    if (v.slot>=39) {
        CHECK(std::get<base::Diagnostic>(title).reason=="unavailable");
        return;
    }
    Selection s;
    s.live_lights=true;
    s.root=v.key;
    auto outside=checked(bake(body,s));
    CHECK(!outside.unresolved);
    s.root=checked(std::move(title));
    auto inside=checked(bake(cab,s,&body));
    CHECK(!inside.unresolved);
    using namespace presentation;
    model::Scene scene;
    auto rig=append_truck(scene,.5f);
    const auto body_faces=outside.triangles,cab_faces=inside.triangles;
    install_vehicle(scene,rig,std::move(outside),std::move(inside));
    CHECK(validate(scene,collect(scene,{},{1,0,0})));
    model::TripState state{};
    model::WeatherFrame weather;
    state.drive.speed_m_s=12;
    state.drive.position_m=7;
    state.drive.rpm=1700;
    state.steering=.2;
    state.contacts=4;
    weather.wiper=.55;
    std::cout << "A " << v.slot << ' ' << body.library.roots.at(v.key) << ' ' << cab.library.roots.at(s.root)
              << ' ' << body_faces << ' ' << cab_faces;
    for (unsigned i=0;i<9;++i) {
        state.braking=(i&1)!=0;
        state.drive.gear=i&2 ? 0 : 2;
        weather.lights=(i&4) ? model::Beam::low : model::Beam::off;
        auto frame=follow(scene,rig,state,state,1,1.5f,i==8,&weather);
        CHECK(frame.transforms.size()==scene.meshes.size());
        unsigned triangles=0;
        for (auto& command:frame.frame.commands) {
            if (command.mesh<rig.outside.front().mesh) continue;
            CHECK((command.mesh>=rig.inside.front().mesh)==(i==8));
            for (float value:frame.transforms.at(command.mesh)) CHECK(std::isfinite(value));
            triangles+=static_cast<unsigned>(scene.meshes.at(command.mesh).indices.size()/3);
        }
        CHECK(triangles);
        std::cout << ' ' << triangles;
    }
    std::cout << '\n';
}
int scan(const char* root) {
    auto store=checked(adapters::open_directory(std::filesystem::u8path(root)));
    const auto catalog=checked(load_catalog(*store));
    const auto shared=checked(load_library(*store,"common/common"));
    const auto common_pack=checked(load_package(*store,"common/common",0));
    const Source objects{shared,common_pack,8*1024*1024};
    for (auto& entry:store->index().names()) {
        auto& path=entry.first;
        if (path.size()<5 || path.substr(path.size()-4)!=".b3d") continue;
        const auto key=path.substr(0,path.size()-4);
        if (!valid_library(key)) continue;
        const auto book=checked(load_library(*store,key));
        std::cout << "B " << key << ' ' << book.nodes << ' ' << book.model.roots.size() << ' '
                  << book.faces << ' ' << book.links << ' ' << book.model.repaired_uv << '\n';
        for (unsigned q=0;q<=(key=="common/trucks" ? 3u : 2u);++q) {
            const auto pack=checked(load_package(*store,key,q));
            materials(key,pack,&book);
            const Source src{book,pack,24*1024*1024};
            Selection selected;
            selected.level=std::min(q,2u);
            selected.night=q==1;
            selected.damage=q==3 ? 2 : 0;
            if (key=="common/trucks") {
                for (auto& v:catalog.vehicles) {
                    selected.root=v.key;
                    model_row('V',v.slot,src,selected);
                }
            } else if (key=="common/cabines") {
                const auto trucks=checked(load_library(*store,"common/trucks"));
                const auto truck_pack=checked(load_package(*store,"common/trucks",q));
                const Source body{trucks,truck_pack};
                if (q==2) for (auto& v:catalog.vehicles) drive_row(*store,v,body,src);
                for (auto& [name,index]:book.roots) {
                    if (name.size()<3 || name.substr(name.size()-3)!="Cab") continue;
                    selected.root=name;
                    model_row('C',index,src,selected,&body);
                }
            } else if (key!="common/common") {
                for (std::size_t i=0;i<book.model.roots.size();++i) {
                    const auto& n=book.model.roots[i];
                    if (n.kind!=19) continue;
                    selected.root=n.name;
                    model_row('R',i,src,selected,&objects);
                }
            }
        }
    }
    for (auto key:{"load","common/esc15","common/esc16","common/ind15","common/ind16"})
        materials(key,checked(load_package(*store,key,0)),nullptr);
    return 0;
}

#include "atlas_cases.hpp"
} // namespace
int main(int argc,char** argv) try {
    std::ios::sync_with_stdio(false);
    if (argc==3 && Name(argv[1])=="--scan") return scan(argv[2]);
    return atomic_main(argc,argv,atlas_case);
} catch (const reht2::base::Diagnostic& d) {
    std::cerr << d.path << " " << d.offset << " " << d.field << " " << d.reason << '\n';
    return 1;
}
