#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::model {
enum class SiteKind { market, used, hidden, stolen };
struct ParkingSite {
    std::uint32_t node;  // All RNODs in catalog order, including unrelated entries.
    SiteKind kind;
    unsigned district;
    Location position;
    bool enabled;
};
using ParkingSites=std::vector<ParkingSite>;
} // namespace reht2::model
