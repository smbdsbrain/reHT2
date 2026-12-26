#include "rockfall.hpp"
#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/road_save.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/sim/rockfall.hpp>
#include <reht2/sim/traffic_path.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {
using namespace reht2;
using namespace delivery_io;

std::string token() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_slide_sample");
    return s;
}

long long mm(double v) { return std::llround(1000.*v); }

void atlas(std::ostream& out,const model::TrafficNetwork& map) {
    unsigned i=0;
    bool comma=false;
    for (const auto& site:map.events->sites) {
        ++i;
        if (!site.fall) continue;
        const auto& fall=*site.fall;
        if (fall.link>=map.links.size()) throw std::invalid_argument("unmapped_slide");
        const auto& link=map.links[fall.link];
        out << (comma ? "," : "") << "{\"site\":" << i << ",\"link\":" << fall.link
            << ",\"flags\":" << link.flags << ",\"length_mm\":" << mm(link.length()) << ",\"frames\":[";
        comma=true;
        for (const auto& f:fall.frames) {
            if (&f!=&fall.frames[0]) out << ',';
            out << "{\"rock\":" << f.rock.size() << ",\"road\":" << f.road.size() << ",\"signs_mm\":[";
            for (const auto& p:f.signs) {
                if (&p!=&f.signs.front()) out << ',';
                out << '[' << mm(p[0]) << ',' << mm(p[1]) << ',' << mm(p[2]) << ']';
            }
            out << "]}";
        }
        out << "]}";
    }
}

// Compare shortest paths at true forks, where both the nominal exit
// and a different legal exit can be reached without reversing in place.
void alternatives(std::ostream& out,const model::TrafficNetwork& map) {
    bool comma=false;
    for (const auto& detour:map.detours) {
        const auto closed=map.links[detour.blocked].closed_by_slide;
        const auto& normal=closed ? detour.goals : map.goals;
        const auto& alternate=closed ? map.goals : detour.goals;
        for (std::size_t k=0;k<normal.size();++k) {
            for (std::uint32_t i=0;i<map.links.size();++i) {
                if (i==detour.blocked) continue;
                const auto& road=map.links[i];
                for (bool forward:{true,false}) {
                    if (!road.legal(forward)) continue;
                    const auto end=forward ? road.b : road.a;
                    const auto& a=normal[k].next.at(end);
                    const auto& b=alternate[k].next.at(end);
                    if (a.cost<=0 || b.cost<=a.cost || a.link==b.link || i==a.link || i==b.link) continue;
                    out << (comma ? "," : "") << '[' << detour.blocked << ',' << k << ',' << i << ','
                        << (forward ? 1 : -1) << ',' << mm(road.length()) << ',' << a.link << ',' << b.link
                        << ',' << mm(b.cost-a.cost) << ']';
                    comma=true;
                }
            }
        }
    }
}

// Exercise the same contact solver used in live traffic. The approach is
// controlled, with a run-up beyond the marked ends to test both portals.
model::TruckPose approach(const model::TrafficLink& road,double station,int direction,double offset) {
    const auto at=direction>0 ? station : road.length()-station;
    const auto d=std::clamp(at,0.,road.length());
    const auto p=sim::TrafficPath::point(road,d);
    const auto a=sim::TrafficPath::point(road,d-.25),b=sim::TrafficPath::point(road,d+.25);
    const auto length=std::hypot(b[1]-a[1],b[0]-a[0]);
    if (length<1e-6) throw std::invalid_argument("invalid_slide_tangent");
    const double x=(b[0]-a[0])/length,y=(b[1]-a[1])/length;
    return {p[0]+x*(at-d)-direction*y*offset,p[1]+y*(at-d)+direction*x*offset,
            p[2]+(b[2]-a[2])*(at-d)/length,std::atan2(direction*y,direction*x)};
}

void probe(std::ostream& out,const model::TrafficNetwork& map,unsigned site,int direction,
           int lateral,unsigned pace,unsigned resistance) {
    const auto& events=*map.events;
    const auto& road=map.links[events.sites[site-1].fall->link];
    if (!(road.length()>.5 && road.length()<1000.)) throw std::invalid_argument("invalid_slide_length");
    const double speed=pace*.001,end=road.length()+24.;
    double distance=0.;
    auto p=approach(road,-12.,direction,lateral*.001);
    sim::Contact hit;
    constexpr double mass=9800.;
    while (distance<end) {
        const double next=std::min(end,distance+speed/model::hz);
        const auto q=approach(road,next-12.,direction,lateral*.001);
        sim::Motion motion{p,q,mass,speed};
        hit=sim::resolve_slide(events,motion);
        if (hit) {
            distance+=hit.time*(next-distance);
            break;
        }
        p=q;
        distance=next;
    }
    const auto loss=hit.impulse/mass;
    out << ",\"site\":" << site << ",\"direction\":" << direction << ",\"frame\":" << (events.active==site)
        << ",\"lateral_mm\":" << lateral << ",\"hit\":" << static_cast<bool>(hit)
        << ",\"travel_mm\":" << mm(distance) << ",\"delta_mm_s\":" << mm(loss)
        << ",\"contact_mm\":[" << mm(hit.x) << ',' << mm(hit.y) << "],\"integrity_ppb\":"
        << std::llround(1e9*sim::after_impact(1.,resistance*.001,loss))
        << ",\"closed\":" << road.closed_by_slide << ",\"legal\":[" << road.legal(true) << ',' << road.legal(false)
        << "]}";
}
} // namespace

int rock_scan(const std::vector<std::string>& args) {
    const auto data=std::filesystem::u8path(args[3]);
    const bool save=args.size()==6 && args[4]=="--save",resume=args.size()==6 && args[4]=="--resume";
    if (args.size()==6 && ((!save && !resume) || args[5].empty())) throw std::invalid_argument("invalid_slide_file");
    const auto seed=number(token()),n=number(token());
    if (!n || n>256) throw std::invalid_argument("invalid_slide_count");
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    const auto edition=checked(assets::edition_key(*source));
    auto map=checked(assets::traffic_network(catalog,{},false,true));
    std::vector<std::string> rooms;
    for (const auto& link:map.links) rooms.push_back(link.room);
    auto& events=map.events.emplace();
    const auto fences=checked(assets::route_fences(*source,catalog,{},nullptr,rooms,nullptr,&map.water,&events));
    sim::RoadWorks schedule;
    if (!schedule.prepare(map,seed^0x416d6249u)) throw std::invalid_argument("invalid_slide_map");
    if (resume) {
        const auto file=adapters::read_file(std::filesystem::u8path(args[5]),session::road_save_size);
        if (!session::load_road(map,schedule,edition,{file.data(),file.size()}))
            throw std::invalid_argument("invalid_road_save");
    }
    std::ostringstream result;
    result << "{\"profile\":\"rock-scan-v1\",\"walls\":" << fences.size() << ",\"atlas\":[";
    atlas(result,map);
    result << "],\"alternatives\":[";
    alternatives(result,map);
    result << "],\"samples\":[";
    auto last=events.clock;
    for (unsigned i=0;i<n;++i) {
        const auto tick=number<std::uint64_t>(token());
        const auto action=number<int>(token());
        const auto site=number(token());
        const auto direction=number<int>(token()),lateral=number<int>(token());
        const auto pace=number(token()),resistance=number(token());
        if (tick<last || tick>std::uint64_t{model::hz}*365*24*3600 || action< -1 ||
            !site || site>events.sites.size() || !events.sites[site-1].fall ||
            (direction!=1 && direction!=-1) || lateral< -15000 || lateral>15000 ||
            pace<5000 || pace>30000 || resistance>1000) throw std::invalid_argument("invalid_slide_probe");
        schedule.update(map,tick,nullptr);
        if (action>=0 && !schedule.select(map,static_cast<unsigned>(action)))
            throw std::invalid_argument("invalid_slide_switch");
        last=tick;
        result << (i ? "," : "") << "{\"tick\":" << tick << ",\"active\":" << events.active
               << ",\"next\":" << schedule.next() << ",\"changes\":" << schedule.events()
               << ",\"tries\":" << schedule.tries() << ",\"draws\":" << schedule.draws();
        probe(result,map,site,direction,lateral,pace,resistance);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_slide_tail");
    if (save) {
        const auto file=session::save_road(map,schedule,edition,last);
        if (file.empty()) throw std::runtime_error("invalid_road_clock");
        adapters::publish(data,std::filesystem::u8path(args[5]),{file.data(),file.size()});
    }
    std::cout << result.str() << "]}\n";
    return 0;
}
