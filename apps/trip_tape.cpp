#include "trip.hpp"
#include <reht2/assets/fingerprint.hpp>
#include <reht2/session/weather_save.hpp>
#include <reht2/adapters/output.hpp>
#include <cmath>
#include <stdexcept>

namespace trip {
using namespace reht2;
namespace {
std::uint64_t stamp(const Run& run) {
    assets::Fingerprint f;
    const auto& w=*run.world;
    const auto& d=*w.job;
    const auto& cfg=run.options.freight;
    const auto& t=run.session.state();
    const auto& s=d.state();
    auto real=[&](double v){ f.word(static_cast<std::uint64_t>(std::llround(v*1e5))); };
    auto pose=[&](const model::TruckPose& p){ real(p.x); real(p.y); real(p.z); real(p.yaw); };
    f.word(w.catalog.dataset_id); f.word(d.route().edition); f.word(run.tech_key);
    f.word(w.inputs.goods); f.word(w.inputs.vehicles); f.word(w.grip_key);
    f.field(d.order().from); f.field(d.order().to); f.field(d.order().bill->cargo);
    f.word(d.order().kilograms); f.word(d.loaded().slot); f.word(d.order().seed);
    f.word(d.route().length()); f.word(d.deadline()); f.word(d.route().dataset);
    f.word(cfg.density); f.word(cfg.patrols); f.word(cfg.gang); f.word(cfg.radars); f.word(cfg.centre_line);
    if (cfg.post) f.word(cfg.post);
    if (cfg.section()) {
        f.field(cfg.section_start); f.field(cfg.section_end);
    }
    {
        const auto& z=d.race()->access();
        if (z.changes()) {
            f.word(z.current()); f.word(z.previous()); f.word(z.earlier()); f.word(z.latched());
            f.word(z.since()); f.word(z.last_warning()); f.word(z.changes()); f.word(z.warnings()); f.word(z.violations());
            f.word(z.admitted()); f.word(z.cleared()); f.word(z.disabled());
            f.word(d.entry_permit()); f.word(d.race()->patrols().warning); f.word(d.race()->patrols().alerts);
        }
        const auto& chase=d.race()->pursuit();
        const auto& air=chase.air;
        if (air.sorties || chase.fired || chase.cut_ins) {
            f.word(air.sorties); f.word(air.alert); f.word(air.launched); f.word(air.contact); f.word(air.leaving);
            f.word(static_cast<unsigned>(air.phase)); pose(air.cab); f.word(air.sight);
            f.word(chase.random); f.word(chase.fired); f.word(chase.last); f.word(chase.hits); f.word(chase.cut_ins);
            for (const auto& car:d.race()->flow()) if (car.gang) real(car.cut);
        }
    }
    f.word(cfg.solo); f.word(run.options.lite);
    if (w.book) f.field(w.book->active());
    if (w.career) {
        const auto& c=*w.career;
        const auto& board=c.board();
        f.word(cfg.gate); f.word(cfg.stand); f.word(cfg.seed);
        if (cfg.nearby) f.word(*cfg.nearby);
        if (c.collections || c.uncoupled || c.towed || c.company().player_trailer()) {
            f.word(c.collections); f.word(c.uncoupled); f.word(c.yard->revisions());
            f.word(c.yard->removed()); f.word(c.towed ? c.towed->serial : 0);
            for (const auto& item:c.yard->objects()) {
                f.word(static_cast<unsigned>(item.kind)); f.word(item.serial); f.word(item.node); f.word(item.model); f.word(item.goods);
                f.word(item.target); f.word(item.since); f.word(item.released); pose(item.pose);
            }
            if (const auto* rear=c.company().player_trailer()) f.word(rear->id);
            if (const auto& train=d.train()) {
                f.word(train->owner()); pose(train->pose()); real(train->speed()); real(train->angle());
                f.word(train->fire().flashes); f.word(train->fire().lit); f.word(train->fire().spent);
            }
        }
        f.word(cfg.rivals.size()); for (auto rival:cfg.rivals) f.word(rival);
        f.word(cfg.bays.size()); for (auto bay:cfg.bays) f.word(bay);
        f.word(w.peak_drivers);
        f.word(cfg.visit); f.field(cfg.deal);
        f.word(c.parking_pilot.marks()); f.word(c.parking_pilot.cursor()); f.word(c.accepted);
        f.word(c.parking); f.word(c.arrived); f.word(c.expected); f.word(c.approach_tick);
        f.word(c.initial); f.word(c.base_ticket); f.word(c.dealer_key);
        f.word(w.past_ticks); f.word(c.guide); f.word(c.aim); f.word(c.pickup); f.word(c.empty_ticks);
        f.word(w.pilot.progress()); f.word(unsigned(w.action)); f.word(run.player.parked());
        f.word(board.profile()); f.word(board.progress()); f.word(board.revisions()); f.word(board.now());
        f.word(c.live->ticket());
        for (const auto& slot:board.postings()) {
            f.word(slot.has_value());
            if (!slot) continue;
            f.word(slot->ticket); f.word(slot->goods.id); f.word(slot->code);
            f.word(slot->target); f.word(slot->issued); f.word(slot->due);
        }
        for (const auto& item:board.cargo()) {
            f.word(item.post.ticket); f.word(item.accepted); real(item.integrity);
        }
        for (const auto& e:c.receipts) {
            f.field(e.from); f.field(e.to); f.field(e.reason);
            f.word(e.ticks); f.word(e.place);
            f.word(static_cast<std::uint64_t>(e.opening)); f.word(static_cast<std::uint64_t>(e.freight));
            f.word(static_cast<std::uint64_t>(e.expenses)); f.word(static_cast<std::uint64_t>(e.balance));
        }
        for (const auto& e:c.log) {
            f.word(e.tick); f.field(e.action); f.field(e.result);
            f.word(static_cast<std::uint64_t>(e.amount)); f.word(static_cast<std::uint64_t>(e.cash)); f.word(e.ticket); f.word(e.road);
        }
        const auto field=[&](const sim::Race& race) {
            f.word(race.tick()); f.word(race.drivers().size());
            if (const auto& win=race.first_delivery()) {
                f.word(win->driver); f.word(win->tick); f.word(win->licence_until);
            }
            for (const auto& r:race.drivers()) {
                f.word(r.carrier); f.word(r.vehicle.slot); f.word(r.start); f.word(r.finish);
                f.word(r.retired); f.word(r.conceded); f.word(static_cast<std::uint64_t>(r.transaction_micro));
                real(r.integrity); real(r.station_m()); real(r.drive.speed_m_s); real(r.career_metres); pose(r.cab);
            }
        };
        if (d.race_tick()!=s.tick) field(*d.race());
        for (const auto& pair:c.live->races()) {
            const auto& away=pair.second;
            f.word(pair.first); f.word(away.ticket); f.word(away.due); f.word(away.seed); f.word(away.ahead);
            f.word(away.radio_seed); f.word(away.help_seed);
            field(away.field);
        }
        const auto& hits=c.live->road_contacts();
        if (hits.rears || hits.tanks) {
            f.word(hits.rears); f.word(hits.both); f.word(hits.tanks);
        }
        for (const auto& pair:c.live->trailers()) {
            const auto& rear=pair.second;
            if (std::abs(rear.angle())<1.e-9 && !rear.fire().lit && !rear.fire().spent) continue;
            f.word(pair.first); f.word(rear.trailer().slot); pose(rear.pose()); real(rear.angle());
            f.word(rear.fire().flashes); f.word(rear.fire().kicks); f.word(rear.fire().lit); f.word(rear.fire().spent);
        }
        for (const auto& byte:w.accounts().save(w.inputs)) f.byte(byte);
        if (d.race()->stream()) f.word(d.race()->stream()->elapsed());
    }
    if (w.shift) {
        f.word(w.shift->company().garage()->owned.id);
        f.word(w.shift->company().consecutive_wins());
    }
    f.word(w.shift ? w.shift->company().now() : 0); f.word(w.visited);
    for (const auto& stop:w.stops) { f.word(stop.at); f.word(stop.site); f.field(session::road_name(stop.key)); }
    if (w.sites) {
        f.word(static_cast<unsigned>(*cfg.stations));
        for (auto v:w.sites->table.prices) f.word(v);
        for (const auto& site:w.sites->sites) {
            f.field(site.node); f.word(site.number); f.word(site.available);
            for (auto coord:site.centre) real(coord);
        }
        const auto& visit=d.stations()->visit();
        f.word(visit.site().value_or(999)); f.word(static_cast<unsigned>(visit.phase()));
        f.word(visit.remaining()); f.word(visit.target()); f.word(visit.receipts());
        f.word(visit.options()); f.word(visit.repairs()); f.word(static_cast<std::uint64_t>(visit.quote()));
    }
    f.word(s.tick); f.word(s.cargo); f.word(d.progress()); f.word(d.place());
    f.word(static_cast<std::uint64_t>(d.opening_micro())); f.word(static_cast<std::uint64_t>(d.balance_micro()));
    f.word(static_cast<unsigned>(d.radio().mode())); f.word(d.radio().selected() ? d.radio().selected()->id : 0);
    f.word(w.desk.log().size()); f.word(static_cast<std::uint64_t>(session::RoadDesk::quote(d)));
    real(d.integrity()); pose(s.cab); real(t.z); real(t.vz); real(t.pitch); real(t.roll); real(t.steering);
    if (t.air_trim) real(t.air_trim);
    if (t.tip.angle || t.tip.rate || t.tip.tipped()) { real(t.tip.angle); real(t.tip.rate); real(t.tip.limit); }
    real(s.drive.position_m); real(s.drive.speed_m_s); real(s.drive.rpm); f.word(s.drive.gear);
    if (t.drive.target || t.drive.ignition_off) {
        if (t.drive.automatic_from) f.word(t.drive.automatic_from);
        f.word(t.drive.target); f.word(t.drive.shift_left); f.word(t.drive.ignition_off);
    }
    f.word(t.contacts); f.word(t.region); f.word(w.profile.event); f.word(w.next_change);
    for (auto dent:t.dents) f.word(dent);
    if (d.wheels() && d.wheels()->history().count) {
        const auto& h=d.wheels()->history();
        f.word(h.count); f.word(h.cursor); f.word(static_cast<unsigned>(h.direction));
        for (auto sample:h.engine) real(sample);
        for (auto sample:h.axle) real(sample);
    }
    const auto u=d.vehicle_use()->condition();
    f.word(u.fuel_ppb); f.word(u.tyres_ppb); f.word(u.brakes_ppb); f.word(u.heat_ppb); f.word(u.odometer_mm);
    f.word(u.engine_ppb); f.word(u.equipment.buttons()); f.word(u.charges_used);
    f.word(static_cast<unsigned>(u.fire)); f.word(u.fire_ticks);
    for (auto part:u.damage_ppb) f.word(part);
    for (const auto& a:d.race()->drivers()) {
        f.word(a.vehicle.slot); f.word(a.start); f.word(a.finish); pose(a.cab); real(a.drive.speed_m_s);
    }
    for (const auto& a:d.race()->flow()) {
        f.word(a.variant); f.word(a.revision); pose(a.cab); real(a.speed); real(a.station);
    }
    for (const auto& c:run.options.changes) { f.word(c.first); f.word(c.second); }
    if (run.sky) {
        for (auto byte:session::save_weather(*run.sky,run.edition)) f.byte(byte);
        f.word(w.local_climate);
        for (const auto& e:run.options.weather.events) {
            f.word(e.tick); f.word(static_cast<unsigned>(e.command.action)); f.word(e.command.value);
        }
    }
    return f.value();
}
}

void Run::device_key(sim::SkyAction action) {
    if (!sky || !sky->command({action})) return;
    if (world && world->archive) world->remember("device",unsigned(action));
    if (tape && !restoring && !tape->device(action)) throw std::runtime_error("device journal full");
}

void Journey::remember(std::string name,std::uint64_t arg) {
    if (archive && !reading_archive && !archive->event(std::move(name),arg))
        throw std::runtime_error("invalid or full career command journal");
}

void Run::load_career() {
    auto& w=*world;
    auto& c=*w.career;
    const auto& cfg=options.freight;
    const auto& a=*w.archive;
    const auto& mark=a.mark();
    tape_start=stamp(*this);
    restored=0;
    if (cfg.resume.empty()) return;
    if (mark.start!=tape_start || mark.pickup>cfg.bays.size() || (mark.aim && !c.gate(mark.aim)))
        throw std::invalid_argument("incompatible career journal or resource set");
    std::size_t next=0;
    w.reading_archive=restoring=true;
    c.automatic=false;
    const auto apply=[&] {
        while (next<a.commands().size() && a.commands()[next].tick==restored) {
            const auto& e=a.commands()[next++];
            if (e.name=="depart") {
                if (!w.job->finished()) throw std::runtime_error("unexpected end of delivery");
                transition(c.guide,false,*c.ledger);
            } else if (e.name=="aim") {
                if (!c.gate(static_cast<unsigned>(e.value))) throw std::runtime_error("unknown career bay");
                c.aim=static_cast<unsigned>(e.value);
            } else if (e.name=="device") {
                if (!sky) throw std::runtime_error("missing weather for device");
                device_key(static_cast<sim::SkyAction>(e.value));
            } else if (e.name=="visited") {
                if (w.visited>=w.stops.size()) throw std::runtime_error("missing station on route");
                ++w.visited;
            } else if (e.name.compare(0,5,"road/")==0) {
                w.press(session,*session::road_key(e.name.substr(5)));
            } else business({restored,e.name,e.value});
        }
    };
    apply();
    for (const auto& group:a.runs()) for (unsigned i=0;i<group.count;++i) {
        if (w.finished || w.job->finished()) throw std::runtime_error("journal step after terminal state");
        if (group.parked!=player.parked()) player.press(session::CabKey::parking);
        if (group.pilot && c.parking) c.parking_pilot.command(session.state());
        if (group.pilot && (!w.job->empty_run() || (options.freight.section() && !w.past_ticks && !c.parking))) {
            std::optional<std::size_t> stop;
            if (w.visited<w.stops.size()) stop=w.stops[w.visited].at;
            w.pilot.command(w.path,session.state(),stop);
        }
        w.action=group.action;
        step(group.input);
        ++restored;
        if (w.past_ticks+w.job->state().tick!=restored || c.company().now()!=c.initial+restored)
            throw std::runtime_error("career replay stopped early");
        apply();
    }
    if (mark.parked!=player.parked()) player.press(session::CabKey::parking);
    c.pickup=mark.pickup;
    c.aim=mark.aim;
    w.action=mark.pending;
    if (w.visited!=mark.visited || next!=a.commands().size() || stamp(*this)!=mark.end)
        throw std::runtime_error("career replay diverged");
    while (c.next<cfg.business.size() && cfg.business[c.next].tick<=restored) ++c.next;
    while (w.next_button<cfg.commands.size() && cfg.commands[w.next_button].first<=restored) ++w.next_button;
    w.reading_archive=restoring=false;
    c.done=c.arrived && cfg.visit==c.arrived;
    c.automatic=options.replay;
    w.dirty=true;
}

void Run::save_career() const {
    const auto& w=*world;
    const auto& c=*w.career;
    const auto& dest=options.freight.checkpoint;
    if (dest.empty()) return;
    if (w.past_ticks+w.job->state().tick!=w.archive->ticks()) throw std::runtime_error("short career recording");
    const auto bytes=w.archive->save({tape_start,stamp(*this),static_cast<unsigned>(w.visited),
        static_cast<unsigned>(c.pickup),c.aim,w.action,c.base_ticket!=0,player.parked()},saved_keys());
    if (bytes.empty()) throw std::runtime_error("career save failed");
    adapters::publish(options.data,dest,{bytes.data(),bytes.size()},session::valid_career_tape,session::CareerTape::limit);
}

void Run::start_tape() {
    if (world && world->archive) { load_career(); return; }
    const auto& cfg=options.freight;
    if (cfg.resume.empty() && cfg.checkpoint.empty()) return;
    tape.emplace();
    tape_start=stamp(*this);
    if (cfg.resume.empty()) return;
    auto bytes=adapters::read_file(cfg.resume,session::TripTape::limit);
    tape=session::TripTape::read({bytes.data(),bytes.size()});
    if (!tape || tape->start()!=tape_start || tape->ticks()>world->job->deadline() ||
        tape->visited()>world->stops.size()) throw std::invalid_argument("incompatible journey journal or resource set");
    std::size_t key=0,sw=0;
    const auto& cmds=tape->commands();
    const auto& devices=tape->switches();
    restoring=true;
    const auto apply_devices=[&] {
        while (sw<devices.size() && devices[sw].first==restored) device_key(devices[sw++].second);
    };
    restored=0;
    apply_devices();
    world->action=model::DepotAction::load;
    for (const auto& group:tape->runs()) for (unsigned j=0;j<group.count;++j) {
        if (group.parked!=player.parked()) player.press(session::CabKey::parking);
        // Keep the pilot's local look-ahead cursor in sync without taking
        // its pedal output. Recorded human steering has the same priority.
        command();
        step(group.input);
        if (world->job->finished() || world->job->state().tick!=++restored)
            throw std::runtime_error("journal replay stopped early");
        while (key<cmds.size() && cmds[key].first==restored) {
            const auto& cmd=cmds[key++].second;
            world->press(session,cmd);
            if (world->visited<tape->visited() && world->job->stations()->visit().site()==world->stops[world->visited].site) {
                auto k=std::get_if<sim::ShopKey>(&cmd);
                if (k && k->action==sim::ShopAction::pay) ++world->visited;
            }
        }
        apply_devices();
    }
    restoring=false;
    if (stamp(*this)!=tape->end()) throw std::runtime_error("journey replay diverged");
    while (world->next_button<cfg.commands.size() && cfg.commands[world->next_button].first<=restored)
        ++world->next_button;
    world->dirty=true;
}

void Run::save_tape() const {
    if (world && world->archive) { save_career(); return; }
    const auto& dest=options.freight.checkpoint;
    if (!tape || dest.empty() || !tape->ticks() || world->job->finished()) return;
    const auto bytes=tape->save(tape_start,stamp(*this),world->desk,static_cast<unsigned>(world->visited),saved_keys());
    if (bytes.empty()) throw std::runtime_error("journey save failed");
    adapters::publish(options.data,dest,{bytes.data(),bytes.size()},session::valid_trip_tape,session::TripTape::limit);
}
} // namespace trip
