#include "travel.hpp"
#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/roadworks.hpp>
#include <reht2/session/map_save.hpp>
#include <reht2/sim/traffic_path.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>

namespace delivery_io {
namespace {
using namespace reht2;
using Map=sim::Shortcuts;
namespace fs=std::filesystem;
using Id=Map::Id;

std::string token() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_cut_input");
    return s;
}

model::Location position() {
    model::Location p{};
    for (auto& x:p) {
        x=number<double>(token());
        if (!(std::abs(x)<1e7)) throw std::invalid_argument("invalid_cut_point");
    }
    return p;
}

void point(std::ostream& out,const model::Location& p) {
    out << '[' << std::llround(p[0]*1000.) << ',' << std::llround(p[1]*1000.) << ',' << std::llround(p[2]*1000.) << ']';
}

void load(Map& map,std::uint64_t edition,const fs::path& file) {
    const auto data=adapters::read_file(file,session::map_save_limit);
    if (!session::load_map(map,edition,{data.data(),data.size()})) throw std::invalid_argument("invalid_map_save");
}

void save(const Map& map,std::uint64_t edition,const fs::path& root,const fs::path& file) {
    const auto bytes=session::save_map(map,edition);
    adapters::publish(root,file,{bytes.data(),bytes.size()},session::valid_map_file,session::map_save_limit);
}

Map::Access access_mode() {
    const auto key=token();
    if (key=="ai") return Map::Access::ordinary;
    if (key=="all") return Map::Access::explore;
    if (key=="known") return Map::Access::known;
    if (key=="cut") return Map::Access::restricted;
    throw std::invalid_argument("invalid_cut_access");
}

void guidance(std::ostream& out,const std::optional<model::Guidance>& g) {
    if (!g) { out << "null"; return; }
    out << '[' << g->cost_mm << ',' << g->remaining_mm << ',' << g->offset_mm << ',';
    point(out,g->exit); out << ','; point(out,g->next);
    out << ']';
}

void ids(std::ostream& out,const std::vector<Id>& v) {
    out << '[';
    for (std::size_t k=0;k<v.size();++k) out << (k ? "," : "") << v[k];
    out << ']';
}

void hidden(std::ostream& out,const Map& map) {
    out << "\"hidden\":[";
    bool comma=false;
    const auto& links=map.survey().links;
    for (Id i=0;i<links.size();++i) if (links[i].flags&32u) {
        out << (comma ? "," : "") << i;
        comma=true;
    }
    out << ']';
}

} // namespace

void Travel::start_map(const assets::Catalog& data,std::uint64_t edition,const fs::path& file) {
    cuts.emplace(checked(assets::road_survey(data)));
    if (!file.empty()) load(*cuts,edition,file);
    opened.assign(cuts->memory().opened.size(),0);
}

void Travel::save_map(std::uint64_t edition,const fs::path& root,const fs::path& file) const {
    save(*cuts,edition,root,file);
}

void Travel::discovery(std::ostream& out) const {
    if (!cuts) return;
    out << ',';
    hidden(out,*cuts);
    out << ",\"reveals\":[";
    for (std::size_t i=0;i<opened.size();++i) {
        const auto id=cuts->memory().opened[i];
        out << (i ? ",[" : "[") << opened[i] << ',' << id << ',';
        ids(out,cuts->branches().at(id).links);
        out << ']';
    }
    out << ']';
}

void Travel::draw_roads(std::ostream& out) const {
    const auto& links=cuts->survey().links;
    for (std::size_t i=0;i<links.size();++i) {
        out << (i ? ",[" : "[");
        const auto& m=links[i].marks;
        // A cubic's inner controls are not points on the road.
        const std::size_t stride=(links[i].flags&1u) ? 8 : 1;
        for (std::size_t j=0;;j=std::min(j+stride,m.size()-1)) {
            out << (j ? "," : "") << m[j].xyz[0] << ',' << m[j].xyz[1];
            if (j==m.size()-1) break;
        }
        out << ']';
    }
}

int cut_scan(const std::vector<std::string>& args) {
    const auto count=number(token());
    if (!count || count>8192) throw std::invalid_argument("invalid_cut_count");
    const auto root=fs::u8path(args[3]);
    const auto source=checked(adapters::open_directory(root));
    const auto catalog=checked(assets::load_catalog(*source));
    const auto edition=checked(assets::edition_key(*source));
    Map map(checked(assets::road_survey(catalog)));
    const auto& links=map.survey().links;
    if (args.size()==6) {
        if (args[5].empty() || (args[4]!="--save" && args[4]!="--resume")) throw std::invalid_argument("invalid_file");
        if (args[4]=="--resume") load(map,edition,fs::u8path(args[5]));
    }
    assets::WorkReader works;
    works.read(catalog);
    std::map<unsigned,Id> gates{{0,Map::none}};
    unsigned site=0;
    for (const auto& event:works.events.sites) {
        ++site;
        if (!event.fall) continue;
        for (Id i=0;i<links.size();++i) {
            const auto& marks=links[i].marks;
            if (event.fall->matches(marks.front().xyz,marks.back().xyz) && !gates.emplace(site,i).second)
                throw std::invalid_argument("ambiguous_gate");
        }
        if (!gates.count(site)) throw std::invalid_argument("missing_gate");
    }
    std::ostringstream out;
    out << "{\"profile\":\"cut-v1\",\"links\":" << links.size() << ',';
    hidden(out,map);
    out << ",\"branches\":[";
    bool comma=false;
    for (const auto& b:map.branches()) {
        out << (comma ? ",[" : "[") << b.first << ',' << std::llround(b.second.bounds.span()*1000) << ',';
        ids(out,b.second.links); out << ']';
        comma=true;
    }
    out << "],\"gates\":[";
    for (auto pair:gates) if (pair.first) out << (pair.first==1 ? "[" : ",[") << pair.first << ',' << pair.second << ']';
    out << "],\"samples\":[";
    const auto vertex=[&] {
        const auto i=number(token()),end=number(token());
        if (i>=links.size() || end>1) throw std::invalid_argument("invalid_cut_vertex");
        return end ? links[i].b : links[i].a;
    };
    const auto gate=[&] {
        const auto i=gates.find(number(token()));
        if (i==gates.end()) throw std::invalid_argument("invalid_gate");
        return i->second;
    };
    unsigned probes=0,searches=0;
    std::size_t steps=0;
    for (unsigned j=0;j<count;++j) {
        const auto key=token();
        if (j) out << ',';
        if (key=="reset") {
            map.restore({});
            out << "null";
        } else if (key=="pose" || key=="walk") {
            const auto driver=number(token());
            auto first=map.memory().opened.size();
            int last=-1,at=-1;
            const auto sample=[&](const model::Location& p,int offset) {
                if (++probes>250000) throw std::invalid_argument("cut_probe_limit");
                const auto hit=map.observe(driver,p);
                if (hit && at<0) at=offset;
                if (key=="pose") {
                    const auto fix=map.locate(p);
                    if (fix) last=static_cast<int>(fix->link);
                }
            };
            if (key=="pose") sample(position(),0);
            else {
                const auto i=number(token());
                const auto direction=number<int>(token());
                if (i>=links.size() || (direction!=1 && direction!=-1)) throw std::invalid_argument("invalid_walk");
                const auto& road=links[i];
                const auto length=road.length();
                const auto slices=static_cast<int>(std::ceil(length));
                for (int k=0;k<slices;++k) {
                    const double along=(k+.5)*length/slices;
                    sample(sim::TrafficPath::point(road,direction==1 ? along : length-along),k);
                }
                last=static_cast<int>(i);
            }
            const auto& opened=map.memory().opened;
            out << '[' << last << ',' << at << ",[";
            for (auto i=first;i<opened.size();++i) out << (i>first ? "," : "") << opened[i];
            out << "]," << opened.size() << ']';
        } else if (key=="route" || key=="guide") {
            if (++searches>2048) throw std::invalid_argument("cut_search_limit");
            if (key=="guide") {
                const auto p=position();
                const auto goal=vertex(),blocked=gate();
                guidance(out,map.guide(p,goal,blocked));
                continue;
            }
            const auto access=access_mode();
            const auto start=vertex(),goal=vertex(),blocked=gate();
            const auto path=map.route(start,goal,access,blocked);
            if (!path) { out << "null"; continue; }
            steps+=path->steps.size();
            if (steps>250000) throw std::invalid_argument("cut_output_limit");
            out << '[' << std::llround(path->metres*1000.) << ',' << std::llround(path->weighted*1000.) << ",[";
            for (const auto& h:path->steps)
                out << (&h==&path->steps.front() ? "" : ",") << (h.forward ? "" : "-") << h.link+1;
            out << "]]";
        } else throw std::invalid_argument("invalid_cut_command");
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_cut_tail");
    out << "],\"probes\":" << probes << ",\"opened\":";
    ids(out,map.memory().opened);
    if (args.size()==6 && args[4]=="--save") save(map,edition,root,fs::u8path(args[5]));
    std::cout << out.str() << "}\n";
    return 0;
}

} // namespace delivery_io
