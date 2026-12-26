#include "travel.hpp"
#include "delivery_io.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/map.hpp>
#include <reht2/session/hud.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>

namespace delivery_io {
namespace {
using namespace reht2;
using namespace presentation;

void point(std::ostream& out,const model::Location& p) {
    out << '[' << std::llround(p[0]*1000.) << ',' << std::llround(p[1]*1000.) << ',' << std::llround(p[2]*1000.) << ']';
}

void notice(std::ostream& out,const Notice& n) {
    out << '[' << n.serial << ',' << n.time << ',';
    string_value(out,n.key);
    out << ',';
    string_value(out,n.text);
    out << ',' << n.read << ']';
}

std::string word() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_map_input");
    return s;
}

double coordinate() {
    const auto v=number<double>(word());
    if (!(std::abs(v)<1e7)) throw std::invalid_argument("invalid_map_coordinate");
    return v;
}

void emit_places(std::ostream& out,const model::RoadAtlas& atlas) {
    out << "\"bounds_mm\":[";
    point(out,atlas.low); out << ','; point(out,atlas.high);
    out << "],\"places\":[";
    bool first=true;
    for (const auto& p:atlas.points) {
        if (!first) out << ',';
        first=false;
        out << '[' << p.node << ',' << static_cast<unsigned>(p.type) << ',';
        string_value(out,p.name);
        out << ',';
        point(out,p.at);
        out << ']';
    }
    out << ']';
}
} // namespace

void panel_key(PanelOptions& options,const std::string& input) {
    const auto at=input.find('@');
    if (at==std::string::npos || options.keys.size()>=256) throw std::invalid_argument("invalid_panel_key");
    const auto tick=number(input.substr(at+1));
    const auto type=input.substr(0,at);
    if ((type!="tab" && type!="p" && type!="mute" && type!="sound") ||
        (!options.keys.empty() && options.keys.back().first>tick)) throw std::invalid_argument("invalid_panel_key");
    options.keys.emplace_back(tick,type);
}

Travel::Travel(const assets::Catalog& data,const std::filesystem::path& file)
    : atlas(checked(assets::road_atlas(data))) {
    if (!file.empty()) {
        const auto bytes=adapters::read_file(file,formats::messages_limit);
        texts=checked(formats::parse_messages(file.u8string(),{bytes.data(),bytes.size()}));
    }
}

void Travel::post(const std::string& key,Argument value,Urgency priority) {
    const auto found=texts.find(key);
    std::string text=key;
    if (found!=texts.end()) {
        auto result=substitute(found->second,value);
        if (!result) throw std::invalid_argument("invalid_message_argument");
        text=*result;
    } else if (auto* n=std::get_if<double>(&value)) text+=" "+std::to_string(*n);
    else if (auto* count=std::get_if<std::int64_t>(&value)) text+=" "+std::to_string(*count);
    else if (auto* id=std::get_if<std::string>(&value)) text+=" "+*id;
    pager.post(key,std::move(text),priority);
}

void Travel::road(const model::RoadSite* site) {
    const auto id=site ? site->id : std::string{};
    if (id==event) return;
    if (!event.empty()) post("ROAD_OPEN",event);
    event=id;
    if (site) {
        centre=site->centre;
        const auto key=site->fall ? "ROCKFALL" : site->kind==model::Hazard::flood ? "FLOOD" : "ROAD_WORKS";
        post(key,event,Urgency::hazard);
    }
}

void Travel::write(std::ostream& out,const model::TruckPose& p) const {
    const auto frame=map.frame(atlas,p,800,600);
    const auto self=frame.project({p.x,p.y,p.z});
    const auto at=frame.project(centre);
    unsigned count=0;
    for (const auto& pin:atlas.points) if (map.shown(pin.type) && frame.project(pin.at).visible) ++count;
    out << "{\"tick\":" << pager.time() << ",\"mode\":" << static_cast<unsigned>(map.view())
        << ",\"zoom\":" << std::setprecision(12) << frame.zoom << ",\"player\":[" << self.x << ',' << self.y
        << ',' << self.z << ',' << frame.heading(p.yaw) << ',' << self.visible << "],\"pins\":" << count
        << ",\"target\":";
    if (map.target()) string_value(out,map.target()->name);
    else out << "null";
    out << ",\"blink\":" << map.pulse(pager.time()) << ",\"event\":";
    string_value(out,event);
    out << ",\"site_mm\":";
    if (!event.empty()) point(out,centre);
    else out << "null";
    out << ",\"visible\":" << (!event.empty() && at.visible) << ",\"focus\":" << map.focus() << ",\"fleet\":[";
    bool comma=false;
    for (const auto& pair:map.fleet()) {
        const auto& car=pair.second;
        const auto v=frame.project(car.at);
        out << (comma ? ",[" : "[") << car.driver << ',' << car.vehicle << ',' << car.color << ','
            << v.x << ',' << v.y << ',' << v.visible << ']';
        comma=true;
    }
    out << ']';
    if (shortcut) {
        out << ",\"cut_mm\":[" << shortcut->cost_mm << ',';
        point(out,shortcut->exit); out << ','; point(out,shortcut->next); out << ']';
    }
    out << ",\"signals\":" << pager.signals() << ",\"unread\":" << pager.unread()
        << ",\"pending\":" << pager.queued() << ",\"dropped\":" << pager.dropped() << ",\"current\":";
    if (pager.current()) notice(out,*pager.current());
    else out << "null";
    out << '}';
}

void Travel::history(std::ostream& out) const {
    out << ",\"history\":[";
    bool comma=false;
    for (const auto& n:pager.history()) {
        if (comma) out << ',';
        notice(out,n);
        comma=true;
    }
    out << ']';
}

bool Travel::observe(std::uint32_t driver,const model::TruckPose& p,const model::RoadSite* site,bool refresh) {
    if (!cuts) return false;
    const model::Location position{p.x,p.y,p.z};
    const bool reveal=cuts->observe(driver,position).has_value();
    if (reveal) opened.push_back(static_cast<std::uint32_t>(pager.time()));
    if (!map.target()) {
        shortcut.reset();
        return reveal;
    }
    if (!refresh && !reveal && pager.time()%model::hz!=0) return false;
    const bool previous=shortcut.has_value();
    shortcut.reset();
    const auto fix=cuts->locate(position);
    if (fix && cuts->branch(fix->link)!=sim::Shortcuts::none) {
        const auto goal=cuts->vertex(map.target()->at);
        const auto blocked=site && site->fall ? site->fall->link : sim::Shortcuts::none;
        if (goal) shortcut=cuts->guide(position,*goal,blocked);
    }
    return previous || shortcut.has_value() || reveal;
}

void Travel::update_fleet(const session::Employment& company,const sim::Market::Fleet& fleet) {
    std::vector<std::uint32_t> erase;
    for (const auto& pair:map.fleet()) erase.push_back(pair.first);
    for (const auto& m:company.markers(fleet)) if (!m.controlled && m.pose) {
        const auto& p=*m.pose;
        const model::Location position{p.x,p.y,p.z};
        const auto prior=map.fleet().find(m.driver);
        if (prior==map.fleet().end() || prior->second.at!=position || prior->second.vehicle!=m.variant)
            fleet_changed=true;
        if (!map.locate({m.driver,m.variant,fleet.at(m.variant).color,position}))
            throw std::invalid_argument("invalid_live_marker");
        erase.erase(std::remove(erase.begin(),erase.end(),m.driver),erase.end());
    }
    for (auto id:erase) {
        map.dismiss(id);
        fleet_changed=true;
    }
}

void Travel::sample(const session::Delivery& run,const PanelOptions& options,const session::Employment* company) {
    const auto& s=run.state();
    const auto before=pager.current() ? pager.current()->serial : 0u;
    if (!pager.advance(s.tick)) throw std::invalid_argument("invalid_panel_clock");
    const auto old=event;
    const auto last_index=index;
    bool browse=false;
    while (index<options.keys.size() && options.keys[index].first==s.tick) {
        const auto& key=options.keys[index++].second;
        if (key=="tab") map.tab();
        else if (key=="p") browse=true;
        else pager.volume(key=="mute" ? 0u : 100u);
    }
    const auto* site=run.race() && run.race()->stream() ? run.race()->stream()->worksite() : nullptr;
    road(site);
    const bool active=run.carrying() && (s.phase==model::Phase::accepted ||
                      s.phase==model::Phase::driving || s.phase==model::Phase::unloading);
    const bool change=active!=map.target().has_value();
    if (change) {
        if (active) {
            const auto* line=run.manifest() && !run.manifest()->cargo().empty() ?
                &run.manifest()->cargo().front() : nullptr;
            const auto station=line && line->post.goods.fuel ? model::pump_number(line->post.target) : 0u;
            const auto name=station ? std::to_string(station) : run.driver_route().to;
            map.destination(model::Landmark{station ? model::Place::fuel : model::Place::store,0,
                                            name,run.driver_route().marks.back().xyz});
            post("DESTINATION",name);
        } else map.destination({});
    }
    const auto explored=observe(session::Employment::player,s.cab,site,old!=event || change);
    if (run.speed_checks()) {
        const auto& tickets=run.speed_checks()->tickets();
        while (fines<tickets.size()) post("FINE_SPEEDING",static_cast<double>(tickets[fines++].cost_micro)/1e6,Urgency::hazard);
    }
    if (run.integrity()<integrity) {
        const auto loss=std::floor(run.integrity()*100.);
        if (loss<std::floor(integrity*100.)) post("X_INTEGRITY",loss,Urgency::order);
        integrity=run.integrity();
    }
    while (calls<run.calls().size()) {
        const auto& call=run.calls()[calls++];
        if (call.paid_micro) post("SERVICE_PAID",static_cast<double>(call.paid_micro)/1e6,Urgency::order);
        else post("NOT_ENOUGH_MONEY",{},Urgency::order);
    }
    if (company || run.race()) {
        const auto count=session::dashboard(run,company).licences.count;
        if (permits>count) post("LICENCES_EXPIRED",static_cast<std::int64_t>(permits-count),Urgency::order);
        permits=count;
    }
    while (notifications<run.events().size()) {
        const auto key=cargo_notice(run.events()[notifications++].name);
        if (!key.empty()) post(std::string(key),{},Urgency::hazard);
    }
    if (run.finished()) {
        if (run.success()) post("YOU_MADE",static_cast<double>(run.transaction_micro())/1e6,Urgency::order);
        else if (run.integrity()<=0.) post("ORDER_LOST",{},Urgency::order);
        else if (run.events().empty() || cargo_notice(run.events().back().name).empty()) {
            const bool expired=!run.events().empty() && run.events().back().name=="expired";
            post(expired ? "ORDER_EXPIRED" : "FORFEIT",std::abs(static_cast<double>(run.transaction_micro())/1e6),
                 Urgency::order);
        }
        if (index!=options.keys.size()) throw std::invalid_argument("panel_after_end");
    }
    pager.present();
    if (browse) pager.browse();
    const auto after=pager.current() ? pager.current()->serial : 0u;
    if (fleet_changed || explored || !s.tick || run.finished() || old!=event ||
        last_index!=index || before!=after || change) {
        if (frames++>=4096+model::max_seconds) throw std::invalid_argument("too_many_panel_events");
        if (frames>1) trace << ',';
        write(trace,s.cab);
        fleet_changed=false;
    }
}

void Travel::worker(std::uint32_t id,const model::Variant& vehicle,
                    const std::vector<session::WorkerPosition>& samples,bool left) {
    // The personnel simulation starts after payment. Retain its own clock
    // instead of projecting these later positions into the player's run.
    workers << ",\"worker\":{\"driver\":" << id << ",\"variant\":" << vehicle.id
            << ",\"color\":" << vehicle.color << ",\"track\":[";
    bool comma=false;
    for (const auto& sample:samples) {
        if (!map.locate({id,vehicle.id,vehicle.color,sample.position}) || !map.focus(id))
            throw std::invalid_argument("invalid_worker_position");
        workers << (comma ? ",[" : "[") << sample.tick << ',';
        point(workers,map.fleet().at(id).at);
        workers << ']';
        comma=true;
    }
    if (left) map.dismiss(id);
    workers << "],\"focus\":" << map.focus() << '}';
}

void Travel::report(std::ostream& out) const {
    out << ",\"panel\":{";
    emit_places(out,atlas);
    discovery(out);
    out << ",\"frames\":[" << trace.str() << ']';
    history(out);
    out << workers.str() << '}';
}

int map_scan(const std::vector<std::string>& args) {
    const auto count=number(word());
    if (!count || count>1024) throw std::invalid_argument("invalid_map_count");
    const auto source=checked(adapters::open_directory(std::filesystem::u8path(args[3])));
    const auto catalog=checked(assets::load_catalog(*source));
    Travel travel(catalog,args.size()==6 ? std::filesystem::u8path(args[5]) : std::filesystem::path{});
    travel.start_map(catalog,0,{});
    auto driver=session::Employment::player;
    auto roads=checked(assets::traffic_network(catalog,{},false,true));
    std::vector<std::string> rooms;
    for (const auto& link:roads.links) rooms.push_back(link.room);
    auto& events=roads.events.emplace();
    const auto walls=checked(assets::route_fences(*source,catalog,{},nullptr,rooms,nullptr,&roads.water,&events));
    sim::RoadWorks schedule;
    if (walls.empty() || !schedule.prepare(roads,10^0x416d6249u)) throw std::invalid_argument("invalid_map_events");
    std::ostringstream result;
    result << "{\"profile\":\"map-v1\",\"messages\":" << travel.texts.size() << ',';
    emit_places(result,travel.atlas);
    result << ",\"frames\":[";
    auto& map=travel.map;
    auto& pager=travel.pager;
    model::TruckPose p{};
    for (unsigned i=0;i<count;++i) {
        const auto tick=number<std::uint64_t>(word());
        const auto op=word();
        if (!pager.advance(tick,op=="pause") || tick>model::hz*model::max_seconds)
            throw std::invalid_argument("invalid_map_time");
        const model::Location observer{p.x,p.y,p.z};
        schedule.update(roads,pager.time(),&observer);
        if (op=="pose") p={coordinate(),coordinate(),coordinate(),coordinate()};
        else if (op=="driver") driver=number(word());
        else if (op=="tab") map.tab();
        else if (op=="filter") map.filter(number(word()));
        else if (op=="volume") pager.volume(number(word()));
        else if (op=="clear") map.destination({});
        else if (op=="goal") {
            const auto node=number(word());
            const auto& points=travel.atlas.points;
            const auto it=std::find_if(points.begin(),points.end(),[&](const auto& x){return x.node==node;});
            if (it==points.end()) throw std::invalid_argument("unknown_landmark");
            map.destination(*it);
        } else if (op=="car") {
            if (!map.locate({number(word()),number(word()),number(word()),{coordinate(),coordinate(),coordinate()}}))
                throw std::invalid_argument("invalid_fleet_pin");
        } else if (op=="follow") {
            if (!map.focus(number(word()))) throw std::invalid_argument("unknown_driver");
        } else if (op=="dismiss") map.dismiss(number(word()));
        else if (op=="site") {
            if (!schedule.select(roads,number(word()))) throw std::invalid_argument("unknown_site");
        } else if (op=="msg") {
            const auto key=word(),v=word();
            if (!travel.texts.count(key)) throw std::invalid_argument("unknown_message");
            if (v=="-") travel.post(key);
            else if (v[0]=='s') travel.post(key,v.substr(1));
            else if (v[0]=='d') travel.post(key,number<std::int64_t>(v.substr(1)));
            else if (v[0]=='g') travel.post(key,number<double>(v.substr(1)));
            else throw std::invalid_argument("invalid_message_argument");
        } else if (op!="wait" && op!="p" && op!="pause") throw std::invalid_argument("invalid_map_action");
        travel.road(events.current());
        if (op=="pose") travel.observe(driver,p,events.current(),true);
        if (op=="clear" || op=="goal" || op=="driver") travel.shortcut.reset();
        pager.present();
        if (op=="p") pager.browse();
        if (i) result << ',';
        travel.write(result,p);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_map_tail");
    result << ']';
    travel.discovery(result);
    travel.history(result);
    std::cout << result.str() << "}\n";
    return 0;
}
} // namespace delivery_io
