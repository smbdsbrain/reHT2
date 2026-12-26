#include "station.hpp"
#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/formats/station.hpp>

#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace delivery_io {
namespace fs=std::filesystem;
using namespace reht2;
using namespace model;

sim::ShopMode station_mode(std::string_view mode) {
    if (mode=="manual") return sim::ShopMode::manual;
    if (mode=="arcade") return sim::ShopMode::arcade;
    throw std::invalid_argument("invalid_station_mode");
}
model::Stations load_stations(const ports::IReadStore& source,const assets::Catalog& catalog,
                              const fs::path& table,const fs::path& stock) {
    std::optional<formats::StationStock> offers;
    if (!stock.empty()) {
        const auto b=adapters::read_file(stock,formats::shop_limit);
        offers=checked(formats::parse_stock(stock.u8string(),{b.data(),b.size()}));
    }
    std::optional<formats::ResourcePrices> prices;
    if (!table.empty()) {
        const auto b=adapters::read_file(table,formats::shop_limit);
        prices=checked(formats::parse_shop(table.u8string(),{b.data(),b.size()}));
    }
    return checked(assets::stations(source,catalog,offers ? &*offers : nullptr,prices ? &*prices : nullptr));
}

} // namespace delivery_io
