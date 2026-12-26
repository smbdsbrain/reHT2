#include "depot.hpp"
#include "delivery_io.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/formats/supply.hpp>
#include <reht2/session/load_sheet.hpp>
#include <iomanip>
#include <cmath>
#include <iostream>

namespace delivery_io {
namespace {
using namespace reht2;
using namespace sim;
using namespace model;
namespace fs=std::filesystem;
const char* reason(DepotResult r) {
    switch (r) {
    case DepotResult::loaded: return "loaded";
    case DepotResult::missing: return "missing";
    case DepotResult::wrong_vehicle: return "wrong_vehicle";
    case DepotResult::wrong_gate: return "wrong_gate";
    case DepotResult::stale: return "stale";
    case DepotResult::busy: return "busy";
    case DepotResult::full: return "full";
    case DepotResult::tanker: return "requires_tanker";
    case DepotResult::unreachable: return "unreachable";
    }
    throw std::logic_error("depot_status");
}
const VehicleSpec& vehicle(const assets::Catalog& data,unsigned slot) {
    if (slot>=data.vehicles.size()) throw std::invalid_argument("unknown_vehicle");
    return data.vehicles[slot];
}
void posting(std::ostream& out,const Posting& post,std::uint64_t tick,bool scan) {
    const auto product=post.goods.shown_id(scan,static_cast<unsigned>(tick/hz));
    out << '[' << post.code << ',' << (post.column==Body::truck ? 0 : 1) << ',' << product << ','
        << post.target << ',' << post.issued << ',' << post.due << ',' << post.ticket << ',' << post.left(tick) << ']';
}
void terms(std::ostream& out,const Quote& q) {
    out << '[' << std::llround(q.seconds*1000) << ',' << std::llround(q.lot.quantity*1e6)
        << ',' << std::llround(q.lot.kg*1000) << ',' << std::llround(q.lot.m3*1000)
        << ',' << std::llround((1.-q.lot.resistance)*10000) << ',' << std::llround(q.lot.rate*100)
        << ',' << static_cast<std::int64_t>(1.5*q.lot.rate) << ']';
}
void card(std::ostream& out,const DepotBoard& board,const DepotMap& map,const VehicleSpec& v,
          unsigned code,bool scanner) {
    const auto* p=board.lookup(code,v.body);
    if (!p) { out << "null"; return; }
    out << "{\"post\":";
    posting(out,*p,board.now(),scanner);
    out << ",\"terms\":";
    if (const auto q=board.preview(map,v,code,scanner)) terms(out,q->terms);
    else out << "null";
    out << '}';
}
void desk(std::ostream& out,const DepotBoard& board,Body body,unsigned town) {
    out << '[';
    bool comma=false;
    for (const auto& p:board.list(town,body)) {
        if (comma) out << ',';
        posting(out,p,board.now(),false);
        comma=true;
    }
    out << ']';
}
void geometry(std::ostream& out,const DepotMap& map) {
    out << "{\"sites\":[";
    bool comma=false;
    for (const auto& s:map.sites) {
        const auto& a=s.area;
        out << (comma ? ",[" : "[") << s.action << ',' << s.code << ',' << s.has_way;
        for (auto v:a.centre) out << ',' << std::llround(v*1000);
        out << ',' << std::llround(a.c*1000000) << ',' << std::llround(a.s*1000000)
            << ',' << std::llround(a.half_x*1000) << ',' << std::llround(a.half_y*1000)
            << ',' << std::llround(s.radius*1000) << ']';
        comma=true;
    }
    out << "],\"legs\":[";
    comma=false;
    for (unsigned from=0;from<freight_towns;++from) for (unsigned j=1;j<=4;++j)
        for (unsigned to=0;to<freight_towns;++to) {
            const unsigned gate=from*100+j;
            if (const auto d=map.leg(gate,to)) {
                out << (comma ? ",[" : "[") << gate << ',' << to << ','
                    << std::llround(d->load_m*1000) << ',' << std::llround(d->town_m*1000) << ']';
                comma=true;
            }
        }
    out << "]}";
}
Location point() {
    Location p{};
    for (auto& v:p) {
        if (!(std::cin>>v) || !(std::abs(v)<1.e9)) throw std::invalid_argument("invalid_depot_point");
        v*=.001;
    }
    return p;
}
std::uint64_t integer() {
    std::string s;
    if (!(std::cin>>s)) throw std::invalid_argument("missing_depot_number");
    return number<std::uint64_t>(s);
}
unsigned field() {
    const auto v=integer();
    if (v>0xffffffffu) throw std::invalid_argument("depot_field_overflow");
    return static_cast<unsigned>(v);
}
}

sim::Posting dispatch_from_depot(const DepotOptions& options,model::Order& order,
    const model::VehicleSpec& vehicle,const model::DepotMap& map,
    const std::vector<model::Product>& goods,std::uint64_t key,std::uint64_t tick,
    std::optional<sim::DepotBoard>& active) {
    auto board=start_board(options,goods,key,order.seed);
    if (!board.advance(tick)) throw std::invalid_argument("depot_clock_range");
    const unsigned gate=number(order.from);
    if (sim::depot_code(gate)!=order.from) throw std::invalid_argument("invalid_gate");
    const auto* p=board.lookup(gate,vehicle.body);
    if (!p) throw std::invalid_argument("no_depot_offer");
    const auto pickup=board.take(map,vehicle,gate,options.ticket.value_or(p->ticket));
    if (!pickup.card) throw std::invalid_argument(reason(pickup.result));
    order.to=sim::depot_code(p->target*100);
    order.bill->product=p->goods;
    order.bill->cargo=p->goods.label();
    active=std::move(board);
    return active->cargo().front().post;
}

void manifest_fields(std::ostream& out,const session::Delivery& run) {
    if (!run.manifest()) return;
    const auto& m=*run.manifest();
    const auto site=depot_at(m.map(),run.position());
    if (run.reversing()) out << ",\"reverse\":true";
    if (const auto& t=run.train()) {
        const auto& p=t->pose();
        const auto weight=t->mass(run.roadside() || run.state().phase!=Phase::offered ? m.kilograms() : 0);
        out << ",\"trailer\":{\"slot\":" << t->trailer().slot << ",\"attached\":" << (t->attached() ? "true" : "false")
            << ",\"waiting\":" << (run.waiting_for_tractor() ? "true" : "false")
            << ",\"indicator\":" << t->indicator(run.state().tick) << ",\"result\":" << static_cast<unsigned>(t->last())
            << ",\"xyz\":[" << p.x << ',' << p.y << ',' << p.z << "],\"yaw\":" << p.yaw << ",\"angle\":" << t->angle()
            << ",\"speed_m_s\":" << t->speed() << ",\"contacts\":" << t->contacts()
            << ",\"saddle_kg\":" << weight.saddle << ",\"tractor_axles_kg\":" << weight.tractor
            << ",\"trailer_axles_kg\":" << weight.trailer << ",\"supports_down\":" << (t->attached() ? "false" : "true")
            << ",\"cargo_kg\":" << (run.roadside() || run.state().phase!=Phase::offered ? m.kilograms() : 0);
        if (t->tanker()) {
            const auto& f=t->fire();
            out << ",\"fire\":{\"lit\":" << (f.lit ? "true" : "false") << ",\"tick\":" << f.start
                << ",\"flashes\":" << f.flashes << ",\"kicks\":" << f.kicks
                << ",\"fires\":" << (f.cluster ? 12 : 0) << ",\"spent\":" << (f.spent ? "true" : "false") << '}';
        }
        out << '}';
    }
    out << ",\"manifest\":{\"clock\":" << m.board().now()
        << ",\"revisions\":" << m.board().revisions()
        << ",\"mass_kg\":" << run.mass_kg() << ",\"gate\":";
    if (site && site->action==17 && site->has_way) out << site->code;
    else out << "null";
    out << ",\"lines\":[";
    bool comma=false;
    const bool scanner=run.devices().scanner;
    if (run.state().phase==Phase::driving && !run.waiting_for_tractor()) for (const auto& c:m.cargo()) {
        auto money=forecast(c.terms.lot,c.integrity,run.ahead() || run.place()>1);
        out << (comma ? ",{" : "{") << "\"ticket\":" << c.post.ticket
            << ",\"gate\":" << c.post.code << ",\"town\":" << c.post.target
            << ",\"cargo_id\":" << c.post.goods.shown_id(scanner,m.now()/hz)
            << ",\"accepted\":" << c.accepted-m.origin() << ",\"deadline\":" << m.deadline(c)
            << ",\"integrity_ppb\":" << std::llround(c.integrity*1e9)
            << ",\"estimate_micro\":" << std::llround(money.net()*1e6) << ",\"terms\":";
        terms(out,c.terms);
        out << '}';
        comma=true;
    }
    out << "],\"receipts\":[";
    comma=false;
    for (const auto& r:m.receipts()) {
        const auto status=r.outcome==Outcome::delivered ? "paid" : r.outcome==Outcome::expired ? "expired" :
                          r.outcome==Outcome::robbed ? "robbed" : r.outcome==Outcome::seized ? "seized" : r.outcome==Outcome::lost ? "lost" : r.outcome==Outcome::abandoned ? "abandoned" : "forfeited";
        out << (comma ? ",{" : "{") << "\"ticket\":" << r.card.post.ticket
            << ",\"gate\":" << r.card.post.code << ",\"town\":" << r.card.post.target
            << ",\"tick\":" << r.tick << ",\"outcome\":\"" << status
            << "\",\"premium\":" << (r.premium ? "true" : "false")
            << ",\"integrity_ppb\":" << std::llround(r.card.integrity*1e9)
            << ",\"amount_micro\":" << r.amount_micro << '}';
        comma=true;
    }
    out << "],\"course\":\"" << run.driver_route().to << "\"}";
}

int depot_scan(const std::vector<std::string>& args) {
    if (args.size()<8 || args[2]!="--data" || args[4]!="--goods" || args[6]!="--supply")
        throw std::invalid_argument("depot_scan_arguments");
    const auto store=checked(adapters::open_directory(fs::u8path(args[3])));
    const auto catalog=checked(assets::load_catalog(*store));
    const auto bytes=adapters::read_file(fs::u8path(args[5]),formats::goods_limit);
    const auto goods=checked(assets::load_goods(args[5],{bytes.data(),bytes.size()}));
    DepotOptions options;
    options.supply=fs::u8path(args[7]);
    unsigned seed=42;
    for (std::size_t j=8;j<args.size();j+=2) {
        if (j+1==args.size()) throw std::invalid_argument("missing_depot_option");
        if (args[j]=="--seed") seed=number(args[j+1]);
        else if (args[j]=="--progress-ppm") options.progress=number(args[j+1]);
        else throw std::invalid_argument("depot_scan_option");
    }
    auto board=start_board(options,goods,table_key(bytes),seed);
    const auto map=checked(assets::depot_map(*store,catalog));
    std::string cmd;
    unsigned requests=0;
    while (std::cin>>cmd) {
        if (++requests>100000) throw std::invalid_argument("depot_request_limit");
        if (!board.advance(integer())) throw std::invalid_argument("depot_clock_range");
        auto& out=std::cout;
        if (cmd=="Sites") geometry(out,map);
        else if (cmd=="All") {
            out << "{\"revisions\":" << board.revisions() << ",\"posts\":[";
            bool comma=false;
            for (const auto& p:board.postings()) if (p) {
                if (comma) out << ',';
                posting(out,*p,board.now(),false);
                comma=true;
            }
            out << "]}";
        } else if (cmd=="Unload") {
            const auto count=board.unload_at(map,point());
            out << "{\"unloaded\":" << count << ",\"remaining\":" << board.cargo().size() << '}';
        } else if (cmd=="Visit" || cmd=="Load") {
            const auto& v=vehicle(catalog,field());
            const auto pos=point();
            if (cmd=="Load") {
                const auto gate=field();
                const auto taken=board.take_at(map,pos,v,gate,integer());
                out << "{\"result\":\"" << reason(taken.result) << "\"";
                out << ",\"lots\":" << board.cargo().size();
                if (taken.card) { out << ",\"terms\":"; terms(out,taken.card->terms); }
                out << '}';
            } else if (const auto* site=depot_at(map,pos)) {
                out << "{\"action\":" << site->action << ",\"code\":" << site->code << ",\"info\":";
                if (site->action==19) desk(out,board,v.body,site->code);
                else card(out,board,map,v,site->code,false);
                out << '}';
            } else out << "null";
        } else if (cmd=="List" || cmd=="Card" || cmd=="Scanner") {
            const auto& v=vehicle(catalog,field());
            const auto code=field();
            if (cmd=="List") desk(out,board,v.body,code);
            else card(out,board,map,v,code,cmd=="Scanner");
        } else if (cmd=="Quote" || cmd=="Sheet") {
            const auto& v=vehicle(catalog,field());
            const auto source=field(),target=field(),item=field();
            if (item>=goods.size()) throw std::invalid_argument("invalid_product");
            const Posting p{source,target,goods[item].body,goods[item]};
            const auto q=depot_quote(map,v,p);
            if (cmd=="Quote") {
                if (q) terms(out,*q);
                else out << "null";
            } else {
                const auto impact=field(),place=field(),finished=field(),age=field();
                if (finished>1 || place<1 || place>6) throw std::invalid_argument("invalid_sheet_position");
                if (!q) out << "null";
                else {
                    const session::LoadStatus live{after_impact(1,q->lot.resistance,impact*.001),place,
                        finished!=0,age,static_cast<std::uint32_t>(q->seconds*hz)};
                    const auto e=session::load_estimate(q->lot,v.capacity,live);
                    out << "{\"terms\":";
                    terms(out,*q);
                    out << ",\"volume\":" << int(q->lot.limit==Limit::volume)
                        << ",\"free\":[" << std::llround(e.spare.kg*1000) << ',' << std::llround(e.spare.m3*1000)
                        << "],\"rate\":" << e.base << ",\"maximum\":" << e.maximum << ",\"left\":" << e.left
                        << ",\"integrity\":" << std::llround(live.integrity*1000000)
                        << ",\"damage\":" << e.damage << ",\"net\":" << e.net << ",\"bonus\":" << int(e.bonus)
                        << ",\"lost\":" << int(e.lost) << ",\"expired\":" << int(e.expired) << ",\"page\":[";
                    bool first=true;
                    for (const auto& line:session::load_lines({p,*q},v.capacity,&live)) {
                        if (!first) out << ',';
                        first=false;
                        out << std::quoted(line);
                    }
                    out << "]}";
                }
            }
        } else throw std::invalid_argument("depot_command");
        out << '\n' << std::flush;
    }
    return 0;
}
} // namespace delivery_io
