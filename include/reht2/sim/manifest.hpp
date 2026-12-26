#pragma once
#include <reht2/sim/depot.hpp>
#include <memory>

namespace reht2::sim {

enum class Outcome { delivered, expired, lost, forfeited, abandoned, seized, robbed };
struct CargoReceipt {
    DepotCard card;
    Outcome outcome;
    std::uint32_t tick;
    bool premium;
    std::int64_t amount_micro;
};

// One physical body and one market clock. An accepted posting owns its
// terms even after the corresponding bay has offered something else.
class Manifest {
public:
    using Tick=std::uint32_t;
    static std::optional<Manifest> start(DepotBoard,model::DepotMap,model::VehicleSpec,
                                         model::Location start);
    const auto& board() const noexcept { return board_; }
    const auto& map() const noexcept { return *map_; }
    const model::DepotSite* receiver(unsigned town) const noexcept {
        return town<receivers_.size() ? receivers_[town] : nullptr;
    }
    const auto& vehicle() const noexcept { return empty_; }
    const auto& cargo() const noexcept { return board_.cargo(); }
    const auto& receipts() const noexcept { return receipts_; }
    auto origin() const noexcept { return origin_; }
    Tick now() const noexcept { return static_cast<Tick>(board_.now()-origin_); }
    Tick deadline(const DepotCard& card) const noexcept;
    std::int64_t posted() const noexcept { return posted_; }
    model::Capacity load() const noexcept;
    std::uint32_t kilograms() const noexcept;
    std::uint32_t received() const noexcept;
    Settlement settled() const noexcept { return settled_; }
    Settlement outstanding(bool behind) const noexcept;
    bool wait_for_tractor(Tick);
    bool advance(Tick,bool unattended=false);
    DepotResult pickup(model::Location,std::optional<std::uint64_t> ticket={});
    bool impact(double strength);
    unsigned receive(const model::TruckPose& before,const model::TruckPose& after,bool behind);
    unsigned cancel();
    unsigned confiscate();
    unsigned surrender();
private:
    Manifest(DepotBoard,model::DepotMap,model::VehicleSpec);
    unsigned close(Outcome,unsigned town=0,bool behind=false,Tick at=0);
    DepotBoard board_;
    std::shared_ptr<const model::DepotMap> map_;
    // Entries borrow the immutable map, which is shared by copies of a trip.
    std::array<const model::DepotSite*,model::first_buyer+model::fuel_buyers> receivers_{};
    model::VehicleSpec empty_;
    std::uint64_t origin_;
    std::vector<CargoReceipt> receipts_;
    std::int64_t posted_=0;
    Settlement settled_{};
    double received_=0;
};

} // namespace reht2::sim
