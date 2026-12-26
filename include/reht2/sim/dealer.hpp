#pragma once

#include <reht2/model/dealer.hpp>
#include <reht2/sim/company.hpp>

namespace reht2::sim {
// The catalog outlives the cursor. An empty assortment has no selection.
class Showroom {
public:
    explicit Showroom(const model::DealerCatalog& catalog) : catalog_(catalog) {}
    Showroom(model::DealerCatalog&&)=delete;
    bool select(std::uint32_t variant) noexcept;
    std::optional<std::uint32_t> current() const noexcept;
    void change_model(bool forward) noexcept;
    void change_color(bool forward) noexcept;
private:
    const model::DealerCatalog& catalog_;
    std::size_t group_=0, color_=0;
};

enum class Deal { trade, reserve, collect };
enum class DealStatus { bought, reserved, declined, unavailable, pending, missing, funds, overflow, scammed };
struct DealRequest {
    Deal action;
    std::uint32_t variant=0;
    Money fee=0;
    bool confirm=true;
};
struct Garage {
    model::Variant owned;
    std::optional<model::Variant> reserved;
    Money paid_fee=0;
    // Standalone settlement for offers with a known fee and list prices.
    DealStatus transact(Money& cash,const model::DealerCatalog& catalog,
                        const std::vector<model::Variant>& fleet,DealRequest request);
};
} // namespace reht2::sim
