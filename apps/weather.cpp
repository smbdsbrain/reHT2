#include "weather.hpp"
#include <reht2/adapters/output.hpp>
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/weather.hpp>
#include <reht2/session/weather_save.hpp>
#include <charconv>
#include <cmath>
#include <string_view>

namespace sky_io {
using namespace reht2;
namespace {
unsigned number(std::string_view s,unsigned limit) {
    unsigned n=0;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if (r.ec!=std::errc{} || r.ptr!=s.data()+s.size() || n>limit)
        throw std::invalid_argument("weather_range");
    return n;
}
sim::SkyCommand command(std::string_view s) {
    using A=sim::SkyAction;
    if (s=="wiper") return {A::wiper};
    if (s=="low") return {A::low};
    if (s=="high") return {A::high};
    if (s=="off") return {A::off};
    if (s.substr(0,5)=="zone.") return {A::zone,number(s.substr(5),8)};
    if (s.substr(0,5)=="days.") return {A::days,number(s.substr(5),100)};
    if (s.substr(0,5)=="fair.") return {A::fair,number(s.substr(5),100)};
    if (s.substr(0,5)=="bolt.") return {A::lightning,number(s.substr(5),1700)};
    throw std::invalid_argument("unknown_sky_event");
}
}
bool Options::accept(const std::vector<std::string>& args,std::size_t& i) {
    const auto& key=args[i];
    auto next=[&]() -> const std::string& {
        if (++i==args.size() || args[i].empty()) throw std::invalid_argument("missing_weather_value");
        return args[i];
    };
    auto set=[&](std::optional<unsigned>& field,unsigned max) {
        if (field) throw std::invalid_argument("duplicate_weather_option");
        field=number(next(),max);
    };
    if (key=="--climate") set(zone,8);
    else if (key=="--day-length") set(days,100);
    else if (key=="--fair") set(fair,100);
    else if (key=="--clock-second") set(start,86399);
    else if (key=="--weather-load" && load.empty()) load=std::filesystem::u8path(next());
    else if (key=="--weather-save" && save.empty()) save=std::filesystem::u8path(next());
    else if (key=="--sky") {
        const std::string_view token=next();
        const auto pos=token.find('@');
        if (pos==token.npos) throw std::invalid_argument("missing_sky_tick");
        const auto tick=number(token.substr(pos+1),1000000000);
        if (!tick || (!events.empty() && tick<events.back().tick) || events.size()>=4096)
            throw std::invalid_argument("sky_event_order");
        events.push_back({tick,command(token.substr(0,pos))});
    } else if (key!="--weather") return false;
    enabled=true;
    return true;
}
sim::Weather Options::begin(const ports::IReadStore& source,std::uint64_t edition,std::uint64_t elapsed) const {
    auto parsed=assets::load_climate(source);
    if (auto* problem=std::get_if<base::Diagnostic>(&parsed)) throw *problem;
    return begin(std::get<model::Climate>(parsed),edition,elapsed);
}
sim::Weather Options::begin(model::Climate data,std::uint64_t edition,std::uint64_t elapsed) const {
    if (!load.empty()) {
        if (start || zone || days || fair) throw std::invalid_argument("weather_load_conflict");
        auto bytes=adapters::read_file(load,session::weather_file_size);
        auto sky=session::read_weather(data,edition,{bytes.data(),bytes.size()});
        if (!sky) throw std::invalid_argument("invalid_weather_save");
        return *sky;
    }
    auto& s=data.settings;
    if (zone) s.zone=*zone;
    if (days) s.days=*days;
    if (fair) s.fair=*fair;
    if (start) s.start_seconds=*start;
    auto sky=sim::Weather::create(data,elapsed);
    if (!sky) throw std::invalid_argument("invalid_climate");
    return *sky;
}
void Options::finish(const std::filesystem::path& data,std::uint64_t edition,
                     const sim::Weather& sky,std::size_t cursor) const {
    if (cursor!=events.size()) throw std::invalid_argument("sky_event_after_end");
    if (save.empty()) return;
    const auto file=session::save_weather(sky,edition);
    if (file.empty()) throw std::runtime_error("invalid_weather_state");
    adapters::publish(data,save,{file.data(),file.size()},session::valid_weather_file,session::weather_file_size);
}

void write(std::ostream& out,const model::WeatherFrame& f) {
    auto q=[](double x) { return std::llround(x*1000000); };
    out << ",\"weather\":{\"tick\":" << f.tick << ",\"zone\":" << f.zone << ",\"day\":" << f.day
        << ",\"second\":" << f.second << ",\"lights\":" << static_cast<unsigned>(f.lights)
        << ",\"night\":" << int(f.night) << ",\"traffic_lights\":" << int(f.traffic_lights)
        << ",\"shelter\":" << int(f.shelter) << ",\"flash\":" << int(f.flash) << ",\"thunder\":" << int(f.thunder)
        << ",\"wiping\":" << int(f.wiping) << ",\"swipe\":" << int(f.swipe) << ",\"wiper_ppm\":" << q(f.wiper)
        << ",\"glass_ppm\":" << q(f.glass) << ",\"elevation_ppm\":" << q(f.elevation)
        << ",\"overcast_ppm\":" << q(f.overcast) << ",\"rain_ppm\":" << q(f.rain)
        << ",\"wet_ppm\":" << q(f.wet) << ",\"reflection_ppm\":" << q(f.reflection)
        << ",\"wind_ppm\":" << q(f.wind) << ",\"scroll_ppm\":" << q(f.cloud_scroll)
        << ",\"fog_mm\":[" << std::llround(1000*f.fog.near_m) << ',' << std::llround(1000*f.fog.far_m)
        << "],\"plane_ppm\":" << q(f.fog.plane);
    auto rgb=[&](const char* name,const model::Rgb& c) {
        out << ",\"" << name << "\":[" << q(c[0]) << ',' << q(c[1]) << ',' << q(c[2]) << ']';
    };
    rgb("sky",f.color.sky); rgb("env",f.color.environment); rgb("ambient",f.color.ambient);
    rgb("fog",f.color.fog); rgb("sun",f.color.sun); rgb("moon",f.color.moon); rgb("cloud",f.color.cloud);
    out << '}';
}
} // namespace sky_io
