#pragma once

#include <reht2/sim/depot.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace reht2::session {
// The place in a moving field can improve. A registered winner is final.
struct LoadStatus {
    double integrity=1;
    unsigned place=1;
    bool rival_finished=false;
    std::uint32_t elapsed=0,deadline=0;
};
struct LoadEstimate {
    model::Capacity spare{};
    std::int64_t base=0,maximum=0,damage=0,net=0; // millionths
    std::uint32_t left=0;
    bool bonus=false,lost=false,expired=false;
};
LoadEstimate load_estimate(const model::Shipment&,model::Capacity,LoadStatus) noexcept;
std::vector<std::string> load_lines(const sim::DepotCard&,model::Capacity,const LoadStatus* active);
} // namespace reht2::session
