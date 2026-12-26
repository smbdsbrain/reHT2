#include <reht2/session/employment.hpp>
#include <cmath>
#include <limits>

namespace reht2::session {
using namespace sim;
using namespace model;
namespace {
using Status=DealStatus;
constexpr Money maximum=std::numeric_limits<Money>::max();
}

bool Employment::register_car(Delivery& trip) const {
    return !title_.stolen || (garage_ && trip.wanted_car(garage_->owned));
}

Valuation Employment::valuation(const ShopTable* table) const noexcept {
    if (!garage_) return {0,0,0,false};
    auto price=appraise(garage_->owned,title_,condition_ ? &*condition_ : nullptr,table);
    // A worker's contract can give the value of the installed kit without
    // individual buttons. Do not book it a second time over itemised parts.
    if (control_ && control_->equipment && (!condition_ || !condition_->equipment.buttons())) {
        if (control_->equipment<0 || control_->equipment>maximum-price.base) price.complete=false;
        else price.parts=control_->equipment;
    }
    return price;
}

DealStatus Employment::order_vehicle(const SalesDesk& seller,std::uint32_t id,
        const DealerCatalog& all,const Market::Fleet& fleet,bool confirm) {
    if (!confirm) return Status::declined;
    if (!garage_ || !market_ || debt_.bankrupt) return Status::unavailable;
    if (garage_->reserved) return Status::pending;
    const auto quote=catalogue(*market_,seller,all,fleet);
    if (!quote) return Status::unavailable;
    const auto before=roster_.find(player)->cash;
    auto cash=before;
    auto next=*garage_;
    const auto result=next.transact(cash,quote->selection,fleet,{Deal::reserve,id,quote->fee});
    if (result!=Status::reserved) return result;
    auto market=*market_;
    const bool lost=seller.mafia && failed_order(market.order_draw());
    if (!lost && !market.deliver(quote->destination.node,id)) return Status::unavailable;
    if (!roster_.receive(player,before,cash,now_,0)) return Status::unavailable;
    market_=std::move(market);
    if (lost) return Status::scammed;
    garage_=std::move(next);
    collection_=Collection{quote->destination.node,now_,quote->title};
    return Status::reserved;
}

DealStatus Employment::purchase(const Variant& car,Title papers,const ShopTable* table,
                                const Location* bay,bool drop_load) {
    if (!garage_ || debt_.bankrupt || car.id==garage_->owned.id || !driveable(car)) return Status::unavailable;
    if (player_trailer() || (driving() && !drop_load)) return Status::declined;
    const auto sale=valuation(table);
    if (!sale.complete) return Status::unavailable;
    const auto delta=sale.total()-appraise(car,papers).total();
    const auto cash=roster_.find(player)->cash;
    if (delta<0 && cash< -delta) return Status::funds;
    if (delta>0 && cash>maximum-delta) return Status::overflow;
    Money loss=0;
    if (driving()) {
        const auto value=control_->order->value;
        if (!(value>=0 && value<static_cast<double>(maximum)/1.e6)) return Status::overflow;
        loss=std::llround(value*1.e6);
        if (delta<std::numeric_limits<Money>::min()+loss) return Status::overflow;
    }
    if (!post(delta-loss)) return Status::overflow;
    garage_->owned=car;
    garage_->reserved.reset();
    garage_->paid_fee=0;
    collection_.reset();
    title_=papers;
    condition_.reset();
    if (control_) {
        if (control_->order) {
            contacts_.remove(player);
            control_->order.reset();
        }
        control_->equipment=control_->cargo=0;
        control_->human.speed=0;
        control_->human.gear=1;
        if (bay) control_->human.parked={(*bay)[0],(*bay)[1],(*bay)[2]};
    }
    return Status::bought;
}

DealStatus Employment::deal(const DealerCatalog& all,const Market::Fleet& fleet,
                            DealRequest request,const ShopTable* table) {
    if (!garage_ || debt_.bankrupt || driving()) return Status::unavailable;
    if (!request.confirm) return Status::declined;
    if (collection_) return Status::pending;
    if (request.action==Deal::reserve) {
        const auto before=roster_.find(player)->cash;
        auto cash=before;
        auto next=*garage_;
        const auto result=next.transact(cash,all,fleet,request);
        if (result!=Status::reserved) return result;
        if (!roster_.receive(player,before,cash,now_,0)) return Status::unavailable;
        garage_=std::move(next);
        return result;
    }
    if (request.fee) return Status::unavailable;
    if (request.action==Deal::collect) {
        if (!garage_->reserved) return Status::missing;
        return purchase(*garage_->reserved,{},table,nullptr,false);
    }
    if (garage_->reserved) return Status::pending;
    const auto id=request.variant;
    if (id>=fleet.size() || fleet[id].id!=id || !Showroom(all).select(id)) return Status::unavailable;
    return purchase(fleet[id],{},table,nullptr,false);
}

DealStatus Employment::buy_here(const Location& position,const DealerCatalog& all,
                                 const Market::Fleet& fleet,const ShopTable* table,bool drop_load) {
    if (!garage_ || debt_.bankrupt) return Status::unavailable;
    const auto* stand=approach(position);
    if (!stand || stand->hire_until) return Status::unavailable;
    const auto id=stand->variant;
    if (driving()) {
        const auto& p=control_->order->cab;
        if (market_->nearest({p.x,p.y,p.z},now_)!=stand) return Status::unavailable;
    }
    if (garage_->reserved && (!collection_ || collection_->node!=stand->site.node ||
        !stand->ordered || garage_->reserved->id!=id)) return Status::pending;
    if (id>=fleet.size() || fleet[id].id!=id || (!stand->ordered && !Showroom(all).select(id)))
        return Status::unavailable;
    const auto title=stand->ordered ? collection_->title : Title::at(stand->site.kind);
    const auto result=purchase(fleet[id],title,table,&stand->site.position,drop_load);
    if (result==Status::bought) {
        market_->remove(stand->site.node);
        if (population_) update_standings(fleet);
    }
    return result;
}

bool Employment::valid_sales() const {
    if (!garage_ && (collection_ || title_.bits() || !employee_titles_.empty())) return false;
    if (collection_) {
        if (!market_ || !garage_->reserved || collection_->issued>now_) return false;
        const Stand* found=nullptr;
        for (const auto& s:market_->stands()) if (s.ordered) found=&s;
        if (!found || found->variant!=garage_->reserved->id || found->site.node!=collection_->node) return false;
    }
    for (const auto& [id,title]:employee_titles_) {
        if (!control_ || !title.bits() || !control_->crew.count(id) || !control_->crew.at(id).account)
            return false;
    }
    return true;
}
} // namespace reht2::session
