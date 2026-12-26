#include <reht2/session/hud.hpp>
#include <reht2/session/employment.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::session {

model::PermitPanel remaining(const sim::Licences& licences,std::uint64_t now) noexcept {
    const auto& ends=licences.deadlines();
    const auto first=std::lower_bound(ends.begin(),ends.end(),now);
    if (first==ends.end()) return {};
    return {static_cast<std::size_t>(ends.end()-first),*first-now};
}

namespace {
std::optional<model::Nearby> nearby(const Delivery& run,const Employment& company) noexcept {
    using Card=model::Nearby;
    using Action=Card::Action;
    if (run.finished()) return {};
    if (run.stations()) {
        const auto& stations=*run.stations();
        if (const auto i=stations.visit().site()) {
            const auto& point=stations.data().sites[*i];
            return Card{point.pump ? Action::pump : Action::workshop,point.number};
        }
    }
    const auto& market=company.market();
    if (market && company.now()<=UINT64_MAX-run.state().tick) {
        const auto* s=market->nearest(run.position(),company.now()+run.state().tick);
        if (s) {
            if (s->hire_until) return Card{Action::hire,s->site.node,s->variant};
            const auto title=s->ordered && company.collection() ? company.collection()->title : sim::Title::at(s->site.kind);
            return Card{s->ordered ? Action::collect : Action::buy,s->site.node,s->variant,title.price(market->price(s->variant))};
        }
    }
    if (run.state().phase==model::Phase::offered && run.order().bill) return Card{Action::load};
    return {};
}
} // namespace

model::Hud dashboard(const Delivery& run,const Employment* departure) noexcept {
    model::Hud panel;
    const auto& state=run.state();
    panel.tick=state.tick;
    panel.drive=state.drive;
    panel.cash_micro=run.company_balance().value_or(run.balance_micro());
    if (run.speed_checks()) panel.radar=run.speed_checks()->warning(state.tick);
    if (const auto& u=run.vehicle_use()) {
        panel.devices=run.devices();
        panel.radar=panel.devices->detector!=0;
        panel.service=model::ServicePanel{u->fuel(),u->fuel()*u->capacity(),u->capacity(),
                                          u->tyres(),u->brakes(),u->distance_m()};
    }
    auto& permits=panel.licences;
    if (departure) {
        panel.nearby=nearby(run,*departure);
        const auto* owner=departure->roster().find(Employment::player);
        if (owner && departure->now()<=std::numeric_limits<std::uint64_t>::max()-panel.tick)
            permits=remaining(owner->licences,departure->now()+panel.tick);
        if (departure->garage()) {
            const auto* table=run.stations() ? &run.stations()->data().table : nullptr;
            auto value=departure->valuation(table);
            if (run.vehicle_use()) {
                const auto state_now=run.vehicle_use()->condition();
                value=sim::appraise(departure->garage()->owned,departure->title(),&state_now,table);
            }
            if (value.complete) {
                const auto whole=std::max<sim::Money>(0,value.total())/1000000;
                panel.vehicle_price=static_cast<std::uint32_t>(std::min<sim::Money>(whole,UINT32_MAX));
            }
        }
    }
    if (run.race()) {
        if (const auto& stream=run.race()->stream()) {
            const auto& law=stream->law();
            panel.pending_fine_micro=law.pending().amount();
            panel.last_fine_micro=law.receipt().amount();
            panel.fine_message=law.receipt().message();
            panel.fine_reasons=law.receipt().reasons;
            panel.payments=law.payments();
            const auto& street=stream->street();
            if (state.phase==model::Phase::driving) {
                panel.demand_micro=street.demand;
                panel.pursued=street.threat==sim::Intervention::Threat::pursuing;
                if (state.tick<street.escorted_until) panel.escort_until=street.escorted_until;
                if (state.tick<street.truce_until) panel.truce_until=street.truce_until;
                if (street.delayed(state.tick,street.held)) {
                    panel.held_driver=street.held;
                    panel.held_until=street.held_until;
                }
            }
        }
        const auto& first=run.race()->first_delivery();
        if (first && !first->driver && first->licence_until && first->licence_until>=run.race_tick()) {
            const auto term=first->licence_until-run.race_tick();
            if (!permits.count || term<permits.left_ticks) permits.left_ticks=term;
            permits.count+=first->grants;
        }
    }
    if (run.weather()) panel.weather=run.weather()->frame();
    panel.parking_brake=run.parking_brake();
    if (run.train()) panel.hitch=run.train()->indicator(state.tick);
    if (!run.carrying() || !run.order().bill || state.phase!=model::Phase::driving) return panel;
    if (const auto nav=run.guidance()) {
        const auto& cab=state.cab;
        const auto& point=nav->direct ? run.driver_route().marks.back().xyz : nav->exit;
        double x=point[0]-cab.x,y=point[1]-cab.y;
        if (x==0 && y==0 && !nav->direct) { x=nav->next[0]-cab.x; y=nav->next[1]-cab.y; }
        const auto length=std::hypot(x,y);
        const auto c=std::cos(cab.yaw),s=std::sin(cab.yaw);
        panel.navigator=model::NavigatorPanel{nav->remaining_mm,
            length ? (x*c+y*s)/length : 0.,length ? (y*c-x*s)/length : 0.};
    }
    auto& order=panel.order.emplace();
    const auto* lead=run.manifest() && !run.manifest()->cargo().empty() ? &run.manifest()->cargo().front() : nullptr;
    if (const auto& product=run.order().bill->product)
        order.shown_id=(lead ? lead->post.goods : *product).shown_id(panel.devices && panel.devices->scanner,
                                                                     state.tick/model::hz);
    if (lead && lead->post.goods.fuel) order.station=model::pump_number(lead->post.target);
    order.left_ticks=run.deadline()>panel.tick ? run.deadline()-panel.tick : 0;
    if (run.race()) {
        order.place=run.place();
        order.field=run.race()->field();
    }
    const auto& lot=lead ? lead->terms.lot : run.shipment();
    order.capacity=run.capacity();
    order.load=lead ? run.manifest()->load() : model::Capacity{lot.kg,lot.m3};
    order.integrity=run.integrity();
    // F3 estimates the order at the current position. Only a completed
    // delivery locks the bonus out of the actual settlement.
    order.maximum_micro=std::llround(sim::forecast(lot,1,false).gross*1e6);
    order.estimate_micro=std::llround(sim::forecast(lot,order.integrity,
                                                  run.ahead() || order.place>1).net()*1e6);
    return panel;
}

} // namespace reht2::session
