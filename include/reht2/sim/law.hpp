#pragma once

#include <reht2/sim/collision.hpp>
#include <cstdint>

namespace reht2::sim {

// Ordered by incident code. The receipt uses a different bit order.
enum class Fault { none, wrong_side, changing_lane, reverse, parking, full_line, negligence };
unsigned fault_bit(Fault) noexcept;
struct AccidentCourse {
    double speed=0, alignment=1, lateral=0;
    bool yard=false, solid=false, closing=false;
};
Fault fault(const AccidentCourse&) noexcept;
double severity(double relative_speed,double mass) noexcept;

struct Citation {
    std::int64_t crashes=0,lights=0; // millionths, like the player's account
    unsigned reasons=0;
    std::int64_t illicit=0,speed=0,bribery=0,stolen=0;
    std::int64_t amount() const noexcept { return crashes+lights+illicit+speed+bribery+stolen; }
    unsigned message() const noexcept;
    Fault reason() const noexcept;
};

// Reports accumulate until a patrol accepts the stop. A red entry is
// provisional until the exit event. Speed cameras have their own ledger.
class TrafficLaw {
public:
    bool cross(unsigned arm,bool allowed,bool witnessed) noexcept;
    bool crash(std::uint32_t tick,Fault,double damage,bool police,bool witnessed) noexcept;
    bool inspect(std::int64_t cargo,std::uint32_t price,unsigned cargo_roll,unsigned car_roll) noexcept;
    bool speeding(double metres_per_second,unsigned threshold_kmh) noexcept;
    bool refusal(unsigned flags) noexcept;
    void forgive() noexcept { pending_={}; }
    bool expire(std::uint32_t tick) noexcept;
    bool collect() noexcept;
    const auto& pending() const noexcept { return pending_; }
    const auto& receipt() const noexcept { return receipt_; }
    bool red_entry() const noexcept { return red_; }
    auto spent() const noexcept { return spent_; }
    unsigned payments() const noexcept { return payments_; }
    unsigned accidents() const noexcept { return accidents_; }
    unsigned reds() const noexcept { return reds_; }
    static bool in_range(const model::TruckPose&,const model::TruckPose&) noexcept;
private:
    bool room(std::int64_t amount) const noexcept;
    Citation pending_{},receipt_{};
    std::int64_t spent_=0;
    std::uint32_t last_=0;
    unsigned payments_=0,accidents_=0,reds_=0;
    bool red_=false;
};
} // namespace reht2::sim
