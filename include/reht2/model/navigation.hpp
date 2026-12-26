#pragma once

#include <reht2/model/delivery.hpp>
#include <cmath>
#include <tuple>

namespace reht2::model {
// Each physical span is represented once. Travel costs are directional and
// may differ from both odometer distance and the original freight tariff.
struct RoadLink {
    struct Mark { Location xyz; double metres; };
    struct Hop { std::size_t link; bool forward; };
    struct Exit {
        // Cost to the target from this end, then cost per metre to reach
        // this end from a point on the link. A negative cost means isolated.
        double remaining, factor;
        Location next;
        std::optional<Hop> then{};
    };
    Location low{},high{};
    Exit front{},back{};
    std::vector<Mark> marks;
    std::string room{};
    double width_m=0;
};

struct RoadField {
    std::uint64_t dataset=0;
    std::string to,closed;
    Location goal{};
    std::vector<RoadLink> links;

    // Optional sparse lookup. Preserve link order for ties on a shared edge.
    static constexpr double radius=12.;
    struct Cell {
        std::int32_t x,y;
        std::size_t link;
        bool operator<(const Cell& other) const noexcept {
            return std::tie(x,y,link)<std::tie(other.x,other.y,other.link);
        }
    };
    static std::int32_t tile(double coordinate) noexcept {
        if (!(coordinate>=-1e8)) return -1562500;
        if (coordinate>=1e8) return 1562500;
        return static_cast<std::int32_t>(std::floor(coordinate/64.));
    }
    std::vector<Cell> cells{};
};

struct Guidance {
    // All distances in millimetres. A vehicle within the depot approach
    // radius is ranked by direct distance, but still sees the network cost.
    std::int64_t cost_mm, remaining_mm, offset_mm;
    bool direct;
    Location exit,next;
};

// The physical pose and the route coordinate are separate. A driver
// switching to distant motion needs the projected road and the entire
// remaining drive, not just the straight-line bearing to the destination.
struct Reentry {
    Guidance guide;
    Itinerary road;
};
} // namespace reht2::model
