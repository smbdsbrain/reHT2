#pragma once
#include <reht2/assets/station.hpp>
#include <reht2/session/station.hpp>
#include <filesystem>
#include <ostream>

namespace delivery_io {
reht2::sim::ShopMode station_mode(std::string_view mode);
reht2::model::Stations load_stations(const reht2::ports::IReadStore&,const reht2::assets::Catalog&,
                                     const std::filesystem::path&,const std::filesystem::path&);
void station_feedback(std::ostream&,const reht2::session::StationCounter&,reht2::sim::ShopResult,
                      const reht2::sim::VehicleUse&,std::int64_t);
int station_scan(const std::vector<std::string>& args);
} // namespace delivery_io
