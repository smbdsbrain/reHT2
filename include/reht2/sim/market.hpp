#pragma once

#include <reht2/model/parking.hpp>
#include <reht2/model/dealer.hpp>

namespace reht2::sim {
// A time of zero means a vehicle offered for sale. A positive value is
// the last clock boundary before a waiting driver leaves the hiring pool.
struct Placement {
    std::uint32_t node=0, variant=0;
    std::uint64_t hire_until=0;
};
struct Stand {
    model::ParkingSite site;
    std::uint32_t variant;
    std::uint64_t hire_until, refresh;
    bool ordered=false;
    bool available(std::uint64_t now) const noexcept { return !hire_until || now<hire_until; }
};
struct Population {
    unsigned regular=25, used=5, rare=5, drivers=20;
};

class Market {
public:
    using Fleet=std::vector<model::Variant>;
    static constexpr std::size_t limit=4096;
    static std::optional<Market> create(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,std::uint64_t now,Population counts={},const std::vector<std::uint32_t>& employed={});
    static std::optional<Market> place(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,const std::vector<Placement>& initial,std::uint64_t now=0);
    static std::optional<Market> restore(const model::ParkingSites& sites,const Fleet& fleet,
        std::uint32_t seed,const std::vector<Placement>& initial,const std::vector<std::uint64_t>& refresh,
        std::optional<std::uint32_t> delivery={});
    const auto& sites() const noexcept { return sites_; }
    bool deliver(std::uint32_t node,std::uint32_t variant);
    unsigned order_draw() { return pick(1000000); }
    const auto& stands() const noexcept { return stands_; }
    auto seed() const noexcept { return seed_; }
    std::uint32_t price(std::uint32_t id) const noexcept { return id<prices_.size() ? prices_[id] : 0; }
    const Stand* nearest(const model::Location& position,std::uint64_t now,double radius=12) const noexcept;
    bool remove(std::uint32_t node);
    bool release(Placement driver,std::uint64_t now);
    // Refill only unoccupied public sites. The caller excludes contracted
    // drivers, race grids and trucks still on the road from the candidates.
    void replenish(std::uint64_t now,std::vector<std::uint32_t> idle,Population counts={});
    // Local simulation time can restart independently of the career clock.
    void visit(std::uint64_t local,const model::Location& player);
private:
    Market()=default;
    std::uint32_t seed_=0;
    model::ParkingSites sites_;
    std::vector<Stand> stands_;
    std::vector<std::uint32_t> stock_,prices_;
    std::uint32_t pick(std::size_t n);
    std::uint64_t next(std::uint64_t now);
};
} // namespace reht2::sim
