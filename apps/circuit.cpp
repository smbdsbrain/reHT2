#include "circuit.hpp"
#include "delivery_io.hpp"
#include "depot.hpp"
#include <reht2/assets/oil.hpp>
#include <reht2/assets/depot.hpp>

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/circuit.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/assets/variants.hpp>
#include <reht2/formats/messages.hpp>
#include <reht2/presentation/pager.hpp>
#include <reht2/session/employment.hpp>
#include <set>
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/circuit.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/sim/circuit.hpp>
#include <reht2/sim/collision.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace delivery_io {
namespace {
using namespace reht2;
using namespace model;
namespace fs=std::filesystem;
long long mm(double v) { return std::llround(1000.*v); }

std::string word() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_ring_input");
    return s;
}
Location position() {
    Location p{};
    for (auto& v:p) {
        v=number<double>(word());
        if (!(std::abs(v)<1e7)) throw std::invalid_argument("invalid_ring_pose");
    }
    return p;
}
void point(std::ostream& out,const Location& p) {
    out << '[' << mm(p[0]) << ',' << mm(p[1]) << ',' << mm(p[2]) << ']';
}

void atlas(std::ostream& out,const Circuit& c) {
    out << "\"direction\":" << c.direction << ",\"length_mm\":" << c.lap.length()
        << ",\"segments\":" << c.lap.legs.size() << ",\"faces\":" << c.surface.size()
        << ",\"fences\":" << c.walls.size() << ",\"stands\":" << c.stand_walls << ",\"grid\":[";
    for (const auto& g:c.grid) {
        out << (&g==&c.grid.front() ? "[" : ",[") << mm(g.station) << ',';
        point(out,{g.pose.x,g.pose.y,g.pose.z});
        out << ',' << mm(g.pose.yaw) << ',';
        point(out,g.parking); out << ']';
    }
    out << "],\"planes\":[";
    for (const auto& gate:c.gates) {
        out << (&gate==&c.gates.front() ? "[" : ",[") << mm(gate.station) << ',';
        point(out,gate.centre);
        out << ',' << mm(gate.nx) << ',' << mm(gate.ny) << ',' << mm(gate.left) << ',' << mm(gate.right) << ']';
    }
    out << "],\"entrance\":[";
    point(out,c.entrance.centre);
    out << ',' << mm(c.entrance.left) << "],\"targets\":[";
    for (const auto& n:c.nodes) {
        if (&n!=&c.nodes.front()) out << ',';
        point(out,n);
    }
    out << "],\"works\":[";
    point(out,c.rollers[0]); out << ','; point(out,c.rollers[1]);
    out << ']';
}

int scan(const Circuit& c) {
    const auto count=number(word());
    if (count>8192) throw std::invalid_argument("invalid_ring_count");
    sim::TrackSurface surface;
    sim::Fences fences;
    if (!surface.build(c) || !fences.build(c.walls)) throw std::invalid_argument("invalid_ring_geometry");
    sim::LapState player,ai;
    std::ostringstream out;
    out << "{\"profile\":\"ring-scan-v1\",";
    atlas(out,c);
    out << ",\"samples\":[";
    for (unsigned j=0;j<count;++j) {
        if (j) out << ',';
        const auto key=word();
        if (key=="cross") {
            const auto time=number(word());
            const auto a=position(),b=position();
            int gate=-1;
            sim::Marker mark=sim::Marker::ignored;
            std::vector<std::pair<double,unsigned>> hits;
            for (unsigned i=0;i<c.gates.size();++i)
                if (const auto t=sim::gate_crossing(c.gates[i],a,b)) hits.emplace_back(*t,i);
            std::sort(hits.begin(),hits.end());
            for (const auto& hit:hits) {
                gate=static_cast<int>(hit.second);
                if (time>sim::green_tick) mark=sim::player_marker(player,hit.second,time-sim::green_tick,hit.first);
            }
            out << '[' << gate << ',' << static_cast<unsigned>(mark) << ',' << player.expected << ','
                << player.laps << ',' << player.warnings << ',' << player.finish << ']';
        } else if (key=="access") {
            const auto time=number(word()),racing=number(word()),ready=number(word());
            const auto a=position(),b=position();
            if (racing>1) throw std::invalid_argument("invalid_access_state");
            const auto invite=sim::RaceInvitation::make(0,700,1200,ready);
            out << static_cast<unsigned>(sim::crossing_access(c,a,b,racing!=0,invite,time));
        } else if (key=="node") {
            const auto mark=sim::rival_target(c,ai,position());
            out << '[' << static_cast<unsigned>(mark) << ',' << ai.targets << ']';
        } else if (key=="road") {
            const auto p=position();
            const auto sample=surface.query(c,p);
            const auto clear=fences.clear({p[0],p[1],p[2]},sim::hull_radius(Body::truck));
            out << '[' << sample.material << ',' << mm(sample.z) << ',' << clear << ']';
        } else if (key=="wall") {
            const auto a=position(),b=position();
            const auto yaw=std::atan2(b[1]-a[1],b[0]-a[0]);
            sim::Motion motion{{a[0],a[1],a[2],yaw},{b[0],b[1],b[2],yaw},6000,12,Body::truck};
            const auto hit=fences.resolve(motion);
            out << '[' << static_cast<bool>(hit) << ',' << mm(motion.speed) << ']';
        } else if (key=="lamp") out << static_cast<unsigned>(sim::start_lamp(number(word())));
        else if (key=="invite") {
            const auto now=number<std::uint64_t>(word());
            const auto range=number<double>(word()),cost=number<double>(word());
            const auto amount=number(word());
            const auto arrive=number<std::uint64_t>(word());
            auto call=sim::RaceInvitation::make(now,range,cost,amount);
            if (call) out << '[' << call->deadline << ',' << call->enter(arrive) << ']';
            else out << "null";
        } else if (key=="reset") { player={}; ai={}; out << "null"; }
        else throw std::invalid_argument("unknown_ring_probe");
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_ring_tail");
    std::cout << out.str() << "]}\n";
    return 0;
}

void standings(const session::CircuitGame& game,const std::string& admission,const session::Employment* career) {
    const auto condition=game.use()->condition();
    std::cout << "{\"profile\":\"ring-v1\",\"direction\":" << game.track().direction
              << ",\"tick\":" << game.tick() << ",\"green\":" << sim::green_tick
              << ",\"lamp\":" << static_cast<unsigned>(sim::start_lamp(game.tick()))
              << ",\"elapsed\":" << (game.tick()>sim::green_tick ? game.tick()-sim::green_tick : 0)
              << ",\"prize_micro\":" << game.prize().amount_micro
              << ",\"licence_until\":" << game.prize().licences.first().value_or(0)
              << ",\"grants\":" << game.prize().licences.count() << ",\"streak\":" << game.prize().streak
              << ",\"condition\":[" << condition.fuel_ppb << ',' << condition.tyres_ppb << ','
              << condition.brakes_ppb << ',' << condition.heat_ppb << ',' << condition.odometer_mm
              << "]," << admission;
    if (career) {
        const auto* account=career->roster().find(session::Employment::player);
        std::cout << ",\"company\":[" << career->now() << ',' << account->cash << ','
                  << account->licences.count() << ',' << career->consecutive_wins() << ']';
    }
    std::cout << ",\"cars\":[";
    std::size_t i=0;
    for (const auto& c:game.cars()) {
        const auto& s=c.standing;
        const auto& lap=s.lap;
        if (i) std::cout << ',';
        std::cout << "{\"slot\":" << s.slot << ",\"tech\":" << c.vehicle.slot
                  << ",\"place\":" << game.place(i) << ",\"laps\":" << lap.laps
                  << ",\"targets\":" << lap.targets << ",\"expected\":" << lap.expected
                  << ",\"warnings\":" << lap.warnings << ",\"finish\":" << lap.finish
                  << ",\"withdrawn\":" << lap.withdrawn << ",\"splits\":["
                  << lap.splits[0] << ',' << lap.splits[1] << ',' << lap.splits[2]
                  << "],\"speed_mm_s\":" << mm(c.drive.speed_m_s)
                  << ",\"station_mm\":" << mm(s.station) << ",\"offset_mm\":" << mm(c.offset)
                  << ",\"contacts\":" << c.contacts << ",\"wet\":" << c.wet
                  << ",\"works\":" << c.works << ",\"xyz_mm\":";
        point(std::cout,{c.cab.x,c.cab.y,c.cab.z});
        std::cout << '}';
        ++i;
    }
    std::cout << "],\"events\":[";
    for (const auto& e:game.events())
        std::cout << (&e==&game.events().front() ? "[" : ",[") << e.tick << ',' << e.slot
                  << ',' << static_cast<unsigned>(e.marker) << ',' << e.value << ']';
    std::cout << "]}\n";
}

int play(const std::vector<std::string>& args,const ports::IReadStore& source,Circuit track) {
    using namespace session;
    unsigned slot=21,opponents=3,position=1,seed=42,until=race_limit;
    bool pilot=false;
    fs::path save,resume,tables,company_in,company_out;
    DepotOptions depot;
    unsigned fuel=sim::Condition::full,wait=0;
    std::optional<std::array<Location,2>> approach;
    double camera=0,cost=0;
    std::set<std::string> flags;
    for (std::size_t i=5;i<args.size();++i) {
        const auto& flag=args[i];
        if (!flags.insert(flag).second) throw std::invalid_argument("duplicate_ring_option");
        if (flag=="--pilot") { pilot=true; continue; }
        if (++i==args.size()) throw std::invalid_argument("missing_ring_value");
        const auto& value=args[i];
        if (flag=="--vehicle") slot=number(value);
        else if (flag=="--invite") {
            if (i+2>=args.size()) throw std::invalid_argument("missing_invitation_value");
            camera=number<double>(value);
            cost=number<double>(args[++i]);
            wait=number(args[++i]);
        } else if (flag=="--entry") {
            if (i+5>=args.size()) throw std::invalid_argument("missing_approach");
            approach.emplace();
            for (auto& p:*approach) for (auto& v:p) {
                v=number<double>(args[i++]);
                if (!(std::abs(v)<1e7)) throw std::invalid_argument("invalid_entry");
            }
            --i;
        } else if (flag=="--fuel-ppb") fuel=number(value);
        else if (flag=="--tables") tables=fs::u8path(value);
        else if (flag=="--supply") depot.supply=fs::u8path(value);
        else if (flag=="--company-load") company_in=fs::u8path(value);
        else if (flag=="--company-save") company_out=fs::u8path(value);
        else if (flag=="--rivals") opponents=number(value);
        else if (flag=="--grid") position=number(value);
        else if (flag=="--seed") seed=number(value);
        else if (flag=="--ticks") until=number(value);
        else if (flag=="--save") save=fs::u8path(value);
        else if (flag=="--resume") resume=fs::u8path(value);
        else throw std::invalid_argument("unknown_ring_option");
    }
    const auto catalog=checked(assets::load_catalog(source));
    const auto edition=checked(assets::edition_key(source));
    if ((approach && !flags.count("--invite")) || opponents>7 || !position || position>8 || until>race_limit || (!save.empty() && !resume.empty()) ||
        (company_in.empty() && (!company_out.empty() || !depot.supply.empty())) || (!company_out.empty() && !save.empty()) ||
        (!company_in.empty() && (flags.count("--vehicle") || flags.count("--fuel-ppb") || tables.empty())))
        throw std::invalid_argument("invalid_ring_setup");
    assets::Variants fleet;
    std::optional<Employment> career;
    CompanyInputs ids{};
    std::optional<DepotMap> map;
    std::optional<sim::FreightDesk> desk;
    if (!company_in.empty()) {
        const auto vp=tables/"evehicles.txt",gp=tables/"merchandise.txt";
        const auto v=adapters::read_file(vp,formats::variants_limit);
        const auto g=adapters::read_file(gp,formats::goods_limit);
        fleet=checked(assets::load_variants(vp.u8string(),{v.data(),v.size()},catalog));
        auto products=checked(assets::load_goods(gp.u8string(),{g.data(),g.size()}));
        ids={catalog.dataset_id,edition,table_key(v),table_key(g)};
        const auto bytes=adapters::read_file(company_in,company_limit);
        career=checked(Employment::load({bytes.data(),bytes.size()},ids,fleet,assets::parking_sites(catalog)));
        if (career->debt().bankrupt) throw std::invalid_argument("bankrupt");
        if (!career->garage()) throw std::invalid_argument("missing_garage");
        if (career->player_trailer() || (career->control() && career->control()->order))
            throw std::invalid_argument("busy_cab");
        if (!depot.supply.empty()) {
            if (!career->competition()) throw std::invalid_argument("missing_competition");
            auto board=start_board(depot,products,ids.goods,career->population_seed(seed));
            if (career->supply() && board.profile()!=career->supply()) throw std::invalid_argument("foreign_depot_supply");
            map=career->populated() ? checked(assets::oil_map(source,catalog)) : checked(assets::depot_map(source,catalog));
            desk.emplace(freight_desk(std::move(board),*map,catalog,edition));
        }
        slot=career->garage()->owned.slot;
    }
    if (slot>=catalog.vehicles.size()) throw std::invalid_argument("unknown_vehicle");
    CircuitEntry entry;
    entry.vehicle.slot=slot;
    entry.vehicle.fuel_ppb=fuel;
    if (career) {
        if (career->condition()) entry.vehicle=*career->condition();
        entry.time=career->now();
        entry.cash=career->roster().find(Employment::player)->cash;
        entry.streak=career->consecutive_wins();
    }
    std::ostringstream admission;
    admission << "\"admission\":";
    if (flags.count("--invite")) {
        const auto offer=sim::RaceInvitation::make(entry.time,camera,cost,opponents);
        if (!offer) { std::cout << "{\"profile\":\"ring-v1\",\"status\":\"waiting\"}\n"; return 0; }
        const auto delay=offer->deadline-offer->announced;
        presentation::Pager pager;
        const std::string key="RACES_TO_TAKE_PLACE_IN";
        const auto minutes=delay/(60*hz);
        auto message=key+" "+std::to_string(minutes);
        if (!tables.empty()) {
            const auto path=tables/"Ms.txt";
            const auto bytes=adapters::read_file(path,formats::messages_limit);
            const auto all=checked(formats::parse_messages(path.u8string(),{bytes.data(),bytes.size()}));
            const auto found=all.find(key);
            if (found==all.end()) throw std::invalid_argument("missing_invitation");
            const auto text=presentation::substitute(found->second,static_cast<double>(minutes));
            if (!text) throw std::invalid_argument("invalid_invitation");
            message=*text;
        }
        if (!pager.advance(entry.time) || !pager.post(key,message)) throw std::runtime_error("invalid_pager");
        pager.present();
        if (!pager.current()) throw std::runtime_error("missing_signal");
        admission << "{\"deadline\":" << offer->deadline << ",\"minutes\":" << minutes
                  << ",\"signals\":" << pager.signals() << ",\"text\":";
        string_value(admission,pager.current()->text);
        admission << '}';
        if (approach && !sim::gate_crossing(track.entrance,approach->front(),approach->back())) {
            std::cout << "{\"profile\":\"ring-v1\",\"status\":\"outside\"," << admission.str() << "}\n";
            return 0;
        }
        if (wait>delay || !offer->enter(entry.time+wait)) {
            std::cout << "{\"profile\":\"ring-v1\",\"status\":\"late\"," << admission.str() << "}\n";
            return 0;
        }
        if (career && wait) {
            if (!career->wait(wait,fleet,desk ? &*desk : nullptr) || career->debt().bankrupt)
                throw std::invalid_argument("invalid_ring_wait");
            entry.time=career->now();
            entry.cash=career->roster().find(Employment::player)->cash;
        }
    } else admission << "null";
    CircuitGame game(std::move(track));
    if (!game.line_up(std::vector<VehicleSpec>(1+opponents,catalog.vehicles[slot]),position,seed,
                      catalog.tech_key,edition,entry)) throw std::invalid_argument("invalid_ring_grid");
    if (!resume.empty()) {
        const auto data=adapters::read_file(resume,circuit_save_limit);
        if (!game.resume({data.data(),data.size()}) || game.tick()>until) throw std::invalid_argument("invalid_ring_save");
    }
    std::string line;
    while (game.tick()<until && !game.ended()) {
        if (pilot) {
            if (!game.step()) throw std::runtime_error("invalid_ring_step");
        } else {
            if (!std::getline(std::cin,line)) break;
            if (line=="quit" || line=="quit\r") { game.step(CircuitInput{DriveKey::release,Turn::centre,true}); break; }
            const auto cmd=parse_player(line);
            if (!cmd || cmd->action!=DepotAction::none || cmd->ticks>until-game.tick())
                throw std::invalid_argument("invalid_ring_keys");
            for (unsigned j=0;j<cmd->ticks && !game.ended();++j)
                if (!game.step(CircuitInput{cmd->pedal,cmd->turn})) throw std::runtime_error("invalid_ring_step");
        }
    }
    if (!save.empty()) {
        const auto bytes=game.save();
        if (bytes.empty()) throw std::invalid_argument("ring_over");
        adapters::publish(fs::u8path(args[4]),save,{bytes.data(),bytes.size()},valid_circuit_file,circuit_save_limit);
    }
    if (career && game.ended() && !career->receive(game,&fleet,desk ? &*desk : nullptr)) throw std::runtime_error("invalid_ring_receipt");
    if (!company_out.empty()) {
        if (!game.ended()) throw std::invalid_argument("unfinished_ring");
        const auto bytes=career->save(ids);
        if (bytes.empty()) throw std::runtime_error("invalid_company_save");
        adapters::publish(fs::u8path(args[4]),company_out,{bytes.data(),bytes.size()},valid_company_file,company_limit);
    }
    standings(game,admission.str(),career ? &*career : nullptr);
    return 0;
}
} // namespace

int circuit_command(const std::vector<std::string>& args) {
    const auto source=checked(adapters::open_directory(fs::u8path(args[4])));
    auto track=checked(assets::circuit(*source,number(args[2])));
    if (args.size()==5 && args[1]=="--ring-scan") return scan(track);
    if (args[1]=="--ring") return play(args,*source,std::move(track));
    throw std::invalid_argument("invalid_ring_options");
}

} // namespace delivery_io
