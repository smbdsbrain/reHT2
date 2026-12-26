#pragma once

#include <reht2/model/variant.hpp>
#include <optional>

namespace reht2::model {
// A display name is not a unique identifier for either a chassis or a paint.
struct DealerRow {
    std::string key,label;
    std::optional<std::uint32_t> variant;
};
struct DealerCatalog {
    std::vector<DealerRow> rows;
    // Groups of variant IDs, one per TECH slot. Order follows the input rows.
    std::vector<std::vector<std::uint32_t>> models;
};
inline bool driveable(const Variant& v) noexcept {
    return v.trucker && !v.police && !v.mafia && v.price && v.kind!=VehicleKind::semitrailer;
}
} // namespace reht2::model
