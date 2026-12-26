#include <reht2/sim/circuit.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
using namespace model;

std::optional<RaceInvitation> RaceInvitation::make(std::uint64_t now,double camera_m,
                                                  double cost_m,unsigned ready,unsigned needed) {
    if (!(camera_m>=700. && std::isfinite(camera_m) && cost_m>=0. && std::isfinite(cost_m)) ||
        !needed || needed>8 || ready<needed || ready>8) return {};
    const auto minutes=static_cast<unsigned>(std::min(cost_m,36600.)/600.);
    const auto delay=minutes*60*hz;
    if (now>std::numeric_limits<std::uint64_t>::max()-delay) return {};
    return RaceInvitation{now,now+delay};
}

StartLamp start_lamp(std::uint32_t tick) noexcept {
    if (tick>=green_tick) return tick<=green_tick+5*hz ? StartLamp::green : StartLamp::off;
    // floor(3*t + .01), without accumulating floating-point seconds.
    const auto phase=(300*tick+hz)/(100*hz);
    return phase<9 && phase%3==2 ? StartLamp::amber : StartLamp::dark;
}

std::optional<double> gate_crossing(const CircuitGate& gate,const Location& a,const Location& b) noexcept {
    const auto u=gate.side(a),v=gate.side(b);
    if (!(u<0 && v>=0)) return {};
    const auto t=u/(u-v);
    const auto x=a[0]+t*(b[0]-a[0])-gate.centre[0],y=a[1]+t*(b[1]-a[1])-gate.centre[1];
    const auto lateral=y*gate.nx-x*gate.ny;
    if (!(lateral>=-gate.right && lateral<=gate.left &&
          std::abs(a[2]+t*(b[2]-a[2])-gate.centre[2])<=4.)) return {};
    return t;
}

CircuitAccess crossing_access(const Circuit& track,const Location& a,const Location& b,bool racing,
                              std::optional<RaceInvitation> invite,std::uint64_t now) noexcept {
    const auto& gate=track.entrance;
    if (racing) return gate_crossing(gate,b,a) ? CircuitAccess::withdraw : CircuitAccess::none;
    if (!gate_crossing(gate,a,b)) return CircuitAccess::none;
    if (!invite || now<invite->announced) return CircuitAccess::waiting;
    return invite->enter(now) ? CircuitAccess::enter : CircuitAccess::late;
}

namespace {
Marker complete(LapState& state,std::uint32_t elapsed,double at) noexcept {
    state.splits[state.laps++]=elapsed;
    if (state.laps<3) return Marker::lap;
    state.finish=elapsed;
    state.fraction=at;
    return Marker::finish;
}
bool timely(const LapState& s,std::uint32_t tick,double at) noexcept {
    return s.active() && s.laps<3 && tick && (!s.laps || tick>s.splits[s.laps-1]) && at>=0 && at<=1;
}
} // namespace

Marker player_marker(LapState& s,unsigned value,std::uint32_t elapsed,double fraction) noexcept {
    if (value>4 || !timely(s,elapsed,fraction)) return Marker::ignored;
    if (value!=s.expected) {
        if (value==2 && s.expected==1) { ++s.warnings; return Marker::missed; }
        return Marker::ignored;
    }
    s.expected=(value+1)%5;
    return value==4 ? complete(s,elapsed,fraction) : Marker::checkpoint;
}

Marker rival_target(const Circuit& track,LapState& s,const Location& p) noexcept {
    if (!s.active() || s.targets>=9) return Marker::ignored;
    const auto& goal=track.nodes[s.targets%3];
    const auto x=p[0]-goal[0],y=p[1]-goal[1],z=p[2]-goal[2];
    if (!(x*x+y*y+z*z<10000.)) return Marker::ignored;
    ++s.targets;
    return Marker::checkpoint;
}

Marker rival_line(LapState& s,std::uint32_t elapsed,double fraction) noexcept {
    if (!timely(s,elapsed,fraction) || s.targets!=3*(s.laps+1)) return Marker::ignored;
    return complete(s,elapsed,fraction);
}

bool circuit_ahead(const Circuit& track,const RaceStanding& a,const RaceStanding& b) noexcept {
    const auto& x=a.lap;
    const auto& y=b.lap;
    if (x.withdrawn!=y.withdrawn) return y.withdrawn;
    if (x.finish || y.finish) {
        if (!x.finish || !y.finish) return x.finish!=0;
        if (x.finish!=y.finish) return x.finish<y.finish;
        if (x.fraction!=y.fraction) return x.fraction<y.fraction;
    } else {
        const auto progress=[&](const RaceStanding& car) {
            const auto& s=car.lap;
            // Hold progress at a missed gate. A player already past the
            // common node, but short of event 4, is still on the same lap.
            const auto length=track.lap.metres;
            auto at=car.station;
            if (s.expected==4 && at<track.gates[0].station) at+=length;
            if (s.expected==0 && !car.computer && at>track.node_m[2]) at-=length;
            if (!car.computer && s.expected<4) at=std::min(at,track.gates[s.expected].station);
            return length*s.laps+at;
        };
        const auto pa=progress(a),pb=progress(b);
        if (pa!=pb) return pa>pb;
    }
    return a.slot<b.slot;
}

bool CircuitPrize::award(const LapState& s,unsigned place,unsigned entrants,std::uint64_t now,std::uint32_t seed,unsigned previous) {
    if (settled || !s.finish || s.laps!=3 || s.withdrawn || !place || place>entrants || entrants>8) return false;
    if (place==1 && entrants>1) {
        const auto term=delivery_term(seed);
        if (now>std::numeric_limits<std::uint64_t>::max()-term || previous>=win_limit) return false;
        streak=previous+1;
        const unsigned grants=victory_grants(streak);
        for (unsigned j=0;j<grants;++j) if (!licences.grant(now,now+term)) return false;
        amount_micro=5000000000LL;
    }
    settled=true;
    return true;
}

bool TrackSurface::build(const Circuit& track) {
    cells_.clear();
    std::size_t count=0;
    for (std::size_t i=0;i<track.surface.size();++i) {
        const auto& f=track.surface[i].points;
        auto low=f[0],high=f[0];
        for (const auto& p:f) for (unsigned j=0;j<3;++j) {
            if (!(std::abs(p[j])<1e7)) return false;
            low[j]=std::min(low[j],p[j]); high[j]=std::max(high[j],p[j]);
        }
        const auto tile=[](double x){return static_cast<int>(std::floor(x/16.));};
        for (int x=tile(low[0]);x<=tile(high[0]);++x) for (int y=tile(low[1]);y<=tile(high[1]);++y) {
            if (++count>500000) return false;
            cells_[{x,y}].push_back(i);
        }
    }
    return !cells_.empty();
}

TrackSample TrackSurface::query(const Circuit& track,const Location& p) const noexcept {
    if (!(std::abs(p[0])<1e7 && std::abs(p[1])<1e7 && std::abs(p[2])<1e7)) return {};
    const auto at=cells_.find({static_cast<int>(std::floor(p[0]/16.)),static_cast<int>(std::floor(p[1]/16.))});
    TrackSample best{0,p[2]};
    if (at==cells_.end()) return best;
    double distance=4.;
    for (const auto i:at->second) {
        if (i>=track.surface.size()) continue;
        const auto& face=track.surface[i];
        const auto& a=face.points[0];
        const auto& b=face.points[1];
        const auto& c=face.points[2];
        const auto x=b[0]-a[0],y=b[1]-a[1],u=c[0]-a[0],v=c[1]-a[1],det=x*v-y*u;
        if (std::abs(det)<1e-8) continue;
        const double s=((p[0]-a[0])*v-(p[1]-a[1])*u)/det;
        const double t=((p[1]-a[1])*x-(p[0]-a[0])*y)/det;
        if (s<0 || t<0 || s+t>1) continue;
        const auto z=a[2]+s*(b[2]-a[2])+t*(c[2]-a[2]);
        const auto gap=std::abs(z-p[2]);
        if (gap<distance) { best={face.material,z}; distance=gap; }
    }
    return best;
}

} // namespace reht2::sim
