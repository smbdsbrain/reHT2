#pragma once
#include <reht2/model/delivery.hpp>

namespace reht2::model {
// Ordinary bases have one receiver and four loading positions. The fuel
// terminals have independent addresses and send cargo to filling stations.
inline constexpr unsigned freight_towns=11,oil_terminals=4,fuel_buyers=14;
inline constexpr unsigned first_buyer=freight_towns+oil_terminals;
inline constexpr bool fuel_target(unsigned town) noexcept {
    return town>=first_buyer && town<first_buyer+fuel_buyers;
}
inline constexpr unsigned pump_number(unsigned town) noexcept {
    // The F8 town ordinal is contiguous. Station signs skip number 34.
    return !fuel_target(town) ? 0u : town+6+(town==28 ? 1u : 0u);
}
inline constexpr bool oil_gate(unsigned code) noexcept {
    return code/100>=freight_towns && code/100<first_buyer && code%100==1;
}
inline constexpr unsigned ordinary_bays=freight_towns*4;
inline constexpr unsigned posting_count=2*(ordinary_bays+oil_terminals);
using Supply=std::array<std::vector<unsigned>,freight_towns>;

struct DepotSite {
    unsigned action=0,code=0;
    ReceivingArea area{};
    double radius=0; // Type 10 uses a range, type 9 uses the local rectangle.
    bool has_way=false;
};

struct DepotMap {
    std::vector<DepotSite> sites;
    // Origin town, gate and destination town. Gate zero prices the allowance.
    using Costs=std::array<std::array<std::array<double,freight_towns>,5>,freight_towns>;
    Costs metres{};
    // Separate service events. A pump can share a destination with a second
    // carriageway. Only the primary event holds the priced WAY anchor.
    std::vector<DepotSite> pumps{};
    using OilCosts=std::array<std::array<double,fuel_buyers>,oil_terminals>;
    OilCosts oil_metres{};
    std::optional<FreightDistances> leg(unsigned code,unsigned target) const noexcept {
        const auto town=code/100,gate=code%100;
        if (oil_gate(code) && fuel_target(target)) {
            const auto m=oil_metres[town-freight_towns][target-first_buyer];
            if (!(m>=100 && m<=100000)) return {};
            return FreightDistances{m,m};
        }
        if (town>=freight_towns || !gate || gate>4 || target>=freight_towns || target==town) return {};
        const auto& row=metres[town];
        if (!row[0][target] || !row[gate][target]) return {};
        return FreightDistances{row[gate][target],row[0][target]};
    }
};
} // namespace reht2::model
