#pragma once

#include <reht2/model/freight.hpp>

#include <optional>
#include <vector>

namespace reht2::sim {

// Explicit draws keep selection independent of the traffic and radio streams.
model::Product disguise(const model::Product&,const std::vector<model::Product>&,
                       unsigned progress_ppm,unsigned roll,unsigned pick);

// Implied by the attached chassis, independent of the payment for first place.
inline constexpr double trailer_time=1.3, trailer_rate=1.5;
inline constexpr double freight_seconds(double metres,bool trailer) noexcept {
    return metres/10*(trailer ? trailer_time : 1.);
}
// Standard warehouse and oil orders. Do not round quantities
// to whole packages or kilograms until passing the load to the drivetrain.
[[nodiscard]] std::optional<model::Shipment> offer(
    const model::VehicleSpec&, const model::Product&, double metres,
    model::Capacity occupied = {}) noexcept;
struct Quote {
    model::Shipment lot;
    double seconds;
};
[[nodiscard]] std::optional<Quote> warehouse_quote(
    const model::VehicleSpec&, const model::Product&, model::FreightDistances) noexcept;
[[nodiscard]] std::optional<model::Shipment> competitor(
    const model::VehicleSpec&, const model::Product&, const model::Shipment& lead) noexcept;

// Compatibility with externally specified quantities in waybill-v1.
[[nodiscard]] std::optional<model::Shipment> specified(
    const model::Product&, double quantity, double metres) noexcept;

struct Settlement {
    double gross{}, damage{};
    double net() const noexcept { return gross - damage; }
};
[[nodiscard]] Settlement forecast(const model::Shipment&, double integrity, bool ahead) noexcept;
[[nodiscard]] double after_impact(double integrity, double resistance, double impact) noexcept;
[[nodiscard]] bool cargo_lost(double integrity) noexcept;

} // namespace reht2::sim
