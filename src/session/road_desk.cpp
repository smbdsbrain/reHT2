#include <reht2/session/road_desk.hpp>
#include <reht2/session/keys.hpp>
#include <reht2/sim/trip.hpp>
#include <cmath>
#include <algorithm>

namespace reht2::session {
namespace {
using namespace sim;
constexpr std::array<std::string_view,17> buttons{"toggle","next","previous","call","back","order","scan",
    "yield","dump","confirm","help","waive","escort","detain","truce","attack","target"};
constexpr std::array<std::string_view,6> replies{"ok","empty","lost","unavailable","refused","funds"};
constexpr std::array<std::string_view,7> services{"ok","unavailable","moving","unchanged","funds","paid","cancelled"};
}

std::optional<RoadKey> road_key(std::string_view s) noexcept {
    if (s=="rescue") return Rescue{};
    if (s.substr(0,3)=="cb-") {
        for (std::size_t i=0;i<buttons.size();++i)
            if (s.substr(3)==buttons[i]) return static_cast<RadioKey>(i);
    }
    if (auto key=shop_key(s);key && key->action!=ShopAction::wait) return *key;
    return {};
}

std::string road_name(const RoadKey& key) {
    if (auto k=std::get_if<RadioKey>(&key))
        return "cb-"+std::string(buttons.at(static_cast<unsigned>(*k)));
    if (auto k=std::get_if<ShopKey>(&key)) {
        switch (k->action) {
        case ShopAction::open:return "Open";
        case ShopAction::cancel:return "Cancel";
        case ShopAction::all_options:return "All";
        case ShopAction::all_repairs:return "AllRepairs";
        case ShopAction::target:return "Level "+std::to_string(k->value);
        case ShopAction::option:return "Option "+std::to_string(k->value);
        case ShopAction::repair:return "Repair "+std::to_string(k->value);
        case ShopAction::pay:return "Pay";
        default:return {};
        }
    }
    return "rescue";
}

std::optional<ServiceStop> approach(model::Trail& path,const model::Stations& data,std::string_view node,ShopKey key) {
    if (key.action!=ShopAction::target && key.action!=ShopAction::all_repairs && key.action!=ShopAction::option &&
        key.action!=ShopAction::repair && key.action!=ShopAction::all_options) return {};
    if (!road_key(road_name(key))) return {};
    const auto& pts=path.path;
    std::optional<ServiceStop> chosen;
    double best=25.;
    for (std::size_t j=0;j<data.sites.size();++j) {
        const auto& site=data.sites[j];
        if (site.node!=node || site.pump!=(key.action==ShopAction::target) ||
            !(site.half_x>2.5 && site.half_y>2.5)) continue;
        for (std::size_t i=0;i<pts.size();++i) {
            if (!(std::abs(pts[i].z-site.centre[2])<3.)) continue;
            const auto delta=std::hypot(pts[i].x-site.centre[0],pts[i].y-site.centre[1]);
            if (delta<best) { best=delta; chosen=ServiceStop{i,j,key}; }
        }
    }
    if (!chosen) return {};
    const auto m=chosen->at;
    constexpr std::size_t ramp=24;
    if (m<ramp || m+ramp>=pts.size()) return {};
    const auto& site=data.sites[chosen->site];
    // Aim just inside the near edge, with enough margin for braking.
    const auto x=pts[m].x-site.centre[0],y=pts[m].y-site.centre[1];
    const auto u=site.c*x+site.s*y,v=site.c*y-site.s*x;
    const auto a=std::clamp(u,2.5-site.half_x,site.half_x-2.5)-u;
    const auto b=std::clamp(v,2.5-site.half_y,site.half_y-2.5)-v;
    for (auto k=m-ramp;k<=m+ramp;++k) {
        const auto t=std::min(1.,static_cast<double>(std::min(k-(m-ramp),m+ramp-k))/(ramp-4));
        const auto w=t*t*(3.-2.*t);
        path.path[k].x+=w*(a*site.c-b*site.s);
        path.path[k].y+=w*(a*site.s+b*site.c);
    }
    return chosen;
}

bool RoadDesk::ordering(const Delivery& d) noexcept {
    return d.stations() && d.stations()->visit().phase()==ShopPhase::order;
}
std::int64_t RoadDesk::quote(const Delivery& d) noexcept {
    if (d.stations() && d.stations()->visit().open()) return d.stations()->visit().quote();
    if (d.pending_help()) return d.pending_help()->quote.price_micro;
    if (d.pending_offer()) return d.pending_offer()->price_micro;
    if (d.street_offer()) return d.street_offer()->price_micro;
    return 0;
}

std::optional<RoadKey> RoadDesk::shortcut(const Delivery& d,Key key) noexcept {
    using R=RadioKey;
    if (d.state().phase!=model::Phase::driving) return {};
    if (key==Key::f12) return Rescue{};
    if (key==Key::f5) return R::toggle;
    if (key==Key::f6) return R::call;
    if (key==Key::f7) return button(d,RoadButton::back);
    if (key==Key::zero) return R::help;
    if (key==Key::f11) return R::confirm;
    if (key==Key::f8) return ShopKey{ShopAction::open};
    if (key==Key::f9) return d.stations() && d.stations()->visit().rate() ?
        ShopKey{ShopAction::target,100} : ShopKey{ShopAction::all_repairs};
    if (key==Key::f10) return ShopKey{ShopAction::pay};
    if (key>=Key::one && key<=Key::eight && !(d.stations() && d.stations()->visit().open())) {
        constexpr R actions[]={R::yield,R::dump,R::waive,R::escort,R::target,R::detain,R::truce,R::attack};
        return actions[code(key)-code(Key::one)];
    }
    return {};
}

std::optional<RoadKey> RoadDesk::button(const Delivery& d,RoadButton key,bool repeated) noexcept {
    if (repeated || d.state().phase!=model::Phase::driving) return {};
    if (d.stations()) {
        const auto& visit=d.stations()->visit();
        if (visit.open()) {
            if (key==RoadButton::back) return ShopKey{ShopAction::cancel};
            if (!ordering(d)) return {};
            if (visit.rate()) {
                if (key==RoadButton::select) return ShopKey{ShopAction::pay};
                const unsigned level=key==RoadButton::plus ? std::min(100u,visit.target()+5) :
                    visit.target()>5 ? visit.target()-5 : 0;
                return ShopKey{ShopAction::target,level};
            }
            if (key==RoadButton::select) return ShopKey{ShopAction::option,option_};
            option_=(option_+(key==RoadButton::plus ? 1u : 18u))%19;
            return {};
        }
        if (visit.phase()==ShopPhase::nearby && key==RoadButton::select)
            return ShopKey{ShopAction::open};
    }
    if (d.radio().mode()==RadioMode::off) return {};
    if (key==RoadButton::plus) return RadioKey::next;
    if (key==RoadButton::minus) return RadioKey::previous;
    if (key==RoadButton::back) return RadioKey::back;
    return d.radio().mode()==RadioMode::tuning ? RadioKey::call : RadioKey::confirm;
}

bool RoadDesk::press(Delivery& d,Trip& trip,const RoadKey& key) {
    const auto& s=d.state();
    auto& t=trip.current_;
    if (!d.race() || !d.vehicle_use() || !trip.road_.world || !t.free_drive ||
        d.loaded().slot!=trip.spec_.slot || t.drive.tick!=s.tick || s.phase!=model::Phase::driving ||
        std::hypot(t.x-s.cab.x,t.y-s.cab.y)>.001 || log_.size()>=limit) return false;
    const auto cb=std::get_if<RadioKey>(&key);
    const auto shop=std::get_if<ShopKey>(&key);
    if ((cb && static_cast<unsigned>(*cb)>=buttons.size()) ||
        (shop && !road_key(road_name(key)))) return false;
    const auto cash=d.balance_micro();
    const auto before=d.calls().size();
    RoadReply reply{s.tick,key,"unavailable"};
    // Validate the same location the race will use before charging for a tow.
    // Reinitialise suspension on B3D, retaining the clock and visible damage.
    std::optional<model::TripState> spawn;
    if ((!cb && !shop) || (cb && *cb==RadioKey::confirm && d.pending_help())) {
        if (auto target=d.race()->recovery(d.driver_route(),s.road.mm)) {
            const auto& p=target->first;
            spawn=sim::spawn(d.loaded(),trip.road_,{p.x,p.y,p.z,p.yaw});
            if (!spawn || !spawn->contacts) {
                reply.result="no_ground";
                log_.push_back(reply);
                return true;
            }
        }
    }
    if (shop) reply.result=services.at(static_cast<unsigned>(d.shop(*shop)));
    else if (!ordering(d)) {
        if (cb) reply.result=replies.at(static_cast<unsigned>(d.press_radio(*cb)));
        else if (d.rescue()) reply.result=d.calls().back().paid_micro ? "paid" : "funds";
    }
    if (d.radio().selected()) reply.peer=d.radio().selected()->id;
    reply.quote=quote(d);
    reply.debit=cash-d.balance_micro();
    if (before!=d.calls().size()) {
        const auto& call=d.calls().back();
        reply.quote=call.quote_micro;
        if (call.placed && spawn) {
            spawn->dents=t.dents;
            t=*spawn;
            reply.moved=true;
        }
    }
    t.drive=s.drive;
    if (reply.moved) trip.previous_=t;
    log_.push_back(reply);
    return true;
}
} // namespace reht2::session
