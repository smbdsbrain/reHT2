#include <reht2/sim/sport.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double tau=6.283185307179586;
constexpr unsigned invalid=seats;
// UTF-8 input, matching the Russian and Latin repertoire of the game.
unsigned letter(std::string_view& text) noexcept {
    auto c=static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (c>='A' && c<='Z') return c+32u;
    if ((c>='a' && c<='z') || (c>='0' && c<='9') || c=='_' || c=='-' || c==' ') return c;
    if ((c!=208 && c!=209) || text.empty()) return 0;
    const auto v=static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (v<128 || v>191) return 0;
    const auto n=(unsigned(c)-192)*64+v-128;
    if (n==1025 || n==1105) return 1105;
    if (n>=1040 && n<=1103) return n<1072 ? n+32 : n;
    return 0;
}
void notice(Entrant& e,SportEvent what) {
    if (what!=SportEvent::none && (!e.notice || e.event!=what)) {
        e.event=what;
        e.notice=hz;
    }
}
Location xyz(const TruckPose& p) { return {p.x,p.y,p.z}; }
bool ahead(const Entrant& a,const Entrant& b,Sport sport) {
    if (a.out!=b.out) return !a.out;
    if (sport==Sport::ball) return a.score>b.score;
    if (a.finish || b.finish) {
        if (!a.finish || !b.finish) return a.finish!=0;
        return a.finish+a.penalty<b.finish+b.penalty;
    }
    if (a.laps!=b.laps) return a.laps>b.laps;
    if (a.progress!=b.progress) return a.progress>b.progress;
    return a.station>b.station;
}
void reset_ball(const Arena& field,Ball& b) {
    b.x=field.centre[0]; b.y=field.centre[1];
    b.vx=b.vy=b.spin=0;
    b.owner=0;
}
void kick(const Arena& field,SportFrame& state,const std::array<double,seats>& masses) {
    auto& ball=state.ball;
    double best=0;
    unsigned owner=ball.owner;
    // Accumulate simultaneous kicks against the same incoming velocity.
    const auto vx=ball.vx,vy=ball.vy;
    for (unsigned i=0;i<seats;++i) {
        auto& car=state.cars[i];
        if (!car.active()) continue;
        const double fx=std::cos(car.pose.yaw),fy=std::sin(car.pose.yaw);
        const double tx=ball.x-car.pose.x,ty=ball.y-car.pose.y;
        const auto axis=std::clamp(tx*fx+ty*fy,-5.,.6);
        const auto dx=tx-axis*fx,dy=ty-axis*fy;
        const auto gap=std::hypot(dx,dy),reach=field.radius+1.23;
        if (gap>=reach) continue;
        const auto nx=gap<1e-8 ? fx : dx/gap,ny=gap<1e-8 ? fy : dy/gap;
        const auto along=nx*fx+ny*fy;
        const auto closing=car.speed*along+car.pose.yaw_rate*axis*(fx*ny-fy*nx)-vx*nx-vy*ny;
        ball.x+=nx*(reach-gap); ball.y+=ny*(reach-gap);
        if (closing<=0) continue;
        constexpr double mass=350.;
        const auto m=std::max(100.,masses[i]);
        const auto impulse=1.72*closing/(1./mass+along*along/m);
        ball.vx+=nx*impulse/mass; ball.vy+=ny*impulse/mass;
        car.speed-=along*impulse/m;
        if (impulse>best) { owner=car.id; best=impulse; }
        notice(car,SportEvent::kick);
    }
    ball.owner=owner;
}
} // namespace

bool racer_name(std::string_view name) noexcept {
    if (name.empty() || name.front()==' ' || name.back()==' ' || name.size()>30) return false;
    unsigned count=0;
    while (!name.empty()) if (!letter(name) || ++count>15) return false;
    return true;
}
bool same_name(std::string_view a,std::string_view b) noexcept {
    if (!racer_name(a) || !racer_name(b)) return false;
    while (!a.empty() && !b.empty()) if (letter(a)!=letter(b)) return false;
    return a.empty() && b.empty();
}
void classify(SportFrame& f) noexcept {
    for (unsigned i=0;i<seats;++i) {
        auto& c=f.cars[i];
        if (!c.id) continue;
        c.rank=1;
        for (const auto& other:f.cars)
            if (other.id && ahead(other,c,f.options.sport)) ++c.rank;
    }
}
bool roster_visible(const SportFrame& f) noexcept {
    for (const auto& c:f.cars) if (c.id &&
        (f.options.sport==Sport::ball ? c.score>1 : c.finish>10*hz)) return true;
    return false;
}

SportEvent passage(const Arena& a,Entrant& e,Progress& r,const TruckPose& before,unsigned t) {
    if (!e.active() || !t || a.sport==Sport::ball) return SportEvent::none;
    const auto p=xyz(before),q=xyz(e.pose);
    if (a.sport==Sport::trial) {
        // The network event is bounded by four BSP planes. RNOD finish is
        // a parking position beyond the timed line and must not score again.
        for (unsigned i=0;i<3;++i) {
            const auto& b=a.boxes[i];
            const auto x=(b.east+b.west)*.5;
            if ((p[0]<x)==(q[0]<x)) continue;
            const auto u=(x-p[0])/(q[0]-p[0]);
            const auto y=p[1]+u*(q[1]-p[1]);
            if (y<b.south || y>b.north) continue;
            if ((q[0]>p[0])!=(i==0)) return SportEvent::reverse;
            if (i!=e.progress) return i<e.progress ? SportEvent::none : SportEvent::miss;
            ++e.progress;
            if (i==2) { e.finish=t; return SportEvent::finish; }
            return SportEvent::gate;
        }
    } else for (unsigned i=0;i<a.track.gates.size();++i) {
        const auto& g=a.track.gates[i];
        if (gate_crossing(g,q,p)) return SportEvent::reverse;
        auto at=gate_crossing(g,p,q);
        if (!at) continue;
        if (i!=r.lap.expected) return SportEvent::miss;
        auto mark=player_marker(r.lap,i,t,*at);
        e.progress=r.lap.expected; e.laps=r.lap.laps; e.finish=r.lap.finish;
        if (mark==Marker::finish) return SportEvent::finish;
        if (mark==Marker::lap) return SportEvent::lap;
        return SportEvent::gate;
    }
    return SportEvent::none;
}

void play_ball(const Arena& field,SportFrame& state,const std::array<double,seats>& masses) {
    auto& ball=state.ball;
    if (state.stage!=Stage::playing || field.sport!=Sport::ball) return;
    if (ball.wait) {
        if (!--ball.wait) reset_ball(field,ball);
        return;
    }
    kick(field,state,masses);
    const auto speed=std::hypot(ball.vx,ball.vy);
    const auto drag=std::min(50.,std::max(0.,speed-.58/hz))/std::max(1e-9,speed);
    ball.vx*=drag; ball.vy*=drag;
    ball.x+=ball.vx/hz; ball.y+=ball.vy/hz;
    ball.spin=std::remainder(ball.spin+speed*drag/(field.radius*hz),tau);
    // Each edge of the convex rink points counter-clockwise. A shot
    // must clear both uprights, not just put its centre on the line.
    for (const auto& rail:field.rink) {
        const auto& edge=rail.edge;
        const auto dx=edge.b[0]-edge.a[0],dy=edge.b[1]-edge.a[1];
        const auto length=std::hypot(dx,dy);
        if (length<.001) continue;
        const auto nx=-dy/length,ny=dx/length;
        const auto x=ball.x-edge.a[0],y=ball.y-edge.a[1];
        const auto along=ny*x-nx*y,inward=nx*x+ny*y;
        if (along<0 || along>length || inward>=field.radius) continue;
        const auto vn=nx*ball.vx+ny*ball.vy;
        if (rail.award && along>field.radius && along<length-field.radius && vn<0 && ball.owner) {
            for (auto& car:state.cars) if (car.id==ball.owner && car.active()) {
                car.score+=rail.award;
                ++ball.goals; ball.award=rail.award; ball.wait=hz;
                ball.vx=ball.vy=0;
                notice(car,SportEvent::goal);
                if (car.score>=victory) {
                    state.winner=car.id;
                    state.stage=Stage::results;
                }
                classify(state);
                return;
            }
        }
        ball.x+=(field.radius-inward)*nx; ball.y+=(field.radius-inward)*ny;
        if (vn<0) {
            ball.vx-=1.77*vn*nx; ball.vy-=1.77*vn*ny;
            for (auto& car:state.cars) if (car.id && car.id==ball.owner) notice(car,SportEvent::post);
        }
    }
}

Contest::Contest(const Arena& a,const std::vector<VehicleSpec>& vehicles,GameOptions o,std::uint64_t dataset)
    :arena_(&a),fleet_(vehicles),dataset_(dataset) {
    if (!o.valid() || a.sport!=o.sport || (o.sport==Sport::circuit && o.direction!=a.track.direction))
        throw std::invalid_argument("mismatched competition");
    frame_.options=o;
}
unsigned Contest::place(unsigned id) const noexcept {
    if (id) for (unsigned i=0;i<seats;++i) if (frame_.cars[i].id==id) return i;
    return invalid;
}
Entry Contest::join(Contestant user,std::uint64_t dataset,unsigned version) {
    if (version!=protocol || dataset!=dataset_) return {Admission::incompatible,0};
    if (frame_.stage!=Stage::lobby) return {Admission::closed,0};
    if (!racer_name(user.name) || user.paint>7 || user.slot>=fleet_.size() ||
        fleet_[user.slot].trailer_type_raw || !initial_drive(fleet_[user.slot],{},0)) return {Admission::invalid,0};
    unsigned free=invalid;
    for (unsigned i=0;i<seats;++i) {
        const auto& c=frame_.cars[i];
        if (c.id && same_name(user.name,c.player.name)) return {Admission::duplicate,0};
        if (!c.id && free==invalid) free=i;
    }
    if (free==invalid) return {Admission::full,0};
    auto& car=frame_.cars[free];
    car.player=std::move(user);
    car.id=++counter_;
    return {Admission::ok,car.id};
}
bool Contest::configure(unsigned host,const Arena& a,GameOptions opts) {
    if (place(host)!=0 || frame_.stage!=Stage::lobby || !opts.valid() || opts.sport!=a.sport ||
        (opts.sport==Sport::circuit && opts.direction!=a.track.direction)) return false;
    arena_=&a;
    frame_.options=opts;
    ++frame_.round;
    return true;
}
bool Contest::cancel(unsigned host) {
    if (place(host)!=0 || frame_.stage==Stage::closed) return false;
    SportFrame next;
    next.options=frame_.options;
    next.round=frame_.round+1;
    for (unsigned i=0;i<seats;++i) if (frame_.cars[i].id && !frame_.cars[i].out) {
        next.cars[i].player=frame_.cars[i].player;
        next.cars[i].id=frame_.cars[i].id;
    }
    frame_=std::move(next);
    drivers_={};
    return true;
}
bool Contest::leave(unsigned id) {
    const auto i=place(id);
    if (i>=seats || frame_.cars[i].out) return false;
    if (!i) { frame_.stage=Stage::closed; return true; }
    if (frame_.stage==Stage::lobby || frame_.stage==Stage::loading) {
        frame_.cars[i]={};
        if (frame_.count()<2 && frame_.stage==Stage::loading) return cancel(frame_.cars[0].id);
    } else if (frame_.stage!=Stage::closed) {
        auto& e=frame_.cars[i];
        e.out=true;
        notice(e,SportEvent::withdraw);
        if (frame_.ball.owner==id) frame_.ball.owner=0;
        if (frame_.stage!=Stage::results) wrap();
    } else return false;
    return true;
}

void Contest::line_up(unsigned i) {
    auto& e=frame_.cars[i];
    auto& d=drivers_[i];
    const auto& a=*arena_;
    d.drive=initial_drive(fleet_[e.player.slot],{},0).value();
    d.route={};
    e.speed=e.travel=e.rpm=0; e.gear=1; e.progress=e.station=0;
    if (a.sport==Sport::ball) {
        // Alternate opposite positions so even a two-player match has a face-off.
        // Stagger opposite starts so a pair of automatic drivers can turn
        // after their first contact, even under exact reflection symmetry.
        const auto angle=tau*(double(i/2)/8.+(i%2)*.5)-(i%2)*.17;
        e.pose={a.centre[0]-17*std::cos(angle),a.centre[1]-17*std::sin(angle),0,std::remainder(angle,tau)};
    } else if (a.sport==Sport::trial) {
        e.pose=a.routes[i].grid;
        if (a.land) e.pose.z=a.land->height(e.pose.x,e.pose.y).value_or(e.pose.z);
    } else {
        e.pose=a.track.grid[i].pose;
        e.station=static_cast<unsigned>(std::llround(a.track.grid[i].station*1000));
        d.route.road.mm=e.station;
        d.route.lap.laps=e.laps;
    }
}
bool Contest::load(unsigned host) {
    if (place(host)!=0 || frame_.stage!=Stage::lobby || frame_.count()<2) return false;
    TrackSurface floor;
    if ((!arena_->track.surface.empty() && !floor.build(arena_->track)) || !fences_.build(arena_->track.walls)) return false;
    floor_=std::move(floor);
    for (unsigned i=0;i<seats;++i) if (frame_.cars[i].id) line_up(i);
    reset_ball(*arena_,frame_.ball);
    frame_.stage=Stage::loading;
    return true;
}
bool Contest::ready(unsigned id,unsigned round) {
    const auto i=place(id);
    if (i>=seats || frame_.stage!=Stage::loading || round!=frame_.round) return false;
    frame_.cars[i].ready=true;
    return true;
}
bool Contest::start(unsigned host) {
    if (place(host)!=0 || frame_.stage!=Stage::loading || frame_.count()<2) return false;
    for (const auto& c:frame_.cars) if (c.id && !c.ready) return false;
    frame_.stage=Stage::countdown;
    return true;
}
bool Contest::control(unsigned id,unsigned round,unsigned sequence,SportInput input) {
    const auto i=place(id);
    if (i>=seats || frame_.round!=round || !input.valid() || !frame_.cars[i].active() ||
        input.pedals.manual>fleet_[frame_.cars[i].player.slot].num_gear_raw ||
        (frame_.stage!=Stage::countdown && frame_.stage!=Stage::playing)) return false;
    auto& d=drivers_[i];
    if (sequence<=d.last) return false;
    d.input=input; d.last=sequence; d.idle=0;
    return true;
}
bool Contest::wrap() {
    classify(frame_);
    for (const auto& c:frame_.cars) if (c.active() && frame_.count()>=2) return false;
    frame_.stage=Stage::results;
    unsigned first=0;
    for (const auto& c:frame_.cars) if (c.id && !c.out && c.rank==1) {
        if (first) { first=0; break; }
        first=c.id;
    }
    frame_.winner=first;
    return true;
}
bool Contest::step() {
    auto& f=frame_;
    if (f.stage!=Stage::countdown && f.stage!=Stage::playing) return false;
    if (++f.tick<green_tick) return true;
    f.stage=Stage::playing;
    ++f.elapsed;
    const auto& a=*arena_;
    std::array<Motion,seats> motions{};
    std::array<double,seats> mass{};
    const auto contact=[&](unsigned i,unsigned other) {
        auto& last=drivers_[i].touched[other];
        if (!last || f.elapsed-last>hz/6) {
            ++f.cars[i].contacts;
            notice(f.cars[i],SportEvent::bump);
        }
        last=f.elapsed;
    };
    for (unsigned i=0;i<seats;++i) {
        auto& e=f.cars[i];
        if (!e.active()) continue;
        if (e.notice && !--e.notice) e.event=SportEvent::none;
        auto& d=drivers_[i];
        if (++d.idle>hz/2) d.input={};
        if (d.input.recover && !d.held) {
            line_up(i);
            e.penalty+=5*hz;
            notice(e,SportEvent::recover);
        }
        d.held=d.input.recover;
        const auto& spec=fleet_[e.player.slot];
        mass[i]=spec.mass_kg;
        auto& gear=d.drive;
        gear.speed_m_s=e.speed;
        const double before=gear.position_m;
        RoadLoad load;
        if (a.land) {
            const auto x=e.pose.x,y=e.pose.y,dx=std::cos(e.pose.yaw),dy=std::sin(e.pose.yaw);
            load.grade=std::clamp((a.land->height(x+dx,y+dy).value_or(e.pose.z)-
                                  a.land->height(x-dx,y-dy).value_or(e.pose.z))*.5,-1.,1.);
        } else if (a.sport==Sport::circuit) load.grade=std::clamp(d.route.road.grade,-1.,1.);
        if (!step_loaded(spec,{},d.input.pedals,load,gear)) return false;
        e.gear=gear.gear; e.rpm=gear.rpm; e.travel=gear.position_m;
        auto& m=motions[i];
        m={e.pose,e.pose,mass[i],gear.speed_m_s,spec.body};
        if (!steer(m.to,d.input.turn,gear.position_m-before,f.options.wet ? 3.2 : 5.)) return false;
        if (fences_.resolve(m)) contact(i,seats);
    }
    for (unsigned i=0;i<seats;++i) if (mass[i]) for (unsigned j=i+1;j<seats;++j) if (mass[j]) {
        if (collide(motions[i],motions[j])) {
            for (auto k:{i,j}) {
                contact(k,k==i ? j:i);
                fences_.resolve(motions[k]);
            }
        }
    }
    for (unsigned i=0;i<seats;++i) if (mass[i]) {
        auto& e=f.cars[i];
        auto& r=drivers_[i].route;
        const auto& m=motions[i];
        e.pose=m.to;
        e.speed=m.speed;
        if (a.sport==Sport::ball) continue;
        const auto& path=a.sport==Sport::circuit ? a.track.lap : a.routes[i].road;
        if (!path.marks.empty()) {
            if (a.sport==Sport::circuit && (r.road.mm<7000 || r.road.mm+7000>=path.length()))
                nearest_station(path,e.pose,r.road);
            else project(path,e.pose,r.road);
            e.station=r.road.mm;
        }
        if (a.land) {
            const auto z=a.land->height(e.pose.x,e.pose.y);
            if (!z) {
                e.pose=m.from; e.speed=0;
                if (e.event!=SportEvent::out) e.penalty+=hz;
                notice(e,SportEvent::out);
                continue;
            }
            e.pose.z=*z;
        } else if (!a.track.surface.empty()) {
            const auto support=floor_.query(a.track,xyz(e.pose));
            // At room seams the road survey may still support a vehicle
            // over a small gap in the collision triangles.
            if (!support.material && (path.marks.empty() || std::abs(r.road.offset)>10.)) {
                e.pose=m.from; e.speed=0;
                notice(e,SportEvent::out);
                continue;
            }
            e.pose.z=support.material ? support.z : r.road.height;
        }
        const auto event=passage(a,e,r,m.from,f.elapsed);
        notice(e,event);
        if (e.finish) e.speed=0;
    }
    if (a.sport==Sport::ball) {
        play_ball(a,f,mass);
        // Contacts change both cars and ball after steering has snapped
        // the poses. Keep the next step on a common sub-millimetre grid.
        auto snap=[](double x) { return std::round(x*1e6)/1e6; };
        for (auto& car:f.cars) if (car.id) {
            car.pose.x=snap(car.pose.x); car.pose.y=snap(car.pose.y);
            car.speed=snap(car.speed);
        }
        auto& b=f.ball;
        b.x=snap(b.x); b.y=snap(b.y); b.vx=snap(b.vx); b.vy=snap(b.vy);
    }
    if (f.stage==Stage::playing) wrap();
    return true;
}
} // namespace reht2::sim
