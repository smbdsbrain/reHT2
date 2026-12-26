#pragma once
#include <reht2/model/trip.hpp>
#include <reht2/model/terrain.hpp>
#include <reht2/model/traffic_network.hpp>
#include <string>

namespace reht2::model {
struct Portal {
    std::string destination;
    RoadPoint a{},b{};
    unsigned target=0;
};
struct RoadCell {
    unsigned id=0;
    std::string name;
    std::vector<Portal> exits;
    std::vector<Pavement> faces;
    std::vector<unsigned> material;
    std::vector<Barrier> walls;
    std::vector<double> levels;
    std::vector<unsigned> level_material;
    unsigned instances=0,instance_faces=0;
    unsigned collision_roots=0; // bit 0 hit_road, bit 1 hit_obj
    unsigned entry=0; // B3D action 27 in this room
    bool tunnel=false,guide_surface=false;
    std::vector<WaterZone> water;
    std::shared_ptr<const Terrain> terrain;
    bool water_profile=false;
    bool submerged(const TruckPose& p) const noexcept {
        for (const auto& clip:water) if (clip.covers(p,clip.frame,false)) return true;
        return false;
    }
    std::size_t bytes() const noexcept {
        return sizeof(*this)+name.size()+exits.capacity()*sizeof(Portal)+faces.capacity()*sizeof(Pavement)
            +material.capacity()*sizeof(unsigned)+walls.capacity()*sizeof(Barrier)
            +(terrain ? sizeof(Terrain) : 0u)+water.capacity()*sizeof(WaterZone)+levels.capacity()*sizeof(double)+level_material.capacity()*sizeof(unsigned);
    }
};
struct RoadWindow {
    // The first cell owns the vehicle. Other cells supply support across seams.
    std::vector<RoadCell> cells;
    std::size_t bytes() const noexcept {
        std::size_t total=sizeof(*this);
        for (auto& cell:cells) total+=cell.bytes();
        return total;
    }
    const RoadCell* find(unsigned id) const noexcept {
        for (const auto& cell:cells) if (cell.id==id) return &cell;
        return nullptr;
    }
};
struct Trail {
    Spawn start;
    std::string from,to;
    std::vector<RoadPoint> path;
    double length=0;
};
} // namespace reht2::model
