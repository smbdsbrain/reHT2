#include <reht2/sim/haulage.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/sim/hitch.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
using namespace model;
namespace {
constexpr auto cruise=50./3.6;
constexpr auto max_distance=100000000u;
constexpr auto max_due=static_cast<std::uint64_t>(hz)*100000;

bool safe(const Location& p) {
    return std::all_of(p.begin(),p.end(),[](double x){return std::abs(x)<=1.e6;});
}

double range(const Location& a,const Location& b) {
    const auto x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return std::sqrt(x*x+y*y+z*z);
}

bool append(Itinerary& r,Location p) {
    if (!safe(p)) return false;
    for (auto& x:p) x=std::round(x*1000.)*.001;
    std::uint32_t mm=0;
    if (!r.marks.empty()) {
        const auto d=std::llround(range(r.marks.back().xyz,p)*1000.);
        if (d<1) return true;
        if (d+r.length()>max_distance) return false;
        mm=r.length()+static_cast<unsigned>(d);
    }
    if (r.marks.size()>=Haul::max_marks) return false;
    r.marks.push_back({p,mm});
    return true;
}

// Simplify short spans against the source vertices. Limit both the lateral
// error and the loss of travelled distance. Keep all receiver crossings.
bool corridor(Itinerary& out,const Itinerary& route,double start=-1.,double stop=1.e9) {
    std::size_t i=0;
    while (i<route.marks.size() && route.marks[i].mm*.001<=start) ++i;
    while (i<route.marks.size() && route.marks[i].mm*.001<=stop) {
        const auto& a=route.marks[i].xyz;
        if (!append(out,a)) return false;
        auto best=i+1;
        double length=0;
        for (auto k=i+1;k<route.marks.size() && k<=i+64 && route.marks[k].mm*.001<=stop;++k) {
            const auto& b=route.marks[k].xyz;
            if (!safe(b)) return false;
            length+=range(route.marks[k-1].xyz,b);
            const auto d=range(a,b);
            if (k==i+1) continue;
            if (d<.001 || d>50 || length-d>.002 ||
                (out.receiver && range(b,out.receiver->centre)<60)) break;
            bool straight=true;
            const auto x=b[0]-a[0],y=b[1]-a[1],z=b[2]-a[2];
            for (auto j=i+1;j<k;++j) {
                const auto& v=route.marks[j].xyz;
                const auto t=((v[0]-a[0])*x+(v[1]-a[1])*y+(v[2]-a[2])*z)/(d*d);
                if (t<0 || t>1 || range(v,{a[0]+x*t,a[1]+y*t,a[2]+z*t})>.02) {
                    straight=false;
                    break;
                }
            }
            if (!straight) break;
            best=k;
        }
        i=best;
    }
    return true;
}

TruckPose along(const Itinerary& r,std::uint64_t distance) {
    const double mm=static_cast<double>(distance)/Haul::units;
    auto b=std::upper_bound(r.marks.begin()+1,r.marks.end(),mm,
        [](auto at,const RoadMark& mark){return at<mark.mm;});
    if (b==r.marks.end()) --b;
    const auto& a=*(b-1);
    const auto t=std::min(1.,(mm-a.mm)/(b->mm-a.mm));
    const auto x=b->xyz[0]-a.xyz[0],y=b->xyz[1]-a.xyz[1],z=b->xyz[2]-a.xyz[2];
    return {a.xyz[0]+x*t,a.xyz[1]+y*t,a.xyz[2]+z*t,std::atan2(y,x)};
}

// Cut the last span at the first receiving-box entry. A chord between
// checkpoints on opposite sides of a bend is never a delivery trigger.
bool trim(Itinerary& r,unsigned& arrival_mm) {
    if (r.marks.size()<2 || !r.receiver) return false;
    TruckPose a=along(r,0);
    if (inside(*r.receiver,a)) return false;
    for (std::size_t i=1;i<r.marks.size();++i) {
        auto lo=r.marks[i-1].mm,hi=r.marks[i].mm;
        auto b=along(r,hi*Haul::units);
        if (!crosses(*r.receiver,a,b)) { a=b; continue; }
        while (hi-lo>1) {
            const auto m=lo+(hi-lo)/2;
            if (crosses(*r.receiver,a,along(r,m*Haul::units))) hi=m;
            else lo=m;
        }
        // Keep the receiver's interior available as a steering target.
        r.marks.resize(i+1);
        arrival_mm=hi;
        return true;
    }
    return false;
}

std::optional<unsigned> address(const std::string& name) {
    if (name.size()!=4) return {};
    unsigned n=0;
    for (auto ch:name) {
        if (ch<'0' || ch>'9') return {};
        n=n*10+static_cast<unsigned>(ch-'0');
    }
    return n;
}

void bill(Haul& h,const Shipment& lot) {
    h.rate=lot.rate;
    h.value=lot.full_value;
    h.quantity=lot.quantity;
}
}

bool Haul::append_mark(Location p) { return append(road,p); }

bool Haul::rebuild() {
    bends.clear();
    return trim(road,arrival_mm);
}

bool Haul::valid(std::uint64_t now) const noexcept {
    const bool oil=oil_gate(code) && fuel_target(target) && ticket;
    if ((!oil && (code/100>=freight_towns || target>=freight_towns)) || !(code%100) || code%100>4 ||
        target==code/100 || cargo>=65536 || due<=now || due-now>max_due || arrived ||
        !(quantity>0 && quantity<=1.e7 && rate>=.0000005 && rate<=5.e12 && value>=0 && value<=5.e12 &&
          integrity>=.01 && integrity<=1 && speed>=(motion.local() ? -200. : 0.) && speed<=200 &&
          std::abs(cab.yaw)<=4 && std::abs(cab.wheel)<=.6 && std::abs(cab.yaw_rate)<=2) ||
        !safe({cab.x,cab.y,cab.z}) || !road.receiver || road.marks.size()<2 ||
        road.marks.size()>max_marks || road.marks.front().mm || road.length()>max_distance ||
        progress>=arrival_mm*units || arrival_mm>road.length() || travel>max_distance*units*4 ||
        motion.local_um>motion.total_um || motion.entries<motion.exits ||
        motion.entries-motion.exits!=(motion.local()?1u:0u)) return false;
    const auto& a=*road.receiver;
    if (!safe(a.centre) || !(a.half_x>0 && a.half_x<=1000 && a.half_y>0 && a.half_y<=1000 &&
        a.half_z>0 && a.half_z<=1000 && std::abs(a.c*a.c+a.s*a.s-1)<.01)) return false;
    for (std::size_t i=0;i<road.marks.size();++i) {
        const auto& p=road.marks[i];
        if (!safe(p.xyz) || (i && (p.mm<=road.marks[i-1].mm ||
            std::llround(range(road.marks[i-1].xyz,p.xyz)*1000.)!=p.mm-road.marks[i-1].mm))) return false;
    }
    const auto expected=along(road,progress);
    // Allow steering error, but reject records placing a distant cab
    // elsewhere on the map or forging an already completed crossing.
    const auto error=range({expected.x,expected.y,expected.z},{cab.x,cab.y,cab.z});
    return error<=(motion.mode==RivalMotion::Mode::distant ? .002 : 100.) && !inside(a,cab);
}

bool Haul::burning(std::uint64_t now) const noexcept {
    if (!ignition || now<ignition || now-ignition>60*hz) return false;
    TankFire fire;
    fire.ignite(static_cast<unsigned>(ignition),TankFire::normal,1.);
    fire.advance(static_cast<unsigned>(now));
    return fire.lit;
}

Money Haul::payment(bool first) const noexcept {
    if (cargo_lost(integrity)) return -std::llround(value*(1.-integrity)*1.e6);
    if (!arrived) return 0;
    Shipment lot{};
    lot.rate=rate;
    lot.full_value=value;
    return std::llround(forecast(lot,integrity,!first).net()*1.e6);
}

std::optional<Haul> Haul::resume(const Itinerary& route,const Rival& r,unsigned cargo_id,std::uint64_t deadline) {
    const auto from=address(route.from),to=address(route.to);
    if (!from || !to || *to%100 || !route.receiver || !deadline || !r.carrier ||
        !r.start || r.finish || r.retired || !(r.drive.position_m>=0)) return {};
    Haul h;
    h.code=*from;
    h.target=*to/100;
    h.cargo=cargo_id;
    h.due=deadline;
    h.integrity=r.integrity;
    h.speed=r.drive.speed_m_s;
    h.motion=r.motion;
    h.cab=r.cab;
    bill(h,r.lot);
    h.road.receiver=route.receiver;
    if (!append(h.road,{r.cab.x,r.cab.y,r.cab.z})) return {};
    if (r.on_branch()) {
        if (!corridor(h.road,r.approach->entry.road,r.drive.position_m,r.approach->merge)) return {};
    }
    const auto start=r.on_branch()? r.approach->merge+r.approach->bias : r.drive.position_m;
    if (!corridor(h.road,route,start)) return {};
    if (!h.rebuild() || !h.valid(deadline-1)) return {};
    return h;
}

unsigned YardTransfer::duration() const noexcept {
    const auto length=range(from,to);
    if (!(length>=1. && length<=200. && std::abs(from[2]-to[2])<5.)) return 0;
    // Cubic distance curve with zero end speeds, at most 5 m/s and 1.5 m/s².
    return unsigned(std::ceil(hz*std::max(.3*length,2*std::sqrt(length))));
}

bool YardTransfer::valid(unsigned town,std::uint64_t now) const noexcept {
    return town<freight_towns && code/100==town && code%100>=1 && code%100<=4 &&
           safe(from) && safe(to) && duration() && start<=now &&
           start<std::numeric_limits<std::uint64_t>::max()-duration();
}
double YardTransfer::metres(std::uint64_t now) const noexcept {
    const auto n=duration();
    if (!n || now<=start) return 0;
    const auto t=std::min(1.,double(now-start)/n);
    return range(from,to)*t*t*(3.-2*t);
}
double YardTransfer::speed(std::uint64_t now) const noexcept {
    if (now<=start || now>=finish()) return 0;
    const auto n=duration();
    const auto t=double(now-start)/n;
    return range(from,to)*6.*t*(1.-t)*hz/n;
}
TruckPose YardTransfer::at(std::uint64_t now) const noexcept {
    const auto n=duration();
    const auto t=now<=start || !n ? 0. : std::min(1.,double(now-start)/n);
    const auto p=[&](unsigned i){return from[i]+(to[i]-from[i])*t*t*(3.-2.*t);};
    return {p(0),p(1),p(2),std::atan2(to[1]-from[1],to[0]-from[0])};
}

std::optional<VehicleSpec> FreightDesk::vehicle(const Variant& car,const Variant* trailer) const {
    if (!driveable(car) || car.slot>=specs.size()) return {};
    const auto& spec=specs[car.slot];
    if (!trailer) return spec;
    if (!offered_together(car,*trailer) || trailer->slot>=specs.size() ||
        spec.body!=Body::none || spec.trailer_type_raw) return {};
    const auto& body=specs[trailer->slot];
    if (!body.trailer_type_raw || body.trailer_type_raw>3 || body.body!=Body::none ||
        trailer->tanker!=(body.trailer_type_raw==3)) return {};
    return combined_spec(spec,body);
}

std::optional<Haul> YardTransfer::collect(const FreightDesk& d,const Variant& car,std::uint64_t now,
                                          const Variant* trailer) const {
    const auto spec=d.vehicle(car,trailer);
    if (!valid(code/100,now) || now<finish() || d.board.now()!=now || !d.plan ||
        !spec || spec->attached==TrailerBody::tanker) return {};
    const auto* gate=depot_at(d.map,to);
    if (!gate || gate->action!=17 || gate->code!=code) return {};
    auto current=d.board.preview(d.map,*spec,code);
    if (!current || !current->post.left(now)) return {};
    auto route=d.plan(code,current->post.target);
    if (!route || route->marks.size()<2) return {};
    route->marks.front().xyz=to;
    return Haul::load(*current,*route,now);
}

std::optional<Haul> FreightDesk::choose(const Variant& car,unsigned town,std::uint64_t now,
                                        std::uint32_t& seed,const Variant* trailer,unsigned blocked) const {
    const auto spec=vehicle(car,trailer);
    if (!plan || !spec || now!=board.now() || now>std::numeric_limits<std::uint64_t>::max()-max_due)
        return {};
    const bool oil=spec->attached==TrailerBody::tanker;
    if (oil ? !oil_gate(town*100+1) || town>=first_buyer : town>=freight_towns) return {};
    std::vector<DepotCard> candidates;
    for (unsigned gate=1;gate<=(oil ? 1u : 4u);++gate) {
        if (blocked&(1u<<gate)) continue;
        auto opt=board.preview(map,*spec,town*100+gate);
        if (opt && opt->post.left(now)) candidates.push_back(std::move(*opt));
    }
    if (candidates.empty()) return {};
    WorldDraws draws(seed);
    seed=draws.next();
    // The low two bits of the first draw reach only two of four gates.
    const auto first=static_cast<std::size_t>((std::uint64_t{seed}*candidates.size())>>32);
    for (std::size_t i=0;i<candidates.size();++i) {
        const auto& card=candidates[(first+i)%candidates.size()];
        const auto& post=card.post;
        auto route=plan(post.code,post.target);
        if (!route || route->from!=depot_code(post.code) || route->to!=depot_code(post.target*100) ||
            !route->receiver || route->marks.empty()) continue;
        if (auto h=Haul::load(card,*route,now)) return h;
    }
    return {};
}

std::optional<Haul> Haul::load(const DepotCard& card,const Itinerary& route,std::uint64_t now) {
    const auto& post=card.post;
    if (post.issued>now || !post.left(now) || !post.ticket ||
        route.from!=depot_code(post.code) || route.to!=depot_code(post.target*100) ||
        !route.receiver || route.marks.size()<2 || !(card.terms.seconds>0 && card.terms.seconds<=100000) ||
        now>std::numeric_limits<std::uint64_t>::max()-max_due) return {};
    Haul h;
    h.code=post.code;
    h.target=post.target;
    h.cargo=post.goods.id;
    h.ticket=post.ticket;
    h.due=now+static_cast<std::uint64_t>(std::ceil(card.terms.seconds*hz));
    h.integrity=card.integrity;
    bill(h,card.terms.lot);
    h.road.receiver=route.receiver;
    if (!corridor(h.road,route) || !h.rebuild()) return {};
    h.cab=along(h.road,0);
    if (!h.valid(now)) return {};
    return h;
}

std::optional<std::uint64_t> Haul::advance(std::uint64_t ticks,const Location* observer,double headway) {
    if (arrived || !arrival_mm || !road.receiver || road.marks.size()<2 || arrival_mm>road.length() ||
        progress>=arrival_mm*units || (observer && !safe(*observer))) return {};
    std::uint64_t used=0;
    const auto finish=arrival_mm*units;
    while (used<ticks && !arrived) {
        const auto lane=along(road,progress);
        const auto distance=observer ? range({lane.x,lane.y,lane.z},*observer) : 1.e9;
        // last_change is diagnostic. Use the local activity counter, never a
        // host timer or the size of the current advance() request.
        motion.observe(distance,motion.ticks+motion.exits+1);
        if (motion.mode==RivalMotion::Mode::distant) {
            rear_angle=0;
            // A distant carrier can cover whole intervals at once. Stop
            // before a possible encounter even if the road folds back.
            const auto free=std::max(0.,distance-RivalMotion::enter_m);
            const auto safe_ticks=static_cast<std::uint64_t>(free*hz/(cruise*1.01));
            const auto n=std::min({ticks-used,std::max(std::uint64_t{1},safe_ticks),
                                   (finish-progress+step_units-1)/step_units});
            const auto ds=std::min(finish-progress,n*step_units);
            const auto old=travel;
            travel+=ds;
            motion.total_um+=(travel*1000+units/2)/units-(old*1000+units/2)/units;
            progress+=ds;
            speed=cruise;
            cab=along(road,progress);
            used+=n;
            arrived=progress==finish;
            continue;
        }
        const auto before=cab;
        const double left=static_cast<double>(finish-progress)/units*.001;
        auto goal=cruise;
        if (motion.local()) {
            if (bends.empty()) bends=RivalMotion::limits(road);
            const auto part=static_cast<std::size_t>(progress/(units*RivalMotion::spacing_mm));
            goal=std::min({cruise,headway,bends[part],yard_speed(left,YardControl::lane)});
        }
        // A reversing human can hand the vehicle back. The AI restarts
        // forward tracking without charging a negative distance.
        speed=std::max(0.,speed);
        speed+=std::clamp(goal-speed,-4./hz,1.5/hz);
        const auto ds=speed/hz;
        const auto next=std::min(finish,progress+static_cast<std::uint64_t>(std::llround(ds*1000.*units)));
        if (motion.local()) {
            const auto aim=along(road,progress+static_cast<unsigned>((5.+speed*.55)*1000.)*units);
            RoadPosition tracked{static_cast<std::uint32_t>(progress/units)};
            if (!project(road,cab,tracked) ||
                !RivalMotion::drive(cab,aim,ds/std::sqrt(1.+tracked.grade*tracked.grade))) return {};
            if (!project(road,cab,tracked)) return {};
            cab.z=tracked.height;
            progress=std::min(finish-1,tracked.mm*units);
        } else {
            cab=motion.align(cab,lane,along(road,next),ds);
            // A driver who took the wheel at low speed may reach the lane
            // long before reaching cruise speed. Keep the acceleration ramp.
            if (motion.mode==RivalMotion::Mode::distant && speed!=cruise)
                motion.mode=RivalMotion::Mode::aligning;
            progress=std::min(finish-1,next);
        }
        const auto moved=range({before.x,before.y,before.z},{cab.x,cab.y,cab.z});
        motion.advance(moved);
        travel+=static_cast<std::uint64_t>(std::llround(moved*1000.*units));
        arrived=crosses(*road.receiver,before,cab);
        ++used;
    }
    return used;
}
} // namespace reht2::sim
