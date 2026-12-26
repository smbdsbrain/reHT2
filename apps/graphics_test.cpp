#include "window.hpp"

#include <reht2/assets/scene.hpp>
#include <reht2/session/drive.hpp>

#include <cmath>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace view {
namespace {
using namespace reht2;
using namespace model;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Scene controls() {
    Scene scene;
    scene.materials.resize(6);
    auto& m = scene.materials;
    m[0].rgba = {255,0,0,255};
    m[1].rgba = {0,0,255,255};
    // Three palette entries, two identical rows. Test the actual color key and NPOT clamping.
    constexpr std::uint8_t data[] = {
        0,1,1,0,0,3,0,24,0,0,0,0,3,0,2,0,8,32,
        0,0,0, 0,255,0, 0,255,255, 0,1,2,0,1,2};
    auto image = std::get<formats::Texels>(formats::parse_texture(
        "synthetic", {data,sizeof data}, {"mask",0,sizeof data}, true));
    m[2].width = image.width;
    m[2].height = image.height;
    m[2].rgba = std::move(image.rgba);
    m[2].repeat = true;
    m[2].pass = Pass::cutout;
    m[3].pass = m[4].pass = Pass::transparent;
    m[3].rgba = {255,0,0,128};
    m[4].rgba = {0,255,0,128};

    auto quad = [&](std::uint32_t slot, float x, float y, float z, float size, float u) {
        Mesh mesh;
        mesh.material = slot;
        mesh.vertices = {{{x,y,z},{0,0}},{{x+size,y,z},{u,0}},
                         {{x+size,y+size,z},{u,1}},{{x,y+size,z},{0,1}}};
        mesh.indices = {0,1,2,0,2,3};
        mesh.center = {x+size/2,y+size/2,z};
        scene.meshes.push_back(std::move(mesh));
    };
    quad(0,-1,-1,-.5f,1,1); // depth occluder, submitted before the blue background
    quad(1,-1,-1, .9f,2,1);
    quad(2,-1, 0,-.2f,1,1.5f);
    quad(3, 0,-1,-.4f,1,1); // near alpha layer deliberately comes first in the model
    quad(4, 0,-1, .4f,1,1);

    // All 65,537 vertices are distinct and referenced. The last two triangles
    // cover the white square across the exact u16 batch boundary.
    std::vector<Vertex> vertices(65537);
    std::vector<std::uint32_t> indices(65535);
    std::iota(indices.begin(), indices.end(), 0u);
    for (std::size_t i = 0; i < 65533; ++i)
        vertices[i].position = {2.f + static_cast<float>(i)/65536.f, 2.f, 0};
    vertices[65533].position = {.05f,.05f,0};
    vertices[65534].position = {.95f,.05f,0};
    vertices[65535].position = {.05f,.95f,0};
    vertices[65536].position = {.95f,.95f,0};
    indices.insert(indices.end(), {65533,65534,65535,65535,65534,65536});
    auto batches = std::get<std::vector<Mesh>>(assets::split_mesh(vertices, indices, 5));
    require(batches.size() == 2 && batches[0].indices.back() == 65535 &&
            batches[1].vertices.size() == 3, "u16 split");
    for (auto& batch : batches) scene.meshes.push_back(std::move(batch));
    return scene;
}

constexpr int size = 128;

void pixel(const std::vector<std::uint8_t>& rgba, int x, int y, std::array<int,3> rgb) {
    for (std::size_t c = 0; c < 3; ++c) {
        const auto value = rgba[static_cast<std::size_t>(4*(size*y+x)) + c];
        if (std::abs(value-rgb[c]) > 3)
            throw std::runtime_error("pixel (" + std::to_string(x) + "," + std::to_string(y) +
                ") channel " + std::to_string(c) + " got " + std::to_string(value) +
                " expected " + std::to_string(rgb[c]));
    }
}

void check_pixels(adapters::Gles2& device, presentation::Frame frame) {
    require(device.draw(device.handle(), frame, size, size), "draw");
    auto pixels = device.pixels(size, size);
    pixel(pixels, 16,37,{255,0,0});    // depth
    pixel(pixels,  5,91,{0,0,255});    // black key reveals background
    pixel(pixels, 21,96,{0,255,0});    // opaque texel
    pixel(pixels, 54,88,{255,255,0});  // NPOT edge past u=1
    pixel(pixels, 90,13,{128,64,63});  // red over green over blue
    pixel(pixels, 77,84,{255,255,255});
    pixel(pixels,114,106,{255,255,255});
    frame.sky = {0,0,0,1};
    frame.fog_start = 0;
    frame.fog_end = 2;
    require(device.draw(device.handle(), frame, size, size), "fog draw");
    pixel(device.pixels(size,size),16,37,{128,0,0}); // clip.w = 1
}

session::DriveSession replay() {
    session::DriveReplay plan;
    plan.runs = {{3600,{Selector::drive,1000,0}}, {3600,{Selector::drive,0,0}},
                 {900,{Selector::drive,0,1000}}, {1200,{Selector::reverse,800,0}},
                 {700,{Selector::reverse,0,1000}}};
    return session::DriveSession::create(plan,session::synthetic_vehicle()).value();
}

} // namespace

Metrics self_test() {
    auto baseline = replay();
    std::vector<DriveState> trace;
    while (baseline.advance()) trace.push_back(baseline.state());
    require(trace.size() == 10000, "P3 baseline length");
    auto drive = replay();
    const auto scene = controls();
    // With identity clip, increasing z goes away from the viewer.
    const auto frame = presentation::collect(scene, {}, {0,0,1});
    constexpr unsigned order[] = {0,1,5,6,2,4,3};
    require(frame.commands.size() == 7, "command count");
    for (std::size_t i = 0; i < frame.commands.size(); ++i)
        require(frame.commands[i].mesh == order[i], "command order");
    Window window(size, size, false);
    window.upload(scene);
    check_pixels(window.device(), frame);
    {
        auto lit=frame;
        model::WeatherFrame wx;
        wx.fog={30,200,1};
        wx.color.sky={.1,.2,.3};
        auto read=[&] {
            presentation::illuminate(lit,wx,true);
            require(window.device().draw(window.device().handle(),lit,size,size),"weather draw");
            return window.device().pixels(size,size);
        };
        const auto night=read();
        pixel(night,16,37,{33,0,0});
        wx.lights=model::Beam::low;
        const auto low=read();
        wx.lights=model::Beam::high;
        const auto high=read();
        require(night!=low && low!=high,"beam did not change");
        wx.rain=wx.glass=1;
        const auto storm=read();
        wx.wiper=.55;
        const auto blade=read();
        wx.flash=true;
        require(storm!=high && storm!=blade && blade!=read(),"rain, wiper or lightning absent");
        check_pixels(window.device(),frame);
    }
    for (std::size_t i = 0; i < trace.size(); ++i) {
        if (i % 1000 == 500) {
            const auto old = window.device().handle();
            window.upload(scene);
            require(!window.device().draw(old, frame, size, size), "stale scene handle accepted");
            check_pixels(window.device(), frame);
        }
        require(drive.advance(), "P3 replay ended early");
        const auto& a = drive.state();
        const auto& b = trace[i];
        require(a.tick == b.tick && a.gear == b.gear && a.events == b.events &&
                a.position_m == b.position_m && a.speed_m_s == b.speed_m_s && a.rpm == b.rpm,
                "P3 state changed after context reset");
    }
    require(drive.done(), "P3 replay length");
    auto metrics = window.metrics();
    metrics.frames = 30;
    require(metrics.resets == 10, "context reset count");
    return metrics;
}

} // namespace view
