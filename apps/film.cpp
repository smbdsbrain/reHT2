#include "trip.hpp"
#include <reht2/adapters/output.hpp>
#include <reht2/assets/itinerary.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace trip {
using namespace reht2;
namespace fs=std::filesystem;
namespace {
fs::path shelf(const Options& o) {
    if (o.films.empty()) throw std::invalid_argument("missing film folder");
    auto folder=fs::weakly_canonical(fs::absolute(o.films));
    for (auto p=folder;;p=p.parent_path()) {
        if (fs::exists(p) && (fs::equivalent(p,o.data) ||
            (fs::exists(p/"vehicle.tech") && fs::is_directory(p/"ENV"))))
            throw std::invalid_argument("film folder inside installation");
        if (p==p.root_path()) break;
    }
    return folder;
}
fs::path movie_path(const Options& o,const std::string& title) {
    if (!session::film_name(title)) throw std::invalid_argument("invalid film name");
    return shelf(o)/fs::u8path("film-"+title+".rhtv");
}
} // namespace

std::vector<std::string> movies(const Options& o) {
    const auto folder=shelf(o);
    std::vector<std::string> results;
    if (!fs::exists(folder)) return results;
    for (const auto& entry:fs::directory_iterator(folder)) {
        const auto& path=entry.path();
        if (path.extension()!=".rhtv" || !fs::is_regular_file(entry.symlink_status())) continue;
        const auto name=path.stem().u8string();
        if (name.compare(0,5,"film-") || !session::film_name(name.substr(5))) continue;
        results.push_back(name.substr(5));
    }
    std::sort(results.begin(),results.end());
    return results;
}
void check_recording(const Options& opts) {
    const auto path=movie_path(opts,opts.recording);
    if (fs::exists(fs::symlink_status(path))) throw std::invalid_argument("film already exists");
    fs::create_directories(path.parent_path());
}
session::Film read_film(const Options& opts,const assets::Catalog& data,const ports::IReadStore& source) {
    auto p=movie_path(opts,opts.playing);
    auto bytes=adapters::read_file(p,session::Film::limit);
    auto film=session::Film::open(std::move(bytes),data.dataset_id,checked(assets::edition_key(source)));
    if (!film) throw std::invalid_argument("invalid or incompatible film");
    return std::move(*film);
}
bool erase_film(const Options& opts,const assets::Catalog& data,const ports::IReadStore& source) {
    const auto path=movie_path(opts,opts.playing);
    if (!fs::is_regular_file(fs::symlink_status(path)) || fs::hard_link_count(path)!=1) return false;
    const auto verified=read_film(opts,data,source);
    return verified.ready() && fs::remove(path);
}

void Run::film_audio(const presentation::SoundFrame& f,const model::TripInput& input) {
    auto& a=movie_sound;
    a.gas=input.pedals.throttle; a.brake=input.pedals.brake;
    a.shot|=f.shot; a.bullet|=f.bullet; a.photo|=f.photo; a.detector|=f.detector;
    a.pager|=f.pager; a.fill|=f.fill; a.repair|=f.repair;
    if (f.impact>=a.impact) { a.impact=f.impact; a.side=f.side; }
    if (f.shot || f.bullet) a.bearing=f.bearing;
    if (f.reply!=model::Cue::count) a.reply=f.reply;
    if (f.horn.sound!=model::Horn::silent) a.horn=f.horn;
    a.shelter=f.shelter; a.water=f.water; a.fire=f.fire;
    a.nearby.clear();
    for (unsigned i=0;i<f.count;++i) {
        const auto& v=f.nearby[i];
        a.nearby.push_back({v.id,v.cue,v.gain,v.pan,v.pitch});
    }
    movie_events|=session.state().events;
    movie_shifts|=session.state().drive.events;
    if (sky) { movie_swipe|=sky->frame().swipe; movie_thunder|=sky->frame().thunder; }
    if (++movie_clock%session::Film::step==0) sample_movie();
}

void Run::sample_movie(bool opening) {
    using namespace model;
    FilmFrame f;
    f.tick=movie_clock;
    f.state=session.state(); f.cabin=cabin; f.parked=player.parked();
    f.slot=session.vehicle().slot; f.sight=view().sight;
    f.damage=options.damage; f.quality=options.quality; f.level=options.level;
    f.state.events|=movie_events; f.state.drive.events|=movie_shifts;
    f.sound=std::move(movie_sound);
    if (sky) {
        f.climate=true;
        f.sky=sky->frame(); f.sky.swipe|=movie_swipe; f.sky.thunder|=movie_thunder;
    }
    if (world) {
        f.room=world->history.back();
        f.event=world->profile.event;
    }
    if (world && world->job) {
        f.job=true;
        auto& job=*world->job;
        f.balance=job.balance_micro();
        const auto& race=*job.race();
        const auto& pos=job.state().cab;
        const auto lights=world->profile.night ? VisualModel::running : 0u;
        f.panel=world->reading();
        using Kind=FilmActor::Kind;
        const auto& air=race.pursuit().air;
        if (air.flying() && !race.pursuit().shelter)
            f.cast.push_back({Kind::helicopter,0,0,air.cab,(race.road_tick(race.tick())%hz)*25.132741228718345/hz});
        unsigned active=0;
        for (const auto& driver:race.drivers()) {
            if (!driver.retired) ++active;
            const auto& p=driver.cab;
            if (driver.running(job.race_tick()) && std::hypot(p.x-pos.x,p.y-pos.y)<220.)
                f.cast.push_back({Kind::vehicle,driver.vehicle.slot,lights|(driver.drive.gear==0 ? 2u:0u),p,
                                  driver.drive.position_m});
        }
        for (const auto& a:world->traffic) {
            const auto& car=race.flow().at(a.index);
            f.cast.push_back({Kind::vehicle,a.slot,lights|(car.speed<0 ? 2u:0u),car.cab,car.station});
        }
        for (const auto& a:world->locals) {
            const auto id=a.object ? a.variant : world->fleet.at(a.variant).slot;
            f.cast.push_back({a.object ? Kind::object : Kind::vehicle,id,a.travel>0 ? lights : 0u,a.cab,a.travel});
        }
        if (!job.empty_run()) {
            f.order=true;
            f.from=job.roadside() ? "ROAD" : job.order().from; f.to=job.order().to;
            f.kg=job.order().kilograms; f.bill=world->bill_reading(active);
        }
    }
    if (!movie->append(f)) {
        if (opening || !movie->finish()) throw std::invalid_argument("invalid initial film frame");
        // Preserve the last complete frame. A full recorder must never end the drive.
        std::cerr << "Recording stopped at tick " << movie->ticks()
                  << " (capacity or unsupported frame). The trip continues.\n";
    }
    movie_events=movie_shifts=0;
    movie_swipe=movie_thunder=false; movie_sound={};
}
void Run::finish_movie() {
    if (!movie) return;
    if (!movie->ready() && movie_clock!=movie->ticks()) sample_movie();
    if (!movie->ready() && !movie->finish()) throw std::runtime_error("incomplete film");
    adapters::publish(options.data,movie_path(options,options.recording),movie->bytes(),nullptr);
}
} // namespace trip
