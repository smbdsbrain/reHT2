#pragma once

#include <reht2/model/traffic_network.hpp>

namespace reht2::sim {

// Road visibility belongs to the map. A driver's partial visit belongs to
// that driver. Neither changes the permitted edges of an AI route.
class Shortcuts {
public:
    using Id=std::uint32_t;
    static constexpr Id none=~Id{0};
    static constexpr unsigned max_drivers=256;
    struct Bounds {
        model::Location low{},high{};
        void include(const model::Location&) noexcept;
        double span() const noexcept;
    };
    struct Branch {
        Bounds bounds;
        std::vector<Id> links;
    };
    struct Visit { Id branch; Bounds bounds; };
    struct Memory {
        std::vector<Id> opened;
        std::map<Id,Visit> visits;
    };
    struct Fix { Id link; double along,miss; };
    struct Path {
        double metres=0,weighted=0;
        std::vector<model::RoadLink::Hop> steps;
    };
    enum class Access { ordinary, known, explore, restricted };

    explicit Shortcuts(model::RoadSurvey roads);
    const auto& survey() const noexcept { return roads_; }
    const auto& branches() const noexcept { return branches_; }
    const auto& memory() const noexcept { return memory_; }
    Id branch(Id link) const noexcept { return link<ids_.size() ? ids_[link] : none; }
    bool visible(Id link) const noexcept;
    bool restore(Memory state);
    void leave(Id driver) { memory_.visits.erase(driver); }
    std::optional<Fix> locate(const model::Location&) const noexcept;
    // The caller supplies only human samples. Unbound poses do not
    // connect two different roads or contribute to a visit.
    std::optional<Id> observe(Id driver,const model::Location&);
    std::optional<Path> route(Id start,Id goal,Access access,Id blocked=none) const;
    std::optional<Id> vertex(const model::Location& point) const noexcept;
    std::optional<model::Guidance> guide(const model::Location& point,Id goal,Id blocked=none) const;

private:
    std::optional<Path> search(Id start,Id goal,Access,Id blocked,Id current) const;
    struct Arc { Id link,to; bool forward; };
    model::RoadSurvey roads_;
    std::vector<std::vector<Arc>> edges_;
    std::vector<model::Location> points_;
    std::vector<model::RoadField::Cell> cells_;
    std::vector<Id> ids_;
    std::map<Id,Branch> branches_;
    std::vector<bool> known_;
    Memory memory_;
};

} // namespace reht2::sim
