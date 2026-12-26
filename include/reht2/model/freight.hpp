#pragma once

#include <reht2/model/vehicle.hpp>

namespace reht2::model {

struct Product {
    std::string key;
    std::uint32_t id{};
    Body body = Body::none;
    double unit_kg{}, unit_m3{}, unit_value{};
    double pricing{}, resistance{};
    bool fuel{}, illegal{}, mafia{};
    // The warehouse bills the payload but advertises the original product.
    std::string declared{};
    std::uint32_t declared_id{};
    double illicit_factor=1.; // additional factor within the illegal goods descriptor
    bool disguised() const noexcept { return illegal && !declared.empty() && declared!=key; }
    const std::string& label() const noexcept { return disguised() ? declared : key; }
    std::uint32_t shown_id(bool scanner,std::uint32_t second) const noexcept {
        return disguised() && !(scanner && second%2) ? declared_id : id;
    }
};

enum class Limit { specified, mass, volume };
// Weighted WAY distances for the driver's rate and the town's time allowance.
struct FreightDistances {
    double load_m{}, town_m{};
};

struct Shipment {
    double quantity{}, kg{}, m3{}, rate{}, full_value{}, resistance{};
    Limit limit = Limit::specified;
};

} // namespace reht2::model
