#pragma once

#include <reht2/presentation/display.hpp>
#include <reht2/presentation/road_hud.hpp>

#include <memory>
#include <string>

namespace reht2::adapters {

struct GraphicsInfo {
    std::string version, renderer;
    int highp_bits, max_texture, depth_bits;
};

// One current context and one uploaded scene. No GL object name escapes the adapter.
class Gles2 {
public:
    struct Handle { std::uint64_t generation; };
    Gles2(std::uint64_t generation, const model::Scene& scene);
    ~Gles2();
    void replace(std::uint64_t generation,const model::Scene& scene);
    [[nodiscard]] GraphicsInfo info() const;
    [[nodiscard]] Handle handle() const;
    [[nodiscard]] bool draw(Handle scene, const presentation::Frame& frame, int width, int height,
                            const std::vector<std::array<float,16>>& transforms = {}, int x=0,int y=0);
    [[nodiscard]] bool drive(const presentation::TruckFrame&,const presentation::Views&,int width,int height);
    [[nodiscard]] std::vector<std::uint8_t> pixels(int width, int height) const;
    void overlay(const presentation::RoadHud& hud);
    void controls(const std::array<presentation::HudLayer,4>& layers,unsigned width);
    void finish() const;

private:
    void layers(const std::array<presentation::HudLayer,4>&,unsigned width,unsigned offset);
    struct Device;
    std::unique_ptr<Device> device_;
};

} // namespace reht2::adapters
