#pragma once

#include <reht2/presentation/view.hpp>

#include <filesystem>
#include <string>

namespace view {

struct Metrics {
    std::string version, renderer;
    int highp_bits = 0, max_texture = 0, depth_bits = 0;
    unsigned width = 0, height = 0, resets = 0, frames = 0;
    double p50 = 0, p95 = 0, p99 = 0;
    std::size_t changed_pixels = 0;
};

Metrics render(const reht2::model::Scene& scene, reht2::model::Camera camera,
               bool benchmark, const std::filesystem::path& capture,
               const reht2::model::WeatherFrame* weather=nullptr);
Metrics self_test();
std::uint64_t peak_rss();

} // namespace view
