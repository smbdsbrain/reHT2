#pragma once
#include <reht2/assets/catalog.hpp>
#include <reht2/sim/haulage.hpp>
#include <reht2/session/delivery.hpp>
#include <iosfwd>
#include <filesystem>

namespace delivery_io {
struct DepotOptions {
    std::filesystem::path supply;
    std::optional<std::uint64_t> ticket;
    std::optional<unsigned> progress,face_gate,trailer;
    bool roadside=false;
    std::optional<unsigned> gap;
};
reht2::sim::DepotBoard start_board(const DepotOptions&,const std::vector<reht2::model::Product>&,
                                      std::uint64_t key,unsigned seed);
reht2::sim::FreightDesk freight_desk(reht2::sim::DepotBoard,const reht2::model::DepotMap&,
    const reht2::assets::Catalog&,std::uint64_t edition,const std::string& closed={});
reht2::sim::Posting dispatch_from_depot(const DepotOptions&,reht2::model::Order&,
    const reht2::model::VehicleSpec&,const reht2::model::DepotMap&,
    const std::vector<reht2::model::Product>&,std::uint64_t key,std::uint64_t tick,
    std::optional<reht2::sim::DepotBoard>&);
void manifest_fields(std::ostream&,const reht2::session::Delivery&);
int depot_scan(const std::vector<std::string>&);
} // namespace delivery_io
