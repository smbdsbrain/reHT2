#include "trip.hpp"
#include <reht2/session/audio_profile.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/formats/wave.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace trip {
using namespace reht2;
using model::Cue;
namespace {
namespace fs=std::filesystem;
using Deck=presentation::Console;
using Profile=session::AudioProfile;
using Frame=presentation::SoundFrame;

void emit(Frame& f,const model::TripState& s,const sim::Race& race) {
    for (auto i=race.impacts().rbegin();i!=race.impacts().rend() && i->tick==race.tick();++i) {
        const auto side=(i->contact.x-s.x)*std::sin(s.yaw)-(i->contact.y-s.y)*std::cos(s.yaw);
        f.hit(std::abs(i->delta_v),side);
    }
    for (const auto& c:race.flow()) if (c.physical() && !c.parked()) {
        const model::RoadPoint at{c.cab.x,c.cab.y,c.cab.z};
        f.listen(s,Cue::pass,c.revision,at,c.speed,c.cab.yaw);
        if (c.priority()) f.listen(s,Cue::siren,c.revision,at,c.speed,c.cab.yaw);
        if (c.queue.waited>=sim::QueueResponse::alert_after && c.queue.waited<sim::QueueResponse::alert_after+24)
            f.listen(s,Cue::light,c.revision,at,c.speed,c.cab.yaw);
    }
    {
        const auto& chase=race.pursuit();
        const auto now=race.road_tick(race.tick());
        if (race.access().warnings() && race.access().last_warning()==now) f.reply=Cue::police;
        const auto& air=chase.air;
        if (air.flying()) {
            f.listen(s,Cue::rotor,air.alert,{air.cab.x,air.cab.y,air.cab.z},air.speed,air.cab.yaw);
            if (air.sight && now==air.contact) f.reply=Cue::police;
        }
        f.shot=chase.shot.gun!=sim::Gun::none;
        f.bullet=chase.shot.hit;
        f.bearing=std::clamp(-chase.shot.left/5.,-1.,1.);
    }
    unsigned grid=0;
    for (const auto& c:race.drivers()) {
        ++grid;
        if (c.running(race.tick())) f.listen(s,Cue::pass,0x80000000u|grid,
            {c.cab.x,c.cab.y,c.cab.z},c.drive.speed_m_s,c.cab.yaw);
    }
}

Cue voice(sim::Channel channel) {
    switch (channel) {
    case sim::Channel::mafia:return Cue::mafia;
    case sim::Channel::police:return Cue::police;
    case sim::Channel::rival:return Cue::rival;
    default:return Cue::driver;
    }
}
}

void Run::start_audio() {
    if (options.provider->music && !console.append(*options.provider->music))
        throw std::invalid_argument("invalid resource music track");
    for (const auto& path:options.tracks) {
        model::Sample clip;
        try {
            const auto buffer=adapters::read_file(path,263168);
            auto data=formats::parse_wave(path.u8string(),{buffer.data(),buffer.size()});
            if (auto* wave=std::get_if<formats::Wave>(&data)) clip={wave->rate,std::move(wave->mono)};
        } catch (const std::runtime_error&) {
            // A missing user file keeps its place but cannot be selected.
        }
        if (clip.pcm.empty()) std::cerr << "Skipping unavailable PCM track " << console.count()+1 << '\n';
        if (!console.append(std::move(clip))) throw std::invalid_argument("invalid playlist");
    }
    if (!options.sound_profile.empty() && fs::exists(options.sound_profile)) {
        const auto bytes=adapters::read_file(options.sound_profile,Profile::file_size);
        const auto state=Profile::load({bytes.data(),bytes.size()});
        if (!state || !console.restore(*state)) throw std::invalid_argument("invalid RHTA sound profile");
    }
    Deck validator;
    unsigned current=0;
    for (const auto& key:options.sound_keys) {
        if ((key.first!=current && validator.open()) || !validator.command(key.second))
            throw std::invalid_argument("invalid sound command or unclosed panel");
        current=key.first;
    }
    if (validator.open()) throw std::invalid_argument("unclosed sound panel");
    if (options.audio_panel && !options.headless) console.command("open");
}

void Run::save_audio() const {
    const auto& file=options.sound_profile;
    if (file.empty()) return;
    const auto bytes=Profile::save(console.state());
    if (fs::exists(file) && adapters::read_file(file,Profile::file_size)==bytes) return;
    adapters::publish(options.data,file,{bytes.data(),bytes.size()},Profile::valid_file,Profile::file_size);
}

void Run::audio_step(const model::TripInput& input) {
    Frame frame;
    frame.clock=++sound_clock;
    const auto& keys=options.sound_keys;
    while (next_sound<keys.size() && keys[next_sound].first==frame.clock)
        if (!console.command(keys[next_sound++].second)) throw std::invalid_argument("sound panel conflict");
    const auto& s=session.state();
    const auto& before=session.previous();
    const bool audible=device || audio=="mix" || (movie && !movie->ready());
    const auto& spec=session.vehicle();
    if (s.events&model::impact) {
        constexpr int pan[]={-1,0,1,-1,1,-1,0,1};
        int side=0;
        for (unsigned i=0;i<s.dents.size();++i) if (s.dents[i]>before.dents[i]) side+=pan[i];
        frame.hit(std::abs(before.drive.speed_m_s-s.drive.speed_m_s),side);
    }
    frame.cabin=cabin;
    if (audible) {
        const auto camera=view().sight;
        frame.look=camera.glance+(cabin ? 0. : camera.orbit);
        if (sky) {
            const auto& w=sky->frame();
            frame.wet=w.wet;
            frame.shelter=w.shelter;
            frame.night=w.night;
        }
        if (world) if (const auto* cell=world->frame.road->find(s.region)) {
            frame.shelter|=cell->tunnel;
            for (double z:cell->levels)
                frame.water=std::max(frame.water,1.-std::abs(s.z-z)/12.);
        }
    }
    sim::Equipment equipment;
    if (world && world->job) {
        const auto& job=*world->job;
        if (job.race() && (audible || (s.events&model::impact) || !job.race()->impacts().empty()))
            emit(frame,s,*job.race());
        if (job.wheels() && job.wheels()->frame().count) {
            const auto& w=job.wheels()->frame();
            frame.measured=true;
            frame.supported=w.support!=0;
            frame.spinning=(w.spinning&w.support)!=0;
            frame.locked=(w.locked&w.support)!=0;
            for (const auto& tyre:w.wheel) frame.loose|=tyre.supported && tyre.kind>1;
        }
        if (job.vehicle_use()) {
            equipment=job.vehicle_use()->equipment();
            frame.fire=job.vehicle_use()->fire();
        }
        const auto& cb=job.radio();
        const auto& peer=cb.selected();
        if (peer && cb.mode()==sim::RadioMode::talking) {
            if (reply_to!=peer->id || reply_revision!=peer->revision) frame.reply=voice(peer->channel);
            reply_to=peer->id; reply_revision=peer->revision;
        } else reply_to=reply_revision=0;
        const auto signals=world->diary.pager().signals();
        frame.pager|=signals>notices;
        notices=signals;
        const auto tickets=job.speed_checks() ? unsigned(job.speed_checks()->tickets().size()) : 0u;
        frame.photo=tickets>photos;
        photos=tickets;
        const bool radar=equipment.has(model::Part::detector) &&
            ((job.speed_checks() && job.speed_checks()->warning(job.state().tick)) ||
             (job.race() && job.race()->signal()>0));
        frame.detector=radar && !detector;
        detector=radar;
        for (auto i=job.events().rbegin();i!=job.events().rend() && i->tick==job.state().tick;++i) {
            const auto& event=i->name;
            frame.fill|=event=="refuel";
            frame.repair|=event=="workshop";
            frame.pager|=event=="loaded" || event=="paid" || event=="expired" || event=="police_fine" ||
                          event=="robbed" || event=="seized" || event=="burnt" || event=="rival_arrived" || event=="radio_cheated" || event=="hitch_broken";
        }
    }
    if (pulse.step(before,s,frame.impact,frame.side,console.level(presentation::Channel::feedback))) {
        ++pulses;
        force_peak=std::max(force_peak,unsigned(std::abs(pulse.force)));
    }
    const auto motion=float(std::min(1.,std::abs(s.drive.speed_m_s)/12.));
    vibration.slip=frame.spinning || frame.locked ? 1.f : 0.f;
    vibration.off_road=(frame.measured ? frame.loose : s.surface>1) ? motion*.5f : 0.f;
    vibration.roughness=0;
    for (unsigned i=0;i<2;++i) {
        const auto& wheel=s.wheels[i];
        if (wheel.contact && before.wheels[i].contact)
            vibration.roughness=std::max(vibration.roughness,
                float(std::min(1.,std::abs(wheel.height-before.wheels[i].height)*10.)));
    }
    if (!audible) return;
    frame.horn=equipment.horn(spec.mass_kg,s.horn,!cabin);
    if (movie && !movie->ready()) film_audio(frame,input);
    if (!device && audio!="mix") return;
    presentation::PcmBlock background{};
    if (sky && mixer.ambient(background,effects,sky->frame(),s.drive.speed_m_s,cabin)) ++ambient;
    const auto block=road_audio.mix(bank,frame,spec,before,s,input,background,console);
    if (std::any_of(block.begin(),block.end(),[](auto n) { return n!=0; })) ++mixed;
    if (device && !queue.send(block)) ++dropped;
}

void Run::audio_report() const {
    const auto& m=road_audio.log();
    std::cout << ",\"sound\":{\"frames\":" << m.frames << ",\"spatial\":" << m.spatial
              << ",\"overlap\":" << m.overlaps << ",\"skipped\":" << m.skipped << ",\"ducked\":" << m.ducked
              << ",\"echo\":" << m.echoes << ",\"pulses\":" << pulses << ",\"peak_force\":" << force_peak
              << ",\"tracks\":" << console.count() << ",\"available\":" << console.available()
              << ",\"track\":" << console.track() << ",\"playing\":" << int(console.playing())
              << ",\"phase\":" << console.position() << ",\"levels\":[";
    for (unsigned i=0;i<unsigned(presentation::Channel::count);++i)
        std::cout << (i ? "," : "") << console.level(static_cast<presentation::Channel>(i));
    std::cout << "],\"starts\":[";
    for (unsigned i=0;i<m.starts.size();++i) std::cout << (i ? "," : "") << m.starts[i];
    std::cout << "],\"rates\":[";
    for (unsigned i=0;i<bank.size();++i) std::cout << (i ? "," : "") << bank[i].rate;
    std::cout << "]}";
}
} // namespace trip
