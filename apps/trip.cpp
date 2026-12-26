#include "projector.hpp"
#include "view.hpp"
#include "station.hpp"
#include "selection.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/sets.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/assets/passage.hpp>
#include <reht2/assets/sound.hpp>
#include <reht2/assets/itinerary.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace trip {
using namespace reht2;
namespace fs = std::filesystem;

void Journey::enter(const std::string& room) {
    enter(room,checked(stream->load(room,profile)));
}

void Journey::enter(const std::string& room,assets::WorldFrame updated) {
    if (history.empty() || room!=history.back()) {
        if (history.size()>=256) history.erase(history.begin());
        history.push_back(room);
    }
    frame=std::move(updated);
    dirty=true;
    peak_rooms=std::max(peak_rooms,frame.road->cells.size());
    peak_modules=std::max(peak_modules,std::size_t(frame.modules));
    peak_ground=std::max(peak_ground,frame.road->bytes());
}

void Run::bind() {
    auto selection=assets::appearance(session.state(),options.level,options.damage);
    const auto& spec=session.vehicle();
    if (world && (world->career || world->shift)) {
        const auto& garage=world->accounts().garage();
        if (garage && garage->owned.slot==spec.slot) selection.paint=garage->owned.color;
    }
    look=options.provider->vehicle(spec,options.quality,selection);
    const auto& hubs=look->exterior.mounted;
    mounts=static_cast<std::size_t>(std::count(hubs.begin(),hubs.begin()+8,true));
    exterior=look->exterior.triangles;
    cockpit=look->cabin.triangles;
}

void Run::scene(model::Scene& out,presentation::TruckRig& rig) {
    if (world) {
        out=std::move(world->frame.view);
        if (expanded()) renderer.prepare(out,options.settings.display);
        world->sheet={};
        if (world->map.view()!=presentation::MapView::hidden) {
            if (!world->chart) {
                world->chart=options.provider->chart(world->catalog);
                world->diary.reveal(*world->chart);
            }
            world->sheet=presentation::append_chart(out,world->map,*world->chart,world->path,session.state());
        }
        if (world->job) world->compose(out);
        else if (world->page==1) world->page_mesh=presentation::append_page(out,world->controls);
        ++world->redraws;
        world->dirty=false;
    } else if (!options.headless) out=checked(assets::load_scenery(source,options.lite));
    if (!world && expanded()) renderer.prepare(out,options.settings.display);
    if (movie && !movie->ready()) indicator=presentation::append_rec(out);
    rig=presentation::append_truck(out,session.vehicle().wheel_radius_m,world!=nullptr,options.panel_units());
    if (look) {
        if (world) presentation::install_vehicle(out,rig,look->exterior,look->cabin);
        else presentation::install_vehicle(out,rig,std::move(look->exterior),std::move(look->cabin));
    }
    if (expanded()) {
        const auto bytes=model::mib*options.settings.display.budget;
        unsigned limit=2048;
        if (bytes) {
            const auto plan=model::texture_plan(bytes,bytes,~std::uint64_t{},true);
            if (!plan) throw std::invalid_argument("texture memory below 2 MiB");
            limit=128u<<plan->detail;
        }
        const auto cost=presentation::fit_textures(out,bytes,limit);
        if (!cost) throw std::runtime_error("invalid texture or insufficient texture budget");
        upload=*cost;
    }
    const auto base=presentation::collect(out,{},{1,0,0});
    if (!presentation::validate(out,base)) throw std::runtime_error("invalid trip mesh");
    if (world || !options.headless) {
        const auto cost=presentation::costs(out,base);
        cpu=std::max(cpu,cost.cpu); gpu=std::max(gpu,cost.gpu);
    }
}
presentation::Views Run::decorate(presentation::TruckFrame& f,const model::Scene& scene,
                                    const presentation::TruckRig& rig,int w,int h,bool cab) {
    if (!expanded()) return {};
    const bool overlay=player.suspended() || (world && (world->page || world->map.view()!=presentation::MapView::hidden));
    auto views=renderer.compose(f,scene,rig,session.state(),sky ? &sky->frame() : nullptr,w,h,cab,overlay);
    if (!options.visual_report) return views;
    auto check=[&](const presentation::TruckFrame& pass){
        for (const auto& c:pass.frame.commands) for (float v:pass.transforms.at(c.mesh))
            if (!std::isfinite(v)) throw std::runtime_error("invalid secondary view");
    };
    ground=views.ground;
    mirror_count=std::max(mirror_count,unsigned(views.mirrors.size()));
    for (const auto& inset:views.mirrors) {
        check(inset.view);
        rear_meshes=std::max(rear_meshes,inset.view.frame.commands.size());
    }
    if (views.reflection) { check(*views.reflection); ++reflections; }
    std::array<std::size_t,4> counts{};
    for (const auto& cmd:f.frame.commands) ++counts.at(cmd.finish);
    for (unsigned i=1;i<4;++i) surfaces[i]=std::max(surfaces[i],counts[i]);
    return views;
}

unsigned Run::duration() const {
    if (options.ticks) return options.ticks;
    if (world && world->career) return (model::hz*model::max_seconds+1)*static_cast<unsigned>(options.freight.bays.size()+1);
    if (world && world->job) return world->job->deadline()+1+
        static_cast<unsigned>(options.freight.next.size())*(model::hz*model::max_seconds+1);
    if (world && !options.to.empty())
        return static_cast<unsigned>(std::clamp(world->path.length*28+1800.,2000.,216000.));
    return session::duration(options.route);
}
model::TripInput Run::command() {
    if (!restoring && (continued_keys || !options.keyboard.empty())) return scripted();
    if (world && world->career) {
        career_controls();
        if (world->job->empty_run()) {
            if (world->career->parking) return world->career->parking_pilot.command(session.state());
            if (options.freight.section() && !world->past_ticks) return world->pilot.command(world->path,session.state());
            const auto* site=world->career->gate(world->career->aim);
            return session::yard_command(session.state(),site);
        }
    } else if (world && world->job && world->job->finished() && !world->finished) onward();
    if (world && (world->job || !options.to.empty())) {
        std::optional<std::size_t> stop;
        if (world->visited<world->stops.size()) stop=world->stops[world->visited].at;
        return world->pilot.command(world->path,session.state(),stop);
    }
    return session::command(options.route,session.state().drive.tick);
}

presentation::Viewpoint Run::view() const {
    auto sight=player.view();
    if (world && world->career && world->job) {
        const auto& d=*world->job;
        const auto* trailer=world->career->yard->near(d.position(),true,sim::HitchLimits::range);
        const auto& cab=d.state().cab;
        const auto* rear=d.train() ? &d.train()->pose() : trailer ? &trailer->pose : nullptr;
        if (rear) {
            // Reserve room behind the trailer while retaining the driver's
            // orbit and zoom. Ease back to the tractor view on departure.
            const auto distance=std::hypot(cab.x-rear->x,cab.y-rear->y);
            const auto extent=std::clamp((sim::HitchLimits::range-distance)/16.,0.,1.);
            sight.zoom*=1.+1.4*extent;
            sight.height+=5.8*extent;
        }
    }
    return {sight,world ? world->frame.road.get() : nullptr,player.parked(),player.paused(),player.confirming()};
}

void Run::restart() {
    renderer.effects={};
    player.reset();
    cabin=options.bonnet;
    ++restarts;
    if (world) {
        world->profile.event=0;
        world->profile.night=initial && initial->frame().night;
        world->next_change=0;
        world->map={};
        for (unsigned i=0;i<options.map;++i) world->map.tab();
        world->pilot={}; world->finished=false; world->history.clear();
        if (world->job) world->prepare(source,options);
        else world->enter(world->path.from);
        model::Passage road;
        road.world=world->frame.road;
        session=session::Trip::create(world->career ? world->catalog.vehicles.at(*options.vehicle) : session.vehicle(),
                                     std::move(road),world->path.start).value();
        if (world->career) join_career();
        bind();
        loads=1;
    } else if (!session.reset(session::start_for(options.route))) throw std::runtime_error("reset failed");
    mixer = {};
    road_audio.reset();
    pulse={}; detector=false; photos=notices=reply_to=reply_revision=0;
    next_sound=0; sound_clock=0;
    sky=initial;
    sky_cursor=ambient=thunder=swipes=0;
    crossings = impacts = landings = 0;
    minimum_contacts = 4;
    peak_speed = 0;
    low = high = session.state().z;
    start_tape();
    reset_keys();
}

void Run::step(model::TripInput input) {
    if (player.suspended() || (world && world->page && !options.replay && !restoring)) return;
    if (world && world->career && world->finished) return;
    if (world && world->career && !options.replay && !restoring) career_controls();
    const auto now=session.state().drive.tick+1+(world ? world->past_ticks : 0);
    if (!restoring && ((now==options.park_at && !player.parked()) || (now==options.release_at && player.parked())))
        player.press(session::CabKey::parking);
    input=player.apply(input);
    if (world && world->next_change<options.changes.size()) {
        const auto change=options.changes[world->next_change];
        if (change.first==now-1) {
            world->profile.event=change.second;
            world->enter(world->history.back());
            if (!session.replace(world->frame.road)) throw std::runtime_error("stale event frame");
            ++world->next_change; ++loads;
        }
    }
    auto result=session::Step::advanced;
    if (world && world->job) {
        auto& job=*world->job;
        if (job.finished()) return;
        auto action=std::exchange(world->action,model::DepotAction::none);
        if (!restoring && options.freight.cancel==now) action=model::DepotAction::drop;
        const auto tick=job.state().tick;
        const auto wet=sky ? sky->frame().wet : 0.;
        if (!(world->career ? world->career->live->drive(job,session,input,action,wet) :
                              job.step_world(session,input,action,wet)))
            throw std::runtime_error("inconsistent freight and truck");
        world->overturned=session.state().tip.tipped();
        if (job.state().tick==tick) return;
        if (world->diary.sample(now,job,session.state(),sky ? &sky->frame() : nullptr)) {
            world->chart.reset();
            if (world->map.view()!=presentation::MapView::hidden) world->enter(world->history.back());
        }
        if (world->career) {
            auto& c=*world->career;
            if (!c.yard->advance(c.company().now(),job.position())) throw std::runtime_error("invalid roadside clock");
            if (job.empty_run()) ++c.empty_ticks;
        }
        if (world->archive && !restoring &&
            !world->archive->sample(input,action,player.parked(),options.replay && !continued_keys && options.keyboard.empty()))
            throw std::runtime_error("career input journal full or invalid");
        if (restoring && world->career) {
            if (job.finished()) world->update_career(options.freight);
            else if (world->career->company().debt().bankrupt) world->settle(options.freight,session);
        }
        if (!restoring) {
            if (tape && !job.finished() && !tape->sample(input,player.parked())) throw std::runtime_error("invalid driving sample");
            world->settle(options.freight,session);
        }
        if (!restoring && options.replay && session::RoadDesk::ordering(job))
            throw std::invalid_argument("service order needs Pay or Cancel on same tick");
    } else result=session.step(input);
    if (result == session::Step::waiting) {
        const auto id = session.missing().value();
        if (options.delay) std::this_thread::sleep_for(std::chrono::milliseconds(options.delay));
        if (!session.install(id,checked(assets::load_zone(source,id))))
            throw std::runtime_error("incompatible road seam");
        ++loads;
        warmed = session.resident();
        result = session.step(input);
    }
    if (result != session::Step::advanced) throw std::runtime_error("invalid trip step");
    const auto& s = session.state();
    const auto& d = s.drive;
    if (sky) {
        if (world && world->local_climate) {
            const auto* cell=world->frame.road->find(s.region);
            sky->command({sim::SkyAction::zone,cell && cell->tunnel ? 5u : 0u});
        }
        options.weather.at(now,sky_cursor,[&](sim::SkyCommand c){return sky->command(c);});
        sky->step(d.speed_m_s);
        if (sky->frame().thunder) ++thunder;
        if (sky->frame().swipe) ++swipes;
    }
    if (world) {
        const bool changed=session.previous().dents!=s.dents;
        const bool night=sky && sky->frame().night;
        const bool recenter=world->map.view()==presentation::MapView::local && world->sheet.recenter(s);
        const bool arrived=world->job && world->load_drivers(source);
        if ((s.events & model::crossed) || changed || night!=world->profile.night || recenter || arrived) {
            auto* next=world->frame.road->find(s.region);
            if (!next) throw std::runtime_error("portal destination not loaded");
            const auto room=next->name;
            world->profile.night=night;
            world->enter(room);
            if (!session.replace(world->frame.road)) throw std::runtime_error("invalid road window");
            if (changed) bind();
            ++loads;
        }
        if (!options.to.empty() && world->history.back()==options.to && world->pilot.arrived(world->path,s))
            world->finished=true;
    }
    if (expanded() && (options.settings.display.effects&1)) {
        bool loose=s.surface>1,wet=sky && sky->frame().wet>.33;
        if (world) {
            if (const auto* cell=world->frame.road->find(s.region))
                for (double z:cell->levels) wet|=std::abs(s.z-z)<1.;
            if (world->job && world->job->wheels()) {
                const auto& wheels=world->job->wheels()->frame();
                if (wheels.count) loose=std::any_of(wheels.wheel.begin(),wheels.wheel.end(),
                    [](const auto& tyre){return tyre.supported && tyre.kind>1;});
            }
        }
        renderer.effects.step(session.previous(),s,sky ? &sky->frame() : nullptr,loose,wet);
    }
    if (!restoring) audio_step(input);
    if (s.events & model::crossed) ++crossings;
    if (s.events & model::impact) ++impacts;
    if (s.events & model::landed) ++landings;
    minimum_contacts = std::min(minimum_contacts,s.contacts);
    peak_speed = std::max(peak_speed,std::abs(d.speed_m_s));
    low = std::min(low,s.z);
    high = std::max(high,s.z);
    if (warmed && session.resident() != warmed) throw std::runtime_error("resident collision size changed");
    if (options.trace && !restoring) {
        std::cout << (d.tick+(world && world->career ? world->past_ticks : 0)) << ',' << input.pedals.throttle << ',' << input.pedals.brake << ','
                  << static_cast<int>(input.pedals.selector) << ',' << input.steer << ',' << input.horn << ','
                  << s.x << ',' << s.y << ',' << s.z << ',' << s.yaw << ',' << s.pitch << ',' << s.roll << ','
                  << d.position_m << ',' << d.speed_m_s << ',' << d.gear << ',' << d.rpm << ','
                  << s.contacts << ',' << s.region << ',' << s.events << ',' << s.vz << ','
                  << s.pitch_rate << ',' << s.roll_rate << ',' << s.steering << ','
                  << s.blocked_direction << ',' << s.braking;
        for (const auto& w : s.wheels) std::cout << ',' << w.height << ',' << w.compression << ',' << w.contact;
        std::cout << '\n';
    }
}

void Run::report() const {
    const auto& s = session.state();
    std::cout << "{\"profile\":" << (world ? "\"world-v1\"" : "\"passage-v1\"") << ",\"hz\":120,\"slot\":" << session.vehicle().slot << ",\"tech_key\":\""
              << std::hex << tech_key << std::dec << "\",\"ticks\":" << (s.drive.tick+(world && world->career ? world->past_ticks : 0))
              << ",\"x\":" << s.x << ",\"y\":" << s.y << ",\"z\":" << s.z
              << ",\"speed\":" << s.drive.speed_m_s << ",\"yaw\":" << s.yaw
              << ",\"peak_speed\":" << peak_speed << ",\"min_z\":" << low << ",\"max_z\":" << high
              << ",\"min_contacts\":" << minimum_contacts << ",\"contacts\":" << s.contacts
              << ",\"crossings\":" << crossings << ",\"impacts\":" << impacts << ",\"landings\":" << landings
              << ",\"loads\":" << loads << ",\"collision_bytes\":" << session.resident()
              << ",\"warm_bytes\":" << warmed << ",\"peak_rss_bytes\":" << view::peak_rss()
              << ",\"frames\":" << frames << ",\"batches\":" << batches << ",\"cpu_bytes\":" << cpu
              << ",\"gpu_bytes\":" << gpu << ",\"graphics\":" << std::quoted(graphics)
              << ",\"audio\":" << std::quoted(audio) << ",\"mixed_blocks\":" << mixed;
    if (options.resources) {
        const auto& set=*options.resources;
        std::cout << ",\"resources\":{\"id\":" << std::quoted(set.manifest.id)
                  << ",\"version\":" << std::quoted(set.manifest.version)
                  << ",\"fingerprint\":\"" << std::hex << set.fingerprint << std::dec << "\",\"overlays\":[";
        for (std::size_t i=0;i<set.overlays.size();++i) std::cout << (i?",":"") << std::quoted(set.overlays[i]);
        std::cout << "]}";
    }
    if (options.instruments) {
        const auto units=options.panel_units();
        const auto meter=presentation::instruments(s.drive,units.speed);
        std::cout << ",\"instruments\":{\"speed\":" << meter.speed << ",\"rpm100\":" << meter.rpm100
                  << ",\"unit\":\"" << (options.mph ? "mph" : "kmh") << "\",\"gear\":" << std::quoted(meter.gear)
                  << ",\"target\":" << s.drive.target << ",\"shift\":" << s.drive.shift_left
                  << ",\"trim_mm\":" << std::lround(s.air_trim*1000);
        if (s.contacts==4) {
            double surface=0;
            for (const auto& w:s.wheels) surface+=w.height*.25;
            std::cout << ",\"ride_mm\":" << std::lround((s.z-surface-session.vehicle().wheel_radius_m)*1000);
        }
        if (world && world->job) {
            const auto card=world->card();
            std::cout << ",\"title\":" << std::quoted(card.title) << ",\"rows\":[";
            bool sep=false;
            for (const auto& row:card.rows) {
                std::cout << (sep ? "," : "") << "[" << std::quoted(row.label) << "," << std::quoted(row.value);
                if (row.fill) std::cout << "," << *row.fill;
                std::cout << "]";
                sep=true;
            }
            std::cout << "]";
        }
        std::cout << "}";
    }
    if (movie) std::cout << ",\"recording\":{\"name\":" << std::quoted(options.recording)
        << ",\"frames\":" << movie->count() << ",\"ticks\":" << movie->ticks()
        << ",\"bytes\":" << movie->bytes().size << ",\"truncated\":" << int(movie_clock!=movie->ticks())
        << ",\"armed\":0}";
    if (s.tip.tipped()) std::cout << ",\"rollover\":{\"roof\":" << int(s.tip.roof()) << ",\"angle\":" << s.tip.angle << "}";
    if (options.mix || options.audio_panel || !options.sound_keys.empty() ||
        !options.sound_profile.empty() || !options.tracks.empty()) audio_report();
    if (options.bound_keys() || continued_keys) {
        const auto& p=options.settings;
        std::cout << ",\"controls\":{\"slot\":" << p.slot << ",\"variant\":" << p.variant
                  << ",\"layout\":\"" << (p.gog ? "gog" : "steam") << "\",\"manual\":" << int(p.manual)
                  << ",\"gas\":" << std::quoted(session::key_name(p.bindings.get(session::Action::gas)))
                  << ",\"confirm\":" << std::quoted(session::key_name(p.bindings.get(session::Action::accept)))
                  << ",\"arcade\":" << int(p.arcade) << ",\"traffic\":" << p.traffic
                  << ",\"fair\":" << p.fair << ",\"days\":" << p.days
                  << ",\"gear\":" << s.drive.gear << ",\"shift\":" << s.drive.shift_left
                  << ",\"rpm\":" << s.drive.rpm << ",\"off\":" << int(s.drive.ignition_off)
                  << ",\"zoom\":" << player.view().zoom << ",\"parking\":" << int(player.parked()) << "}";
    }
    if (world && !world->controls.empty()) {
        std::cout << ",\"f1\":[";
        for (std::size_t i=0;i<world->controls.size();++i)
            std::cout << (i ? "," : "") << std::quoted(world->controls[i]);
        std::cout << "]";
    }
    if (world && world->archive) {
        const auto& a=*world->archive;
        std::cout << ",\"resumed\":" << restored << ",\"input_runs\":" << a.runs().size()
                  << ",\"input_events\":" << a.commands().size();
    }
    if (tape) std::cout << ",\"resumed\":" << restored << ",\"input_runs\":" << tape->runs().size();
    if (restarts || options.park_at)
        std::cout << ",\"restarts\":" << restarts << ",\"parked\":" << int(player.parked());
    if (world) {
        auto& w=*world;
        std::cout << ",\"world\":{\"room\":" << std::quoted(w.history.back())
                  << ",\"peak_rooms\":" << w.peak_rooms << ",\"peak_modules\":" << w.peak_modules
                  << ",\"peak_ground\":" << w.peak_ground << ",\"module_loads\":" << w.stream->reads()
                  << ",\"module_drops\":" << w.stream->drops() << ",\"refreshes\":" << w.redraws
                  << ",\"faces\":" << w.frame.triangles << ",\"terrain\":" << s.surface
                  << ",\"heightfield\":" << int(bool(w.frame.road->cells.front().terrain))
                  << ",\"map\":" << unsigned(w.map.view()) << ",\"marks\":" << w.sheet.places
                  << ",\"roads\":" << w.sheet.roads
                  << ",\"event\":" << w.profile.event << ",\"changes\":" << w.next_change
                  << ",\"tunnel\":" << int(w.frame.road->cells.front().tunnel)
                  << ",\"arrived\":" << int(w.job ? w.job->success() : w.finished) << ",\"dents\":[";
        for (unsigned i=0;i<s.dents.size();++i) std::cout << (i?",":"") << s.dents[i];
        std::cout << "],\"rooms\":[";
        for (std::size_t i=0;i<w.history.size();++i) std::cout << (i?",":"") << std::quoted(w.history[i]);
        std::cout << "]}";
        w.report_job(std::cout);
    }
    if (look) {
        std::cout << ",\"visual\":{\"root\":" << std::quoted(look->name) << ",\"cab\":" << std::quoted(look->cockpit)
                  << ",\"quality\":" << options.quality << ",\"level\":" << options.level
                  << ",\"damage\":" << options.damage << ",\"body_faces\":" << exterior
                  << ",\"cab_faces\":" << cockpit << ",\"wheels\":" << mounts;
        if (options.visual_report) {
            std::cout << ",\"slots\":[";
            bool sep=false;
            for (const auto& m:look->exterior.scene.materials) {
                if (sep) std::cout << ',';
                std::cout << m.slot;
                sep=true;
            }
            std::cout << ']';
        }
        std::cout << '}';
    }
    if (sky) {
        sky_io::write(std::cout,sky->frame());
        std::cout << ",\"ambient_blocks\":" << ambient << ",\"thunder_count\":" << thunder
                  << ",\"swipes\":" << swipes;
    }
    if (options.visual_report) {
        const auto& screen=options.settings.display;
        const auto size=screen.size(options.lite);
        std::cout << ",\"display\":{\"size\":[" << size.width << ',' << size.height
                  << "],\"mode\":" << screen.mode << ",\"range\":" << screen.range()
                  << ",\"mib\":" << screen.budget << ",\"textures\":[" << upload.before << ','
                  << upload.after << ',' << upload.reduced << "],\"mirrors\":" << mirror_count
                  << ",\"rear_meshes\":" << rear_meshes << ",\"reflections\":" << reflections
                  << ",\"surfaces\":[" << surfaces[1] << ',' << surfaces[2] << ',' << surfaces[3]
                  << "],\"ground\":[" << ground[0] << ',' << ground[1] << ',' << ground[2]
                  << "],\"particles\":[";
        unsigned n=0;
        for (auto v:renderer.effects.emitted()) std::cout << (n++ ? "," : "") << v;
        std::cout << "],\"live\":" << renderer.effects.live() << '}';
    }
    std::cout << ",\"queue_drops\":" << dropped << ",\"underruns\":" << queue.underruns() << "}\n";
}

int execute(const std::vector<std::string>& args,bool revisit) {
    Options opts;
    std::vector<fs::path> roots;
    adapters::Selection choice;
    fs::path settings;
    bool list=false, choose=false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto& arg = args[i];
        auto next = [&]() -> const std::string& {
            if (++i == args.size()) throw std::invalid_argument("missing value");
            return args[i];
        };
        if (opts.weather.accept(args,i)) continue;
        auto number=[&](unsigned limit) {
            const auto& text=next();
            unsigned n=0;
            const auto r=std::from_chars(text.data(),text.data()+text.size(),n);
            if (r.ec!=std::errc{} || r.ptr!=text.data()+text.size() || n>limit)
                throw std::invalid_argument("invalid vehicle option");
            return n;
        };
        auto& freight=opts.freight;
        if (arg=="--sets") roots.push_back(fs::u8path(next()));
        else if (arg=="--set") choice.id=next();
        else if (arg=="--overlay") choice.overlays.push_back(next());
        else if (arg=="--set-settings") settings=fs::u8path(next());
        else if (arg=="--list-sets") list=true;
        else if (arg=="--choose-set") choose=true;
        else if (arg=="--world") opts.world=true;
        else if (arg=="--menu") opts.menu=true;
        else if (arg=="--fonts") opts.fonts=true;
        else if (arg=="--visual-report") opts.visual_report=true;
        else if (arg=="--screen") opts.settings.display.mode=number(4);
        else if (arg=="--mirrors") opts.settings.display.mirrors=number(2);
        else if (arg=="--detail") opts.settings.display.distance=number(3);
        else if (arg=="--effects") opts.settings.display.effects=number(3);
        else if (arg=="--texture-mib") opts.settings.display.budget=number(4096);
        else if (arg=="--films") { opts.films=fs::u8path(next()); opts.film_menu=true; }
        else if (arg=="--record" || arg=="--play" || arg=="--demo") {
            if (opts.list_films || !opts.recording.empty() || !opts.playing.empty())
                throw std::invalid_argument("duplicate film action");
            auto& title=arg=="--record" ? opts.recording : opts.playing;
            title=next();
            if (!session::film_name(title)) throw std::invalid_argument("invalid film name");
            opts.demo=arg=="--demo";
        } else if (arg=="--list-films") opts.list_films=true;
        else if (arg=="--transport") opts.transport=next();
        else if (arg=="--audio-panel") opts.audio_panel=true;
        else if (arg=="--track") {
            if (opts.tracks.size()>=presentation::Console::limit) throw std::invalid_argument("too many tracks");
            opts.tracks.push_back(fs::u8path(next()));
        }
        else if (arg=="--sound-profile") opts.sound_profile=fs::u8path(next());
        else if (arg=="--sound-at") {
            const auto time=number(session::CareerTape::max_ticks);
            if (!time || (!opts.sound_keys.empty() && time<opts.sound_keys.back().first))
                throw std::invalid_argument("sound keys out of order");
            opts.sound_keys.emplace_back(time,next());
        }
        else if (arg=="--tables") {
            const auto directory=fs::u8path(next());
            if (freight.goods.empty()) freight.goods=directory/"merchandise.txt";
            if (freight.fleet.empty()) freight.fleet=directory/"evehicles.txt";
            if (freight.dealers.empty() && fs::is_regular_file(directory/"vd.txt"))
                freight.dealers=directory/"vd.txt";
        }
        else if (arg=="--menu-input") { opts.menu=true; opts.menu_input=next(); }
        else if (arg=="--preferences") { opts.menu=true; opts.preferences=fs::u8path(next()); }
        else if (arg=="--manual") opts.settings.manual=true;
        else if (arg=="--mph") opts.mph=true;
        else if (arg=="--instruments") opts.instruments=true;
        else if (arg=="--language") {
            const auto& name=next();
            if (name!="en" && name!="ru") throw std::invalid_argument("expected ru or en");
            opts.english=name=="en";
        } else if (arg=="--currency") {
            const auto& name=next();
            if (name!="EUR" && name!="USD") throw std::invalid_argument("expected USD or EUR");
            opts.euro=name=="EUR";
        }
        else if (arg=="--layout") {
            const auto& name=next();
            if (name!="steam" && name!="gog") throw std::invalid_argument("expected steam or gog");
            opts.settings.gog=name=="gog";
        } else if (arg=="--keys-at") {
            const auto tick=number(10000000);
            if (!tick || opts.keyboard.size()>=4096 || (!opts.keyboard.empty() && tick<=opts.keyboard.back().first))
                throw std::invalid_argument("key frames must increase");
            opts.keyboard.emplace_back(tick,next());
        }
        else if (arg=="--job") {
            if (freight.requested) throw std::invalid_argument("duplicate job");
            freight.requested=true;
            freight.pickup=next(); freight.destination=next(); freight.product=next();
        }
        else if (arg=="--population") freight.population=true;
        else if (arg=="--buyers") freight.population=freight.buyers=true;
        else if (arg=="--career") {
            if (freight.requested) throw std::invalid_argument("duplicate job");
            freight.requested=true;
            freight.gate=number(1004);
            if (!freight.gate) throw std::invalid_argument("expected nonzero bay");
        }
        else if (arg=="--free") freight.free=true;
        else if (arg=="--stand") freight.stand=number(1000000);
        else if (arg=="--near-find") freight.nearby=number(0xffffffffu);
        else if (arg=="--section") {
            if (freight.section()) throw std::invalid_argument("duplicate section");
            freight.section_start=next();
            freight.section_end=next();
            if (!freight.section() || freight.section_end.empty()) throw std::invalid_argument("expected room pair");
        }
        else if (arg=="--list-finds") freight.list_roadside=true;
        else if (arg=="--visit") {
            freight.visit=number(1000000);
            freight.deal=next();
            if (!freight.visit || (freight.deal!="inspect" && freight.deal!="buy" && freight.deal!="hire"))
                throw std::invalid_argument("expected parking node and inspect, buy or hire");
            freight.pilot=true;
        }
        else if (arg=="--pickup") {
            if (freight.bays.size()>=31) throw std::invalid_argument("too many pickups");
            freight.bays.push_back(number(1004));
        }
        else if (arg=="--supply") freight.supply=fs::u8path(next());
        else if (arg=="--dealers") freight.dealers=fs::u8path(next());
        else if (arg=="--business") {
            if (freight.business.size()>=512) throw std::invalid_argument("too many business commands");
            Business entry{number(session::CareerTape::max_ticks),next()};
            if (entry.action=="ticket") {
                const auto& text=next();
                const auto r=std::from_chars(text.data(),text.data()+text.size(),entry.arg);
                if (r.ec!=std::errc{} || r.ptr!=text.data()+text.size()) throw std::invalid_argument("invalid ticket");
            } else if (entry.action=="order" || entry.action=="mafia" || entry.action=="dismiss" || entry.action=="exchange")
                entry.arg=number(0xffffffffu);
            else if (entry.action!="buyers" && entry.action!="buy" && entry.action!="hire" && entry.action!="load" && entry.action!="drop" &&
                     entry.action!="collect" && entry.action!="hitch")
                throw std::invalid_argument("unknown business command");
            freight.business.push_back(entry);
        }
        else if (arg=="--goods") freight.goods=fs::u8path(next());
        else if (arg=="--fleet") freight.fleet=fs::u8path(next());
        else if (arg=="--profiles") freight.profiles=fs::u8path(next());
        else if (arg=="--driver") freight.driver=next();
        else if (arg=="--emblem") freight.emblem=number(255);
        else if (arg=="--portrait") freight.portrait=number(255);
        else if (arg=="--variant") freight.variant=number(10000);
        else if (arg=="--page") {
            freight.page=number(7);
            if (!freight.page) throw std::invalid_argument("expected page 1..7");
        }
        else if (arg=="--run-load") freight.resume=fs::u8path(next());
        else if (arg=="--run-save") freight.checkpoint=fs::u8path(next());
        else if (arg=="--company-load") freight.load=fs::u8path(next());
        else if (arg=="--company-save") freight.save=fs::u8path(next());
        else if (arg=="--next") {
            if (freight.next.size()>=31) throw std::invalid_argument("too many deliveries");
            freight.next.push_back({next(),next(),next()});
        }
        else if (arg=="--traffic") {
            freight.density=number(14);
            if (!freight.density) throw std::invalid_argument("expected nonzero traffic");
        }
        else if (arg=="--patrols") freight.patrols=true;
        else if (arg=="--post") {
            freight.post=number(360);
            if (freight.post<=5) throw std::invalid_argument("expected post speed 6..360");
            freight.patrols=true;
        }
        else if (arg=="--gang") freight.gang=true;
        else if (arg=="--radars") freight.radars=true;
        else if (arg=="--stations") freight.stations=delivery_io::station_mode(next());
        else if (arg=="--shop-table") freight.prices=fs::u8path(next());
        else if (arg=="--stock") freight.stock=fs::u8path(next());
        else if (arg=="--stop") {
            const auto site=next();
            const auto key=session::shop_key(next());
            if (!key || freight.stops.size()>=32) throw std::invalid_argument("invalid stop");
            freight.stops.emplace_back(site,*key);
            freight.pilot=true;
        }
        else if (arg=="--at") {
            const auto time=number(32u*(model::hz*model::max_seconds+1));
            const auto cmd=session::road_key(next());
            if (!cmd || freight.commands.size()>=session::RoadDesk::limit)
                throw std::invalid_argument("unknown or excessive service command");
            freight.commands.emplace_back(time,*cmd);
        }
        else if (arg=="--grip") freight.grip=fs::u8path(next());
        else if (arg=="--centre-line") freight.centre_line=true;
        else if (arg=="--pilot") freight.pilot=true;
        else if (arg=="--solo") freight.solo=true;
        else if (arg=="--fuel") freight.fuel=number(100);
        else if (arg=="--cash") freight.opening=number(40000000)*1000000ull;
        else if (arg=="--seed") freight.seed=number(0xffffffffu);
        else if (arg=="--rival") freight.rivals.push_back(number(79));
        else if (arg=="--cancel") {
            freight.cancel=number(model::hz*model::max_seconds);
            if (freight.cancel<2) throw std::invalid_argument("cancel after loading");
        }
        else if (arg=="--invert-wheel") opts.mapping.wheel.inverted=true;
        else if (arg=="--combined") opts.mapping.single=true;
        else if (arg=="--dead-zone") opts.mapping.wheel.dead=static_cast<int>(number(32766));
        else if (arg=="--restart-at") {
            opts.restart_at=number(216000);
            if (!opts.restart_at) throw std::invalid_argument("invalid restart tick");
        }
        else if (arg=="--park") {
            opts.park_at=number(216000); opts.release_at=number(216000);
            if (!opts.park_at || opts.park_at>=opts.release_at) throw std::invalid_argument("invalid parking interval");
        }
        else if (arg=="--map") opts.map=number(2);
        else if (arg=="--map-load") freight.map_load=fs::u8path(next());
        else if (arg=="--map-save") freight.map_save=fs::u8path(next());
        else if (arg=="--from") opts.from=next();
        else if (arg=="--to") opts.to=next();
        else if (arg=="--ticks") { opts.ticks=number(216000); if (!opts.ticks) throw std::invalid_argument("zero duration"); }
        else if (arg=="--pose") {
            model::Spawn p;
            for (double* x:{&p.x,&p.y,&p.ground,&p.yaw}) {
                const auto& v=next();
                auto r=std::from_chars(v.data(),v.data()+v.size(),*x);
                if (r.ec!=std::errc{} || r.ptr!=v.data()+v.size() || !std::isfinite(*x))
                    throw std::invalid_argument("invalid spawn pose");
            }
            opts.pose=p;
        } else if (arg=="--change") {
            const auto tick=number(216000),event=number(17);
            if (opts.changes.size()>=128 || (!opts.changes.empty() && tick<=opts.changes.back().first))
                throw std::invalid_argument("world changes must be strictly increasing");
            opts.changes.emplace_back(tick,event);
        }
        else if (arg=="--vehicle") opts.vehicle=number(79);
        else if (arg=="--quality") opts.quality=number(3);
        else if (arg=="--level") opts.level=number(2);
        else if (arg=="--damage") opts.damage=number(4);
        else if (arg=="--bonnet") opts.bonnet=true;
        else if (arg == "--data") opts.data = fs::u8path(next());
        else if (arg == "--route") {
            const auto& name = next();
            opts.replay = true;
            if (name == "drive") opts.route = session::Route::drive;
            else if (name == "shuttle") opts.route = session::Route::shuttle;
            else if (name == "wall") opts.route = session::Route::wall;
            else if (name == "drop") opts.route = session::Route::drop;
            else throw std::invalid_argument("unknown trip route");
        } else if (arg == "--delay-ms") {
            const auto& text = next();
            auto parsed = std::from_chars(text.data(),text.data()+text.size(),opts.delay);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size() ||
                opts.delay < 0 || opts.delay > 2000) throw std::invalid_argument("delay must be 0..2000");
        } else if (arg == "--headless") opts.headless = true;
        else if (arg == "--lite") opts.lite = true;
        else if (arg == "--touch") opts.touch = true;
        else if (arg == "--mute") opts.mute = true;
        else if (arg == "--mix") opts.mix = true;
        else if (arg == "--trace") opts.trace = true;
        else if (arg == "--check-graphics") opts.test = true;
        else if (arg == "--capture") { opts.capture = fs::u8path(next()); opts.test = true; }
        else if (arg == "--help") {
            std::cout << "reht2_trip --data ROOT [--headless | --check-graphics] [--route drive|shuttle|wall|drop]\n"
                         "reht2_trip --sets DIR [--sets DIR ...] --list-sets | --set ID [--overlay ID ...] [--set-settings FILE]\n"
                         "  --choose-set [--set-settings FILE] opens resource settings.\n"
                         "  Use --set-settings FILE alone to reopen the previous selection.\n"
                         "  --menu --career GATE --tables DIR --supply FILE [--run-save FILE] opens a playable career.\n"
                         "  [--sound-profile RHTA] [--sound-at TICK command] [--track PCM.wav ...] [--audio-panel]\n"
                         "  Ctrl+F6 sound, Ctrl+F7 previous, Ctrl+F8 play/pause, Ctrl+F9 next. Keys master/engine/skid/player/force=N (0..100).\n"
                         "  [--films DIR] --record NAME | --play NAME | --demo NAME | --list-films\n"
                         "  [--transport play,pause,reverse,next,prev,home,faster,slower,seek=N,us=N,finish,exit]\n"
                         "  [--fonts] [--screen 0..4] [--mirrors 0..2] [--detail 0..3] [--effects 0..3] [--texture-mib N] [--visual-report]\n"
                         "  [--menu [--preferences RHTI] [--menu-input ENTER,DOWN,...]] [--layout steam|gog]\n"
                         "  [--manual] [--keys-at TICK UP,CTRL,... | --keys-at TICK -]  Physical keys, '-' releases all.\n"
                         "  [--language ru|en] [--currency USD|EUR] [--mph] [--instruments] F3 and digital dashboard\n"
                         "  [--trace] [--delay-ms N] [--lite] [--mute | --mix] [--capture NEW.bmp]\n"
                         "  [--touch] [--combined] [--invert-wheel] [--dead-zone 0..32766] [--park FROM UNTIL] [--restart-at TICK]\n"
                         "  B parking brake, P pause, R then Enter restart, Esc cancel / exit.\n"
                         "  Del / PgDn look, drag right button to orbit, wheel zoom, Home reset, End rear.\n"
                         "  [--world [--map 0..2] [--from ROOM [--pose X Y GROUND YAW]] [--to ROOM] [--ticks N] [--change TICK SITE]]\n"
                         "  [--world --career GATE --goods FILE --fleet FILE --supply FILE [--cash MONEY] [--population] [--buyers] [--pickup GATE ...] [--dealers vd.txt]\n"
                         "  [--free [--stand NODE | --near-find SERIAL | --section ROOM ROOM]] [--list-finds] T couples or releases, Enter/Num+ collects freight.\n"
                         "  [--visit NODE inspect|hire|buy] [--business TICK load|drop|collect|hitch|ticket ID|buy|buyers|hire|order ID|mafia ID|dismiss ID|exchange ID]]\n"
                         "  [--world --job FROM TO PRODUCT --goods FILE [--grip FILE] [--pilot] [--centre-line] [--solo | --rival SLOT ...]\n"
                         "     [--fuel PERCENT] [--seed N] [--cancel TICK]] Enter loads, Backspace cancels.\n"
                         "  [--fleet evehicles.txt [--dealers vd.txt] [--company-load FILE] [--company-save FILE] [--next FROM TO PRODUCT ...]]\n"
                         "  [--profiles FILE --driver NAME [--emblem N] [--portrait N]] [--variant ID] [--page 1..4 or 5..7 in career]\n"
                         "  [--traffic 1..14 [--patrols | --post KPH] [--gang]] [--radars] [--stations manual|arcade [--stock FILE] [--shop-table FILE]]\n"
                         "  [--map-load FILE] [--map-save FILE] shortcut discoveries for --job or --career (RHTM).\n"
                         "  [--run-save FILE] [--run-load FILE] RHTU (--job) or RHTK (--career), --ticks counts new steps.\n"
                         "  [--stop NODE Full|AllRepairs ...] Pilot service stops on the first leg.\n"
                         "  [--at TICK rescue|cb-toggle|cb-call|cb-help|cb-confirm|Open|Full|Pay|Cancel ...]\n"
                         "  F1..4 pages, F12 rescue, F5 CB, [ ] tune, F6 call, 0 help, F11 confirm, F7 back. F8 service, F9 full, F10 pay.\n"
                         << sky_io::help <<
                         "  [--vehicle SLOT [--quality 0..3] [--level 0..2] [--damage 0..4]] V switches body/cab.\n"
                         "  [--bonnet] Weather controls: arrows drive, W wipers, L low, Ctrl+L high\n"
                         "No route: interactive in a graphics build. --route: replay fixed commands.\n"
                         "W/S forward/reverse, A/D turn, Space brake, H horn, V camera, R restart, Esc exit\n";
            return 0;
        } else throw std::invalid_argument("unknown trip argument");
    }
#ifndef REHT2_GLES2
    opts.headless = true;
#endif
    adapters::Registry registry;
    adapters::Mounted mounted;
    const bool remember=!settings.empty() && (!choice.id.empty() || choose);
    if (list || choose || !roots.empty() || !choice.id.empty() || !settings.empty() || !choice.overlays.empty()) {
        if (!opts.data.empty()) throw std::invalid_argument("choose --data or --sets");
        if (choose && (list || !choice.id.empty() || !choice.overlays.empty()))
            throw std::invalid_argument("choose --choose-set or an explicit selection");
        if (roots.empty()) roots.emplace_back("sets");
        registry=adapters::discover(roots);
        for (const auto& issue:registry.problems) std::cerr << "Resource set: " << issue << '\n';
        if (list) {
            for (const auto& entry:registry.installed) {
                const auto& m=entry.second.manifest;
                std::cout << m.id << '\t' << m.version << '\t' << (m.base.empty() ? "base" : m.base) << '\n';
            }
            return registry.problems.empty() ? 0 : 1;
        }
        if (choose && !(revisit && remember)) {
            const auto selected=choose_set(registry,opts.headless);
            if (!selected) return 0;
            choice=*selected;
        }
        if (choice.id.empty()) {
            if (settings.empty() || !choice.overlays.empty()) throw std::invalid_argument("select a base with --set ID");
            choice=adapters::read_selection(settings);
        }
        mounted=adapters::mount(registry,choice);
        opts.data=mounted.root;
        opts.resources=&mounted.resources;
        if (mounted.resources.manifest.provider==assets::Provider::gog) opts.settings.gog=true;
    }
    if (opts.restart_at && (!opts.headless || !opts.ticks || opts.restart_at>=opts.ticks || opts.trace))
        throw std::invalid_argument("--restart-at needs a later --ticks value, --headless and no trace");
    if (opts.data.empty() || (opts.headless && opts.test) || (opts.mute && opts.mix))
        throw std::invalid_argument("expected --data ROOT and compatible modes, graphics require REHT2_GLES2");
    if (!opts.capture.empty()) {
        auto parent = fs::canonical(fs::absolute(opts.capture).parent_path());
        if (fs::exists(opts.capture) || fs::is_symlink(opts.capture))
            throw std::invalid_argument("capture file already exists");
        for (;;) {
            if (fs::equivalent(parent,opts.data)) throw std::invalid_argument("capture inside installation");
            if (parent == parent.root_path()) break;
            parent = parent.parent_path();
        }
    }
    std::cout << std::setprecision(17);
    const auto source=mounted.store ? std::move(mounted.store) : checked(adapters::open_directory(opts.data));
    if (opts.freight.population && !opts.freight.gate)
        throw std::invalid_argument("--population requires --career");
    const auto provider=assets::drive_provider(*source,opts.resources);
    opts.provider=provider.get();
    auto catalog=provider->catalog();
    if (opts.resources && !opts.contract()) {
        assets::Fingerprint key;
        key.word(catalog.dataset_id);
        key.word(opts.resources->fingerprint);
        catalog.dataset_id=key.value();
    }
    const auto& ui=provider->ui;
    if (!opts.english) opts.english=ui.english;
    if (ui.mph && !opts.mph) opts.mph=*ui.mph;
    if (ui.bonnet && !opts.bonnet) opts.bonnet=*ui.bonnet;
    opts.font=ui.font;
    if (opts.contract()) {
        const auto& cfg=opts.freight;
        if (cfg.requested || !cfg.goods.empty() || !cfg.fleet.empty() || !cfg.grip.empty() || cfg.stations ||
            cfg.radars || !cfg.rivals.empty() || !opts.changes.empty() ||
            (opts.weather.enabled && !opts.contract()->climate) ||
            opts.list_films || opts.film_menu || !opts.playing.empty() || !opts.recording.empty() || opts.replay)
            throw std::invalid_argument("unsupported feature for a packaged contract");
        opts.world=true;
        if (!opts.vehicle) opts.vehicle=catalog.vehicles.front().slot;
    }
    const auto key = catalog.tech_key;
    if (opts.list_films && (!opts.recording.empty() || !opts.playing.empty() || opts.menu))
        throw std::invalid_argument("conflicting film modes");
    if (opts.list_films || !opts.playing.empty()) {
        if (opts.menu || (!opts.transport.empty() && !opts.headless && !opts.test))
            throw std::invalid_argument("film transport requires headless mode or capture");
        return project(opts,catalog,*source);
    }
    if (!opts.transport.empty()) throw std::invalid_argument("film transport requires --play");
    if (revisit) opts.film_menu=true;
    if (!startup(opts,catalog,*source)) return 0;
    if (const auto* contract=opts.contract()) {
        auto& cfg=opts.freight;
        cfg.requested=cfg.solo=true;
        cfg.pickup=contract->road.from;
        cfg.destination=contract->road.to;
        cfg.product=contract->product.key;
        cfg.seed=contract->seed;
    }
    if (!opts.playing.empty()) return project(opts,catalog,*source);
    if (!opts.settings.display.valid()) throw std::invalid_argument("texture memory below 2 MiB");
    if (!opts.recording.empty()) check_recording(opts);
    const auto dataset=catalog.dataset_id;
    if (!opts.world && (!opts.to.empty() || !opts.from.empty() || opts.pose || opts.ticks || opts.map || !opts.changes.empty()))
        throw std::invalid_argument("world options require --world");
    const auto& job=opts.freight;
    job.validate();
    if (job.requested) {
        if (!opts.world || (!opts.contract() && job.goods.empty()) || !opts.from.empty() || !opts.to.empty() || opts.pose ||
            opts.replay || (job.solo && !job.rivals.empty())) throw std::invalid_argument("incompatible freight options");
        opts.replay=job.pilot || opts.headless || opts.test;
    } else if (job.centre_line || job.pilot || job.solo || job.cancel || !job.rivals.empty() || !job.goods.empty() ||
               !job.grip.empty() || job.fuel!=100 || job.seed!=42) throw std::invalid_argument("expected --job");
    if (opts.world) {
        if (!opts.vehicle) opts.vehicle=21;
        if (!opts.to.empty() && (opts.pose || opts.replay)) throw std::invalid_argument("automatic route requires an unmodified start");
        if (opts.pose && opts.from.empty()) throw std::invalid_argument("--pose needs --from");
        if (!opts.to.empty() || opts.ticks) opts.replay=true;
    }
    if ((opts.level || opts.quality || opts.damage) && !opts.vehicle)
        throw std::invalid_argument("visual options need --vehicle");
    const auto slot=opts.vehicle.value_or(0);
    if (slot>=catalog.vehicles.size() || catalog.vehicles[slot].trailer_type_raw)
        throw std::invalid_argument("expected a powered vehicle");
    auto spec = catalog.vehicles.at(slot);
    model::Passage road;
    auto spawn=session::start_for(opts.route);
    std::unique_ptr<Journey> world;
    if (opts.world) {
        world=std::make_unique<Journey>();
        world->provider=provider.get();
        world->catalog=std::move(catalog);
        if (opts.bound_keys()) world->controls=opts.settings.bindings.help(opts.settings.manual,opts.settings.gog,job.gate!=0);
        for (unsigned i=0;i<opts.map;++i) world->map.tab();
        world->stream=provider->stream(world->catalog);
        world->profile={std::min(opts.quality,2u),opts.level,opts.lite ? 1u : 2u,0,false};
        auto& path=world->path;
        if (!job.requested) path.from=opts.from.empty() ? "room_be09" : opts.from;
        if (job.requested) world->prepare(*source,opts);
        else if (opts.pose) path.start=*opts.pose;
        else if (!opts.from.empty() || !opts.to.empty()) path=checked(assets::trail(world->catalog,path.from,opts.to));
        else path.start=spawn;
        spawn=path.start;
        if (!job.requested) world->enter(path.from);
        road.world=world->frame.road;
    } else {
        catalog = {};
        road.zones[0] = checked(assets::load_zone(*source,0));
    }
    auto session = session::Trip::create(std::move(spec),std::move(road),spawn);
    if (!session) throw std::runtime_error("invalid vehicle or start");
    Run run{*source,opts,std::move(*session),key};
    run.world=std::move(world);
    if (run.world && run.world->career) run.join_career();
    run.cabin=opts.bonnet;
    if (opts.vehicle) run.bind();
    if (opts.weather.enabled) {
        run.edition=opts.contract() ? opts.contract()->road.edition : checked(assets::edition_key(*source));
        run.sky=run.initial=opts.contract() ? opts.weather.begin(*opts.contract()->climate,run.edition)
                                           : opts.weather.begin(*source,run.edition);
        if (run.world)
            run.world->local_climate=!opts.weather.zone && opts.weather.load.empty() &&
                std::none_of(opts.weather.events.begin(),opts.weather.events.end(),[](auto& e) {
                    return e.command.action==sim::SkyAction::zone;
                });
    }
    run.start_tape();
    run.reset_keys();
    if (!opts.preferences.empty() && (!fs::exists(opts.preferences) ||
        adapters::read_file(opts.preferences,session::GameSettings::extended_size)!=opts.settings.save())) {
        const auto bytes=opts.settings.save();
        if (bytes.empty()) throw std::invalid_argument("invalid settings");
        adapters::publish(opts.data,opts.preferences,{bytes.data(),bytes.size()},session::GameSettings::valid_file,session::GameSettings::extended_size);
    }
    if (!opts.mute && (opts.mix || !opts.headless)) {
        auto sounds = provider->sounds();
        if (auto* problem = std::get_if<base::Diagnostic>(&sounds)) {
            if (opts.mix) throw *problem;
            run.audio = "missing";
            std::cerr << "Sound disabled: " << problem->field << ' ' << problem->reason << '\n';
        } else {
            run.bank = std::get<model::RoadBank>(std::move(sounds));
            run.audio = "mix";
            if (run.sky && !opts.contract()) {
                auto effects=assets::load_weather_effects(*source);
                if (const auto* missing=std::get_if<base::Diagnostic>(&effects)) {
                    if (opts.mix) throw *missing;
                    std::cerr << "Weather audio disabled: " << missing->reason << '\n';
                } else run.effects=std::get<model::WeatherBank>(std::move(effects));
            }
        }
    }
    run.start_audio();
    if (remember) adapters::write_selection(registry,choice,settings);
    if (!opts.recording.empty()) {
        run.movie.emplace(dataset,checked(assets::edition_key(*source)));
        run.sample_movie(true);
    }
    if (opts.trace)
        std::cout << "tick,throttle,brake,selector,steer,horn,x,y,z,yaw,pitch,roll,distance,speed,gear,rpm,"
                     "contacts,region,events,vz,pitch_rate,roll_rate,steering,blocked,braking,"
                     "fl,cfl,hfl,fr,cfr,hfr,rl,crl,hrl,rr,crr,hrr\n";
    if (opts.headless) {
        model::Scene scene;
        presentation::TruckRig rig{};
        const auto size=opts.settings.display.size(opts.lite);
        const auto aspect=float(size.width)/float(size.height);
        if (run.look) run.scene(scene,rig);
        if (run.world && run.world->page) {
            // Inspect the same modal page before the first input in a scripted run.
            auto f=presentation::follow(scene,rig,run.session.state(),run.session.state(),1.,aspect,
                                        run.cabin,run.sky ? &run.sky->frame() : nullptr,run.view());
            run.world->display(f,scene,aspect);
            const auto id=run.world->page_mesh;
            if (std::none_of(f.frame.commands.begin(),f.frame.commands.end(),[&](const auto& c){return c.mesh==id && c.unlit;}))
                throw std::runtime_error("missing dashboard page");
            run.world->show_page(0);
            run.scene(scene,rig);
        }
        const auto ticks=run.duration();
        for (unsigned i=0;i<ticks;++i) {
            if (i && i==opts.restart_at) run.restart();
            run.step(run.command());
            const bool reload=run.world && run.world->dirty;
            if (reload) run.scene(scene,rig);
            const bool done=run.world && run.world->finished;
            if (!run.look || (i%120 && !reload && !done && !(opts.visual_report && i+1==ticks))) continue;
            for (bool cab:{false,true}) {
                auto frame=presentation::follow(scene,rig,run.session.previous(),run.session.state(),
                    .5,aspect,cab,run.sky ? &run.sky->frame() : nullptr,run.view());
                frame.record_instances=run.expanded();
                if (run.world && run.world->job) run.world->display(frame,scene,aspect);
                if (run.world) run.world->sheet.update(frame,aspect,run.session.previous(),run.session.state(),.5,bool(run.world->job));
                run.decorate(frame,scene,rig,int(size.width),int(size.height),cab);
                for (auto& command:frame.frame.commands)
                    for (auto v:frame.transforms.at(command.mesh))
                        if (!std::isfinite(v)) throw std::runtime_error("invalid vehicle transform");
                run.batches=std::max(run.batches,frame.frame.commands.size());
                ++run.frames;
            }
            if (done) break;
        }
    }
#ifdef REHT2_GLES2
    else window(run);
#endif
    if (run.sky) opts.weather.finish(opts.data,run.edition,*run.sky,run.sky_cursor);
    run.save_audio();
    run.save_tape();
    if (run.world) run.world->save(opts);
    run.finish_movie();
    if (!opts.trace) run.report();
    if (run.leave_menu && opts.menu && opts.menu_input.empty() && !opts.test) return 30;
    if (job.visit && run.world->career->done) return run.world->career->accepted ? 0 : 3;
    if (job.requested && opts.replay && !run.world->job->success() &&
        (run.world->finished || !opts.ticks)) return 3;
    if (!opts.to.empty() && !run.world->finished && !opts.ticks) return 3;
    return 0;
}
} // namespace trip

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    auto result=trip::execute(args,false);
    while (result==30) result=trip::execute(args,true);
    return result;
} catch (const reht2::base::Diagnostic& e) {
    std::cerr << e.path << ':' << e.offset << ": " << e.field << ' ' << e.reason << '\n';
    return 1;
} catch (const std::invalid_argument& e) {
    std::cerr << e.what() << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
