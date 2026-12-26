#include "check.hpp"

#include <reht2/assets/scene.hpp>
#include <reht2/presentation/view.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/presentation/headlights.hpp>

#include <cmath>
#include <numeric>

using namespace reht2;
using namespace reht2::model;
using namespace reht2::presentation;

int main() {
    const auto& lights=headlights();
    CHECK(lights.range[0]==12 && lights.range[1]==60 && lights.tilt[0]<lights.tilt[1]);
    const auto beam=[&](unsigned x,unsigned y,unsigned channel) {
        return lights.pixels.at(4*(y*lights.side+x)+channel);
    };
    CHECK(beam(64,106,0)==0 && beam(64,106,1)>0);
    CHECK(beam(76,102,0)>beam(52,102,0));
    CHECK(beam(0,0,2)==0 && beam(16,0,2)>beam(80,0,2) && beam(16,0,3)>beam(80,0,3));
    std::vector<Vertex> input(65537);
    std::vector<std::uint32_t> indices(65535);
    std::iota(indices.begin(),indices.end(),0u);
    for (std::size_t i = 0; i < input.size(); ++i)
        input[i].position[0] = static_cast<float>(i);
    indices.insert(indices.end(), {65534,65535,65535, 65535,0,65536});
    const auto parts = std::get<std::vector<Mesh>>(assets::split_mesh(input,indices,1));
    CHECK(parts.size() == 2 && parts[0].vertices.size() == 65536 && parts[1].vertices.size() == 3);
    std::size_t offset = 0;
    for (const auto& part : parts) {
        CHECK(part.material == 1 && part.indices.size() % 3 == 0);
        for (auto v : part.indices) CHECK(part.vertices.at(v).position == input.at(indices.at(offset++)).position);
    }
    CHECK(offset == indices.size());
    CHECK(std::holds_alternative<base::Diagnostic>(assets::split_mesh(input,{1,2},1)));
    CHECK(std::holds_alternative<base::Diagnostic>(assets::split_mesh(input,{1,2,65537},1)));

    Scene scene;
    scene.materials.resize(3);
    auto& mask = scene.materials[0];
    mask.pass = Pass::cutout;
    mask.width = 3;
    mask.height = 2;
    mask.repeat = true;
    CHECK(!tiled(mask));
    mask.width = 4;
    CHECK(tiled(mask));
    mask.repeat = false;
    CHECK(!tiled(mask));
    mask.rgba.resize(32);
    scene.materials[1].pass = Pass::transparent;
    scene.meshes = {{1,{}, {},{0,1,0}}, {0,{}, {},{}}, {1,{}, {},{0,3,0}}, {2,{}, {},{}}};
    scene.origin = {0,500,0};
    Camera camera{{0,500,0},{0,501,0},90};
    const auto frame = project(scene,camera,2).value();
    CHECK(frame.commands.size() == 4 && frame.commands[0].mesh == 3 && frame.commands[1].mesh == 1);
    CHECK(frame.commands[2].mesh == 2 && frame.commands[3].depth == 1);
    CHECK(collect(scene,{}, {0,-1,0}).commands[2].mesh == 0);
    // Relative coordinates. Positive X projects right, positive Z up, W is forward distance.
    CHECK(std::abs(frame.clip[0] - .5f) < 1e-5f && std::abs(frame.clip[9] - 1.f) < 1e-5f);
    CHECK(frame.clip[7] == 1 && frame.clip[15] == 0);
    camera.target = camera.eye;
    CHECK(!project(scene,camera,1));
    camera.target = {0,500,1};
    CHECK(!project(scene,camera,1));
    CHECK(!project(scene,camera,0));
    scene.meshes = parts;
    auto packet = collect(scene,{},{});
    CHECK(validate(scene,packet));
    std::swap(packet.commands[0],packet.commands[1]);
    packet.commands[1].depth = 8;
    CHECK(!validate(scene,packet));
    packet = collect(scene,{},{});
    packet.commands[0] = packet.commands[1];
    CHECK(!validate(scene,packet));
    packet = collect(scene,{},{});
    scene.meshes[1].indices[0] = 3;
    CHECK(!validate(scene,packet));
    const auto bytes = costs(scene,packet);
    CHECK(bytes.triangles == indices.size()/3);
    CHECK(bytes.gpu == 40 + 65539*sizeof(Vertex) + indices.size()*2 && bytes.cpu >= bytes.gpu);

    Scene world;
    world.origin = {-200,3600,0};
    const auto rig = append_truck(world,.33f);
    CHECK(validate(world,collect(world,{},{1,0,0})));
    TripState old{}, state{};
    old.x = -201;
    old.y = 3613;
    old.z = 3.71;
    state = old;
    state.x = -199;
    state.drive.speed_m_s = 15;
    state.drive.position_m = 2;
    state.braking = true;
    state.region = 1;
    state.contacts = 4;
    const auto chase = follow(world,rig,old,state,.5f,16.f/9,false);
    const auto front = follow(world,rig,old,state,1,16.f/9,true);
    const auto shown = [](const TruckFrame& f, std::size_t mesh) {
        for (auto cmd : f.frame.commands) if (cmd.mesh == mesh) return true;
        return false;
    };
    CHECK(shown(chase,rig.body) && !shown(front,rig.body));
    CHECK(shown(chase,rig.lamps) && shown(chase,rig.shadow));
    CHECK(shown(chase,rig.region+1) && !shown(chase,rig.region));
    CHECK(chase.transforms.at(rig.wheels) != chase.transforms.at(rig.body));
    CHECK(shown(chase,rig.digits+15) && shown(chase,rig.digits+24)); // 54 km/h
    for (const auto& matrix : chase.transforms) for (auto n : matrix) CHECK(std::isfinite(n));
}
