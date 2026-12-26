#include "hud.hpp"
#include "weather.hpp"

#include <reht2/session/delivery.hpp>
#include <cmath>
#include <iomanip>

namespace delivery_io {
using namespace reht2;
using presentation::SpeedUnit;

HudFeed::HudFeed(const session::Employment* departure,bool mph,bool trace,bool map)
    : departure_(departure),unit_(mph ? SpeedUnit::mph : SpeedUnit::kmh),trace_(trace),map_(map) {}

void HudFeed::write(std::ostream& out,const model::Hud& hud,const Run& run,bool map) const {
    const auto d=presentation::instruments(hud.drive,unit_);
    const auto& permits=hud.licences;
    const auto& order=hud.order;
    out << "{\"tick\":" << hud.tick << ",\"speed\":" << d.speed
        << ",\"unit\":\"" << (unit_==SpeedUnit::mph ? "mph" : "km/h")
        << "\",\"rpm100\":" << d.rpm100 << ",\"gear\":\"" << d.gear << "\",\"automatic\":true"
        << ",\"cash_micro\":" << hud.cash_micro << ",\"licences\":" << permits.count
        << ",\"licence_time\":";
    if (permits.count) out << '"' << presentation::countdown(permits.left_ticks) << '"';
    else out << "null";
    if (hud.weather) sky_io::write(out,*hud.weather);
    if (hud.hitch || hud.parking_brake) out << ",\"parking_brake\":" << (hud.parking_brake ? "true" : "false");
    if (hud.hitch) out << ",\"hitch\":" << *hud.hitch;
    if (hud.radar) out << ",\"radar\":true";
    if (hud.demand_micro || hud.escort_until || hud.truce_until || hud.held_driver || hud.pursued)
        out << ",\"street\":{\"demand_micro\":" << hud.demand_micro << ",\"pursued\":" << hud.pursued
            << ",\"escort_until\":" << hud.escort_until << ",\"truce_until\":" << hud.truce_until
            << ",\"held\":" << hud.held_driver << ",\"held_until\":" << hud.held_until << '}';
    if (hud.pending_fine_micro || hud.payments)
        out << ",\"fine\":{\"pending_micro\":" << hud.pending_fine_micro
            << ",\"last_micro\":" << hud.last_fine_micro << ",\"message\":" << hud.fine_message
            << ",\"reasons\":" << hud.fine_reasons << ",\"payments\":" << hud.payments << '}';
    if (const auto& s=hud.service) {
        const auto fuel=presentation::fuel_gauge(s->fuel);
        out << ",\"service\":{\"fuel_ppm\":" << std::llround(s->fuel*1e6)
            << ",\"litres_ml\":" << std::llround(s->litres*1000)
            << ",\"capacity_ml\":" << std::llround(s->capacity*1000)
            << ",\"level\":" << fuel.level << ",\"blink\":" << (fuel.blink ? "true" : "false")
            << ",\"warning\":" << (fuel.warning ? "true" : "false")
            << ",\"tyres_ppm\":" << std::llround(s->tyres*1e6)
            << ",\"brakes_ppm\":" << std::llround(s->brakes*1e6)
            << ",\"odometer_mm\":" << std::llround(s->metres*1000) << '}';
    }
    if (const auto& p=hud.devices) {
        out << ",\"devices\":{\"installed\":" << p->installed << ",\"lit\":" << p->lit
            << ",\"fire\":" << static_cast<unsigned>(p->fire) << ",\"charges\":" << p->charges
            << ",\"engine_ppb\":" << p->engine_ppb << ",\"engine_warning\":" << (p->engine_warning ? "true" : "false")
            << ",\"brake_warning\":" << (p->brake_warning ? "true" : "false")
            << ",\"detector\":" << p->detector << ",\"scanner\":" << (p->scanner ? "true" : "false")
            << ",\"horn\":" << static_cast<unsigned>(p->horn.sound)
            << ",\"volume\":" << p->horn.volume << ",\"radius\":" << p->horn.radius;
        out << ",\"bars\":[";
        for (unsigned i=0;i<p->bars.size();++i) out << (i ? "," : "") << p->bars[i];
        out << "],\"repair\":[";
        for (unsigned i=0;i<p->repair_cost.size();++i) out << (i ? "," : "") << p->repair_cost[i];
        out << "]}";
    }
    if (const auto& n=hud.navigator)
        out << ",\"gps\":{\"remaining_mm\":" << n->remaining_mm
            << ",\"forward_ppm\":" << std::llround(n->forward*1e6)
            << ",\"left_ppm\":" << std::llround(n->left*1e6) << '}';
    if (const auto& near=hud.nearby) {
        static constexpr const char* actions[]={"load","workshop","pump","hire","buy","collect"};
        out << ",\"nearby\":{\"action\":\"" << actions[static_cast<unsigned>(near->action)]
            << "\",\"node\":" << near->node << ",\"variant\":" << near->variant
            << ",\"price_micro\":" << near->price_micro << '}';
    }
    if (hud.vehicle_price) out << ",\"vehicle_price\":" << *hud.vehicle_price;
    // Detached freight still belongs to this order. Keep the driver's
    // load gauge empty and show the consignment separately until expiry.
    auto left=order ? order->left_ticks : 0u;
    if (run.train() && !run.train()->attached() && run.manifest() && !run.manifest()->cargo().empty()) {
        const auto& m=*run.manifest();
        const auto cargo=m.load();
        const auto limit=run.train()->combined().capacity;
        left=run.deadline()>hud.tick ? run.deadline()-hud.tick : 0u;
        out << ",\"trailer_load\":{\"left_ticks\":" << left << ",\"kg\":" << cargo.kg << ",\"m3\":" << cargo.m3
            << ",\"integrity_ppb\":" << std::llround(m.cargo().front().integrity*1e9)
            << ",\"mass_permille\":" << presentation::gauge(cargo.kg,limit.kg,1000)
            << ",\"volume_permille\":" << presentation::gauge(cargo.m3,limit.m3,1000) << '}';
    }
    out << ",\"time\":\"" << presentation::countdown(left)
        << "\",\"order\":";
    if (!order) out << "null";
    else {
        const auto& o=*order;
        out << '{';
        if (o.station) out << "\"station_number\":" << o.station << ',';
        if (o.shown_id) out << "\"cargo_id\":" << *o.shown_id << ',';
        out << "\"place\":" << o.place << ",\"field\":" << o.field
            << ",\"left_ticks\":" << o.left_ticks
            << ",\"integrity_ppb\":" << std::llround(o.integrity*1e9)
            << ",\"maximum_micro\":" << o.maximum_micro << ",\"estimate_micro\":" << o.estimate_micro
            << ",\"kg\":" << o.load.kg << ",\"m3\":" << o.load.m3
            << ",\"mass_permille\":" << presentation::gauge(o.load.kg,o.capacity.kg,1000)
            << ",\"volume_permille\":" << presentation::gauge(o.load.m3,o.capacity.m3,1000) << '}';
    }
    const auto bars=presentation::info_bars(hud);
    out << ",\"f3\":{\"estimate\":" << bars.estimate << ",\"mass\":" << bars.mass
        << ",\"volume\":" << bars.volume;
    if (bars.capital)
        out << ",\"cash\":" << bars.capital->cash << ",\"vehicle\":" << bars.capital->vehicle;
    out << '}';
    if (map) {
        const auto& cab=run.state().cab;
        out << ",\"pose\":[" << cab.x << ',' << cab.y << ',' << cab.yaw
            << "],\"progress_mm\":" << run.progress() << ",\"rivals\":[";
        bool first=true;
        for (const auto& r:run.race()->drivers()) {
            if (!first) out << ',';
            first=false;
            if (r.running(run.race_tick())) out << '[' << r.cab.x << ',' << r.cab.y << ']';
            else out << "null";
        }
        out << ']';
    }
    out << '}';
}

void HudFeed::feedback(std::ostream& out,const Run& run) const {
    out << ",\"hud\":";
    write(out,session::dashboard(run,departure_),run);
}

void HudFeed::sample(const Run& run) {
    if (!trace_) return;
    const auto next=session::dashboard(run,departure_);
    const auto& order=next.order;
    const auto& prior=previous_.order;
    const auto same_sky=[&] {
        if (!next.weather || !previous_.weather) return bool(next.weather)==bool(previous_.weather);
        const auto& a=*next.weather;
        const auto& b=*previous_.weather;
        return a.zone==b.zone && a.lights==b.lights && a.wiping==b.wiping &&
               a.flash==b.flash && a.thunder==b.thunder && a.night==b.night;
    };
    const auto same_fuel=[&] {
        if (!next.service || !previous_.service) return bool(next.service)==bool(previous_.service);
        if (next.devices && previous_.devices) {
            const auto& d=*next.devices;
            const auto& p=*previous_.devices;
            if (d.installed!=p.installed || d.lit!=p.lit || d.charges!=p.charges || d.fire!=p.fire ||
                d.detector!=p.detector || d.horn.sound!=p.horn.sound || d.scanner!=p.scanner ||
                d.engine_warning!=p.engine_warning || d.brake_warning!=p.brake_warning) return false;
        }
        const auto a=presentation::fuel_gauge(next.service->fuel);
        const auto b=presentation::fuel_gauge(previous_.service->fuel);
        return a.level==b.level && a.warning==b.warning;
    };
    // Keep rank changes and same-tick transactions even between map frames.
    if (!first_ && !run.finished() && next.tick%(model::hz/5)!=0 &&
        next.nearby==previous_.nearby && next.vehicle_price==previous_.vehicle_price &&
        next.parking_brake==previous_.parking_brake && next.hitch==previous_.hitch &&
        next.demand_micro==previous_.demand_micro && next.pursued==previous_.pursued &&
        next.escort_until==previous_.escort_until && next.truce_until==previous_.truce_until &&
        next.held_driver==previous_.held_driver && next.held_until==previous_.held_until &&
        next.pending_fine_micro==previous_.pending_fine_micro && next.payments==previous_.payments &&
        next.navigator.has_value()==previous_.navigator.has_value() &&
        same_sky() && same_fuel() && next.radar==previous_.radar && next.drive.gear==previous_.drive.gear &&
        (run.company_balance() ? next.cash_micro/1000000==previous_.cash_micro/1000000 :
                                 next.cash_micro==previous_.cash_micro) &&
        next.licences.count==previous_.licences.count &&
        next.licences.left_ticks/model::hz==previous_.licences.left_ticks/model::hz &&
        order.has_value()==prior.has_value() &&
        (!order || (order->left_ticks/model::hz==prior->left_ticks/model::hz &&
                    order->station==prior->station && order->shown_id==prior->shown_id &&
                    order->place==prior->place && order->field==prior->field &&
                    order->estimate_micro==prior->estimate_micro &&
                    order->integrity==prior->integrity))) return;
    if (!first_) track_ << ',';
    track_ << std::setprecision(12);
    write(track_,next,run,map_);
    first_=false;
    previous_=next;
}

void HudFeed::finish(const Run& run) {
    sample(run);
    feedback(last_,run);
}

void HudFeed::report(std::ostream& out,bool history) const {
    out << last_.str();
    if (history && trace_) out << ",\"hud_track\":[" << track_.str() << ']';
}

} // namespace delivery_io
