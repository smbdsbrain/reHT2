#pragma once

#include <reht2/assets/catalog.hpp>
#include <reht2/model/delivery.hpp>
#include <reht2/model/access.hpp>
#include <reht2/model/navigation.hpp>
#include <reht2/model/wheels.hpp>
#include <reht2/model/traffic_network.hpp>

namespace reht2::assets {

[[nodiscard]] base::Result<model::Itinerary> plan(const Catalog&, const model::Order&,
                                                 std::uint64_t edition);
// Build once for a destination, including both directions of all approaches.
[[nodiscard]] base::Result<model::RoadField> road_field(const Catalog&,const std::string& to,
                                                       const std::string& closed={});
// Alternate cost field for stationary orders on minor roads. Never use for through traffic.
[[nodiscard]] base::Result<model::RoadField> minor_road_field(const Catalog&,const std::string& to,
                                                            const std::string& closed={});
[[nodiscard]] base::Result<model::RoadSurvey> road_survey(const Catalog&);
[[nodiscard]] base::Result<model::TrafficNetwork> traffic_network(const Catalog&,
                                                                  const std::string& closed={},
                                                                  bool parking=false,bool slides=false);
// Fingerprint only. The scenario script is never evaluated.
[[nodiscard]] base::Result<std::uint64_t> edition_key(const ports::IReadStore&);
[[nodiscard]] base::Result<std::vector<model::Fence>> route_fences(
    const ports::IReadStore&, const Catalog&, const model::Itinerary&,
    std::vector<model::SpeedCamera>* cameras=nullptr,
    const std::vector<std::string>& extra_rooms={},model::TrafficSignals* signals=nullptr,
    model::RoadWater* water=nullptr,model::RoadEvents* events=nullptr,
    std::vector<model::RoadFace>* surfaces=nullptr,model::AccessMap* access=nullptr);
[[nodiscard]] base::Result<model::ReceivingArea> warehouse(
    const ports::IReadStore&, const Catalog&, const model::Itinerary&);

} // namespace reht2::assets
