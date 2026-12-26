#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <array>
#include <map>
#include <set>
#include <vector>

namespace reht2::formats {

struct B3dHeader {
    std::uint32_t words, material_words, node_words, materials;
};

struct Corner {
    std::array<float, 3> position;
    std::array<float, 2> uv;
};

struct Triangle {
    std::uint32_t material;
    std::array<Corner, 3> corners;
};

struct B3dNode {
    std::size_t offset;
    std::uint32_t kind;
    std::string name;
    std::array<std::string, 2> references;
    std::array<float, 12> space{};
    std::vector<Triangle> triangles;
    std::vector<B3dNode> children;
    std::uint32_t action = 0, argument = 0, parameters = 0;
    std::array<float,4> radar{}; // action 30, threshold in km/h and forward vector
    bool negative_only = false;
    // Children of a switch are grouped by frame delimiters, not by ordinal.
    std::uint32_t frame = 0;
    std::size_t first_wall = 0, wall_count = 0;
    std::size_t first_face = 0, face_count = 0;
    std::vector<std::array<float,3>> rail{};
};

struct B3d {
    std::vector<std::string> materials;
    std::vector<B3dNode> roots;
    std::map<std::uint32_t, std::size_t> counts;
    std::size_t scratch_bytes = 0;
    std::size_t repaired_uv = 0;
    using Position = std::array<float,3>;
    std::vector<std::array<Position,3>> pavement;
    std::vector<std::array<Position,3>> switch_faces;
    std::vector<std::array<Position,2>> barriers;
};

struct TextureFile {
    std::string label; // RES metadata, never a path to open on the host
    std::size_t offset, size;
};

struct Res {
    std::vector<TextureFile> masks,backgrounds,sounds,palettes;
    std::vector<TextureFile> textures;
    std::vector<std::string> materials;
    std::vector<std::uint8_t> colors;
};

struct Overlay {
    std::map<std::string,std::vector<std::string>> clusters;
    std::vector<std::vector<std::string>> groups;
};
[[nodiscard]] base::Result<Overlay> parse_overlay(const std::string&,base::ByteView,const Res&);

struct Texels {
    std::uint32_t width, height;
    std::vector<std::uint8_t> rgba;
    bool displacement=false;
};

[[nodiscard]] base::Result<B3dHeader> b3d_header(const std::string& path, base::ByteView data);
// Full visual profile includes the common object, vehicle and cockpit libraries.
// Combined world profile keeps independent visual, pavement and barrier ranges.
[[nodiscard]] base::Result<B3d> parse_world(const std::string&,base::ByteView);
[[nodiscard]] base::Result<B3d> parse_visual(const std::string& path,base::ByteView data);
[[nodiscard]] base::Result<B3d> parse_b3d(const std::string& path, base::ByteView data,
                                          const std::string& collision_room = {});
// Only world-space type 20 polylines under named hit_obj roots.
[[nodiscard]] base::Result<B3d> parse_barriers(const std::string& path, base::ByteView data,
                                              const std::set<std::string>& rooms,bool surfaces=false);
// Event traversal reads the tree, planes and actions without constructing meshes.
// Preserve collision polylines, surface tags and StartKey frames for DR.
[[nodiscard]] base::Result<B3d> parse_circuit(const std::string& path,base::ByteView data);
[[nodiscard]] base::Result<B3d> parse_events(const std::string& path, base::ByteView data);
// Interface and loading screen archives may have no B3D material table.
[[nodiscard]] base::Result<Res> parse_package(const std::string& path,base::ByteView data);
[[nodiscard]] base::Result<Res> parse_res(const std::string& path, base::ByteView data);
// The byte range is relative to the original archive. Diagnostics use archive offsets.
[[nodiscard]] base::Result<Texels> parse_texture(const std::string& path, base::ByteView archive,
                                                 const TextureFile& file, bool black_key);

} // namespace reht2::formats
