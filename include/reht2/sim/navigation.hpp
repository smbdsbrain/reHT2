#pragma once

#include <reht2/model/navigation.hpp>

namespace reht2::sim {
// Project in three dimensions. A nearby parallel road may have a very
// different cost, especially halfway along a divided highway.
std::optional<model::Guidance> navigate(const model::RoadField&,const model::Location&) noexcept;

// Acquire a legal carriageway for a physical cab returning to road motion.
// Heading in radians, positive from +X towards +Y.
std::optional<model::Reentry> retrace(const model::RoadField&,const model::TruckPose&);

// A stationary load has no travel direction. Its RNOD can be far from
// the carriageway, so joining one must not change the live cab position.
std::optional<model::Reentry> roadside_path(const model::RoadField&,const model::Location&,
                                             const model::RoadField* minor=nullptr);

// A provisional display rank, separate from the finish order. Observations
// are non-negative road distances in mm. Zero previous means no valid sample.
class RoadRank {
public:
    explicit RoadRank(std::int64_t player) noexcept : player_(player) {}
    void opponent(std::int64_t remaining) noexcept;
    unsigned place(unsigned finished,unsigned previous=0) const noexcept;
private:
    std::int64_t player_;
    unsigned ahead_=0, active_=0;
    bool close_=false;
};
} // namespace reht2::sim
