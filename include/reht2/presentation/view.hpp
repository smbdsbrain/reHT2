#pragma once

#include <reht2/model/scene.hpp>
#include <reht2/model/weather.hpp>

#include <cstddef>
#include <optional>

namespace reht2::presentation {

struct Command {
    std::uint32_t mesh, material;
    model::Pass pass;
    float depth;
    bool unlit=false;
    unsigned finish=0;
    float opacity=1,world_z=0;
    bool moving=false;
};

struct Frame {
    std::array<float, 16> clip{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    model::Color sky{0.65f, 0.81f, 0.94f, 1};
    float fog_start = 90, fog_end = 370;
    std::vector<Command> commands;
    model::Color tint{1,1,1,1};
    std::optional<model::WeatherFrame> weather{};
    bool cabin=false,model_wiper=false;
    float phase=0;
    bool reflected=false,water_image=false;
    std::optional<float> plane{};
    // Position relative to scene.origin and the half-distance between lamps.
    model::Color headlights{};
    model::Color forward{1,0,0,0};
};

void illuminate(Frame&,const model::WeatherFrame&,bool cabin) noexcept;

// Device-independent command list. Clip-space mode is used for pixel controls.
[[nodiscard]] Frame collect(const model::Scene& scene, const model::Vec3& eye, const model::Vec3& forward);
[[nodiscard]] std::optional<Frame> project(const model::Scene& scene, const model::Camera& camera,
                                          float aspect);
// Consume the same complete static scene as GLES, without allocating device objects.
[[nodiscard]] bool validate(const model::Scene& scene, const Frame& frame);
struct Costs {
    std::size_t cpu = 0, gpu = 0, triangles = 0;
};
[[nodiscard]] Costs costs(const model::Scene& scene, const Frame& frame);
[[nodiscard]] bool tiled(const model::Material& material) noexcept;

} // namespace reht2::presentation
