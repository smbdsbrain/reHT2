#pragma once
#include <reht2/assets/scene.hpp>
#include <reht2/model/visual.hpp>
#include <optional>

namespace reht2::assets {
struct Library {
    std::string path;
    formats::B3d model;
    std::map<std::string,std::size_t> roots;
    std::map<std::string,std::array<float,12>> spaces;
    std::vector<std::uint32_t> uses;
    std::size_t nodes=0,faces=0,links=0;
};
struct Package {
    std::string path;
    ports::ByteBuffer bytes;
    formats::Res res;
    std::optional<formats::Overlay> overlay;
    unsigned quality=0;
};
struct Selection {
    std::string root; // empty selects all rooms
    unsigned level=0,damage=0;
    bool night=false;
    float distance=0;
    std::optional<model::Vec3> eye;
    model::Vec3 origin{};
    bool live_lights=false;
    std::map<std::string,unsigned> keys{};
    std::vector<std::string> rooms{};
    unsigned paint=0;
};
// Create a fresh source when changing library, edition or texture quality.
// The optional decoder cache belongs to one pair of files and one caller.
struct Source {
    const Library& library;
    const Package& package;
    Source(const Library& l,const Package& p,std::size_t limit=0)
        :library(l),package(p),free_(limit) {}
    Source(const Source&)=delete;
    Source& operator=(const Source&)=delete;
    base::Result<model::Material> decode(std::size_t slot) const;
private:
    mutable std::size_t free_;
    mutable std::map<std::size_t,model::Material> cache_;
};
// RES material links are one-based. A chain stops at the last available finish.
base::Result<unsigned> paint_slot(const formats::Res&,unsigned slot,unsigned paint);
unsigned fleet_level(double metres,unsigned previous=3) noexcept;
struct VehicleLook {
    model::VisualModel exterior,cabin;
    std::string name,cockpit;
};
base::Result<std::string> cockpit_name(const ports::IReadStore&,unsigned slot);
base::Result<VehicleLook> load_vehicle(const ports::IReadStore&,const std::string& name,unsigned slot,
                                       unsigned quality,Selection);
bool valid_library(std::string_view key) noexcept;
base::Result<Library> index_library(std::string path,formats::B3d tree);
base::Result<Library> load_library(const ports::IReadStore&,const std::string& key);
base::Result<Package> load_package(const ports::IReadStore&,const std::string& key,unsigned quality);
base::Result<model::Material> material_at(const Source&,std::size_t slot);
base::Result<model::VisualModel> bake(const Source&,const Selection&,const Source* shared=nullptr);
base::Result<model::VisualModel> load_visual(const ports::IReadStore&,const std::string& key,
                                             unsigned quality,const Selection&);
} // namespace reht2::assets
