#include <reht2/assets/scene.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace reht2::assets {

base::Result<std::vector<model::Mesh>> split_mesh(
    const std::vector<model::Vertex>& vertices, const std::vector<std::uint32_t>& indices,
    std::uint32_t material) {
    constexpr std::size_t capacity = 65536;
    constexpr auto missing = std::numeric_limits<std::uint32_t>::max();
    if (indices.empty() || indices.size() % 3)
        return base::Diagnostic{"mesh", 0, "indices", "not_triangles"};
    std::vector<std::uint32_t> local(vertices.size(), missing);
    std::vector<model::Mesh> batches;
    model::Mesh mesh;
    auto finish = [&]() {
        mesh.material = material;
        model::Vec3 lo = mesh.vertices.front().position, hi = lo;
        for (const auto& v : mesh.vertices) {
            for (std::size_t a = 0; a < 3; ++a) {
                lo[a] = std::min(lo[a], v.position[a]);
                hi[a] = std::max(hi[a], v.position[a]);
                mesh.center[a] = (lo[a] + hi[a]) * 0.5f;
            }
        }
        batches.push_back(std::move(mesh));
        mesh = {};
    };
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        unsigned needed = 0;
        for (std::size_t j = i; j < i + 3; ++j) {
            const auto v = indices[j];
            if (v >= vertices.size()) return base::Diagnostic{"mesh", j * 4, "index", "out_of_range"};
            if (local[v] == missing && (j == i || indices[i] != v) && (j != i + 2 || indices[i + 1] != v))
                ++needed;
        }
        if (mesh.vertices.size() + needed > capacity) {
            finish();
            std::fill(local.begin(), local.end(), missing);
        }
        for (std::size_t j = i; j < i + 3; ++j) {
            const auto v = indices[j];
            if (local[v] == missing) {
                local[v] = static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back(vertices[v]);
            }
            mesh.indices.push_back(static_cast<std::uint16_t>(local[v]));
        }
    }
    finish();
    return batches;
}

} // namespace reht2::assets
