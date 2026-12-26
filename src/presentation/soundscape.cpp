#include <reht2/presentation/soundscape.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
using model::Cue;
double unit(double v) noexcept { return std::clamp(v,0.,1.); }
std::int16_t clip(double n) noexcept {
    return static_cast<std::int16_t>(std::clamp(n,-32768.,32767.));
}
bool better(const Emitter& a,const Emitter& b) noexcept {
    if (a.priority!=b.priority) return a.priority>b.priority;
    if (a.gain!=b.gain) return a.gain>b.gain;
    if (a.id!=b.id) return a.id<b.id;
    return a.cue<b.cue;
}
double kerb(const model::TripState& a,const model::TripState& b) noexcept {
    double left=0,right=0;
    for (unsigned i=0;i<4;++i) {
        const auto& w=a.wheels[i];
        const auto& v=b.wheels[i];
        if (!w.contact || !v.contact) continue;
        auto& rise=i%2==0 ? left : right;
        rise=std::max(rise,std::abs(v.height-w.height));
    }
    const auto delta=right-left;
    return std::abs(delta)>.035 ? delta : 0.;
}
}

bool WheelPulse::step(const model::TripState& a,const model::TripState& b,
                      double impact,double side,unsigned level) noexcept {
    if (!level) { *this={}; return false; }
    if (ticks && !--ticks) force=0;
    const double bump=kerb(a,b);
    const double drop=(b.events&model::landed) ? std::abs(a.vz) : 0.;
    const double speed=(b.events&model::impact) ? std::abs(a.drive.speed_m_s-b.drive.speed_m_s) : 0.;
    const auto hit=std::max({impact,speed,drop});
    if (hit<.45 && !bump) return false;
    double amplitude=unit(std::max(std::abs(bump)*4.,hit/13.));
    const auto direction=hit<.45 ? bump : side!=0 ? -side : b.steering>0 ? -1. : 1.;
    const int next=int(std::lround(amplitude*std::min(level,100u)*10.))*(direction<0 ? -1 : 1);
    if (!next || (ticks && std::abs(force)>std::abs(next))) return false;
    ticks=hit>=.45 ? 6+unsigned(18*amplitude) : 5;
    force=next;
    return true;
}

void SoundFrame::hit(double severity,double pan) noexcept {
    if (!(severity>0 && std::isfinite(severity) && std::isfinite(pan))) return;
    ++contacts;
    if (severity>impact) {
        impact=severity;
        side=std::clamp(pan,-1.,1.);
    }
}
void SoundFrame::listen(const model::TripState& s,Cue cue,std::uint32_t id,
                        model::RoadPoint p,double speed,double yaw) noexcept {
    const bool engine=cue==Cue::pass, siren=cue==Cue::siren, rotor=cue==Cue::rotor;
    if (!id || (!engine && !siren && !rotor && cue!=Cue::light) || (rotor && shelter)) return;
    const double range=rotor ? 200. : siren ? 125. : engine ? 55. : 15.;
    const double x=p.x-s.x,y=p.y-s.y,z=p.z-s.z;
    const double d=std::sqrt(x*x+y*y+z*z);
    if (!(d<range && std::isfinite(speed) && std::isfinite(yaw))) return;
    const auto norm=std::max(1.,d);
    const double pan=std::clamp((x*std::sin(s.yaw+look)-y*std::cos(s.yaw+look))/norm,-1.,1.);
    const double relative=((speed*std::cos(yaw)-s.drive.speed_m_s*std::cos(s.yaw))*x+
                           (speed*std::sin(yaw)-s.drive.speed_m_s*std::sin(s.yaw))*y)/norm;
    const auto pitch=343./(343.+std::clamp(relative,-80.,80.));
    const auto gain=(1.-d/range)/(1.+d/(engine ? 10. : 40.))*(engine ? .3 : .63)*(cabin ? .55 : 1.);
    const Emitter e{id,cue,gain,pan,pitch*(engine ? .8+unit(std::abs(speed)/34.) : 1.),
                    siren ? 3u : rotor ? 2u : engine ? 0u : 1u};
    unsigned pos=0;
    for (unsigned i=0;i<count;++i) if (nearby[i].cue==cue && nearby[i].id==id) return;
    while (pos<count && better(nearby[pos],e)) ++pos;
    if (pos>=nearby.size()) return;
    if (count<nearby.size()) ++count;
    for (unsigned i=count-1;i>pos;--i) nearby[i]=nearby[i-1];
    nearby[pos]=e;
}

void Soundscape::reset() noexcept {
    local_={}; distant_={}; reflections_={};
    last_=write_=quiet_=0; burnt_=reflecting_=false;
}
void Soundscape::loop(Cue c,double gain,double pitch) noexcept {
    auto& v=channel(c);
    if (gain<=0) { v={}; return; }
    if (v.cue!=c) ++log_.starts[model::index(c)];
    v={v.phase,0,c,gain,0,pitch,true};
}
void Soundscape::once(Cue c,double gain,double pan) noexcept {
    channel(c)={0,0,c,gain,pan,1.,false};
    ++log_.starts[model::index(c)];
}

Stereo Soundscape::mix(const model::RoadBank& bank,const SoundFrame& frame,const model::VehicleSpec& spec,
                       const model::TripState& a,const model::TripState& b,const model::TripInput& input,
                       const PcmBlock& weather,Console& console) noexcept {
    Stereo result{};
    if (!frame.clock || frame.clock<=last_ || console.open()) return result;
    last_=frame.clock;
    ++log_.frames;
    const double speed=std::abs(b.drive.speed_m_s);
    const bool engine=!b.drive.ignition_off && frame.fire!=model::Fire::burnt;
    const bool car=spec.body==model::Body::car;
    const auto rev=unit(b.drive.rpm/std::max(600.,60.*spec.peak_rev_s));
    const auto pitch=.69+rev*1.52;
    const auto load=engine ? unit(.75*input.pedals.throttle/1000.+.25*rev) : 0.;
    const auto volume=engine ? (frame.cabin ? .4 : .54) : 0.;
    loop(Cue::idle,car ? 0. : volume*(1.-load),pitch);
    loop(Cue::car_idle,car ? volume*(1.-load) : 0.,pitch);
    loop(Cue::power,car ? 0. : volume*load,pitch);
    loop(Cue::car_power,car ? volume*load : 0.,pitch);
    if (engine && a.drive.ignition_off) {
        channel(Cue::stop)={};
        once(Cue::start,.62);
    }
    if (!engine && !a.drive.ignition_off && b.drive.ignition_off) {
        channel(Cue::start)={};
        once(Cue::stop,.49);
    }
    if (engine && (b.events&model::shifted)) once(Cue::shift,.44);
    const bool supported=frame.measured ? frame.supported : b.contacts!=0;
    const auto roll=supported ? unit(speed/14.) : 0.;
    const bool dirt=frame.measured ? frame.loose : b.surface>1;
    const auto grip=unit((double(input.pedals.brake)-500.)/500.);
    const auto slide=unit(std::abs(b.steering)*speed/9.-.6);
    const auto spin=speed<3. && b.drive.gear!=1 && engine && (dirt || frame.wet>.35) ?
        unit((double(input.pedals.throttle)-800.)/200.) : 0.;
    const auto loss=frame.measured ? std::max(slide,frame.spinning || frame.locked ? 1. : 0.) :
        std::max({spin,slide,grip*unit((speed-2.)/6.)});
    loop(Cue::gravel,dirt ? .32*roll : .055*roll,.55+speed/32.);
    loop(Cue::skid,supported ? loss*(dirt ? .21 : .52) : 0.,.9+roll*.25);
    loop(Cue::brake,supported && b.braking ? roll*grip*.36 : 0.);
    if (std::abs(kerb(a,b))>0 && channel(Cue::bump).cue==Cue::count) once(Cue::bump,.24);
    if (frame.contacts>1) log_.overlaps+=frame.contacts-1;
    if (frame.impact>0 || (b.events&model::impact)) {
        const auto strength=std::max(frame.impact,std::abs(a.drive.speed_m_s-b.drive.speed_m_s));
        const auto c=strength>=7. ? Cue::crash : Cue::strike;
        if (!quiet_ || (c==Cue::crash && channel(c).cue==Cue::count)) {
            once(c,.12+.66*unit(strength/14.),frame.side);
            quiet_=7;
        } else ++log_.skipped;
    }
    if (quiet_) --quiet_;
    if ((b.events&model::landed) && std::abs(a.vz)>.35) once(Cue::land,.15+.55*unit(std::abs(a.vz)/9.));
    loop(Cue::fire,frame.fire==model::Fire::burning ? .47 : 0.);
    if (frame.fire==model::Fire::burnt && !burnt_) once(Cue::explode,.86);
    burnt_=frame.fire==model::Fire::burnt;
    loop(Cue::water,frame.shelter ? 0. : unit(frame.water)*(frame.cabin ? .09 : .21)*(frame.night ? .82 : 1.));
    const auto horn=frame.horn;
    loop(Cue::light,horn.sound==model::Horn::light ? .66*horn.volume : 0.);
    loop(Cue::horn,horn.sound==model::Horn::heavy ? .66*horn.volume : 0.);
    loop(Cue::upgraded,horn.sound==model::Horn::enhanced ? .72*horn.volume : 0.);
    if (frame.shot) once(Cue::shot,.59,frame.bearing);
    if (frame.bullet) once(Cue::bullet,.72,frame.bearing);
    if (frame.pager) once(Cue::pager,.65);
    if (frame.photo) once(Cue::photo,.64);
    if (frame.detector) once(Cue::detector,.55);
    if (frame.fill) once(Cue::fill,.44);
    if (frame.repair) once(Cue::repair,.44);
    if (frame.reply>=Cue::driver && frame.reply<=Cue::rival) {
        for (auto c:{Cue::driver,Cue::police,Cue::mafia,Cue::rival}) channel(c)={};
        once(frame.reply,.75);
    }
    bool voice=false;
    for (auto c:{Cue::driver,Cue::police,Cue::mafia,Cue::rival}) voice|=channel(c).cue==c;
    const bool priority=voice || channel(Cue::pager).cue==Cue::pager;
    if (priority) ++log_.ducked;
    const auto old=distant_;
    distant_={};
    if (frame.count) ++log_.spatial;
    for (unsigned i=0;i<frame.count && i<distant_.size();++i) {
        const auto& e=frame.nearby[i];
        if (e.cue>=Cue::count) continue;
        auto it=std::find_if(old.begin(),old.end(),[&](const auto& v){return e.id==v.id && e.cue==v.cue;});
        if (it==old.end()) ++log_.starts[model::index(e.cue)];
        distant_[i]={it==old.end() ? 0 : it->phase,e.id,e.cue,e.gain,e.pan,e.pitch,true};
    }
    // Phases are in 1/(24000*1024) of a source sample. Only live voices
    // enter the inner loop. All buffers are bounded, including the wet path.
    std::array<double,std::tuple_size<Stereo>::value> bus{};
    auto mix_voice=[&](Voice& v) {
        if (v.cue==Cue::count) return;
        const auto& sample=bank[model::index(v.cue)];
        if (sample.pcm.empty() || !sample.rate) { v={}; return; }
        constexpr std::uint64_t unit_phase=sample_rate*1024;
        const auto length=sample.pcm.size()*unit_phase;
        const auto step=std::uint64_t(sample.rate)*unsigned(1024*std::clamp(v.pitch,.25,4.));
        auto gain=v.gain;
        if (v.cue<=Cue::stop || v.cue==Cue::pass) gain*=console.level(Channel::engine)*.01;
        if (v.cue==Cue::skid || v.cue==Cue::brake) gain*=console.level(Channel::skid)*.01;
        if (priority && (v.cue<Cue::siren || v.cue==Cue::water)) gain*=.45;
        const auto l=gain*unit(1.-v.pan),r=gain*unit(1.+v.pan);
        for (std::size_t i=0;i<bus.size();i+=2) {
            if (v.phase>=length) {
                if (!v.loop) { v={}; return; }
                v.phase%=length;
            }
            const double n=sample.pcm[static_cast<std::size_t>(v.phase/unit_phase)];
            bus[i]+=n*l; bus[i+1]+=n*r;
            v.phase+=step;
        }
        if (!v.loop && v.phase>=length) v={};
    };
    for (auto& v:local_) mix_voice(v);
    for (auto& v:distant_) mix_voice(v);
    const auto master=console.level(Channel::master)*.01;
    const auto playback=console.level(Channel::player)*(priority ? .003 : .01);
    if (frame.shelter) ++log_.echoes;
    if (!frame.shelter && reflecting_) {
        reflections_={};
        write_=0;
    }
    reflecting_=frame.shelter;
    for (unsigned i=0;i<weather.size();++i) {
        const double centre=weather[i]+playback*console.sample();
        // Read the complete reflected pair before replacing either channel.
        const auto l=frame.shelter ? reflections_[write_+1]*.23 : 0.;
        const auto r=frame.shelter ? reflections_[write_]*.23 : 0.;
        const auto j=i*2;
        result[j]=clip((bus[j]+l+centre)*master);
        result[j+1]=clip((bus[j+1]+r+centre)*master);
        if (frame.shelter) {
            reflections_[write_]=clip(bus[j]);
            reflections_[write_+1]=clip(bus[j+1]);
            write_=(write_+2)%unsigned(reflections_.size());
        }
    }
    return result;
}
} // namespace reht2::presentation
