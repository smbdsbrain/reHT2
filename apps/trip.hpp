#pragma once

#include "weather.hpp"
#include "trip_diary.hpp"
#include <reht2/assets/provider.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/presentation/chart.hpp>
#include <reht2/presentation/hud.hpp>
#include <reht2/presentation/display.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/film.hpp>
#include <reht2/session/player.hpp>
#include <reht2/session/menu.hpp>
#include <reht2/session/road_desk.hpp>
#include <reht2/session/shift.hpp>
#include <reht2/session/road_fleet.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/session/profile_book.hpp>
#include <reht2/session/trip_tape.hpp>
#include <reht2/session/career_tape.hpp>
#include <reht2/sim/roadside.hpp>
#include <reht2/presentation/soundscape.hpp>
#include <reht2/presentation/rumble.hpp>
#include <reht2/ports/store.hpp>

#include <filesystem>
#include <string>
#include <utility>

namespace trip {

template<class T> T checked(reht2::base::Result<T> result) {
    if (auto* error = std::get_if<reht2::base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

struct Leg {
    std::string pickup,destination,product;
};
struct Business {
    unsigned tick=0;
    std::string action;
    std::uint64_t arg=0;
};
struct Freight : Leg {
    std::filesystem::path supply,dealers,map_load,map_save;
    unsigned gate=0,stand=0,visit=0;
    std::optional<unsigned> nearby;
    std::string section_start,section_end;
    bool section() const noexcept { return !section_start.empty(); }
    bool list_roadside=false,population=false,buyers=false;
    std::string deal;
    bool free=false;
    std::vector<unsigned> bays;
    std::vector<Business> business;
    std::filesystem::path goods,grip,fleet,load,save,stock,prices,checkpoint,resume;
    std::vector<Leg> next;
    std::filesystem::path profiles;
    std::optional<std::string> driver;
    std::optional<unsigned> variant,emblem,portrait;
    unsigned page=0;
    std::vector<std::pair<unsigned,reht2::session::RoadKey>> commands;
    std::optional<reht2::sim::ShopMode> stations;
    std::vector<std::pair<std::string,reht2::sim::ShopKey>> stops;
    unsigned density=0;
    bool patrols=false,gang=false,radars=false;
    unsigned post=0;
    void validate() const;
    std::vector<std::uint32_t> rivals;
    unsigned seed=42,fuel=100,cancel=0;
    std::uint64_t opening=40000000000ull;
    bool solo=false,pilot=false,requested=false,centre_line=false;
};

struct Options {
    const reht2::assets::DriveProvider* provider=nullptr;
    const reht2::assets::ResourceSet* resources=nullptr;
    const reht2::assets::Contract* contract() const { return provider ? provider->contract() : nullptr; }
    Freight freight{};
    bool menu=false,fonts=false,visual_report=false;
    std::optional<bool> english,euro;
    bool mph=false,instruments=false;
    reht2::presentation::PanelUnits panel_units() const noexcept {
        const auto western=settings.gog || (font && !font->cyrillic);
        return {mph ? reht2::presentation::SpeedUnit::mph : reht2::presentation::SpeedUnit::kmh,
                english.value_or(western),euro.value_or(western)};
    }
    std::optional<reht2::model::BitmapFont> font{};
    std::vector<std::array<unsigned,6>> metrics{};
    std::string menu_input;
    std::filesystem::path films="films";
    std::string recording,playing,transport;
    bool list_films=false,film_menu=false,demo=false;
    std::filesystem::path preferences;
    std::filesystem::path sound_profile;
    std::vector<std::filesystem::path> tracks;
    std::vector<std::pair<unsigned,std::string>> sound_keys;
    bool audio_panel=false;
    reht2::session::GameSettings settings{};
    std::vector<std::pair<unsigned,std::string>> keyboard;
    std::vector<reht2::model::Variant> menu_fleet;
    std::uint64_t menu_key=0;
    bool bound_keys() const { return menu || settings.manual || settings.gog || !keyboard.empty(); }
    reht2::session::Mapping mapping{};
    unsigned restart_at=0,park_at=0,release_at=0;
    reht2::session::Route route = reht2::session::Route::drive;
    std::filesystem::path data, capture;
    bool headless = false, trace = false, lite = false, mute = false, mix = false, test = false, touch = false;
    sky_io::Options weather;
    std::optional<unsigned> vehicle;
    unsigned quality=0,level=0,damage=0;
    bool bonnet=false;
    bool replay=false,world=false;
    std::string from{},to{};
    std::optional<reht2::model::Spawn> pose{};
    unsigned ticks=0,map=0;
    std::vector<std::pair<unsigned,unsigned>> changes{};
    int delay = 0;
};

struct Career {
    using Company=reht2::session::Employment;
    std::optional<Company> ledger;
    std::optional<reht2::session::Handover> reopening;
    std::unique_ptr<reht2::session::RoadFleet> live;
    reht2::model::DepotMap depots;
    std::optional<reht2::sim::DepotBoard> opening;
    std::optional<reht2::sim::Roadside> yard;
    std::optional<reht2::model::Find> towed;
    std::vector<reht2::model::WheelRig> rigs;
    std::map<unsigned,reht2::sim::Train> combinations;
    unsigned collections=0,uncoupled=0,roadside_models=0;
    bool list_finds=false;
    std::vector<reht2::model::Product> goods;
    reht2::model::DealerCatalog dealers;
    struct Record {
        unsigned tick,gate;
        std::string action,result;
        reht2::model::Location at;
        std::int64_t amount,cash;
        std::uint64_t ticket,odometer;
        double yaw,speed;
        unsigned road,cars,retained;
        unsigned slot,gear;
        std::uint64_t due;
        std::int64_t rate;
        unsigned integrity;
    };
    std::vector<Record> log;
    std::vector<reht2::session::Receipt> receipts;
    std::size_t next=0,pickup=0;
    unsigned guide=0,aim=0,empty_ticks=0,active_slot=0;
    unsigned parking=0,arrived=0,approach_tick=0,expected=0;
    reht2::session::ParkingPilot parking_pilot;
    bool accepted=false;
    bool done=false;
    std::uint64_t initial=0,base_ticket=0,dealer_key=0;
    bool automatic=false,mafia=false;
    unsigned selection=0,crew_selection=0,street_peak=0,moving_peak=0;
    std::optional<unsigned> member(const reht2::sim::Market::Fleet&,int direction=0);
    std::optional<unsigned> selected;
    const auto& board() const { return live ? live->desk()->board : *opening; }
    const auto& company() const { return live ? live->current() : *ledger; }
    const reht2::model::DepotSite* gate(unsigned code) const;
    void record(const reht2::session::Delivery&,std::string action,std::string result,
                std::int64_t amount=0,unsigned retained=0);
};
struct Journey {
    const reht2::assets::DriveProvider* provider=nullptr;
    RoadDiary diary;
    std::unique_ptr<Career> career;
    std::optional<reht2::session::CareerTape> archive;
    bool reading_archive=false;
    void remember(std::string name,std::uint64_t arg=0);
    void begin_career(const reht2::ports::IReadStore&,const Options&,reht2::session::Employment,
                      const std::vector<std::uint8_t>&);
    std::unique_ptr<reht2::session::Delivery> make_job(const reht2::ports::IReadStore&,const Options&,
            const reht2::model::Product&,reht2::model::Order,unsigned slot,
            const reht2::session::Employment* company,bool first,bool empty,reht2::model::Trail* staged=nullptr,
            const reht2::model::Itinerary* original=nullptr,const reht2::sim::Train* tow=nullptr,bool roadside=false);
    void spawn_roadside(unsigned node,unsigned slot);
    void report_roadside(std::ostream&,bool list) const;
    void update_career(const Freight&);
    void report_career(std::ostream&) const;
    std::vector<std::string> career_lines(unsigned which) const;
    void change_listing(bool switch_channel,int direction);
    const reht2::session::Employment& accounts() const;
    std::uint64_t save_clock=0;
    reht2::assets::Catalog catalog{};
    std::unique_ptr<reht2::session::Delivery> job;
    reht2::model::DepotAction action=reht2::model::DepotAction::none;
    std::optional<reht2::session::Shift> shift;
    std::optional<reht2::session::ProfileBook> book;
    std::uint64_t book_key=0;
    unsigned page=0,opened=0;
    std::array<unsigned,4> sample_total{};
    unsigned samples=0;
    std::size_t page_mesh=0;
    void show_page(unsigned number);
    std::vector<std::string> controls;
    std::vector<std::string> lines() const;
    reht2::presentation::PanelUnits units{};
    reht2::presentation::TruckCard card() const;
    reht2::model::DealerCatalog names;
    std::string vehicle_name(const reht2::model::Variant&) const;
    reht2::session::CompanyInputs inputs{};
    std::vector<reht2::model::Variant> fleet;
    std::optional<reht2::model::Stations> sites;
    reht2::session::RoadDesk desk;
    std::vector<reht2::session::ServiceStop> stops;
    std::size_t visited=0;
    std::uint64_t grip_key=0;
    void itinerary(const Freight&);
    std::size_t leg=0,next_button=0;
    unsigned peak_flow=0,past_ticks=0;
    void setup(const reht2::ports::IReadStore&,const Options&,const std::vector<std::uint8_t>&,std::uint64_t);
    void prepare(const reht2::ports::IReadStore&,const Options&,bool onward=false);
    void press(reht2::session::Trip&,const reht2::session::RoadKey&);
    void settle(const Freight&,reht2::session::Trip&);
    void save(const Options&);
    void report_shift(std::ostream&) const;
    struct Exteriors {
        explicit Exteriors(const reht2::ports::IReadStore& source)
            : library(checked(reht2::assets::load_library(source,"common/trucks"))),
              package(checked(reht2::assets::load_package(source,"common/trucks",2))),
              body(library,package,8*1024*1024) {}
        reht2::assets::Library library;
        reht2::assets::Package package;
        reht2::assets::Source body;
    };
    std::unique_ptr<Exteriors> exteriors;
    struct Actor {
        reht2::model::VisualModel model;
        reht2::presentation::TruckRig rig{};
        unsigned level=3,paint=0;
    };
    bool fit(const reht2::ports::IReadStore&,Actor&,unsigned slot,std::optional<unsigned> variant,double metres);
    struct TrafficModel {
        std::size_t index;
        unsigned slot;
        Actor actor;
    };
    struct StreetModel {
        unsigned key,variant;
        reht2::model::TruckPose cab;
        double travel;
        Actor actor;
        bool object=false;
    };
    std::vector<StreetModel> locals;
    bool load_locals(const reht2::ports::IReadStore&);
    std::vector<TrafficModel> traffic;
    std::vector<Actor> rivals;
    Actor helicopter{};
    bool overturned=false;
    reht2::presentation::BillPanel panel;
    reht2::presentation::RoadPanel road_panel{};
    reht2::presentation::RoadReading reading() const;
    reht2::presentation::BillReading bill_reading(unsigned active) const;
    unsigned peak_drivers=0;
    bool load_drivers(const reht2::ports::IReadStore&);
    void compose(reht2::model::Scene&);
    void display(reht2::presentation::TruckFrame&,const reht2::model::Scene&,float aspect);
    void report_job(std::ostream&) const;
    std::unique_ptr<reht2::assets::WorldSource> stream;
    reht2::assets::WorldFrame frame;
    reht2::assets::WorldOptions profile;
    reht2::model::Trail path;
    reht2::sim::Cruise pilot;
    reht2::presentation::TravelMap map;
    reht2::presentation::Sheet sheet;
    std::optional<reht2::model::RoadChart> chart;
    std::vector<std::string> history;
    std::size_t next_change=0,peak_rooms=0,peak_modules=0,peak_ground=0;
    bool dirty=true,finished=false,local_climate=false;
    unsigned redraws=0;
    void enter(const std::string& room);
    void enter(const std::string& room,reht2::assets::WorldFrame updated);
};
struct Run {
    const reht2::ports::IReadStore& source;
    const Options& options;
    reht2::session::Trip session;
    std::uint64_t tech_key;
    bool expanded() const noexcept {
        return options.visual_report || options.settings.display.extended() || (!options.headless && !options.lite);
    }
    reht2::presentation::RoadDisplay renderer{};
    reht2::presentation::Vibration vibration{};
    reht2::presentation::Upload upload{};
    unsigned mirror_count=0,reflections=0;
    std::size_t rear_meshes=0;
    std::array<unsigned,3> ground{};
    std::array<std::size_t,4> surfaces{};
    reht2::presentation::Views decorate(reht2::presentation::TruckFrame&,const reht2::model::Scene&,
                                         const reht2::presentation::TruckRig&,int,int,bool);
    unsigned crossings = 0, impacts = 0, loads = 1, frames = 0, landings = 0;
    unsigned minimum_contacts = 4;
    std::size_t warmed = 0, cpu = 0, gpu = 0, batches = 0;
    double peak_speed = 0, low = 1e6, high = -1e6;
    std::string graphics{}, audio = "off";
    std::optional<reht2::sim::Weather> initial{}, sky{};
    std::uint64_t edition=0;
    std::size_t sky_cursor=0;
    std::optional<reht2::assets::VehicleLook> look{};
    std::size_t exterior=0,cockpit=0,mounts=0;
    unsigned ambient=0, thunder=0, swipes=0;
    bool cabin=false;
    reht2::session::Player player{};
    reht2::session::Shifter shifter{};
    reht2::session::KeyPedals arrows{};
    reht2::session::Keys held{};
    std::size_t next_keys=0;
    bool continued_keys=false;
    reht2::session::HeldControls saved_keys() const;
    void reset_keys();
    bool cab_key(reht2::session::Key,bool ctrl);
    reht2::model::TripInput scripted();
    unsigned restarts=0;
    reht2::presentation::Viewpoint view() const;
    reht2::model::WeatherBank effects{};
    reht2::model::RoadBank bank{};
    reht2::presentation::Soundscape road_audio{};
    reht2::presentation::Console console{};
    reht2::presentation::WheelPulse pulse{};
    std::size_t next_sound=0;
    std::uint64_t sound_clock=0;
    unsigned reply_to=0,reply_revision=0,photos=0,notices=0,pulses=0,force_peak=0;
    bool detector=false;
    std::optional<reht2::session::Film> movie{};
    unsigned movie_clock=0,movie_events=0,movie_shifts=0;
    reht2::model::FilmSound movie_sound{};
    bool movie_swipe=false,movie_thunder=false,leave_menu=false;
    void film_audio(const reht2::presentation::SoundFrame&,const reht2::model::TripInput&);
    void sample_movie(bool opening=false);
    void finish_movie();
    std::size_t indicator=0;
    void start_audio();
    void save_audio() const;
    void audio_step(const reht2::model::TripInput&);
    void audio_report() const;
    reht2::presentation::Mixer mixer{};
    reht2::presentation::StereoQueue queue{};
    unsigned mixed = 0, dropped = 0;
    bool device = false;
    std::unique_ptr<Journey> world{};
    void bind();
    void join_career();
    void collect(bool hitch);
    bool exchange(unsigned account);
    void business(const Business&);
    void transition(unsigned gate,bool load,reht2::session::Employment,
                    std::optional<reht2::session::Trip> swap={});
    void career_controls();
    void scene(reht2::model::Scene&,reht2::presentation::TruckRig&);
    unsigned duration() const;
    reht2::model::TripInput command();
    void step(reht2::model::TripInput input);
    std::optional<reht2::session::TripTape> tape{};
    bool restoring=false;
    unsigned restored=0;
    std::uint64_t tape_start=0;
    void start_tape();
    void load_career();
    void save_career() const;
    void save_tape() const;
    void device_key(reht2::sim::SkyAction);
    void onward();
    void restart();
    void report() const;
};

bool startup(Options&,const reht2::assets::Catalog&,const reht2::ports::IReadStore&);
int project(const Options&,const reht2::assets::Catalog&,const reht2::ports::IReadStore&);
void check_recording(const Options&);
void menu_window(reht2::session::Menu&,const Options&);
void window(Run& run);
} // namespace trip
