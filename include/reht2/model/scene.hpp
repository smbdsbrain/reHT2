#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace reht2::model {

using Vec3 = std::array<float, 3>;
using Color = std::array<float, 4>;

struct Vertex {
    Vec3 position;
    std::array<float, 2> uv;
};

enum class Pass { opaque, cutout, transparent };

struct Material {
    std::uint32_t slot = 0;
    std::string name;
    Pass pass = Pass::opaque;
    bool repeat = false;
    std::uint32_t width = 1, height = 1;
    std::vector<std::uint8_t> rgba{255, 255, 255, 255};
};

struct Mesh {
    std::uint32_t material = 0;
    std::vector<Vertex> vertices;
    std::vector<std::uint16_t> indices;
    Vec3 center{};
};

struct Scene {
    Vec3 origin{};
    std::vector<Material> materials;
    std::vector<Mesh> meshes;
};

struct Camera {
    Vec3 eye;
    Vec3 target;
    float vertical_degrees = 60;
};

} // namespace reht2::model
