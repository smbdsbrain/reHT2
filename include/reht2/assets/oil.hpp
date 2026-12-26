#pragma once
#include <reht2/assets/depot.hpp>
#include <reht2/model/station.hpp>

namespace reht2::assets {
// Indexed by TWNS ordinal minus first_buyer. The priced road node is
// independent of map labels and of the number of physical forecourts.
struct FuelStop { std::string_view pump,road; };
inline constexpr std::array<FuelStop,model::fuel_buyers> fuel_stops{{
    {"benzo_BA","node_car_fuel_BA"},
    {"benzo_ag_07","node_car_fuel_ag_07"},
    {"benzo_ag_10","node_car_fuel_ag_10"},
    {"benzo_ag_15","node_car_fuel_ag_15"},
    {"benzo_aj","node_car_fuel_aj"},
    {"node_benzo_ce","node_car_fuel_ce00"},
    {"benzo_ar1","node_car_fuel_ar10"},
    {"benzo_ar","node_car_fuel_ar"},
    {"benzo_dq","node_car_fuel_dq0"},
    {"benzo_au","node_car_fuel_au0"},
    {"benzo_ac","node_car_fuel_ac"},
    {"benzo_ae","node_car_fuel_ae"},
    {"node_benzo_cc","node_car_fuel_cc00"},
    {"benzo_dc","node_car_fuel_dc10"}
}};

base::Result<model::DepotMap::OilCosts> oil_costs(const Catalog&,const std::string& closed={});
base::Result<model::DepotMap> oil_map(const ports::IReadStore&,const Catalog&,const std::string& closed={},
                                      const model::Stations* loaded=nullptr);
} // namespace reht2::assets
