#include <reht2/session/circuit.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::session {
using namespace model;
namespace {
Location xyz(const TruckPose& p) { return {p.x,p.y,p.z}; }
double heading(const Location& a,const Location& b) { return std::atan2(b[1]-a[1],b[0]-a[0]); }
constexpr double full=6.283185307179586;
constexpr std::uint32_t magic=0x52544852u; // RHTR
} // namespace

const CircuitGame::Guide& CircuitGame::at(int i) const noexcept {
    const auto n=static_cast<int>(guide_.size());
    return guide_[static_cast<std::size_t>((i%n+n)%n)];
}

CircuitGame::CircuitGame(Circuit track):track_(std::move(track)) {
    const auto& route=track_.lap;
    if (route.marks.size()<3 || route.length()<20000 || route.length()>100000000 ||
        !surface_.build(track_) || !fences_.build(track_.walls)) return;
    const auto n=static_cast<int>(route.length()/1000);
    spacing_=route.length()*.001/n;
    guide_.resize(static_cast<std::size_t>(n));
    for (int i=0;i<n;++i)
        guide_[static_cast<std::size_t>(i)].p=sim::locate(route,static_cast<std::uint32_t>(std::llround(i*spacing_*1000)));
    auto& finish=common_;
    finish.centre=guide_.front().p;
    const auto angle=heading(finish.centre,guide_[1].p);
    finish.nx=std::cos(angle); finish.ny=std::sin(angle);
    finish.offset=-(finish.nx*finish.centre[0]+finish.ny*finish.centre[1]);
    finish.left=finish.right=25.;
    // A speed budget for the driver. This never changes the actual position,
    // wheel angle, speed or braking ability of a vehicle.
    for (int i=0;i<n;++i) {
        const auto& p=at(i).p;
        const double turn=std::remainder(heading(p,at(i+5).p)-heading(at(i-5).p,p),full);
        guide_[static_cast<std::size_t>(i)].limit=std::sqrt(2.25*5*spacing_/std::max(.025,std::abs(turn)));
    }
    for (int i=2*n-1;i>=0;--i) {
        const auto next=at(i+1).limit;
        auto& v=guide_[static_cast<std::size_t>(i%n)].limit;
        v=std::min(v,std::sqrt(next*next+3.2*spacing_));
    }
}

bool CircuitGame::line_up(const std::vector<VehicleSpec>& vehicles,unsigned player_slot,
                          std::uint32_t seed,std::uint64_t fleet,std::uint64_t edition,std::optional<CircuitEntry> entry) {
    if (!cars_.empty() || guide_.empty() || !player_slot || player_slot>8 ||
        vehicles.empty() || vehicles.size()>8) return false;
    std::vector<CircuitCar> grid;
    unsigned next=1;
    for (const auto& spec:vehicles) {
        auto initial=sim::initial_drive(spec,{},0);
        if (!initial || spec.body==Body::none) return false;
        if (next==player_slot) ++next;
        const unsigned slot=grid.empty() ? player_slot : next++;
        const auto& start=track_.grid[slot-1];
        if (!(start.station>=0 && start.station<track_.lap.metres)) return false;
        CircuitCar c;
        c.standing={{},start.station,slot,!grid.empty()};
        c.vehicle=spec;
        c.cab=start.pose;
        c.drive=*initial;
        c.pedals=KeyPedals::for_load(spec,0,Keyboard::freight);
        grid.push_back(std::move(c));
    }
    if (entry) {
        use_=sim::VehicleUse::resume(vehicles.front(),entry->vehicle);
        if (!use_) return false;
        entry_=entry;
    }
    cars_=std::move(grid);
    seed_=seed;
    fleet_=fleet;
    edition_=edition;
    return true;
}

void CircuitGame::project(CircuitCar& c) const noexcept {
    auto& p=c.cab;
    const auto origin=static_cast<int>(c.standing.station/spacing_);
    double best=1e30,height=p.z;
    const auto segment=[&](int i) {
        const auto& a=at(i).p;
        const auto& b=at(i+1).p;
        const auto dx=b[0]-a[0],dy=b[1]-a[1],dz=b[2]-a[2];
        const auto len=dx*dx+dy*dy;
        if (len<1e-10) return;
        const auto x=p.x-a[0],y=p.y-a[1];
        const auto t=std::clamp((x*dx+y*dy)/len,0.,1.);
        const auto h=a[2]+t*dz;
        const auto gap=(x-t*dx)*(x-t*dx)+(y-t*dy)*(y-t*dy)+(p.z-h)*(p.z-h);
        if (gap>=best) return;
        height=h;
        best=gap;
        const auto length=track_.lap.length()*.001;
        auto s=(i+t)*spacing_;
        if (s<0) s+=length;
        if (s>=length) s-=length;
        c.standing.station=s;
        c.offset=(y*dx-x*dy)/std::sqrt(len);
        c.grade=std::clamp(dz*(dx*std::cos(p.yaw)+dy*std::sin(p.yaw))/len,-.4,.4);
    };
    for (int i=origin-2;i<=origin+2;++i) segment(i);
    if (best>100. && tick_%24==0)
        for (int i=0;i<static_cast<int>(guide_.size());++i) segment(i);
    const auto road=surface_.query(track_,xyz(p));
    if (road.material) p.z=road.z;
    else if (best<=100.) p.z=height;
    if (best>100.) c.grade=0.;
    c.wet+=road.material==9;
    c.works+=road.material==6;
}

CircuitInput CircuitGame::autopilot(const CircuitCar& c) const noexcept {
    const auto& p=c.cab;
    const auto v=c.drive.speed_m_s;
    const double s=c.standing.station;
    const auto i=static_cast<int>((s+5.2+.62*std::max(v,0.))/spacing_);
    const auto& a=at(i).p;
    const double direction=heading(at(i-1).p,at(i+1).p);
    const double lane=c.standing.slot%2 ? 1.65 : -1.65;
    const auto angle=std::atan2(a[1]+lane*std::cos(direction)-p.y,a[0]-lane*std::sin(direction)-p.x);
    const auto steer=std::remainder(angle-p.yaw,full)-.23*p.yaw_rate-.12*p.wheel;
    CircuitInput r;
    if (std::abs(steer)>.020) r.turn=steer>0 ? Turn::left : Turn::right;
    double target=std::min(at(static_cast<int>(s/spacing_)+2).limit,20.-.12*(c.standing.slot-1));
    for (const auto& b:cars_) {
        if (&b==&c || !b.standing.lap.active() || std::abs(lane-b.offset)>2.8) continue;
        auto gap=b.standing.station-s;
        if (gap<0) gap+=track_.lap.metres;
        if (gap>0 && gap<32.) target=std::min(target,std::max(0.,b.drive.speed_m_s+.55*(gap-10.-.35*v)));
    }
    if (v>target+.3) r.pedal=DriveKey::down;
    else if (v<target-.10) r.pedal=DriveKey::up;
    return r;
}

void CircuitGame::score(CircuitCar& c,const sim::Motion& move) {
    const auto a=xyz(move.from),b=xyz(move.to);
    auto& lap=c.standing.lap;
    const auto record=[&](sim::Marker result,unsigned value) {
        if (result!=sim::Marker::ignored) events_.push_back({tick_,c.standing.slot,result,value});
    };
    if (c.standing.computer) {
        const auto changed=sim::rival_target(track_,lap,b);
        record(changed,lap.targets);
        if (const auto t=sim::gate_crossing(common_,a,b))
            record(sim::rival_line(lap,tick_-sim::green_tick,*t),lap.targets);
    } else {
        if (sim::crossing_access(track_,a,b,true,{},tick_)==sim::CircuitAccess::withdraw) {
            lap.withdrawn=true;
            return;
        }
        for (unsigned j=0;j<track_.gates.size();++j)
            if (const auto t=sim::gate_crossing(track_.gates[j],a,b))
                record(sim::player_marker(lap,j,tick_-sim::green_tick,*t),j);
    }
}

unsigned CircuitGame::place(std::size_t i) const noexcept {
    if (i>=cars_.size()) return 0;
    unsigned result=1;
    for (const auto& c:cars_) if (sim::circuit_ahead(track_,c.standing,cars_[i].standing)) ++result;
    return result;
}

bool CircuitGame::step(std::optional<CircuitInput> player) {
    if (cars_.empty() || ended() || (player && (player->pedal<DriveKey::release ||
        player->pedal>DriveKey::down || player->turn<Turn::centre || player->turn>Turn::right))) return false;
    ++tick_;
    if ((player && player->withdraw) || tick_>=race_limit) {
        cars_[0].standing.lap.withdrawn=true;
        return true;
    }
    const auto command=player ? *player : autopilot(cars_[0]);
    const unsigned key=static_cast<unsigned>(command.pedal)+4*static_cast<unsigned>(command.turn);
    if (keys_.empty() || keys_.back().second!=key) keys_.emplace_back(0,key);
    ++keys_.back().first;
    if (tick_<=sim::green_tick) return true;
    std::array<sim::Motion,8> moves{};
    // Decide from the previous grid, then integrate and solve contacts. Rank
    // only after every truck has received its crossing time for this step.
    std::array<CircuitInput,8> actions{command};
    for (std::size_t i=1;i<cars_.size();++i)
        if (cars_[i].standing.lap.active()) actions[i]=autopilot(cars_[i]);
    for (std::size_t i=0;i<cars_.size();++i) {
        auto& c=cars_[i];
        if (!c.standing.lap.active()) continue;
        const double prior=c.drive.position_m;
        const auto service=i==0 && use_.has_value();
        const auto stalled=service && use_->empty();
        auto pedal=c.pedals.step(stalled && actions[i].pedal!=DriveKey::down ? DriveKey::release :
                                 actions[i].pedal,c.drive.speed_m_s);
        if (stalled) pedal.selector=Selector::neutral;
        auto pose=c.cab;
        if (!sim::step_loaded(c.vehicle,{},pedal,service ? use_->load(c.grade) : sim::RoadLoad{c.grade},c.drive) ||
            !sim::steer(pose,actions[i].turn,c.drive.position_m-prior)) return false;
        if (service) {
            c.drive.rpm=sim::tachometer(c.vehicle,c.drive,pedal);
            if (!use_->step(c.drive,pedal,c.drive.position_m-prior,c.pedals.brake_pressure())) return false;
            if (use_->empty()) c.drive.rpm=0;
        }
        moves[i]={c.cab,pose,c.vehicle.mass_kg,c.drive.speed_m_s,c.vehicle.body};
        if (fences_.resolve(moves[i])) ++c.contacts;
        for (std::size_t j=0;j<i;++j)
            if (cars_[j].standing.lap.active() && sim::collide(moves[j],moves[i])) {
                ++cars_[j].contacts;
                ++c.contacts;
            }
    }
    for (std::size_t i=0;i<cars_.size();++i) {
        auto& c=cars_[i];
        if (!c.standing.lap.active()) continue;
        c.cab=moves[i].to;
        c.drive.speed_m_s=moves[i].speed;
        project(c);
        moves[i].to=c.cab;
        score(c,moves[i]);
    }
    if (cars_[0].standing.lap.finish) return prize_.award(cars_[0].standing.lap,place(0),static_cast<unsigned>(cars_.size()),tick_,seed_,entry_ ? entry_->streak : 0);
    return true;
}

std::uint32_t CircuitGame::starting_key() const {
    if (!entry_) return 0;
    const auto& c=entry_->vehicle;
    detail::Writer w;
    w.u64(entry_->time); w.u64(static_cast<std::uint64_t>(entry_->cash)); w.u32(entry_->streak);
    w.u32(c.slot); w.u32(c.equipment.flags()); w.u32(c.fuel_ppb); w.u32(c.brakes_ppb);
    w.u32(c.tyres_ppb); w.u32(c.heat_ppb); w.u64(c.odometer_mm);
    if (c.extended()) {
        if (c.has_damage_state()) {
            w.u32(c.engine_ppb); w.u32(c.charges_used);
            w.u32(static_cast<std::uint32_t>(c.fire)); w.u32(c.fire_ticks);
        }
        w.u32(c.equipment.extras);
        for (auto v:c.damage_ppb) w.u32(v);
    }
    return detail::checksum({w.bytes.data(),w.bytes.size()});
}

std::vector<std::uint8_t> CircuitGame::save() const {
    if (cars_.empty() || ended()) return {};
    detail::Writer w;
    w.u32(magic); w.u32(1); w.u64(track_.key); w.u64(fleet_); w.u64(edition_);
    w.u32(seed_); w.u32(starting_key()); w.u32(cars_[0].standing.slot);
    w.u32(static_cast<std::uint32_t>(cars_.size()));
    for (const auto& c:cars_) w.u32(c.vehicle.slot);
    w.u32(static_cast<std::uint32_t>(keys_.size()));
    for (const auto& k:keys_) { w.u32(k.first); w.u32(k.second); }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

bool valid_circuit_file(base::ByteView bytes) {
    if (!bytes.data || bytes.size<60 || bytes.size>circuit_save_limit) return false;
    base::Reader r(bytes);
    if (r.u32_le()!=magic || r.u32_le()!=1u || !r.bytes(32)) return false;
    const auto slot=*r.u32_le(),n=*r.u32_le();
    if (!slot || slot>8 || !n || n>8 || !r.bytes(n*4) || r.remaining()<8) return false;
    const auto count=*r.u32_le();
    if (count>=race_limit || r.remaining()!=8*count+4) return false;
    unsigned total=0,last=12;
    for (unsigned i=0;i<count;++i) {
        const auto ticks=*r.u32_le(),cmd=*r.u32_le();
        if (!ticks || ticks>=race_limit-total || cmd>=12 || cmd==last) return false;
        last=cmd;
        total+=ticks;
    }
    return r.u32_le()==detail::checksum({bytes.data,bytes.size-4});
}

bool CircuitGame::resume(base::ByteView bytes) {
    if (tick_ || cars_.empty() || !valid_circuit_file(bytes)) return false;
    base::Reader r(bytes);
    if (!r.bytes(8) || r.u64_le()!=track_.key || r.u64_le()!=fleet_ || r.u64_le()!=edition_ ||
        r.u32_le()!=seed_ || r.u32_le()!=starting_key() || r.u32_le()!=cars_[0].standing.slot || r.u32_le()!=cars_.size()) return false;
    for (const auto& c:cars_) if (r.u32_le()!=c.vehicle.slot) return false;
    CircuitGame replay=*this;
    const auto n=*r.u32_le();
    for (unsigned j=0;j<n;++j) {
        const auto ticks=*r.u32_le(),cmd=*r.u32_le();
        const CircuitInput command{static_cast<DriveKey>(cmd%4),static_cast<Turn>(cmd/4)};
        for (unsigned i=0;i<ticks;++i) if (!replay.step(command) || replay.ended()) return false;
    }
    *this=std::move(replay);
    return true;
}

} // namespace reht2::session
