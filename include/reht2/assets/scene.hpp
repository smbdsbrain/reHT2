#pragma once

#include <reht2/formats/scene.hpp>
#include <reht2/model/scene.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {

struct Section {
    model::Scene scene;
    std::map<std::uint32_t, std::size_t> nodes;
    std::map<std::string, std::size_t> external;
    std::vector<std::uint64_t> material_keys;
    std::uint64_t geometry_key = 0;
    std::uint64_t archive_key = 0;
    std::size_t temporary_bytes = 0;
    std::size_t input_bytes = 0;
    std::size_t instances = 0;
};

using HeaderList = std::map<std::string, formats::B3dHeader>;
[[nodiscard]] base::Result<HeaderList> scan_headers(const ports::IReadStore& store);
[[nodiscard]] base::Result<Section> load_section(const ports::IReadStore& store,
                                                const std::string& code, model::Vec3 origin,
                                                const std::vector<std::string>& rooms = {});
[[nodiscard]] base::Result<std::vector<model::Mesh>> split_mesh(
    const std::vector<model::Vertex>& vertices, const std::vector<std::uint32_t>& indices,
    std::uint32_t material);

} // namespace reht2::assets
