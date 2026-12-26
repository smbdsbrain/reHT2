#pragma once
#include "trip.hpp"

namespace trip {
std::vector<std::string> movies(const Options&);
bool erase_film(const Options&,const reht2::assets::Catalog&,const reht2::ports::IReadStore&);
reht2::session::Film read_film(const Options&,const reht2::assets::Catalog&,const reht2::ports::IReadStore&);

// The viewer has no Trip, Delivery, live company or save destinations.
struct Screening {
    const Options& options;
    const reht2::assets::Catalog& data;
    const reht2::ports::IReadStore& source;
    reht2::session::Film film;
    reht2::session::Projector head;
    reht2::assets::WorldStream stream;
    reht2::model::Scene scene{};
    std::shared_ptr<const reht2::model::RoadWindow> road{};
    reht2::presentation::TruckRig player{};
    reht2::presentation::VideoPanel bar{};
    reht2::presentation::BillPanel bill{};
    reht2::presentation::RoadPanel panel{};
    std::vector<reht2::presentation::TruckRig> actors;
    reht2::model::FilmFrame frame{};
    unsigned drawn=0,loads=0,mixed=0,clock=0,shots=0,hits=0,collisions=0,maximum=0;
    reht2::model::RoadBank bank{};
    reht2::model::WeatherBank effects{};
    reht2::presentation::Soundscape audio{};
    reht2::presentation::Console console{};
    reht2::presentation::Mixer sky{};
    bool audible=false,hidden=false;
    std::optional<bool> camera;
    std::vector<reht2::presentation::Stereo> samples;
    Screening(const Options&,const reht2::assets::Catalog&,const reht2::ports::IReadStore&);
    void show(bool continuous=false);
    void rebuild();
    void mix(const reht2::model::TripState& before);
    reht2::presentation::TruckFrame draw(float aspect);
    void script();
    void report() const;
};
void film_window(Screening&);
} // namespace trip
