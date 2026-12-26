#include <reht2/sim/dealer.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace reht2::sim {
namespace {
std::size_t rotate(std::size_t i,std::size_t size,bool forward) noexcept {
    if (!size) return 0;
    return forward ? (i+1==size ? 0 : i+1) : (i ? i-1 : size-1);
}
} // namespace

bool Showroom::select(std::uint32_t variant) noexcept {
    for (std::size_t i=0;i<catalog_.models.size();++i) {
        const auto& group=catalog_.models[i];
        const auto p=std::find(group.begin(),group.end(),variant);
        if (p!=group.end()) {
            group_=i;
            color_=static_cast<std::size_t>(p-group.begin());
            return true;
        }
    }
    return false;
}
std::optional<std::uint32_t> Showroom::current() const noexcept {
    if (group_>=catalog_.models.size() || color_>=catalog_.models[group_].size()) return {};
    return catalog_.models[group_][color_];
}
void Showroom::change_model(bool forward) noexcept {
    group_=rotate(group_,catalog_.models.size(),forward);
    color_=0;
}
void Showroom::change_color(bool forward) noexcept {
    if (group_<catalog_.models.size()) color_=rotate(color_,catalog_.models[group_].size(),forward);
}

DealStatus Garage::transact(Money& cash,const model::DealerCatalog& catalog,
                            const std::vector<model::Variant>& fleet,DealRequest r) {
    if (!r.confirm) return DealStatus::declined;
    if (r.action==Deal::collect) {
        if (!reserved) return DealStatus::missing;
        r.variant=reserved->id;
    } else if (reserved) return DealStatus::pending;
    if (r.variant>=fleet.size() || r.variant==owned.id || !model::driveable(owned) ||
        (r.action!=Deal::reserve && r.fee)) return DealStatus::unavailable;
    const auto& target=r.action==Deal::collect ? *reserved : fleet[r.variant];
    if (target.id!=r.variant || !model::driveable(target) ||
        (r.action!=Deal::collect && !Showroom(catalog).select(r.variant)))
        return DealStatus::unavailable;
    if (r.action==Deal::reserve) {
        if (r.fee<=0) return DealStatus::unavailable;
        if (cash<r.fee) return DealStatus::funds;
        reserved=target;
        paid_fee=r.fee;
        cash-=r.fee;
        return DealStatus::reserved;
    }

    // Multiply the signed difference. Both prices are unsigned whole units.
    const auto delta=(static_cast<Money>(owned.price)-target.price)*1000000;
    if (delta<0 && cash< -delta) return DealStatus::funds;
    if (delta>0 && cash>std::numeric_limits<Money>::max()-delta) return DealStatus::overflow;
    auto next=target;
    owned=std::move(next);
    reserved.reset();
    paid_fee=0;
    cash+=delta;
    return DealStatus::bought;
}
} // namespace reht2::sim
