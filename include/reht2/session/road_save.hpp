#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/sim/roadworks.hpp>

namespace reht2::session {

// Independent world component. This does not store driver inputs or poses.
inline constexpr std::size_t road_save_size=296;
std::vector<std::uint8_t> save_road(const model::TrafficNetwork&,const sim::RoadWorks&,
                                   std::uint64_t edition,std::uint64_t clock);
std::optional<model::RoadPhase> read_road(const model::TrafficNetwork&,std::uint64_t edition,base::ByteView);
bool load_road(model::TrafficNetwork&,sim::RoadWorks&,std::uint64_t edition,base::ByteView);

} // namespace reht2::session
