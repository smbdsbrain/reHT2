#include "depot.hpp"
#include "delivery_io.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/formats/supply.hpp>
#include <cmath>
#include <iostream>

namespace delivery_io {
using namespace reht2;
using namespace sim;
using namespace model;
DepotBoard start_board(const DepotOptions& options,const std::vector<Product>& goods,
                       std::uint64_t key,unsigned seed) {
    auto bytes=adapters::read_file(options.supply,formats::supply_limit);
    auto table=checked(formats::supply_table(options.supply.u8string(),{bytes.data(),bytes.size()}));
    if (table.catalogue!=key || table.count!=goods.size()) throw std::invalid_argument("foreign_depot_supply");
    auto board=DepotBoard::create(goods,std::move(table.stock),seed,options.progress.value_or(0),table_key(bytes));
    if (!board) throw std::invalid_argument("invalid_depot_supply");
    return std::move(*board);
}
sim::FreightDesk freight_desk(sim::DepotBoard board,const model::DepotMap& map,const assets::Catalog& data,
                              std::uint64_t edition,const std::string& closed) {
    return {std::move(board),map,data.vehicles,
        [&data,&map,edition,closed](unsigned code,unsigned target)->std::optional<model::Itinerary>{
            model::Order order;
            order.from=sim::depot_code(code);
            order.to=sim::depot_code(target*100);
            order.closed=closed;
            // The pump is the destination for a bulk load, without a town allowance.
            order.bill.emplace().product.emplace().fuel=model::oil_gate(code);
            auto result=assets::plan(data,order,edition);
            auto* route=std::get_if<model::Itinerary>(&result);
            if (!route || !sim::connect_depots(*route,map)) return {};
            return std::move(*route);
        }};
}

} // namespace delivery_io
