#pragma once

#include <reht2/model/station.hpp>
#include <reht2/sim/fuel.hpp>

namespace reht2::sim {

enum class ShopMode { manual,arcade };
enum class ShopPhase { outside,nearby,order,pumping,completed };
enum class ShopResult { ok,unavailable,moving,unchanged,funds,paid,cancelled };
enum class ShopAction { open,target,option,repair,all_options,all_repairs,pay,wait,cancel };
struct ShopKey {
    ShopAction action=ShopAction::open;
    unsigned value=0;
};

// Prices are in tenths of a unit per litre. Costs and balances use millionths.
unsigned pump_rate(const model::Location&) noexcept;
bool in_station(const model::Station&,const model::Location&) noexcept;

class StationVisit {
public:
    using Cash=std::int64_t;
    static constexpr unsigned brake_job=3,tyre_job=6;
    ShopResult observe(const model::Stations&,const model::Location&,double speed,ShopMode,
                       VehicleUse&,Cash balance);
    ShopResult press(ShopKey,VehicleUse&,Cash balance);
    ShopPhase phase() const noexcept { return phase_; }
    const auto& site() const noexcept { return site_; }
    unsigned rate() const noexcept { return rate_; }
    unsigned target() const noexcept { return level_; }
    unsigned repairs() const noexcept { return repairs_; }
    unsigned options() const noexcept { return options_; }
    const auto& jobs() const noexcept { return jobs_; }
    Cash quote() const noexcept { return quote_; }
    Cash spent() const noexcept { return spent_; }
    unsigned receipts() const noexcept { return receipts_; }
    double dispensed() const noexcept { return dispensed_; }
    double requested() const noexcept { return requested_; }
    std::uint32_t remaining() const noexcept { return duration_-elapsed_; }
    bool open() const noexcept { return phase_==ShopPhase::order || phase_==ShopPhase::pumping; }
private:
    std::optional<std::size_t> site_;
    ShopPhase phase_=ShopPhase::outside;
    model::Station station_;
    model::ShopTable table_;
    bool stopped_=false;
    std::uint32_t elapsed_=0,duration_=0;
    unsigned rate_=0,level_=0,options_=0,repairs_=0,receipts_=0,initial_=0;
    std::array<int,7> jobs_{};
    Cash quote_=0,spent_=0;
    double requested_=0,dispensed_=0,start_l_=0,capacity_=0;
    void reset() noexcept;
    void price() noexcept;
    ShopResult charge(Cash);
    ShopResult automatic(VehicleUse&,Cash);
    ShopResult payment(VehicleUse&,Cash);
    ShopResult pump(std::uint32_t,VehicleUse&,Cash);
};

} // namespace reht2::sim
