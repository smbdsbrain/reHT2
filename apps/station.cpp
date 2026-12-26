#include "station.hpp"
#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/formats/station.hpp>

#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace delivery_io {
namespace fs=std::filesystem;
using namespace reht2;
using namespace model;

namespace {
void feedback(std::ostream& out,const sim::StationVisit& v,sim::ShopResult r,
              const sim::VehicleUse& use,std::int64_t cash) {
    const auto c=use.condition();
    out << '[' << static_cast<unsigned>(r) << ',' << (v.site() ? static_cast<int>(*v.site()) : -1)
        << ',' << static_cast<unsigned>(v.phase()) << ',' << v.rate() << ',' << v.quote()
        << ',' << std::llround(v.requested()*1000) << ',' << std::llround(v.dispensed()*1000)
        << ',' << v.remaining() << ',' << v.repairs() << ',' << v.options() << ',' << c.equipment.buttons()
        << ',' << c.fuel_ppb << ',' << c.tyres_ppb << ',' << c.brakes_ppb << ',' << v.spent()
        << ',' << cash << ',' << v.receipts() << ',' << std::llround(use.capacity()*1000)
        << ',' << v.target();
    for (auto d:c.damage_ppb) out << ',' << d;
    out << ']';
}
void atlas(std::ostream& out,const Stations& data) {
    out << "{\"profile\":\"station-scan-v1\",\"sites\":[";
    for (const auto& s:data.sites) {
        if (&s!=&data.sites.front()) out << ',';
        out << '[';
        string_value(out,s.node);
        out << ',';
        string_value(out,s.room);
        for (auto d:s.centre) out << ',' << std::llround(1000*d);
        out << ',' << std::llround(1000000*s.c) << ',' << std::llround(1000000*s.s)
            << ',' << std::llround(1000*s.half_x) << ',' << std::llround(1000*s.half_y)
            << ',' << s.pump << ',' << s.number << ',' << s.available << ']';
    }
    out << "],\"prices\":[";
    for (auto& v:data.table.prices) out << (&v==&data.table.prices.front() ? "" : ",") << v;
    out << "],\"samples\":[";
}
std::string word(std::istream& line) {
    std::string s;
    if (!(line>>s)) throw std::invalid_argument("missing_station_argument");
    return s;
}
}

void station_feedback(std::ostream& out,const session::StationCounter& counter,sim::ShopResult result,
                      const sim::VehicleUse& use,std::int64_t balance) {
    const auto& v=counter.visit();
    out << ",\"station\":";
    feedback(out,v,result,use,balance);
    if (const auto i=v.site()) {
        const auto& s=counter.data().sites[*i];
        out << ",\"station_node\":";
        string_value(out,s.node);
        out << ",\"offered\":" << s.available << ",\"jobs\":[";
        for (auto& j:v.jobs()) out << (&j==&v.jobs().front() ? "" : ",") << j;
        out << ']';
    }
}

int station_scan(const std::vector<std::string>& args) {
    fs::path table,stock;
    if (args.size()%2) throw std::invalid_argument("missing_station_value");
    for (std::size_t i=4;i<args.size();i+=2) {
        const auto path=fs::u8path(args[i+1]);
        if (args[i]=="--tables" && table.empty()) table=path/"restable.txt";
        else if (args[i]=="--stock" && stock.empty()) stock=path;
        else throw std::invalid_argument("invalid_station_flag");
    }
    const auto source=checked(adapters::open_directory(fs::u8path(args[3])));
    const auto catalog=checked(assets::load_catalog(*source));
    const auto data=load_stations(*source,catalog,table,stock);
    std::ostringstream out;
    atlas(out,data);
    sim::StationVisit visit;
    std::optional<sim::VehicleUse> use;
    sim::ShopMode mode=sim::ShopMode::manual;
    std::int64_t opening=0;
    unsigned rows=0;
    char buffer[257];
    while (std::cin.getline(buffer,sizeof buffer)) {
        auto n=static_cast<std::size_t>(std::cin.gcount());
        if (!std::cin.eof()) --n;
        if (n && buffer[n-1]=='\r') --n;
        if (!n) continue;
        if (++rows>16384) throw std::invalid_argument("station_sample_limit");
        std::string command(buffer,n);
        std::istringstream line(command);
        sim::ShopResult result=sim::ShopResult::ok;
        const auto name=word(line);
        if (name=="Start") {
            visit={};
            sim::Condition c;
            c.slot=number(word(line));
            c.fuel_ppb=number(word(line));
            const auto eq=sim::Equipment::from_buttons(number(word(line)));
            opening=number<std::int64_t>(word(line));
            mode=station_mode(word(line));
            if (!eq || c.slot>=catalog.vehicles.size() || opening<0 || opening>1000000000000000LL)
                throw std::invalid_argument("invalid_station_start");
            c.equipment=*eq;
            line>>std::ws;
            if (!line.eof()) {
                for (unsigned j=0;j<7;++j) {
                    const auto d=number(word(line));
                    if (d>c.full) throw std::invalid_argument("invalid_wear");
                    if (j==3) c.brakes_ppb=c.full-d;
                    else if (j==6) c.tyres_ppb=c.full-d;
                    else c.damage_ppb[j<3 ? j : j-1]=d;
                }
            }
            use=sim::VehicleUse::resume(catalog.vehicles[c.slot],c);
            if (!use) throw std::invalid_argument("invalid_station_vehicle");
        } else if (!use) throw std::invalid_argument("missing_station_start");
        else if (name=="At") {
            Location pos{};
            for (auto& v:pos) {
                v=number<double>(word(line));
                if (!(std::abs(v)<1e6)) throw std::invalid_argument("invalid_position");
            }
            const auto speed=number<double>(word(line));
            if (!(std::abs(speed)<=1000)) throw std::invalid_argument("invalid_speed");
            result=visit.observe(data,pos,speed,mode,*use,opening-visit.spent());
        } else {
            const auto k=session::shop_key(command);
            if (!k) throw std::invalid_argument("invalid_station_command");
            result=visit.press(*k,*use,opening-visit.spent());
            line.ignore(256);
        }
        std::string extra;
        if (line>>extra) throw std::invalid_argument("trailing_station_argument");
        if (rows>1) out << ',';
        feedback(out,visit,result,*use,opening-visit.spent());
    }
    if (!std::cin.eof()) throw std::invalid_argument("invalid_station_input");
    std::cout << out.str() << "]}\n";
    return 0;
}
} // namespace delivery_io
