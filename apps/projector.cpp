#include "projector.hpp"
#include <reht2/assets/passage.hpp>
#include <reht2/assets/sound.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace trip {
namespace {
using namespace reht2;
using namespace model;
bool same_scene(const FilmFrame& a,const FilmFrame& b) {
    return a.slot==b.slot && a.damage==b.damage && a.quality==b.quality && a.level==b.level &&
        a.state.dents==b.state.dents && a.room==b.room && a.event==b.event && a.sky.night==b.sky.night &&
        a.job==b.job && a.order==b.order && a.from==b.from && a.to==b.to && a.kg==b.kg &&
        a.cast.size()==b.cast.size() && std::equal(a.cast.begin(),a.cast.end(),b.cast.begin(),[](auto& x,auto& y){
            return x.kind==y.kind && x.slot==y.slot;
        });
}
void mount(const FilmActor& a,const assets::Catalog& data,const ports::IReadStore& source,
           Scene& scene,presentation::TruckRig& rig) {
    assets::Selection pick;
    rig.radius=.4f;
    if (a.kind==FilmActor::Kind::vehicle) {
        const auto& spec=data.vehicles.at(a.slot);
        rig.radius=spec.wheel_radius_m;
        if (!spec.trailer_type_raw) {
            auto model=checked(assets::load_vehicle(source,spec.key,spec.slot,2,assets::appearance({},2,0)));
            presentation::install_vehicle(scene,rig,std::move(model.exterior),{});
            return;
        }
        pick.root=spec.key;
    } else if (a.kind==FilmActor::Kind::helicopter) pick.root="k50";
    else pick.root=sim::Roadside::visual(a.slot);
    const auto* path=a.kind==FilmActor::Kind::object && a.slot>=56 ? "common/common":"common/trucks";
    presentation::install_vehicle(scene,rig,checked(assets::load_visual(source,path,2,pick)),{});
}
unsigned number(std::string_view s) {
    unsigned n=0;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if (r.ec!=std::errc{} || r.ptr!=s.data()+s.size()) throw std::invalid_argument("invalid film position");
    return n;
}
void describe(const Screening& p) {
    const auto& f=p.frame;
    const auto& s=f.state;
    unsigned dents=0;
    for (auto v:s.dents) dents+=v;
    std::cout << "{\"frame\":" << p.head.position() << ",\"rate\":" << p.head.speed()
              << ",\"tick\":" << f.tick << ",\"room\":" << std::quoted(f.room) << ",\"slot\":" << f.slot
              << ",\"xyz\":[" << std::llround(s.x*1000) << ',' << std::llround(s.y*1000) << ',' << std::llround(s.z*1000)
              << "],\"speed\":" << std::llround(s.drive.speed_m_s*1000) << ",\"gear\":" << s.drive.gear
              << ",\"cabin\":" << int(f.cabin) << ",\"night\":" << int(f.sky.night) << ",\"dents\":" << dents
              << ",\"events\":" << s.events << ",\"shot\":" << int(f.sound.shot) << ",\"hit\":" << int(f.sound.bullet)
              << ",\"panel\":" << f.panel.title << ",\"cash\":" << f.balance << ",\"kg\":" << f.kg
              << ",\"actors\":[";
    bool first=true;
    for (const auto& a:f.cast) {
        if (!first) std::cout << ',';
        first=false;
        std::cout << '[' << unsigned(a.kind) << ',' << a.slot << ',' << std::llround(a.cab.x*1000)
                  << ',' << std::llround(a.cab.y*1000) << ',' << std::llround(a.cab.z*1000) << ']';
    }
    std::cout << "]}";
}
} // namespace

Screening::Screening(const Options& o,const assets::Catalog& catalog,const ports::IReadStore& store)
    :options(o),data(catalog),source(store),film(read_film(o,data,source)),head(film.count()),stream(store,data) {
    audible=!o.mute && (o.mix || !o.headless);
    hidden=o.demo;
    if (audible) {
        auto sounds=assets::load_road_sounds(source);
        if (auto* content=std::get_if<RoadBank>(&sounds)) bank=std::move(*content);
        else if (o.mix) throw std::get<base::Diagnostic>(sounds);
        else audible=false;
        if (auto fx=assets::load_weather_effects(source);auto* content=std::get_if<WeatherBank>(&fx))
            effects=std::move(*content);
    }
    show();
}
void Screening::show(bool continuous) {
    auto next=film.at(head.position()).value();
    const auto changed=!loads || !same_scene(next,frame);
    const auto before=frame.state;
    const auto forward=loads && next.tick>frame.tick && next.tick-frame.tick<=session::Film::step;
    frame=std::move(next);
    if (changed) rebuild();
    maximum=std::max(maximum,static_cast<unsigned>(actors.size()));
    samples.clear();
    if (forward) {
        shots+=frame.sound.shot;
        hits+=frame.sound.bullet;
        collisions+=bool(frame.state.events&model::impact);
    }
    // Reaching the final frame stops the clock, even during normal playback.
    // Only the caller knows whether this frame came from the clock or a seek.
    if (forward && audible && continuous) mix(before);
    else { audio.reset(); sky={}; }
}
void Screening::rebuild() {
    ++loads;
    const auto& f=frame;
    if (f.room.empty()) {
        scene=checked(assets::load_scenery(source,options.lite));
        road.reset();
    } else {
        const assets::WorldOptions profile{std::min(f.quality,2u),f.level,options.lite ? 1u:2u,f.event,f.sky.night};
        auto world=checked(stream.load(f.room,profile));
        scene=std::move(world.view);
        road=std::move(world.road);
    }
    actors.clear(); actors.resize(f.cast.size());
    for (std::size_t i=0;i<actors.size();++i) mount(f.cast[i],data,source,scene,actors[i]);
    if (f.order) bill=presentation::append_bill(scene,f.from,f.to,f.kg);
    if (f.job) panel=presentation::append_road_panel(scene);
    bar=presentation::append_transport(scene);
    const auto& vehicle=data.vehicles.at(f.slot);
    if (vehicle.trailer_type_raw) throw std::invalid_argument("film driver is not powered");
    player=presentation::append_truck(scene,vehicle.wheel_radius_m,!f.room.empty());
    const auto pick=assets::appearance(f.state,f.level,f.damage);
    auto look=checked(assets::load_vehicle(source,vehicle.key,f.slot,f.quality,pick));
    presentation::install_vehicle(scene,player,std::move(look.exterior),std::move(look.cabin));
    if (!presentation::validate(scene,presentation::collect(scene,{},{1,0,0})))
        throw std::runtime_error("invalid film scene");
}
presentation::TruckFrame Screening::draw(float aspect) {
    const auto& s=frame.state;
    auto view=presentation::follow(scene,player,s,s,1.,aspect,camera.value_or(frame.cabin),
              frame.climate ? &frame.sky : nullptr,{frame.sight,road.get(),frame.parked,false,false});
    for (std::size_t i=0;i<actors.size();++i) {
        const auto& a=frame.cast[i];
        presentation::show_driver(view,scene,actors[i],a.cab,a.travel,true,a.lamps);
    }
    if (frame.job) presentation::show_road_panel(view,panel,frame.panel,aspect);
    if (frame.order) presentation::show_bill(view,bill,frame.bill,aspect);
    if (!hidden) presentation::show_transport(view,bar,head.position(),head.last(),head.speed(),aspect);
    else {
        auto& commands=view.frame.commands;
        commands.erase(std::remove_if(commands.begin(),commands.end(),[&](const auto& c){
            return c.mesh>=bar.base && c.mesh<bar.end;
        }),commands.end());
    }
    ++drawn;
    return view;
}
void Screening::mix(const TripState& before) {
    const auto& a=frame.sound;
    const auto& s=frame.state;
    auto previous=before;
    const auto remainder=frame.tick%session::Film::step;
    const auto count=remainder ? remainder : session::Film::step;
    for (unsigned i=0;i<count;++i) {
        presentation::SoundFrame f;
        f.clock=++clock;
        f.cabin=camera.value_or(frame.cabin); f.shelter=a.shelter; f.night=frame.sky.night; f.wet=frame.sky.wet;
        f.look=frame.sight.glance+(f.cabin ? 0. : frame.sight.orbit);
        f.horn=a.horn; f.fire=a.fire; f.water=a.water;
        if (!i) {
            f.shot=a.shot; f.bullet=a.bullet; f.bearing=a.bearing; f.photo=a.photo; f.pager=a.pager;
            f.fill=a.fill; f.repair=a.repair; f.detector=a.detector; f.reply=a.reply;
            if (a.impact>0) f.hit(a.impact,a.side);
        }
        for (const auto& v:a.nearby) f.nearby[f.count++]={v.id,v.cue,v.gain,v.pan,v.pitch,1};
        presentation::PcmBlock weather{};
        auto light=frame.sky;
        auto vehicle=s;
        if (i) { light.thunder=light.swipe=false; vehicle.events=vehicle.drive.events=0; }
        if (frame.climate) sky.ambient(weather,effects,light,s.drive.speed_m_s,f.cabin);
        TripInput input;
        input.pedals.throttle=a.gas; input.pedals.brake=a.brake;
        auto pcm=audio.mix(bank,f,data.vehicles.at(frame.slot),previous,vehicle,input,weather,console);
        if (std::any_of(pcm.begin(),pcm.end(),[](auto v){return v!=0;})) ++mixed;
        samples.push_back(std::move(pcm));
        previous=vehicle;
    }
}
void Screening::script() {
    auto validate=[&]{
        const auto v=draw(16.f/9);
        if (v.frame.commands.empty() || v.transforms.size()!=scene.meshes.size() || !(v.frame.fog_start<v.frame.fog_end)) throw std::runtime_error("invalid film view");
        for (const auto& c:v.frame.commands) for (auto k:v.transforms.at(c.mesh))
            if (!std::isfinite(k)) throw std::runtime_error("invalid film transform");
    };
    validate();
    std::string_view commands=options.transport.empty() ? std::string_view("finish") : std::string_view(options.transport);
    std::cout << "{\"steps\":[";
    describe(*this);
    while (!commands.empty()) {
        if (head.closed()) throw std::invalid_argument("transport after exit");
        const auto end=commands.find(',');
        const auto cmd=commands.substr(0,end);
        if (cmd=="finish") {
            head.command(session::Transport::play);
            while (head.position()<head.last()) {
                const auto before=loads;
                head.elapse(33334);
                show(true);
                if (before!=loads || !(head.position()%30)) validate();
            }
        } else {
            const auto prior=head.position();
            const bool continuous=head.speed()==10 && cmd.substr(0,3)=="us=";
            if (cmd.substr(0,5)=="seek=") head.seek(number(cmd.substr(5)));
            else if (cmd.substr(0,3)=="us=") head.elapse(number(cmd.substr(3)));
            else if (cmd=="focus") head.focus(true);
            else if (cmd=="blur") head.focus(false);
            else if (cmd=="camera") camera=!camera.value_or(frame.cabin);
            else if (cmd=="panel") hidden=!hidden;
            else if (auto key=session::transport(cmd)) head.command(*key);
            else throw std::invalid_argument("unknown film command");
            if (prior!=head.position()) show(continuous);
        }
        validate();
        std::cout << ',';
        describe(*this);
        if (end==commands.npos) break;
        commands.remove_prefix(end+1);
        if (commands.empty()) throw std::invalid_argument("empty film command");
    }
    std::cout << "],";
}
void Screening::report() const {
    std::cout << "\"film\":" << std::quoted(options.playing) << ",\"frames\":" << film.count()
              << ",\"ticks\":" << film.ticks() << ",\"bytes\":" << film.bytes().size
              << ",\"loads\":" << loads << ",\"drawn\":" << drawn << ",\"actors\":" << maximum
              << ",\"mixed\":" << mixed << ",\"shots\":" << shots << ",\"hits\":" << hits
              << ",\"impacts\":" << collisions << ",\"closed\":" << int(head.closed())
              << ",\"demo\":" << int(options.demo) << "}\n";
}
int project(const Options& opts,const assets::Catalog& data,const ports::IReadStore& source) {
    if (opts.list_films) {
        bool first=true;
        std::cout << "{\"films\":[";
        for (const auto& name:movies(opts)) {
            if (!first) std::cout << ',';
            std::cout << std::quoted(name);
            first=false;
        }
        std::cout << "]}\n";
        return 0;
    }
    Screening player(opts,data,source);
    if (opts.headless || opts.test) player.script();
    else std::cout << '{';
#ifdef REHT2_GLES2
    if (!opts.headless) film_window(player);
#endif
    player.report();
    return 0;
}
} // namespace trip
