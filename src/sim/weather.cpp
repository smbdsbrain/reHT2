#include <reht2/sim/weather.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double tau=6.2831852;
constexpr unsigned wet_limit=3600,glass_limit=10000,travel=80,fade=120;
constexpr std::uint64_t ticks_limit=1000000000000ull;
double unit(double x) noexcept { return std::clamp(x,0.,1.); }
double mix(double a,double b,double t) noexcept { return a+(b-a)*t; }
Rgb mix(const Rgb& a,const Rgb& b,double t) noexcept {
    return {mix(a[0],b[0],t),mix(a[1],b[1],t),mix(a[2],b[2],t)};
}
SkyColors mix(const SkyColors& a,const SkyColors& b,double t) noexcept {
    return {mix(a.fog,b.fog,t),mix(a.sun,b.sun,t),mix(a.sky,b.sky,t),mix(a.cloud,b.cloud,t),
            mix(a.ambient,b.ambient,t),mix(a.environment,b.environment,t),mix(a.moon,b.moon,t)};
}
SkyRange mix(const SkyRange& a,const SkyRange& b,double t) noexcept {
    return {mix(a.near_m,b.near_m,t),mix(a.far_m,b.far_m,t),mix(a.plane,b.plane,t)};
}
struct Palette {
    SkyColors color;
    SkyRange fog;
};
Palette blend(const Palette& a,const Palette& b,double t) noexcept {
    return {mix(a.color,b.color,t),mix(a.fog,b.fog,t)};
}
Palette palette(const ClimateZone& z,double time,double elevation,double cloud) noexcept {
    const auto color=[&](unsigned sky) {
        const auto& c=z.color[sky];
        return mix(c[time<=.5 ? 1 : 3],c[elevation<0 ? 0 : 2],unit(std::abs(elevation)*5.));
    };
    const auto distance=[&](unsigned sky) {
        return mix(z.range[sky][0],z.range[sky][1],1.-std::abs(2.*time-1.));
    };
    return {mix(color(0),color(1),cloud),mix(distance(0),distance(1),cloud)};
}
double rotation(std::uint64_t ticks,unsigned period) noexcept {
    const auto scale=std::uint64_t(period)*120;
    return tau*(static_cast<double>((ticks*1000)%scale)/static_cast<double>(scale));
}
} // namespace

bool WeatherState::valid() const noexcept {
    return options.zone<=8 && options.days<=100 && options.fair<=100 && options.start_seconds<86400 &&
        options.period_ms>=3600 && options.period_ms<=86400000 && tick<ticks_limit &&
        solar<86400ull*day_ticks() && day<1000000000 && transition<=fade && previous<=8 &&
        (transition!=0)==(previous!=0) && water<=wet_limit && glass<=glass_limit && stroke<2*travel &&
        flash<=18 && delay<=600 && lights<=Beam::high;
}

std::optional<Weather> Weather::create(const Climate& data,std::uint64_t elapsed) {
    WeatherState s;
    s.options=data.settings;
    if (!s.valid() || elapsed>=ticks_limit) return {};
    s.tick=elapsed;
    const auto ticks=s.day_ticks();
    const auto total=s.options.start_seconds*std::uint64_t(ticks)+elapsed*86400;
    s.solar=total%(86400ull*ticks);
    s.day=static_cast<unsigned>(total/(86400ull*ticks));
    auto result=resume(data,s);
    if (result && elapsed) {
        // A newly attached editor or career view has no preceding windshield.
        // Recover the last 30 seconds of rain, sufficient for a fully dry road.
        const auto from=elapsed>wet_limit ? elapsed-wet_limit : 0;
        auto& next=*result;
        auto& state=next.state_;
        const auto start=total-(elapsed-from)*86400;
        state.solar=start%(86400ull*ticks);
        state.day=static_cast<unsigned>(start/(86400ull*ticks));
        state.tick=from;
        next.sample();
        for (auto i=from;i<elapsed;++i) next.step(0.);
    }
    return result;
}

std::optional<Weather> Weather::resume(const Climate& data,const WeatherState& s) {
    if (!s.valid()) return {};
    Weather w(data);
    w.state_=s;
    w.sample();
    return w;
}

void Weather::sample() noexcept {
    const auto& s=state_;
    auto& out=frame_;
    out.tick=s.tick;
    out.second=static_cast<unsigned>(s.solar/s.day_ticks());
    out.day=s.day;
    const auto hour=static_cast<double>(s.solar)/(s.day_ticks()*3600.);
    const auto phase=(hour+(hour<2 ? 22. : -2.))/24.;
    out.elevation=.5+std::sin(phase*tau-tau*.25);
    out.night=out.elevation<0.;
    const auto fair=s.options.fair*.01;
    const auto angle=rotation(s.tick,s.options.period_ms)+fair*(tau*.25);
    const auto beat=tau*std::fmod(static_cast<double>(s.tick)*10000./(s.options.period_ms*120.*57.),1.);
    const auto width=std::min(fair,1.-fair)*(1.+.3*std::sin(beat));
    const auto wave=[&](double bias){return unit(1.-fair+width*std::sin(angle-tau*.25-bias));};
    const auto level=wave(0);
    out.overcast=unit(2.*level-1.);
    const auto i=s.options.zone ? s.options.zone-1 : (s.day+(hour<2 ? 3u : 0u))%4;
    const auto& zones=data_->zones;
    auto p=palette(zones[i],phase,out.elevation,out.overcast);
    if (!s.options.zone && phase<.05)
        p=blend(palette(zones[(i+3)%4],phase,out.elevation,out.overcast),p,phase*20.);
    if (s.transition)
        p=blend(p,palette(zones[s.previous-1],phase,out.elevation,out.overcast),s.transition/double(fade));
    const auto active=s.transition>6 ? s.previous-1 : i;
    const auto& z=zones[active];
    out.zone=active+1;
    out.shelter=!z.rain;
    out.color=p.color;
    out.fog=p.fog;
    if (!z.sun) out.color.sun={};
    out.rain=z.rain && level>.7 ? unit((level-.7)/.3) : 0.;
    out.wet=z.rain ? s.water/double(wet_limit) : 0.;
    const auto bias=std::clamp(std::fmod(angle,tau)-tau*.25,0.,tau*.125);
    out.reflection=z.rain ? std::sqrt(unit((wave(bias)-.7)/.3)) : 0.;
    out.wind=z.rain ? .35*std::cos(angle)+.5*std::sin(beat) : 0.;
    out.cloud_scroll=static_cast<double>(s.tick%28800)/28800.;
    out.flash=z.thunder && s.flash && (s.flash>=14 || (s.flash>=3 && s.flash<=7));
    if (out.flash) out.color.environment={.9,1.,1.};
    out.thunder=s.thunder;
    out.swipe=s.swipe;
    out.wiping=s.wiping;
    out.wiper=std::min(s.stroke,2*travel-s.stroke)/double(travel);
    out.glass=s.glass/double(glass_limit);
    out.lights=s.lights;
    out.traffic_lights=out.night || out.shelter || level>.7;
}

bool Weather::command(SkyCommand c) noexcept {
    auto& s=state_;
    const auto v=c.value;
    if (c.action>=SkyAction::wiper && c.action!=SkyAction::lightning && v) return false;
    switch (c.action) {
        case SkyAction::days: {
            if (v>100) return false;
            const auto prior=s.day_ticks();
            s.options.days=v;
            s.solar=s.solar*s.day_ticks()/prior;
            break;
        }
        case SkyAction::fair:
            if (v>100) return false;
            s.options.fair=v;
            break;
        case SkyAction::zone:
            if (v>8) return false;
            if (s.options.zone==v) return true;
            s.previous=frame_.zone;
            s.transition=fade;
            s.options.zone=v;
            break;
        case SkyAction::wiper: s.wiping=!s.wiping; break;
        case SkyAction::low: s.lights=s.lights==Beam::low ? Beam::off : Beam::low; break;
        case SkyAction::high: s.lights=s.lights==Beam::high ? Beam::low : Beam::high; break;
        case SkyAction::off: s.lights=Beam::off; break;
        case SkyAction::lightning:
            if (!data_->zones[frame_.zone-1].thunder || frame_.overcast<.6 || v>1700 || s.delay) return false;
            s.flash=18;
            s.delay=std::max(1u,(v*120+339)/340);
            break;
        default: return false;
    }
    sample();
    return true;
}

void Weather::step(double speed) noexcept {
    auto& s=state_;
    if (s.tick+1>=ticks_limit || !std::isfinite(speed)) return;
    ++s.tick;
    s.solar+=86400;
    const auto day=86400ull*s.day_ticks();
    if (s.solar>=day) { ++s.day; s.solar-=day; }
    if (s.transition && !--s.transition) s.previous=0;
    if (s.flash) --s.flash;
    s.thunder=s.delay && !--s.delay;
    s.swipe=(s.wiping && !s.stroke) || s.stroke==travel;
    if (s.wiping || s.stroke) s.stroke=(s.stroke+1)%(travel*2);
    sample();
    // Two physical reservoirs. The sheltered camera never clears the
    // exposed road or a windscreen which has not yet finished drying.
    if (frame_.rain>0.) {
        const auto intensity=static_cast<unsigned>(std::ceil(6*frame_.rain));
        s.water=std::min(wet_limit,s.water+intensity);
        s.glass=std::min(glass_limit,s.glass+intensity*(3u+static_cast<unsigned>(std::min(80.,std::abs(speed)))/5u));
    } else if (s.water && !frame_.shelter) --s.water;
    if (s.glass && !frame_.rain && !(s.tick%5)) s.glass=s.glass>12 ? s.glass-12 : 0;
    if (s.stroke) s.glass=s.glass>100 ? s.glass-100 : 0;
    frame_.wet=frame_.shelter ? 0. : s.water/double(wet_limit);
    frame_.glass=s.glass/double(glass_limit);
    if (s.tick%2160==120 && frame_.overcast>=.6 && !s.delay)
        command({SkyAction::lightning,170u+static_cast<unsigned>((s.tick/2160*137)%850)});
}
} // namespace reht2::sim
