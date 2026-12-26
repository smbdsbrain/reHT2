#pragma once

#include <reht2/sim/dealer.hpp>
#include <reht2/sim/fuel.hpp>
#include <reht2/sim/market.hpp>
#include <reht2/model/station.hpp>

namespace reht2::sim {

// Two independent properties of a physical car. A police check is an
// event on a particular journey and does not change the vehicle's papers.
struct Title {
    bool used=false,stolen=false;
    unsigned bits() const noexcept { return unsigned(used)+2u*unsigned(stolen); }
    static Title from(unsigned flags) noexcept { return {bool(flags&1),bool(flags&2)}; }
    static Title at(model::SiteKind) noexcept;
    Money price(std::uint32_t list) const noexcept {
        return Money(list)*(used ? 65 : 100)*(stolen ? 45 : 100)*100;
    }
};

struct Valuation {
    Money base=0,parts=0,damage=0;
    bool complete=true;
    Money total() const noexcept { return base+parts-damage; }
};
Valuation appraise(const model::Variant&,Title,const Condition* state=nullptr,
                   const model::ShopTable* table=nullptr) noexcept;

struct Collection {
    std::uint32_t node;
    std::uint64_t issued;
    Title title;
};
struct SalesDesk {
    std::uint32_t seller=0,revision=0;
    model::Location position{};
    bool mafia=false;
    bool operator==(const SalesDesk& other) const noexcept {
        return seller==other.seller && revision==other.revision && position==other.position && mafia==other.mafia;
    }
};
struct CarOffer {
    SalesDesk source;
    model::ParkingSite destination;
    Money fee;
    model::DealerCatalog selection;
    Title title;
    bool lists(std::uint32_t variant) const noexcept { return Showroom(selection).select(variant); }
};
Money broker_fee(const model::Location&) noexcept;
double assortment_weight(unsigned models,std::uint32_t price) noexcept;
std::optional<CarOffer> catalogue(const Market&,const SalesDesk&,const model::DealerCatalog&,const Market::Fleet&);
bool failed_order(unsigned roll) noexcept;

} // namespace reht2::sim
