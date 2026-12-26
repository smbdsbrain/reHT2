#include "scene_data.hpp"

#include <reht2/assets/scene.hpp>
#include <reht2/assets/passage.hpp>

using namespace fixture;
using namespace reht2;
using namespace reht2::formats;

namespace {

void check_barrier_auxiliary() {
    auto b=map_data();
    b.resize(64);
    node(b,"bag",29);
    append(b,Bytes(16));
    const auto n=b.size();
    push(b,2);
    append(b,Bytes(28));
    push(b,1);
    node(b,"aux",34);
    append(b,Bytes(20));
    const auto m=b.size();
    push(b,2);
    append(b,Bytes(32));
    for (auto v:{555u,555u,222u}) push(b,v);
    const auto words=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,words);
    put(b,20,words-15);
    const auto map=std::get<B3d>(parse_barriers("m",view(b),{"unit"}));
    CHECK(map.counts.at(29)==1 && map.counts.at(34)==1 && map.barriers.empty());
    error(parse_b3d("m",view(b)));
    for (auto at:{m,n}) {
        auto bad=b;
        put(bad,at,0xffffffffu);
        error(parse_barriers("m",view(bad),{"unit"}));
    }
}

void check_map() {
    auto b = map_data();
    const auto h = std::get<B3dHeader>(b3d_header("m",view(b)));
    CHECK(h.materials == 1 && h.material_words == 9 && 15+h.node_words == h.words);
    const auto map = std::get<B3d>(parse_b3d("m",view(b)));
    CHECK(map.counts.at(7) == 1 && map.materials.at(0) == "tile");
    const auto& faces = map.roots.at(0).children.at(0).children.at(0).triangles;
    CHECK(faces.size() == 2 && faces[1].corners[0].position[0] == 0);
    const auto strip = std::get<B3d>(parse_b3d("m",view(map_data(false,0x82))));
    const auto& last = strip.roots.at(0).children.at(0).children.at(0).triangles.at(1);
    CHECK(last.corners[0].position[0] == 2 && last.corners[1].position[0] == 1);
    CHECK(last.corners[2].uv[0] == 1 && last.corners[2].uv[1] == .5f);
    for (std::size_t n = 0; n < b.size(); ++n) error(parse_b3d("m",{b.data(),n}));
    for (auto offset : {0u,4u,8u,12u,16u,20u,24u,60u}) {
        auto bad = b;
        put(bad,offset,0xffffffff);
        error(b3d_header("m",view(bad)));
    }
    const auto face = find(b,"face");
    auto bad = [&](std::size_t offset, std::uint32_t value, const char* field) {
        auto altered = b;
        put(altered,offset,value);
        CHECK(error(parse_b3d("m",view(altered))).field == field);
    };
    bad(face+32,999,"node_type");
    bad(face+56,4,"face_flags");
    bad(face+68,1,"material_index");
    bad(face+72,2,"corners");
    bad(face+76,4,"vertex_index");
    bad(find(b,"pool")+88,0x7fc00000,"position");
    bad(find(b,"room")+36,0xffffffff,"children");
    bad(b.size()-8,0,"node.end");
    bad(b.size()-4,0,"nodes.end");
}

void check_textures() {
    for (const unsigned stride:{3u,4u}) for (const bool tagged:{false,true}) {
        Bytes body{0,0,2,0,0,0,0,0,0,0,0,0,1,0,2,0,24,0};
        body[16]=static_cast<std::uint8_t>(stride*8);
        if (tagged) {
            body[0]=12;
            append(body,Bytes{'L','O','F','F',4,0,0,0,0,0,0,0});
            put(body,26,30+2*stride);
        }
        for (auto v:{10,40}) {
            append(body,Bytes{3,2,static_cast<std::uint8_t>(v)});
            if (stride==4) body.push_back(128);
        }
        if (tagged) {
            append(body,Bytes{'P','F','R','M',16,0,0,0,0,0,255,0,0,255,0,0,255,0,0,0,0,0,0,0,
                              'E','N','D','R',0,0,0,0});
            if (stride==4) body[body.size()-9]=255;
        }
        const TextureFile f{"custom",0,body.size()};
        const auto a=static_cast<std::uint8_t>(stride==4 ? 128 : 255);
        CHECK(std::get<Texels>(parse_texture("t",view(body),f,false)).rgba==Bytes({40,2,3,a,10,2,3,a}));
        body[17]=32;
        CHECK(std::get<Texels>(parse_texture("t",view(body),f,false)).rgba.front()==10);
        for (std::size_t n=0;n<body.size();++n) error(parse_texture("t",view(body),{"",0,n},false));
        if (tagged && stride==3) {
            body[body.size()-9]=255;
            error(parse_texture("t",view(body),f,false));
        }
    }
    auto b = archive("tile ttx 1");
    const auto res = std::get<Res>(parse_res("r",view(b)));
    CHECK(res.materials.size() == 1 && res.colors.at(0) == 128);
    const auto file = res.textures.at(0);
    CHECK(file.label == "../not-a-path");
    const auto image = std::get<Texels>(parse_texture("r",view(b),file,true));
    CHECK(image.width == 2 && image.height == 2);
    CHECK(image.rgba == Bytes({255,0,0,255,0,255,0,255,0,0,255,255,0,0,0,0}));
    CHECK(std::get<Texels>(parse_texture("r",view(b),file,false)).rgba.back() == 255);
    for (std::size_t i = 0; i < b.size(); ++i) error(parse_res("r",{b.data(),i}));
    for (std::size_t i = 0; i < file.size; ++i) {
        const auto d = error(parse_texture("r",view(b),{"x",file.offset,i},true));
        CHECK(d.offset >= file.offset && d.offset <= file.offset+i);
    }
    for (auto offset : {file.offset+12, find(b,"LOFF")+8, find(b,"LVMP")+4,
                        find(b,"LVMP")+12, find(b,"PFRM")+8, find(b,"ENDR")}) {
        auto bad = b;
        put(bad,offset,0xffffffff);
        error(parse_texture("r",view(bad),file,false));
    }
    auto alpha = b;
    for (bool single : {false,true}) {
        auto at = find(b,"PFRM")+8;
        const auto masks = single ? std::array<unsigned,4>{0x7c00,0x3e0,0x1f,0x8000}
                                  : std::array<unsigned,4>{0xf00,0xf0,0xf,0xf000};
        for (auto mask : masks) {
            put(alpha,at,mask);
            at += 4;
        }
        alpha[file.offset+35] = 0x80;
        const auto rgba = std::get<Texels>(parse_texture("r",view(alpha),file,false)).rgba;
        CHECK(rgba[3] == (single ? 255 : 136) && rgba[7] == 0);
    }
    Bytes palette{0,1,1,0,0,1,0,32,0,0,0,0,1,0,1,0,8,32, 3,2,1,128,0};
    TextureFile p{"p",0,palette.size()};
    CHECK(std::get<Texels>(parse_texture("p",view(palette),p,false)).rgba == Bytes({1,2,3,128}));
    palette.back() = 1;
    CHECK(error(parse_texture("p",view(palette),p,false)).field == "palette.index");
    token(b,"COLORS 0");
    CHECK(error(parse_res("r",view(b))).reason == "duplicate");
    put(b,file.offset-4,0xffffffff);
    CHECK(error(parse_res("r",view(b))).field == "file.data");
}

void check_collision() {
    Bytes b{'b','3','d',0};
    for (auto value : {0u,6u,1u,7u,0u,0u,111u}) push(b,value);
    auto real = [&](float x) {
        push(b,0);
        put_float(b,b.size()-4,x);
    };
    node(b,"room_be09",19);
    push(b,1);
    node(b,"portal",30);
    real(-200); real(3620); real(48); real(100);
    label(b,"bf:room_bf00");
    append(b,Bytes(24));
    push(b,555); push(b,555);
    node(b,"hit_road_be09",5);
    append(b,Bytes(48));
    push(b,1);
    node(b,"floor",23);
    for (auto v : {1u,1u,0u,1u,4u}) push(b,v);
    for (float a : {-2.f,0.f,1.f, 2.f,0.f,1.f, 2.f,3.f,1.f, -2.f,3.f,1.f}) real(a);
    push(b,555); push(b,555);
    node(b,"hit_obj_be09",5);
    append(b,Bytes(48));
    push(b,1);
    node(b,"rail",20);
    append(b,Bytes(16));
    push(b,2);
    append(b,Bytes(12));
    for (float a : {-2.f,0.f,1.f, 2.f,0.f,1.f}) real(a);
    push(b,555); push(b,555); push(b,222);
    const auto words = static_cast<std::uint32_t>(b.size()/4);
    put(b,4,words); put(b,20,words-7);
    auto load = [&](const Bytes& data) {
        return assets::load_zone(Store(Store::Files{{"env/be.b3d",data}}),0);
    };
    const auto filtered=parse_barriers("m",view(b),{"be09"});
    CHECK(std::get<B3d>(filtered).barriers.size()==1);
    CHECK(std::get<B3d>(parse_barriers("m",view(b),{"else"})).barriers.empty());
    auto broken=b;
    put(broken,find(b,"rail")+52,10000);
    error(parse_barriers("m",view(broken),{"be09"}));
    auto zone = std::get<model::Zone>(load(b));
    CHECK(zone.floor.size() == 2 && zone.walls.size() == 2);
    CHECK(zone.floor[1][2].y == 3 && zone.walls[0][1].x == 2);
    for (const auto offset : {find(b,"floor")+32,find(b,"floor")+40,find(b,"floor")+52,
                              find(b,"rail")+52,find(b,"rail")+68,find(b,"portal")+36}) {
        auto bad = b;
        put(bad,offset,0x7fc00000);
        error(load(bad));
    }
}

void check_scene() {
    const auto map = map_data(true);
    auto files = [&](std::string_view mat) { return Store({{"ENV/ZX.b3d",map},{"env/zx.res",archive(mat)}}); };
    const auto store = files("tile ttx 1 notile");
    CHECK(std::get<assets::HeaderList>(assets::scan_headers(store)).size() == 1);
    const auto a = std::get<assets::Section>(assets::load_section(store,"zx",{1,2,3}));
    CHECK(a.scene.meshes.size() == 1 && a.instances == 1 && a.external.empty());
    CHECK(a.scene.meshes[0].vertices[0].position == model::Vec3({4,5,6}));
    CHECK(a.scene.materials[0].pass == model::Pass::cutout && !a.scene.materials[0].repeat);
    const auto c = std::get<assets::Section>(assets::load_section(files("tile col 1"),"zx",{1,2,3}));
    CHECK(c.scene.materials[0].rgba == Bytes({128,128,128,255}));
    CHECK(a.geometry_key == c.geometry_key && a.material_keys != c.material_keys && a.archive_key != c.archive_key);
    for (auto bad : {"tile tex 0","tile tex 2","tile col 2","tile xxx 1","other tex 1"})
        error(assets::load_section(files(bad),"zx",{}));
    auto bad = map;
    bad[find(map,"group")] = 'G';
    Store broken({{"env/zx.b3d",bad},{"env/zx.res",archive("tile tex 1")}});
    CHECK(error(assets::load_section(broken,"zx",{})).field == "instance");
    CHECK(error(assets::load_section(store,"..",{})).reason == "invalid_name");
}

} // namespace

int main() {
    check_barrier_auxiliary();
    check_map();
    check_textures();
    check_scene();
    check_collision();
}
