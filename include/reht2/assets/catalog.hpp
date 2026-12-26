#pragma once

#include <reht2/formats/tech.hpp>
#include <reht2/formats/way.hpp>
#include <reht2/model/vehicle.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {

inline constexpr std::string_view profile = "tech2416-way1";
inline constexpr std::string_view tech_path = "vehicle.tech";

struct RoadMap {
    std::string path;
    std::uint64_t cache_key;
    formats::Way way;
};

struct OpenEnd {
    std::string path;
    std::string room;
    std::size_t offset;
    bool last;
};

struct Connectivity {
    std::size_t vertices = 0;
    std::size_t components = 0;
    std::size_t attached_nodes = 0;
    std::map<std::string, std::size_t> route_labels;
    std::vector<OpenEnd> unresolved;
};

struct Catalog {
    std::uint64_t dataset_id; // Only the inputs decoded by this profile.
    std::uint64_t tech_key;
    std::uint32_t timestamp;
    std::array<std::uint32_t, 5> bounds;
    std::vector<model::VehicleSpec> vehicles;
    std::vector<RoadMap> maps;
};

[[nodiscard]] base::Result<Catalog> load_catalog(const ports::IReadStore& store,
                                                 std::string_view requested = profile);

// Geometric check across all files. Equality is exact on all three coordinates.
[[nodiscard]] Connectivity check_connectivity(const Catalog& catalog);

} // namespace reht2::assets
