#pragma once
#include <reht2/model/delivery.hpp>
#include <reht2/model/roam.hpp>
#include <reht2/model/depot.hpp>
#include <reht2/model/vehicle.hpp>
#include <vector>

namespace reht2::session {
model::TripInput yard_command(const model::TripState&,const model::DepotSite* gate) noexcept;
model::TripInput parking_command(const model::TripState&,model::Location target) noexcept;
class ParkingPilot {
public:
    bool choose(const model::RoadWindow&,const model::TripState&,model::Location);
    model::TripInput command(const model::TripState&) noexcept;
    std::size_t marks() const noexcept { return path_.size(); }
    std::size_t cursor() const noexcept { return next_; }
private:
    model::Location target_{};
    std::vector<model::RoadPoint> path_;
    std::size_t next_=0;
    bool reverse_=false,valid_=false;
};
double pickup_heading(const model::Itinerary&);
// Select a physically usable pickup point inside the original bay before the
// driver accepts the order. The quote remains based on the surveyed WAY.
bool place_at_depot(model::Itinerary&,const model::DepotMap&,const model::VehicleSpec&,const model::Passage&);
// A geometric target for the controller. Pricing and progress stay on the original itinerary.
std::optional<model::Trail> freight_trail(const model::Itinerary&,bool follow_lane=true);
} // namespace reht2::session
