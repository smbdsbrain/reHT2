#include <reht2/assets/passage.hpp>
#include <reht2/assets/scene.hpp>
#include <reht2/formats/scene.hpp>

#include <cmath>
#include <utility>

namespace reht2::assets {

base::Result<model::Zone> load_zone(const ports::IReadStore& source, unsigned side) {
    if (side > 1) return base::Diagnostic{".",0,"zone","invalid_side"};
    const std::string room = side ? "bf00" : "be09";
    const std::string peer = side ? "be:room_be09" : "bf:room_bf00";
    const auto path = "env/" + room.substr(0,2) + ".b3d";
    const auto file = source.open(path);
    ports::ByteBuffer bytes;
    if (!file || ports::read_all(*file, 4*1024*1024, bytes) != ports::IoError::none)
        return base::Diagnostic{path,0,"zone","read_error_or_limit"};
    auto result = formats::parse_b3d(path,{bytes.data(),bytes.size()},room);
    if (auto* error = std::get_if<base::Diagnostic>(&result)) return *error;
    const auto& map = std::get<formats::B3d>(result);

    unsigned links = 0;
    for (const auto& root : map.roots) {
        if (root.kind != 19 || root.name != "room_" + room) continue;
        for (const auto& node : root.children)
            if (node.kind == 30 && node.references[0] == peer && node.space[0] == -200 &&
                node.space[1] == 3620) ++links;
    }
    if (links != 1 || map.pavement.empty() || map.barriers.empty())
        return base::Diagnostic{path,0,"zone","missing_link_or_collision"};

    model::Zone zone;
    zone.floor.reserve(map.pavement.size());
    zone.walls.reserve(map.barriers.size()+1);
    const auto convert = [](const formats::B3d::Position& p) { return model::RoadPoint{p[0],p[1],p[2]}; };
    for (const auto& triangle : map.pavement) {
        const auto a = convert(triangle[0]), b = convert(triangle[1]), c = convert(triangle[2]);
        if (std::abs((b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x)) < 1e-8)
            return base::Diagnostic{path,0,"zone","degenerate_pavement"};
        zone.floor.push_back({a,b,c});
    }
    for (const auto& line : map.barriers)
        zone.walls.push_back({convert(line[0]),convert(line[1])});
    zone.walls.push_back(side ? model::east_gate : model::west_gate);
    if (zone.bytes() > 512*1024) return base::Diagnostic{path,0,"zone","collision_budget"};
    return zone;
}

base::Result<model::Scene> load_scenery(const ports::IReadStore& source, bool lite) {
    model::Scene scene;
    scene.origin = {-200,3600,0};
    using Rooms = std::vector<std::string>;
    const Rooms west = lite ? Rooms{"room_be09"} : Rooms{"room_be08","room_be09"};
    const Rooms east = lite ? Rooms{"room_bf00"} : Rooms{"room_bf00","room_bf01","room_bf02"};
    for (unsigned side = 0; side < 2; ++side) {
        auto section = load_section(source,side ? "bf" : "be",scene.origin,side ? east : west);
        if (auto* error = std::get_if<base::Diagnostic>(&section)) return *error;
        auto& part = std::get<Section>(section).scene;
        const auto first = static_cast<std::uint32_t>(scene.materials.size());
        for (auto& m : part.materials) scene.materials.push_back(std::move(m));
        for (auto& mesh : part.meshes) {
            mesh.material += first;
            scene.meshes.push_back(std::move(mesh));
        }
    }
    return scene;
}

} // namespace reht2::assets
