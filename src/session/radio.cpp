#include <reht2/session/radio.hpp>

namespace reht2::session {
using sim::Channel;
using sim::RadioKey;
using sim::Reception;
namespace {
constexpr std::uint32_t traffic_base=128;
}

void radio_peers(sim::Radio::Peers& out,const Delivery* trip,const sim::Market* market,
                 std::uint64_t clock) {
    out.clear();
    if (trip && trip->race()) {
        const auto& race=*trip->race();
        std::uint32_t id=1;
        for (const auto& r:race.drivers()) {
            ++id;
            if (r.running(trip->race_tick()))
                out.push_back({id,Channel::rival,{r.cab.x,r.cab.y,r.cab.z},r.variant.value_or(0)});
        }
        id=traffic_base;
        for (const auto& c:race.flow()) {
            ++id;
            if (c.parked()) {
                if (!market && c.departure->phase==sim::Departure::Phase::offer)
                    out.push_back({0x80000000u|c.departure->node,Channel::driver,{c.cab.x,c.cab.y,c.cab.z},c.variant});
                continue;
            }
            if (c.live()) out.push_back({id,c.patrol ? Channel::police : c.gang ? Channel::mafia : Channel::driver,{c.cab.x,c.cab.y,c.cab.z},c.revision});
        }
    }
    if (market) for (const auto& offer:market->stands()) {
        if (offer.ordered || offer.site.node>=0x80000000u || !offer.available(clock)) continue;
        const auto channel=sim::Title::at(offer.site.kind).stolen ? Channel::mafia : Channel::dealer;
        out.push_back({0x80000000u|offer.site.node,offer.hire_until ? Channel::driver : channel,
                       offer.site.position,offer.variant});
    }
}

std::optional<sim::StreetOffer> Delivery::terms(RadioKey key,const sim::Signal& station) const {
    if (!race_ || !race_->stream() || state_.phase!=model::Phase::driving || station.id<=traffic_base ||
        !race_->stream()->street().eligible(key,race_->road_tick(race_tick()))) return {};
    const auto i=station.id-traffic_base-1;
    const auto& cars=race_->flow();
    if (i>=cars.size()) return {};
    const auto& car=cars[i];
    const bool gang=key==RadioKey::truce || key==RadioKey::attack;
    if (station.channel!=(gang ? Channel::mafia : Channel::police) ||
        (gang ? !car.gang : !car.patrol || car.patrol->condition<=.3) ||
        !car.live() || car.revision!=station.revision ||
        !sim::Radio::in_range(position(),{car.cab.x,car.cab.y,car.cab.z})) return {};
    const bool target=key==RadioKey::detain || key==RadioKey::attack;
    if (target && (!mark_ || mark_>race_->drivers().size() ||
        !race_->drivers()[mark_-1].running(race_tick()))) return {};
    if (key!=RadioKey::waive && !state_.cargo) return {};
    const auto debt=race_->stream()->law().pending().amount();
    const auto income=manifest_ ? manifest_->outstanding(ahead_).net() : gross()-charge();
    const auto pay=income>0. ? income : 0.;
    const auto fee=sim::street_price(key,debt,key==RadioKey::waive ? pay*progress()/driver_route().length() : pay,
                                     ahead_ ? 0. : rate()*.5);
    if (!fee) return {};
    return sim::StreetOffer{station,key,fee,target ? mark_ : 0u,key==RadioKey::waive ? debt : 0};
}

void Delivery::expire_offer() noexcept {
    if (deal_) {
        const auto current=terms(deal_->request,deal_->station);
        if (!current || !current->same(*deal_)) deal_.reset();
    }
    if (help_) {
        const auto i=help_->station.id-traffic_base-1;
        const auto& traffic=race_->flow();
        if (!can_service() || i>=traffic.size() || !traffic[i].live() ||
            traffic[i].revision!=help_->station.revision ||
            !sim::Radio::in_range(position(),{traffic[i].cab.x,traffic[i].cab.y,traffic[i].cab.z}))
            help_.reset();
    }
    if (!pending_) return;
    // Reaching a depot, a first delivery elsewhere or even a short excursion
    // out of range invalidates the displayed terms between input polls.
    const auto now=race_->quote(pending_->driver,pending_->request);
    const auto& p=race_->drivers()[pending_->driver-1].cab;
    const auto& s=state_.cab;
    if (state_.phase!=model::Phase::driving || !state_.cargo || !now ||
        now->price_micro!=pending_->price_micro || now->premium!=pending_->premium ||
        !sim::Radio::in_range({s.x,s.y,s.z},{p.x,p.y,p.z})) pending_.reset();
}

Reception Delivery::press_radio(RadioKey key,const sim::Market* market,std::uint64_t clock) {
    radio_peers(peers_,this,market,clock);
    const auto send=[&](RadioKey k) { return radio_.press(k,1,position(),peers_); };
    const bool help=key==RadioKey::help;
    const bool street=key>=RadioKey::waive;
    const bool ask=street || help || key==RadioKey::yield || key==RadioKey::dump;
    const bool confirm=key==RadioKey::confirm;
    const bool cancel=(pending_ || help_ || deal_) && key==RadioKey::back;
    const auto result=send(ask || confirm || cancel ? RadioKey::scan : key);
    if (radio_.mode()!=sim::RadioMode::talking || cancel) {
        pending_.reset();
        help_.reset();
        deal_.reset();
        mark_=0;
    }
    if (result!=Reception::ok || cancel) return result;
    const auto& selected=radio_.selected();
    const bool rival=radio_.mode()==sim::RadioMode::talking && selected &&
                     selected->channel==Channel::rival;
    if (key==RadioKey::call && rival) replies_.draw(radio_seed_);
    // Only traffic is eligible here. A parked candidate also uses the
    // driver channel, but has a different identity and no moving cab.
    const bool passing=radio_.mode()==sim::RadioMode::talking && selected && race_ &&
        selected->channel==Channel::driver && selected->id>traffic_base &&
        selected->id-traffic_base<=race_->flow().size();
    if (key==RadioKey::call && passing) {
        // Provisional equal odds per call. Repeating a question or polling
        // does not change the answer or consume a rival's random draw.
        help_seed_=1664525u*help_seed_+1013904223u;
        willing_=help_seed_<0x80000000u;
    }
    if (!ask && !confirm) return result;
    if (street || (confirm && deal_)) {
        if (!race_ || radio_.mode()!=sim::RadioMode::talking || !selected ||
            (selected->channel!=Channel::police && selected->channel!=Channel::mafia) ||
            state_.phase!=model::Phase::driving) return Reception::unavailable;
        if (key==RadioKey::target) {
            deal_.reset();
            const auto& drivers=race_->drivers();
            for (std::size_t n=0;n<drivers.size();++n) {
                mark_=mark_>=drivers.size() ? 1 : mark_+1;
                if (drivers[mark_-1].running(race_tick())) return Reception::ok;
            }
            mark_=0;
            return Reception::unavailable;
        }
        if (!confirm) {
            if (deal_) return Reception::unavailable;
            deal_=terms(key,*selected);
            return deal_ ? Reception::ok : Reception::unavailable;
        }
        const auto offer=*deal_;
        deal_.reset();
        const auto live=terms(offer.request,*selected);
        if (!live || !live->same(offer)) return Reception::unavailable;
        if (offer.price_micro>company_balance_.value_or(balance_micro())) return Reception::funds;
        const auto& car=race_->flow()[selected->id-traffic_base-1];
        const auto answer=race_->intervene(offer,car.patrol && car.patrol->accepts);
        if (answer==Reception::ok || (selected->channel==Channel::mafia && answer==Reception::refused)) {
            spent_+=offer.price_micro;
            if (company_balance_) *company_balance_-=offer.price_micro;
            state_.balance=whole_cents(balance_micro());
            events_.push_back({state_.tick,answer==Reception::ok ? "radio_paid" : "radio_cheated"});
        } else if (answer==Reception::refused) events_.push_back({state_.tick,"bribe_refused"});
        return answer;
    }
    if (help || (confirm && help_)) {
        if (!passing || !can_service()) return Reception::unavailable;
        if (help) {
            if (help_ || pending_) return Reception::unavailable;
            if (!willing_) return Reception::refused;
            help_=RoadOffer{*selected,*usage_->quote(sim::Help::motorist)};
            return Reception::ok;
        }
        if (!help_->station.same(*selected)) return Reception::unavailable;
        const auto quote=help_->quote;
        return service(quote,selected->id) ? Reception::ok : Reception::funds;
    }
    if (!rival || !race_ || state_.phase!=model::Phase::driving || !state_.cargo)
        return Reception::unavailable;
    const unsigned driver=selected->id-1;
    if (ask) {
        if (pending_) return Reception::unavailable;
        const bool dump=key==RadioKey::dump;
        const auto quote=race_->quote(driver,dump ? sim::RivalRequest::dump : sim::RivalRequest::yield);
        if (!quote) return Reception::unavailable;
        if (!(dump ? replies_.dump : replies_.yield)) return Reception::refused;
        pending_=quote;
        return Reception::ok;
    }
    if (!pending_ || pending_->driver!=driver) return Reception::unavailable;
    const auto offer=*pending_;
    pending_.reset();
    if (offer.price_micro>company_balance_.value_or(balance_micro())) return Reception::funds;
    if (!race_->accept(offer)) return Reception::unavailable;
    spent_+=offer.price_micro;
    if (company_balance_) *company_balance_-=offer.price_micro;
    state_.balance=whole_cents(balance_micro());
    if (offer.request==sim::RivalRequest::dump) {
        if (shared_road_ && race_->drivers()[offer.driver-1].carrier) withdrawals_.push_back(offer.driver);
        send(RadioKey::toggle);
        refresh_place();
    }
    return Reception::ok;
}

Reception call_dealer(sim::Radio& radio,const model::Location& position,const sim::Radio::Peers& peers,
                            Channel channel) {
    if (channel!=Channel::dealer && channel!=Channel::mafia) return Reception::unavailable;
    const auto send=[&](RadioKey key) { return radio.press(key,1,position,peers); };
    if (radio.mode()!=sim::RadioMode::off) return Reception::unavailable;
    const auto result=send(RadioKey::toggle);
    if (result!=Reception::ok) return result;
    for (std::size_t i=0;i<radio.count();++i) {
        if (radio.selected()->channel==channel) {
            const auto response=send(RadioKey::call);
            return response==Reception::ok ? send(RadioKey::order) : response;
        }
        send(RadioKey::next);
    }
    return Reception::unavailable;
}

std::optional<sim::SalesDesk> sales_desk(sim::Radio& radio,const model::Location& pos,
                                         const sim::Radio::Peers& peers) {
    if (radio.mode()!=sim::RadioMode::catalog || radio.press(RadioKey::scan,1,pos,peers)!=Reception::ok)
        return {};
    const auto& station=*radio.selected();
    for (const auto& peer:peers) if (station.id==peer.id && station.channel==peer.channel &&
        station.revision==peer.revision && sim::Radio::in_range(pos,peer.position))
        return sim::SalesDesk{peer.id,peer.revision,peer.position,peer.channel==Channel::mafia};
    return {};
}

sim::DealStatus radio_order(Employment& company,sim::Radio& radio,const model::Location& position,
                            const model::DealerCatalog& catalog,const sim::Market::Fleet& fleet,
                            sim::DealRequest request) {
    if (!radio.selected() || radio.selected()->channel!=Channel::dealer ||
        request.action!=sim::Deal::reserve || !company.market() ||
        radio.mode()!=sim::RadioMode::catalog) return sim::DealStatus::unavailable;
    sim::Radio::Peers peers;
    radio_peers(peers,nullptr,&*company.market(),company.now());
    if (radio.press(RadioKey::scan,1,position,peers)!=Reception::ok)
        return sim::DealStatus::unavailable;
    return company.deal(catalog,fleet,request);
}
} // namespace reht2::session
