#pragma once

#include <reht2/sim/station.hpp>
#include <utility>
#include <string_view>

namespace reht2::session {
std::optional<sim::ShopKey> shop_key(std::string_view) noexcept;
class StationCounter {
public:
    explicit StationCounter(model::Stations data,sim::ShopMode mode):data_(std::move(data)),mode_(mode) {}
    sim::ShopResult approach(const model::Location& p,double speed,sim::VehicleUse& use,std::int64_t balance) {
        return visit_.observe(data_,p,speed,mode_,use,balance);
    }
    sim::ShopResult press(sim::ShopKey key,sim::VehicleUse& use,std::int64_t balance) {
        return visit_.press(key,use,balance);
    }
    const auto& data() const noexcept { return data_; }
    const auto& visit() const noexcept { return visit_; }
private:
    model::Stations data_;
    sim::ShopMode mode_;
    sim::StationVisit visit_;
};
} // namespace reht2::session
