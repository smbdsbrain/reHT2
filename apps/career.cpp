#include "trip.hpp"
#include "depot.hpp"
#include "delivery_io.hpp"
#include <reht2/adapters/output.hpp>
#include <reht2/assets/dealers.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/parking.hpp>
#include "finds.hpp"
#include <reht2/assets/oil.hpp>
#include <reht2/assets/atlas.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/session/radio.hpp>
#include <reht2/session/load_sheet.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/sim/steering.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <stdexcept>

namespace trip {
using namespace reht2;
using namespace model;
using namespace session;
using std::to_string;
namespace {
sim::Money funds(const Employment& game) { return game.roster().find(Employment::player)->cash; }
const char* sale(sim::DealStatus status) {
    constexpr const char* names[]={"bought","reserved","declined","unavailable","pending","missing","funds","overflow","scammed"};
    return names[static_cast<unsigned>(status)];
}

Order terms(const sim::Posting& post,const Employment& game,unsigned seed) {
    Order o;
    o.from=sim::depot_code(post.code);
    o.to=sim::depot_code(post.target*100);
    o.seed=seed;
    o.bill=Waybill{post.goods.label(),game.garage()->owned.slot,0,1000000000,
                   static_cast<std::uint64_t>(std::max<sim::Money>(0,funds(game))),0,0,post.goods};
    return o;
}

std::unique_ptr<RoadFleet> prepare_road(Journey& w,Delivery& job,const Employment& owner) {
    auto& c=*w.career;
    auto desk=delivery_io::freight_desk(c.board(),c.depots,w.catalog,w.inputs.edition);
    auto road=RoadFleet::begin(owner,job,w.fleet,w.catalog.vehicles,c.goods,&desk,c.rigs);
    if (!road) throw std::runtime_error("incompatible road and firm");
    return std::make_unique<RoadFleet>(std::move(*road));
}

const sim::Train& combination(Journey& w,const ports::IReadStore& source,unsigned variant,const Variant& rear) {
    auto& c=*w.career;
    auto found=c.combinations.find(variant);
    if (found==c.combinations.end()) {
        if (c.rigs.empty()) c.rigs=checked(assets::wheel_rigs(source,w.catalog));
        const auto slot=w.fleet.at(variant).slot;
        const auto train=sim::Train::make(w.catalog.vehicles.at(slot),w.catalog.vehicles.at(rear.slot),
                                           c.rigs.at(slot),c.rigs.at(rear.slot));
        if (!train) throw std::runtime_error("invalid company coupling");
        found=c.combinations.emplace(variant,*train).first;
    }
    return found->second;
}

std::optional<Trip> place_cab(Journey& w,const VehicleSpec& vehicle,const Itinerary& route,
                             const TruckPose& p,RoadPosition& at,std::string& room,assets::WorldFrame& frame) {
    if (!sim::nearest_station(route,p,at) || route.legs.empty()) return {};
    auto leg=std::find_if(route.legs.begin(),route.legs.end(),[&](const auto& l){return at.mm<=l.end_mm;});
    if (leg==route.legs.end()) --leg;
    // A parked cab can be outside the waybill's room, e.g. still at the
    // stand where the driver signed. Try nearby rooms at the exact same
    // pose, never move the truck to the nearest point of the route.
    std::vector<std::pair<double,std::string>> rooms{{-1.,leg->room}};
    for (const auto& map:w.catalog.maps) for (const auto& r:map.way.rooms) {
        if (r.name==leg->room) continue;
        double gap=450.;
        for (const auto& node:r.nodes) {
            const auto& v=node.position;
            gap=std::min(gap,std::hypot(p.x-v[0],p.y-v[1],p.z-v[2]));
        }
        if (gap<450.) rooms.emplace_back(gap,r.name);
    }
    std::sort(rooms.begin(),rooms.end());
    std::optional<Trip> trip;
    for (const auto& candidate:rooms) {
        room=candidate.second;
        frame=checked(w.stream->load(room,w.profile));
        Passage road;
        road.world=frame.road;
        trip=Trip::create(vehicle,std::move(road),{p.x,p.y,p.z,p.yaw});
        if (trip && trip->state().contacts && std::abs(trip->state().z-vehicle.wheel_radius_m-ride-p.z)<=2.5) break;
        trip.reset();
    }
    return trip;
}

bool prepare_train(Journey& w,const ports::IReadStore& source,const session::Handover& change,
                   std::optional<sim::Train>& train) {
    train=change.incoming;
    const auto* rear=change.owner.player_trailer();
    if (!rear || train) return true;
    const auto& p=*change.seat.parked;
    train=combination(w,source,change.owner.garage()->owned.id,*rear);
    return train->park(train->aligned(p)) &&
           train->connect(1,p,change.seat.speed)==sim::HitchResult::connected;
}

unsigned live_count(const Delivery& d) {
    if (!d.race()->stream()) return 0;
    const auto& flow=d.race()->flow();
    return static_cast<unsigned>(std::count_if(flow.begin(),flow.end(),[](const auto& a){return a.live();}));
}

void spawn_near(Journey& w,unsigned node,unsigned slot) {
    const auto& company=*w.career->ledger;
    const auto& market=*company.market();
    unsigned cursor=0;
    for (const auto& m:w.catalog.maps) for (const auto& room:m.way.rooms) for (const auto& n:room.nodes) {
        if (cursor++!=node) continue;
        w.enter(room.name);
        Passage road;
        road.world=w.frame.road;
        const auto& spec=w.catalog.vehicles.at(slot);
        for (double d:{8.,10.,6.,4.}) for (unsigned i=0;i<16;++i) {
            const auto yaw=i*.392699081698724;
            auto p=n.position;
            p[0]+=d*std::cos(yaw);
            p[1]+=d*std::sin(yaw);
            const auto* stand=market.nearest(p,company.now());
            if (!stand || stand->site.node!=node) continue;
            const Spawn start{p[0],p[1],p[2],yaw};
            const auto s=sim::spawn(spec,road,start);
            if (!s || s->contacts!=4 || std::abs(s->roll)>.2) continue;
            w.path.start=start;
            return;
        }
    }
    throw std::invalid_argument("no clear position by this offer");
}

std::optional<sim::CarOffer> broker(const Journey& w,bool mafia) {
    const auto& g=w.accounts();
    sim::Radio radio;
    sim::Radio::Peers peers;
    session::radio_peers(peers,nullptr,&*g.market(),g.now());
    const auto here=w.job->position();
    if (session::call_dealer(radio,here,peers,mafia ? sim::Channel::mafia : sim::Channel::dealer)!=sim::Reception::ok)
        return {};
    const auto seller=session::sales_desk(radio,here,peers);
    return seller ? sim::catalogue(*g.market(),*seller,w.career->dealers,w.fleet) : std::nullopt;
}
}

const DepotSite* Career::gate(unsigned code) const {
    for (const auto& site:depots.sites) if (site.action==17 && site.has_way && site.code==code) return &site;
    return nullptr;
}

void Career::record(const Delivery& d,std::string action,std::string result,std::int64_t amount,unsigned retained) {
    if (log.size()==512) log.erase(log.begin());
    const auto* site=sim::depot_at(depots,d.position());
    const auto& s=d.state();
    log.push_back({static_cast<unsigned>(company().now()-initial),site ? site->code : 9999,
        std::move(action),std::move(result),d.position(),amount,d.company_balance().value_or(d.balance_micro()),
        live->ticket(),d.vehicle_use()->condition().odometer_mm,s.cab.yaw,s.drive.speed_m_s,
        d.race()->stream() ? d.race()->stream()->elapsed() : 0,live_count(d),retained,d.loaded().slot,s.drive.gear,
        live->ticket() ? company().now()+d.deadline()-s.tick : 0,
        std::llround(d.rate()*1000000),static_cast<unsigned>(std::llround(d.integrity()*1000000))});
}

const Employment& Journey::accounts() const {
    if (!career) return shift->company();
    return job->finished() ? *career->ledger : career->company();
}

void Journey::begin_career(const ports::IReadStore& source,const Options& opts,Employment owner,
                           const std::vector<std::uint8_t>& data) {
    const auto& cfg=opts.freight;
    const auto slot=*opts.vehicle;
    if (!owner.garage() || owner.garage()->owned.slot!=slot || owner.debt().bankrupt || (funds(owner)<0 && !cfg.free))
        throw std::invalid_argument("invalid career vehicle or balance");
    const bool fresh=!owner.competition() && !owner.market() && cfg.load.empty() && cfg.resume.empty() &&
                     !archive && !(book && book->quick());
    if (!owner.competition() && !owner.open_competition(fleet,cfg.seed))
        throw std::invalid_argument("invalid list of drivers");
    if (!owner.market() && !owner.populate(assets::parking_sites(catalog),fleet,cfg.seed))
        throw std::invalid_argument("invalid car market");
    // Headless scripts can still open the original isolated test world.
    // A diary always reuses its recorded opening, including older formats.
    if (!owner.populated() && (cfg.population || (fresh && !opts.replay)) &&
        (!fresh || !owner.launch(fleet,cfg.seed,cfg.buyers)))
        throw std::invalid_argument("cannot activate population in this career");
    if (cfg.buyers && !owner.competition()->history.buyers)
        throw std::invalid_argument("buyer policy differs from saved career");
    if (!archive && !cfg.checkpoint.empty()) {
        archive=session::CareerTape::begin(owner.save(inputs));
        if (!archive) throw std::runtime_error("cannot anchor career journal");
    }
    career=std::make_unique<Career>();
    auto& c=*career;
    if (!cfg.dealers.empty()) {
        auto buffer=adapters::read_file(cfg.dealers,formats::dealers_limit);
        c.dealer_key=delivery_io::table_key(buffer);
        c.dealers=checked(assets::load_dealers(cfg.dealers.u8string(),{buffer.data(),buffer.size()},fleet));
    }
    c.goods=checked(assets::load_goods(cfg.goods.u8string(),{data.data(),data.size()}));
    if (owner.populated() && c.rigs.empty()) c.rigs=checked(assets::wheel_rigs(source,catalog));
    c.depots=owner.populated() ? checked(assets::oil_map(source,catalog,{},sites ? &*sites : nullptr))
                               : checked(assets::depot_map(source,catalog));
    c.yard=sim::Roadside::create(find_sites(catalog),fleet,c.goods,cfg.seed,owner.now());
    if (!c.yard) throw std::invalid_argument("invalid roadside inventory");
    delivery_io::DepotOptions depot;
    depot.supply=cfg.supply;
    c.opening=delivery_io::start_board(depot,c.goods,inputs.goods,owner.population_seed(cfg.seed));
    if (!c.opening->advance(owner.now())) throw std::invalid_argument("invalid depot clock");
    c.initial=owner.now();
    c.ledger=std::move(owner);
    c.guide=cfg.gate;
    c.automatic=opts.replay;
    c.list_finds=cfg.list_roadside;
    const bool rolling=c.ledger->rolling() && cfg.free && !cfg.stand && !cfg.nearby && !cfg.section();
    if (rolling || (c.ledger->control() && c.ledger->control()->order)) {
        if (cfg.stand || cfg.nearby || cfg.section()) throw std::invalid_argument("cannot relocate an active bill");
        auto orders=delivery_io::freight_desk(c.board(),c.depots,catalog,inputs.edition);
        c.reopening=RoadFleet::reopen(*c.ledger,orders,c.goods);
        if (!c.reopening) throw std::invalid_argument("invalid active company bill");
        const auto& change=*c.reopening;
        const auto body=catalog.vehicles.at(slot).body;
        const auto* offer=change.load ? &change.load->post :
            change.board.lookup(cfg.gate,body==Body::none ? Body::truck : body);
        if (!offer) throw std::invalid_argument("missing road guide");
        const auto& post=*offer;
        const auto& p=*change.seat.parked;
        std::optional<sim::Train> train;
        if (!prepare_train(*this,source,change,train)) throw std::invalid_argument("invalid saved coupling");
        c.base_ticket=rolling ? 0 : post.ticket;
        c.ledger=change.owner;
        job=make_job(source,opts,post.goods,terms(post,*c.ledger,cfg.seed),slot,&*c.ledger,false,rolling,&path,
                     nullptr,train ? &*train : nullptr);
        std::string room;
        assets::WorldFrame next;
        RoadPosition at{};
        if (!place_cab(*this,catalog.vehicles.at(slot),job->route(),p,at,room,next))
            throw std::invalid_argument("no road under the saved cab");
        path.start={p.x,p.y,p.z,p.yaw};
        enter(room,std::move(next));
        pilot.rejoin(at.mm);
    } else {
        const auto body=catalog.vehicles.at(slot).body;
        const auto* p=c.board().lookup(cfg.gate,body==Body::none ? Body::truck : body);
        if (!p) throw std::invalid_argument("no offer for this body");
        const auto load=!cfg.resume.empty() ? archive->mark().initial_load : opts.replay && !cfg.free && body!=Body::none;
        c.base_ticket=load ? p->ticket : 0;
        const auto* rear=c.ledger->player_trailer();
        const auto* tow=rear ? &combination(*this,source,c.ledger->garage()->owned.id,*rear) : nullptr;
        job=make_job(source,opts,p->goods,terms(*p,*c.ledger,cfg.seed),slot,&*c.ledger,true,!c.base_ticket,nullptr,nullptr,tow);
        if (cfg.stand) spawn_near(*this,cfg.stand,slot);
        if (cfg.nearby) spawn_roadside(*cfg.nearby,slot);
        if (cfg.section()) {
            path=checked(assets::trail(catalog,cfg.section_start,cfg.section_end));
            history.clear();
            enter(path.from);
        }
    }
    traffic.clear();
    rivals.clear();
    rivals.resize(job->race()->drivers().size());
    desk={};
    peak_drivers=0;
    action=c.base_ticket && !c.reopening ? DepotAction::load : DepotAction::none;
}

void Run::join_career() {
    auto& w=*world;
    auto& c=*w.career;
    auto road=prepare_road(w,*w.job,*c.ledger);
    if (!road->join(*w.job,session,nullptr,c.base_ticket,c.reopening ? &*c.reopening : nullptr)) throw std::runtime_error("start is outside the loading gate");
    c.live=std::move(road);
    c.opening.reset();
    w.load_locals(source);
    c.record(*w.job,c.reopening ? "resume" : c.base_ticket ? "load" : "drive","ok");
    c.reopening.reset();
}

void Journey::update_career(const Freight& cfg) {
    auto& c=*career;
    auto paid=c.live->checkpoint(*job);
    if (!paid) throw std::runtime_error("invalid live receipt");
    const auto& d=*job;
    const auto amount=d.transaction_micro();
    c.receipts.push_back({d.order().from,d.order().to,d.events().back().name,d.state().tick,d.opening_micro(),
        amount,d.opening_micro()+amount-d.balance_micro(),funds(*paid),d.vehicle_use()->condition(),d.place(),d.success()});
    c.ledger=std::move(paid);
    c.record(d,"close",d.events().back().name,amount);
    finished=d.events().back().name=="submerged" || c.ledger->debt().bankrupt ||
             (c.automatic && !cfg.visit && c.pickup==cfg.bays.size() && c.next==cfg.business.size() && funds(*c.ledger)>=0);
}

// A contract is replaced only once its board, accounts, route, new race
// and actual cab position have all been checked.
void Run::transition(unsigned gate,bool load,Employment owner,std::optional<Trip> swap) {
    auto& w=*world;
    auto& c=*w.career;
    const auto& cfg=options.freight;
    const auto slot=owner.garage()->owned.slot;
    const auto& train=w.job->train();
    const auto* tow=train && train->attached() ? &*train : nullptr;
    const auto body=tow ? Body::truck : w.catalog.vehicles.at(slot).body;
    const auto* post=c.board().lookup(gate,body==Body::none ? Body::truck : body);
    if (!post) throw std::runtime_error("unavailable gate for vehicle");
    const auto o=terms(*post,owner,cfg.seed+static_cast<unsigned>(c.receipts.size()));
    const auto old_count=live_count(*w.job);
    auto next=w.make_job(source,options,post->goods,o,slot,&owner,false,!load,nullptr,nullptr,tow);
    auto road=prepare_road(w,*next,owner);
    if (!road->join(*next,swap ? *swap : session,w.job.get(),load ? post->ticket : 0,nullptr,c.live.get()))
        throw std::runtime_error("could not continue at physical position");
    if (!tow && c.towed) {
        if (!train || !c.yard->release(*c.towed,train->pose())) throw std::runtime_error("invalid detached trailer");
        c.towed.reset();
    }
    w.past_ticks+=w.job->state().tick;
    // Retain a regular navigation anchor after an oil delivery or uncoupling.
    if (!oil_gate(gate)) c.guide=gate;
    c.live=std::move(road);
    c.ledger=std::move(owner);
    w.job=std::move(next);
    if (swap) { session=std::move(*swap); bind(); }
    w.action=load ? DepotAction::load : DepotAction::none;
    w.leg=c.receipts.size();
    w.rivals.clear();
    w.rivals.resize(w.job->race()->drivers().size());
    w.pilot={};
    w.load_locals(source);
    c.record(*w.job,load ? "load" : "drive","ok",0,old_count);
    w.enter(w.history.back());
}

std::optional<unsigned> Career::member(const sim::Market::Fleet& fleet,int direction) {
    std::vector<unsigned> staff;
    for (const auto& a:company().carriers(fleet)) if (a.account) staff.push_back(a.account);
    if (staff.empty()) { crew_selection=0; return {}; }
    const auto count=static_cast<unsigned>(staff.size());
    crew_selection=(crew_selection%count+(direction<0 ? count-1 : direction>0 ? 1u : 0u))%count;
    return staff[crew_selection];
}

bool Run::exchange(unsigned account) {
    auto& w=*world;
    auto& c=*w.career;
    const auto reject=[&](const char* reason) {
        c.record(*w.job,"exchange",reason);
        return false;
    };
    if (w.job->roadside() || c.towed) return reject("release_first");
    if (const auto& t=w.job->train()) {
        if (!t->attached()) return reject("couple_first");
        if (t->fire().lit) return reject("fire");
    }
    if (c.parking || c.aim || w.action!=DepotAction::none) return reject("pending");
    auto change=c.live->exchange(*w.job,account,*w.frame.road);
    if (!change) return reject("inactive_or_busy");
    const auto& home=change->owner;
    const auto slot=home.garage()->owned.slot;
    const auto& vehicle=w.catalog.vehicles.at(slot);
    const auto* post=change->load ? &change->load->post :
        change->board.lookup(change->town*100+1,vehicle.body==Body::none ? Body::truck : vehicle.body);
    if (!post) return reject("no_route");
    auto o=terms(*post,home,options.freight.seed+static_cast<unsigned>(home.now()));
    Trail trail;
    const auto* original=change->returning ? &change->returning->route : nullptr;
    if (original) o.seed=change->returning->seed;
    const auto& p=*change->seat.parked;
    std::optional<sim::Train> train;
    if (!prepare_train(w,source,*change,train)) return reject("alignment");
    auto next=w.make_job(source,options,post->goods,o,slot,&home,false,!change->load,&trail,original,
                         train ? &*train : nullptr);
    const auto& route=next->route();
    RoadPosition at{};
    std::string room;
    assets::WorldFrame frame;
    auto trip=place_cab(w,vehicle,route,p,at,room,frame);
    if (!trip) return reject("no_ground");
    const auto ticket=change->load ? post->ticket : 0;
    auto desk=delivery_io::freight_desk(change->board,c.depots,w.catalog,w.inputs.edition);
    auto live=RoadFleet::begin(home,*next,w.fleet,w.catalog.vehicles,c.goods,&desk,c.rigs);
    if (!live || !live->join(*next,*trip,w.job.get(),ticket,&*change)) return reject("incompatible");
    // All checks above refer to temporary objects. No charge or load event
    // is emitted here. The board and the garage change ownership together.
    const auto previous=live_count(*w.job);
    c.record(*w.job,"leave","crew");
    w.past_ticks+=w.job->state().tick;
    if (!oil_gate(post->code)) c.guide=post->code;
    c.live=std::make_unique<RoadFleet>(std::move(*live));
    c.ledger=std::move(change->owner);
    w.job=std::move(next);
    session=std::move(*trip);
    w.path=std::move(trail);
    w.pilot={};
    if (ticket) w.pilot.rejoin(at.mm);
    w.stops.clear();
    w.visited=0;
    w.desk={};
    w.rivals.clear();
    w.rivals.resize(w.job->race()->drivers().size());
    w.traffic.clear();
    w.enter(room,std::move(frame));
    ++loads;
    bind();
    w.load_drivers(source);
    c.record(*w.job,"exchange","switched",0,previous);
    return true;
}

void Run::business(const Business& key) {
    auto& w=*world;
    auto& c=*w.career;
    const auto& d=*w.job;
    w.remember(key.action,key.arg);
    if (key.action=="hitch" || key.action=="collect") { collect(key.action=="hitch"); return; }
    if (key.action=="exchange") { exchange(static_cast<unsigned>(key.arg)); return; }
    const auto report=[&](const char* why){ c.record(d,key.action,why); };
    if (key.action=="drop") {
        if (d.empty_run() || d.state().phase!=Phase::driving) return report("empty");
        w.action=DepotAction::drop;
        return;
    }
    if (!d.empty_run()) return report("loaded");
    if (d.stations() && d.stations()->visit().open()) return report("service");
    const auto here=d.position();
    const auto* site=sim::depot_at(c.depots,here);
    if (key.action=="approach") {
        for (const auto& s:c.company().market()->stands()) {
            if (s.site.node!=key.arg || !s.available(c.company().now())) continue;
            const auto& p=s.site.position;
            if (!(std::hypot(p[0]-here[0],p[1]-here[1])<=200. && std::abs(p[2]-here[2])<5.)) return report("distant");
            if (!c.parking_pilot.choose(*w.frame.road,session.state(),p)) return report("blocked");
            c.parking=s.site.node;
            c.expected=s.variant;
            c.approach_tick=static_cast<unsigned>(c.company().now()-c.initial);
            return report("approaching");
        }
        return report("unavailable");
    }
    if (key.action=="inspect") {
        const auto* near=c.company().market()->nearest(here,c.company().now());
        if (!near || near->site.node!=c.parking || near->variant!=c.expected ||
            std::abs(session.state().drive.speed_m_s)>.05) return report("unavailable");
        c.accepted=options.freight.deal=="inspect";
        c.arrived=c.parking;
        c.parking=0;
        return report("parked");
    }
    auto next=c.live->checkpoint(d);
    if (!next || next->debt().bankrupt || (funds(*next)<0 && key.action!="buy")) return report("funds");
    if (key.action=="load" || key.action=="ticket") {
        if (!site || !site->has_way || site->action!=17 || !(site->code%100) || (site->code/100>=freight_towns && !oil_gate(site->code))) {
            if (key.action=="load" && c.yard->near(here,false,sim::Roadside::cargo_range)) return collect(false);
            return report("wrong_gate");
        }
        if (oil_gate(site->code) && (!d.train() || !d.train()->attached() || !d.train()->tanker()))
            return report("requires_tanker");
        const auto post=c.board().preview(c.depots,d.loaded(),site->code);
        if (!post) return report("missing");
        if (key.action=="ticket" && post->post.ticket!=key.arg) return report("stale");
        if (!session.state().contacts) return report("airborne");
        transition(site->code,true,std::move(*next));
        c.aim=0;
        return;
    }
    if (d.train() && (key.action=="buy" || key.action=="mafia")) return report("release_first");
    if (std::abs(session.state().drive.speed_m_s)>.1) return report("moving");
    const auto prior=funds(*next);
    const auto* prices=w.sites ? &w.sites->table : nullptr;
    std::optional<Trip> swap;
    const char* answer="unavailable";
    if (key.action=="hire") {
        const sim::Motion parked{d.state().cab,d.state().cab,1.,0.,session.vehicle().body};
        const auto reply=next->recruit(here,w.fleet,c.depots,options.freight.seed+static_cast<unsigned>(next->now()),
                                       &*c.live->desk(),w.frame.road.get(),&parked);
        constexpr const char* names[]={"hired","declined","unknown","self","busy","ineligible","no_licence","funds","no_logo","overflow"};
        answer=names[static_cast<unsigned>(reply)];
        if (reply!=sim::HireStatus::hired) return report(answer);
    } else if (key.action=="dismiss") {
        const auto reply=next->dismiss(static_cast<unsigned>(key.arg));
        if (reply.status!=sim::ReleaseStatus::released) return report("inactive_or_busy");
        answer="released";
    } else if (key.action=="buyers") {
        if (!next->buyers(here,w.fleet,c.live.get())) return report("no_buyer");
        answer="sold";
    } else if (key.action=="buy") {
        const auto outcome=next->buy_here(here,c.dealers,w.fleet,prices);
        answer=sale(outcome);
        if (outcome!=sim::DealStatus::bought) return report(answer);
        const auto& spec=w.catalog.vehicles.at(next->garage()->owned.slot);
        if (spec.body!=Body::none && !c.board().preview(c.depots,spec,c.guide)) return report("unsupported_body");
        Passage road;
        road.world=w.frame.road;
        swap=Trip::create(spec,std::move(road),{here[0],here[1],here[2],d.state().cab.yaw});
        if (!swap || swap->state().contacts!=4) return report("no_ground");
    } else if (key.action=="order" || key.action=="mafia") {
        const auto quote=broker(w,key.action=="mafia");
        if (!quote) return report("no_signal");
        const auto outcome=next->order_vehicle(quote->source,static_cast<unsigned>(key.arg),c.dealers,w.fleet);
        answer=sale(outcome);
        if (outcome!=sim::DealStatus::reserved && outcome!=sim::DealStatus::scammed) return report(answer);
    } else return report("unknown");
    const auto delta=funds(*next)-prior;
    transition(c.guide,false,std::move(*next),std::move(swap));
    c.record(*w.job,key.action,answer,delta);
    if (c.arrived && options.freight.deal==key.action) c.accepted=true;
}

void Journey::spawn_roadside(unsigned serial,unsigned slot) {
    auto& yard=*career->yard;
    const auto* f=yard.find(serial);
    if (!f) throw std::invalid_argument("unknown roadside object");
    const auto site=std::find_if(yard.sites().begin(),yard.sites().end(),[&](const auto& s){return s.node==f->node;});
    if (site==yard.sites().end()) throw std::invalid_argument("missing roadside site");
    enter(site->room);
    Passage driveway;
    driveway.world=frame.road;
    auto& v=catalog.vehicles.at(slot);
    for (double d:{6.,8.,5.,4.,10.,2.,12.}) {
        for (int i:{0,1,-1,2,-2,3,-3,4,-4,5,-5,6,-6,7,-7,8}) {
            const auto yaw=f->pose.yaw;
            const auto a=yaw+i*.392699081698724;
            Spawn at{f->pose.x+d*std::cos(a),f->pose.y+d*std::sin(a),f->pose.z,
                     f->trailer() ? yaw : std::atan2(-std::sin(a),-std::cos(a))};
            auto s=sim::spawn(v,driveway,at);
            if (!s || s->contacts!=4 || std::abs(s->roll)>.2 || std::abs(s->z-f->pose.z)>3.) continue;
            if ((f->cargo() || f->trailer()) && yard.near({s->x,s->y,f->pose.z},f->trailer(),20.)!=f) continue;
            path.start=at;
            return;
        }
    }
    throw std::invalid_argument("no clear position by this object");
}

void Run::collect(bool hitch) {
    auto& w=*world;
    auto& c=*w.career;
    auto& d=*w.job;
    const auto report=[&](const char* reason) { c.record(d,hitch ? "hitch" : "collect",reason); };
    if (d.finished() || w.action!=DepotAction::none || c.parking || c.aim) return report("pending");
    if (d.stations() && d.stations()->visit().open()) return report("service");
    if (!session.state().contacts || session.state().tip.tipped()) return report("no_ground");
    if (hitch && d.train()) {
        // A trailer holding an active order retains the ticket and its deadline.
        if (!d.train()->attached()) return report(d.reattach() ? "coupled" : "alignment");
        if (!d.empty_run() || c.company().player_trailer()) {
            if (!d.park_train()) return report("busy");
            ++c.uncoupled;
            return report("released");
        }
        auto owner=c.live->checkpoint(d);
        if (!owner || !c.towed) return report("busy");
        auto yard=*c.yard;
        if (!yard.release(*c.towed,d.train()->pose()) || !d.park_train()) return report("busy");
        c.yard=std::move(yard);
        c.towed.reset();
        ++c.uncoupled;
        transition(c.guide,false,std::move(*owner));
        c.record(*w.job,"hitch","released");
        return;
    }
    if (!d.empty_run()) return report("loaded");
    const auto p=d.position();
    const auto* item=c.yard->near(p,hitch,hitch ? sim::HitchLimits::range : sim::Roadside::cargo_range);
    if (!item) return report("missing");
    auto owner=c.live->checkpoint(d);
    if (!owner || owner->debt().bankrupt || funds(*owner)<0) return report("funds");
    const auto& base=session.vehicle();
    const auto slot=base.slot;
    auto train=d.train();
    if (hitch) {
        const auto& trailer=w.fleet.at(item->model);
        if (!sim::offered_together(owner->garage()->owned,trailer)) return report("incompatible");
        if (c.rigs.empty()) c.rigs=checked(assets::wheel_rigs(source,w.catalog));
        train=sim::Train::make(base,w.catalog.vehicles.at(trailer.slot),c.rigs.at(slot),c.rigs.at(trailer.slot));
        if (!train || !train->park(item->pose) ||
            train->connect(1,d.state().cab,d.state().drive.speed_m_s)!=sim::HitchResult::connected)
            return report("alignment");
    }
    const auto vehicle=train ? train->combined() : base;
    if (vehicle.body==Body::none || (train && !train->attached())) return report("no_body");
    const bool load=item->cargo();
    const auto* guide=c.board().lookup(c.guide,Body::truck);
    if (!load && !guide) return report("no_route");
    const auto& g=load ? c.goods.at(item->goods) : guide->goods;
    auto order=terms(load ? sim::Posting{9000+item->node,item->target,g.body,g} : *guide,*owner,
                     options.freight.seed+static_cast<unsigned>(c.receipts.size()));
    if ((g.fuel || (train && train->tanker())) && c.depots.pumps.empty())
        c.depots=checked(assets::oil_map(source,w.catalog,{},w.sites ? &*w.sites : nullptr));
    std::optional<Itinerary> route;
    if (load) {
        auto field=assets::road_field(w.catalog,order.to,{});
        if (!std::holds_alternative<RoadField>(field)) return report("no_route");
        const auto minor=assets::minor_road_field(w.catalog,order.to);
        if (!std::holds_alternative<RoadField>(minor)) return report("no_route");
        route=sim::from_roadside(*item,std::get<RoadField>(field),c.depots,w.inputs.edition,&std::get<RoadField>(minor));
        if (!route) return report("no_route");
        if (!sim::roadside_quote(vehicle,g,*route->pricing)) return report("incompatible");
    }
    // Both the scene claim and the carrier sheet are staged. An invalid
    // alignment, bad route or missed deadline can never consume a pickup.
    auto yard=*c.yard;
    if (!yard.take(item->serial,p)) return report("missing");
    Trail path;
    auto next=w.make_job(source,options,g,order,slot,&*owner,false,!load,&path,
                         route ? &*route : nullptr,train ? &*train : nullptr,load);
    auto road=prepare_road(w,*next,*owner);
    if (!road->join(*next,session,&d,load ? sim::Roadside::ticket(*item) : 0,nullptr,
                    c.live.get(),load ? item : nullptr)) return report("incompatible");
    const auto previous=live_count(d);
    if (hitch) c.towed=*item;
    c.yard=std::move(yard);
    ++c.collections;
    w.past_ticks+=d.state().tick;
    c.live=std::move(road);
    c.ledger=std::move(*owner);
    w.job=std::move(next);
    w.action=load ? DepotAction::load : DepotAction::none;
    w.path=std::move(path);
    w.leg=c.receipts.size();
    w.stops.clear(); w.visited=0;
    w.rivals.clear();
    w.pilot={};
    w.load_locals(source);
    c.record(*w.job,hitch ? "hitch" : "collect",load ? "collected" : "coupled",0,previous);
    w.enter(w.history.back());
}

void Journey::report_roadside(std::ostream& out,bool list) const {
    const auto& c=*career;
    const auto& yard=*c.yard;
    std::array<unsigned,5> counts{};
    for (const auto& f:yard.objects()) ++counts[unsigned(f.kind)];
    const auto p=job->position();
    const auto* crate=yard.near(p,false,sim::Roadside::cargo_range);
    const auto* other=yard.near(p,true,sim::HitchLimits::range);
    out << ",\"roadside\":{\"sites\":" << yard.sites().size() << ",\"clock\":" << yard.now()
        << ",\"spawned\":" << yard.revisions() << ",\"removed\":" << yard.removed()
        << ",\"collected\":" << c.collections << ",\"released\":" << c.uncoupled
        << ",\"title\":" << reading().title << ",\"hint\":" << reading().hint
        << ",\"models\":" << c.roadside_models << ",\"near_crate\":" << (crate ? crate->serial : 0)
        << ",\"near_trailer\":" << (other ? other->serial : 0) << ",\"offer\":" << int(job->roadside());
    for (unsigned i=0;i<counts.size();++i) out << ",\"" << sim::Roadside::name(FindKind(i)) << "\":" << counts[i];
    if (auto& train=job->train()) {
        const auto& t=train->pose();
        out << ",\"rig\":{\"serial\":" << (c.towed ? c.towed->serial : 0) << ",\"slot\":" << train->trailer().slot
            << ",\"attached\":" << int(train->attached()) << ",\"indicator\":" << train->indicator(job->state().tick)
            << ",\"x\":" << t.x << ",\"y\":" << t.y << ",\"z\":" << t.z << ",\"yaw\":" << t.yaw
            << ",\"speed\":" << train->speed() << ",\"angle\":" << train->angle() << ",\"lit\":" << int(train->fire().lit) << "}";
    }
    if (list) {
        bool first=true;
        out << ",\"objects\":[";
        for (const auto& f:yard.objects()) {
            out << (first ? "" : ",") << "[" << f.serial << "," << f.node << ",\"" << sim::Roadside::name(f.kind)
                << "\"," << f.model << "," << f.goods << "," << f.target << "," << f.pose.x << "," << f.pose.y << "," << f.pose.z << "]";
            first=false;
        }
        out << "]";
    }
    out << "}";
}

void Run::career_controls() {
    auto& w=*world;
    auto& c=*w.career;
    const auto& cfg=options.freight;
    if (w.finished) return;
    if (w.job->finished()) {
        if (funds(*c.ledger)>=0 && c.pickup<cfg.bays.size()) {
            c.aim=cfg.bays[c.pickup];
            if (c.aim<=4) {
                const auto* here=sim::depot_at(c.depots,w.job->position());
                if (!here || here->action!=17) throw std::runtime_error("no warehouse for local bay");
                c.aim+=here->code/100*100;
            }
        }
        if (c.aim) w.remember("aim",c.aim);
        w.remember("depart");
        transition(c.guide,false,*c.ledger);
    }
    const auto now=w.past_ticks+w.job->state().tick+1;
    while (c.next<cfg.business.size() && cfg.business[c.next].tick==now)
        business(cfg.business[c.next++]);
    if (cfg.visit && w.job->empty_run() && !c.aim && !c.arrived && c.pickup==cfg.bays.size()) {
        if (!c.parking) {
            business({now,"approach",cfg.visit});
            if (!c.parking) throw std::runtime_error("parking offer unavailable or too far from the truck");
        }
        const auto* land=c.company().market()->nearest(w.job->position(),c.company().now());
        if (land && land->site.node==c.parking && std::abs(session.state().drive.speed_m_s)<.05) {
            business({now,"inspect"});
            if (!c.arrived) throw std::runtime_error("offer changed while approaching");
            if (cfg.deal!="inspect") {
                business({now,cfg.deal});
            }
            c.done=true;
            if (!options.ticks) w.finished=true;
        } else if (now-c.approach_tick>120*hz) throw std::runtime_error("parking pilot timed out");
    }
    if (c.aim && w.job->empty_run()) {
        const auto* gate=sim::depot_at(c.depots,w.job->position());
        if (gate && gate->action==17 && gate->code==c.aim && std::abs(session.state().drive.speed_m_s)<.05) {
            business({now,"load"});
            if (w.job->empty_run()) throw std::runtime_error("cannot collect at bay");
            ++c.pickup;
        }
        if (w.job->empty_run() && w.job->state().tick>=60*hz)
            throw std::runtime_error("yard pilot could not reach loading gate");
    }
}

void Journey::change_listing(bool switch_channel,int direction) {
    auto& c=*career;
    if (switch_channel) { c.mafia=!c.mafia; c.selection=0; }
    c.selected.reset();
    if (auto q=broker(*this,c.mafia)) {
        std::vector<unsigned> ids;
        for (const auto& group:q->selection.models) ids.insert(ids.end(),group.begin(),group.end());
        const auto count=static_cast<unsigned>(ids.size());
        if (!count) return;
        c.selection=(c.selection+(switch_channel ? 0u : direction<0 ? count-1 : static_cast<unsigned>(direction)))%count;
        c.selected=ids[c.selection];
    }
}

bool Journey::load_locals(const ports::IReadStore& source) {
    auto& c=*career;
    const auto& g=accounts();
    const auto p=job->position();
    // Parking nodes and personnel accounts have independent identifiers.
    // Only the latter move and take part in the shared contact solver.
    bool changed=false;
    std::size_t active=0;
    unsigned moving=0;
    const auto put=[&](unsigned key,unsigned variant,TruckPose cab,double travel,const char* root=nullptr) {
        if (std::abs(p[0]-cab.x)>180. || std::abs(p[1]-cab.y)>180. ||
            std::hypot(p[0]-cab.x,p[1]-cab.y,p[2]-cab.z)>180.) return;
        if (travel>0) ++moving;
        auto i=locals.begin()+static_cast<std::ptrdiff_t>(active);
        const auto found=std::find_if(i,locals.end(),[&](const auto& v){return v.key==key && v.variant==variant;});
        if (found==locals.end()) {
            Actor actor;
            if (root) {
                assets::Selection pick;
                pick.root=root;
                actor.model=checked(assets::load_visual(source,variant<56 ? "common/trucks" : "common/common",2,pick));
                actor.rig.radius=.4f;
            }
            i=locals.insert(i,StreetModel{key,variant,cab,travel,std::move(actor),root!=nullptr});
            changed=true;
        } else {
            if (i!=found) std::iter_swap(i,found);
            i->cab=cab;
            i->travel=travel;
        }
        if (!root && fit(source,i->actor,fleet.at(variant).slot,variant,
                         std::hypot(p[0]-cab.x,p[1]-cab.y,p[2]-cab.z))) changed=true;
        ++active;
    };
    const auto truck=[&](unsigned key,unsigned variant,TruckPose cab,double travel,bool connected) {
        put(key,variant,cab,travel);
        if (!connected || std::hypot(p[0]-cab.x,p[1]-cab.y)>210.) return;
        const auto driver=key&0x7fffffffu;
        const bool worker=(key&0x80000000u)!=0;
        const auto* rear=worker ? g.coupled(driver,variant) : g.trailer(variant);
        if (!rear) return;
        const auto& trailers=c.live->trailers();
        const auto position=worker && trailers.count(driver) ? trailers.at(driver).pose() :
            combination(*this,source,variant,*rear).aligned(cab);
        put(key|0x10000000u,rear->id,position,travel);
    };
    for (const auto& s:g.market()->stands()) if (s.available(g.now())) {
        const auto& at=s.site.position;
        truck(s.site.node,s.variant,{at[0],at[1],at[2],0},0.,s.hire_until!=0);
    }
    for (const auto& pair:g.haulers()) if (pair.second.run || pair.second.transfer) {
        const auto* account=g.competition()->firms.find(pair.first);
        if (!account) continue;
        const auto& h=pair.second;
        truck(0x80000000u|pair.first,account->terms.vehicle.id,
            h.run ? h.run->cab : h.transfer->at(g.now()),h.run ? h.run->metres() : h.transfer->metres(g.now()),true);
    }
    if (g.control()) for (const auto& pair:g.control()->crew) {
        const auto& seat=pair.second;
        const auto* employee=g.roster().find(seat.account);
        if (seat.cab.parked && employee && employee->employer)
            truck(0x80000000u|pair.first,employee->terms.vehicle.id,*seat.cab.parked,0.,true);
    }
    // A race may be in sight from a different cab. Its grid numbers
    // are local to the employee and distinct from other road users.
    for (const auto& pair:c.live->races()) {
        const auto& race=pair.second.field;
        unsigned grid=0;
        for (const auto& r:race.drivers()) {
            ++grid;
            if (!r.running(race.tick())) continue;
            auto id=r.variant;
            if (!id) {
                const auto v=std::find_if(fleet.begin(),fleet.end(),[&](const auto& a){return a.slot==r.vehicle.slot;});
                if (v==fleet.end()) continue;
                id=v->id;
            }
            put(0x40000000u|(pair.first<<8)|grid,*id,r.cab,r.drive.position_m);
        }
    }
    if (const auto* rear=g.player_trailer(); rear && job->train())
        put(0x90000001u,rear->id,job->train()->pose(),job->train()->attached() ? job->state().drive.position_m : 0.);
    c.street_peak=std::max(c.street_peak,static_cast<unsigned>(active));
    const auto before=active;
    for (const auto& f:c.yard->objects())
        put(0x20000000u|f.serial,f.model,f.pose,0.,f.trailer() ? nullptr : sim::Roadside::visual(f.model));
    if (c.towed && job->train()) put(0x20000000u|c.towed->serial,c.towed->model,job->train()->pose(),
                                      job->train()->attached() ? job->state().drive.position_m : 0.);
    c.roadside_models=static_cast<unsigned>(active-before);
    if (active!=locals.size()) { locals.resize(active); changed=true; }
    c.moving_peak=std::max(c.moving_peak,moving);
    return changed;
}

std::vector<std::string> Journey::career_lines(unsigned which) const {
    const auto& c=*career;
    const auto& g=accounts();
    const auto& b=c.board();
    const auto here=job->position();
    const auto* site=sim::depot_at(c.depots,here);
    const auto spec=job->train() && job->train()->attached() ? job->train()->combined() :
                    catalog.vehicles.at(g.garage()->owned.slot);
    std::vector<std::string> rows;
    const auto money=[this](auto value){return presentation::currency(value,units.euro);};
    if (which==5) {
        rows={"05 / WAREHOUSE"};
        if (!job->empty_run() && !b.cargo().empty()) {
            const LoadStatus live{job->integrity(),job->place(),job->ahead(),job->state().tick,job->deadline()};
            const auto details=load_lines(b.cargo().front(),spec.capacity,&live);
            rows.insert(rows.end(),details.begin(),details.end());
        } else if (site && (site->action==17 || site->action==19)) {
            const auto town=site->action==17 ? site->code/100 : site->code;
            const auto chosen=site->action==17 ? b.preview(c.depots,spec,site->code) : std::nullopt;
            if (site->action==17 && oil_gate(site->code)) {
                if (!chosen) rows.push_back("TANKER REQUIRED");
                else rows.push_back("FUEL    STATION "+to_string(pump_number(chosen->post.target)));
            } else if (!chosen) rows.push_back("BAY     TO     CARGO            LEFT");
            for (const auto& p:b.list(town,spec.body)) {
                if (chosen && p.code/100!=town) continue;
                auto name=p.goods.label().substr(0,14);
                name.resize(14,' ');
                rows.push_back((site->action==17 && site->code==p.code ? "> " : "  ")+sim::depot_code(p.code)+
                    "  "+sim::depot_code(p.target*100)+"   "+name+" "+to_string(p.left(b.now())/hz)+" S");
            }
            if (chosen) {
                const auto details=load_lines(*chosen,spec.capacity,nullptr);
                rows.insert(rows.end(),details.begin(),details.end());
                rows.push_back("ENTER   LOAD AT THE CURRENT BAY");
            } else if (site->action==17 && site->code%100) rows.push_back("NO MATCHING ORDER AT THIS BAY");
            else rows.push_back("DRIVE TO A LOADING BAY");
        } else rows.push_back("DRIVE TO THE WAREHOUSE");
    } else if (which==6) {
        rows={"06 / VEHICLES AND DRIVERS","CASH       "+money(job->company_balance().value_or(job->balance_micro()))};
        const auto* s=g.market()->nearest(here,g.now());
        if (s) {
            const auto& v=fleet.at(s->variant);
            rows.push_back("NEARBY     "+vehicle_name(v).substr(0,21)+" / "+to_string(v.id));
            rows.push_back("POWER      "+to_string(v.horsepower)+(units.english ? " HP" : " Л.С."));
            if (s->hire_until) {
                if (const auto* rear=g.trailer(v.id))
                    rows.push_back("TRAILER    "+rear->key+" / "+to_string(rear->id));
                if (auto t=g.table(fleet)) {
                    const auto advance=t->advance(v).value_or(0);
                    rows.push_back("ADVANCE    "+money(advance)+"   TOTAL  "+money(advance+sim::Money(v.price)*1000000));
                }
                rows.push_back("H   HIRE AND DISPATCH");
            } else {
                const auto title=s->ordered && g.collection() ? g.collection()->title : sim::Title::at(s->site.kind);
                rows.push_back("PRICE      "+money(sim::appraise(v,title).total()));
                rows.push_back("TRADE IN   "+money(g.valuation(sites ? &sites->table : nullptr).total()));
                rows.push_back("B   TRADE IN AND BUY");
            }
        } else rows.push_back("STOP BY A CAR FOR SALE OR HIRE");
        auto offer=broker(*this,c.mafia);
        if (offer) {
            rows.push_back(std::string(c.mafia ? "MAFIA" : "DEALER")+"   FEE "+money(offer->fee)+"    M  SWITCH");
            const auto& models=offer->selection.models;
            std::vector<unsigned> ids;
            for (const auto& group:models) for (auto v:group) ids.push_back(v);
            if (!ids.empty()) {
                const auto id=ids[c.selection%ids.size()];
                rows.push_back("< >   "+vehicle_name(fleet.at(id)).substr(0,17)+" / "+to_string(id)+"   "+money(sim::appraise(fleet.at(id),offer->title).total()));
                rows.push_back("O   PLACE ORDER");
            }
        } else rows.push_back("M   SWITCH DEALER / MAFIA");
        if (g.collection()) rows.push_back("COLLECT AT NODE "+to_string(g.collection()->node));
        if (const auto& h=g.competition()->history; h.sales) {
            rows.push_back("SOLD "+to_string(h.last.after)+" AT "+to_string(h.last.node)+
                           "   DRIVER "+to_string(h.last.buyer));
        }
        if (!c.log.empty()) rows.push_back(c.log.back().action+" / "+c.log.back().result);
    } else {
        rows={"07 / COMPANY DRIVERS","  ID   CAR      M LEFT      PAID   FAILED"};
        if (const auto* rear=g.player_trailer())
            rows.front()+="   YOU "+to_string(g.garage()->owned.id)+" + T "+to_string(rear->id);
        unsigned index=0;
        for (const auto& a:g.carriers(fleet)) if (a.account) {
            const auto line=index++;
            if (line/3!=c.crew_selection/3) continue;
            const auto* worker=g.roster().find(a.account);
            const auto i=g.haulers().find(a.id);
            if (!worker || i==g.haulers().end()) continue;
            const auto& h=i->second;
            rows.push_back((line==c.crew_selection ? "> " : "  ")+to_string(a.account)+"    "+to_string(a.variant)+"        "+
                to_string((sim::Companies::period_mm-worker->used_mm)/1000)+"        "+
                to_string(h.delivered)+"       "+to_string(h.expired));
            if (h.transfer) {
                rows.push_back("     EMPTY > "+sim::depot_code(h.transfer->code)+"   "+
                    to_string(std::lround(h.transfer->metres(g.now())))+" M");
            } else rows.push_back(h.run ? "     "+sim::depot_code(h.run->code)+" > "+sim::depot_code(100*h.run->target)+
                "    "+to_string(std::lround(h.run->metres()))+" M" : h.ready ? "     WAITING" : "     PARKED");
            if (const auto* rear=g.coupled(a.id,a.variant)) rows.back()+="   T "+to_string(rear->id);
            if (h.run && h.run->burning(g.now())) rows.back()+="   FIRE";
            if (h.run && h.run->integrity<1.)
                rows.back()+="   "+to_string(std::lround(100.*h.run->integrity))+"%";
            const auto competition=c.live->races().find(a.id);
            if (h.run && competition!=c.live->races().end()) {
                const auto& race=competition->second.field;
                const auto position=race.place(race.tick(),static_cast<unsigned>(h.run->progress/sim::Haul::units),false);
                rows.back()+="   P "+to_string(position)+"/"+to_string(race.field());
            }
            if (rows.size()>=10) break;
        }
        if (rows.size()==2) rows.push_back("NO EMPLOYEES");
        if (const auto& move=g.competition()->history.staff; move.carrier) {
            auto line="DRIVER "+to_string(move.carrier);
            if (move.company) line+=" JOINED FIRM "+to_string(move.company);
            else line+=move.dismissed ? " DISMISSED" : " LEFT / NO ADVANCE";
            rows.push_back(line);
        }
        rows.push_back("LICENCES   "+to_string(g.roster().find(1)->licences.count()));
        if (const auto plan=g.next_hire(fleet))
            rows.push_back(std::string(plan->wins() ? "51% AT " : "HIRE AT ")+to_string(plan->node)+
                           "   CAR "+to_string(plan->variant)+"   "+money(plan->cost));
        if (index) {
            rows.push_back("UP DOWN  SELECT     ENTER  SWAP CABS");
            rows.push_back("DEL  DISMISS A FREE DRIVER");
        }
        if (!c.log.empty() && (c.log.back().action=="exchange" || c.log.back().action=="dismiss"))
            rows.push_back(c.log.back().action+" / "+c.log.back().result);
    }
    return rows;
}

void Journey::report_career(std::ostream& out) const {
    report_roadside(out,career->list_finds);
    const auto& c=*career;
    const auto& g=accounts();
    const auto& b=c.board();
    const auto* site=sim::depot_at(c.depots,job->position());
    const auto* stand=g.market()->nearest(job->position(),g.now());
    if (g.populated()) {
        const auto ranks=g.table(fleet);
        if (!ranks) throw std::runtime_error("invalid market shares");
        const auto& h=g.competition()->history;
        const auto& sale=h.last;
        const auto& left=h.staff;
        if (const auto p=g.next_hire(fleet))
            out << ",\"candidate\":{\"node\":" << p->node << ",\"variant\":" << p->variant
                << ",\"cost\":" << p->cost << ",\"advance\":" << p->advance << ",\"until\":" << p->until
                << ",\"result_g\":" << p->after << ",\"wins\":" << int(p->wins()) << "}";
        out << ",\"competition\":{\"winner\":" << g.champion() << ",\"victory_tick\":" << h.victory
            << ",\"total_g\":" << ranks->total << ",\"teams\":[";
        bool separate=false;
        for (const auto& t:ranks->leaders) {
            out << (separate ? "," : "") << "[" << t.id << "," << t.vehicles << "," << t.grams << "]";
            separate=true;
        }
        out << "],\"buyers\":" << int(h.buyers) << ",\"sales\":" << h.sales
            << ",\"purchase\":{\"at\":" << sale.at << ",\"driver\":" << sale.buyer
            << ",\"node\":" << sale.node << ",\"before\":" << sale.before << ",\"after\":" << sale.after
            << ",\"bids\":" << sale.contenders << ",\"paid\":" << sale.paid
            << "},\"staff\":{\"driver\":" << left.carrier << ",\"account\":" << left.account
            << ",\"dismissed\":" << int(left.dismissed) << ",\"left\":" << left.left
            << ",\"boss\":" << left.company << ",\"joined\":" << left.joined << ",\"fee\":" << left.fee
            << "}}";
        const auto& hits=c.live->road_contacts();
        const auto& last=g.contacts().last;
        out << ",\"rig_contacts\":{\"pairs\":" << g.contacts().count
            << ",\"last\":[" << last.tick << ',' << last.a << ',' << last.b
            << ',' << int(last.hit.rear_a) << ',' << int(last.hit.rear_b)
            << ',' << std::llround(last.hit.impulse*1000.) << ',' << std::llround(last.first*1.e6)
            << ',' << std::llround(last.second*1.e6) << "],\"rears\":" << hits.rears << ",\"both\":" << hits.both
            << ",\"tanks\":" << hits.tanks << ",\"moving\":[";
        bool first=true;
        for (const auto& pair:c.live->trailers()) {
            const auto& train=pair.second;
            const auto it=g.haulers().find(pair.first);
            const auto* run=it!=g.haulers().end() && it->second.run ? &*it->second.run : nullptr;
            out << (first ? "" : ",") << "{\"driver\":" << pair.first << ",\"slot\":" << train.trailer().slot
                << ",\"angle_urad\":" << std::llround(train.angle()*1.e6)
                << ",\"x_mm\":" << std::llround(train.pose().x*1000.) << ",\"y_mm\":" << std::llround(train.pose().y*1000.)
                << ",\"integrity_ppb\":" << (run ? std::llround(run->integrity*1.e9) : -1)
                << ",\"lit\":" << int(train.fire().lit) << ",\"flashes\":" << train.fire().flashes << '}';
            first=false;
        }
        out << "]}";
        out << ",\"population\":{\"drivers\":[";
        bool comma=false;
        for (const auto& row:g.carriers(fleet)) {
            const auto* firm=g.competition()->firms.find(row.id);
            if (!firm) continue;
            const auto* rear=g.coupled(row.id,row.variant);
            const auto it=g.haulers().find(row.id);
            const auto* run=it!=g.haulers().end() && it->second.run ? &*it->second.run : nullptr;
            int node=-1;
            if (!row.account) for (const auto& s:g.market()->stands())
                if (s.hire_until && s.variant==row.variant) node=static_cast<int>(s.site.node);
            out << (comma ? "," : "") << "{\"id\":" << row.id << ",\"variant\":" << row.variant
                << ",\"paint\":" << fleet.at(row.variant).color << ",\"stand\":" << node
                << ",\"trailer\":" << (rear ? int(rear->id) : -1)
                << ",\"employer\":" << row.employer << ",\"cash\":" << firm->cash
                << ",\"code\":" << (run ? run->code : 0) << ",\"target\":" << (run ? int(run->target) : -1)
                << ",\"cargo\":" << (run ? int(run->cargo) : -1) << '}';
            comma=true;
        }
        out << "],\"visible\":[";
        comma=false;
        for (const auto& v:locals) if (!v.object) {
            out << (comma ? "," : "") << "{\"key\":" << v.key << ",\"variant\":" << v.variant
                << ",\"paint\":" << v.actor.paint << ",\"level\":" << v.actor.level
                << ",\"faces\":" << v.actor.model.triangles << '}';
            comma=true;
        }
        out << "]}";
    }
    for (const auto number:{5u,7u}) {
        out << (number==5 ? ",\"warehouse_page\":[" : ",\"crew_page\":[");
        bool comma=false;
        for (const auto& line:career_lines(number)) {
            if (comma) out << ',';
            out << std::quoted(line);
            comma=true;
        }
        out << ']';
    }
    out << ",\"career\":{\"empty\":" << int(job->empty_run()) << ",\"empty_ticks\":" << c.empty_ticks
        << ",\"gate\":" << (site && site->action==17 ? int(site->code) : -1)
        << ",\"initial\":" << c.initial << ",\"snapshot\":" << save_clock
        << ",\"debt_due\":" << (g.debt().checks.empty() ? 0 : g.debt().checks.front())
        << ",\"bankrupt\":" << int(g.debt().bankrupt)
        << ",\"board\":" << b.now() << ",\"offers\":" << b.revisions()
        << ",\"ticket\":" << c.live->ticket() << ",\"loads\":" << b.cargo().size()
        << ",\"due\":" << (c.live->ticket() ? g.now()+job->deadline()-job->state().tick : 0)
        << ",\"gear\":" << job->state().drive.gear
        << ",\"road_tick\":" << (job->race()->stream() ? job->race()->stream()->elapsed() : 0)
        << ",\"detour\":" << c.parking_pilot.marks() << ",\"visit_ok\":" << int(c.accepted)
        << ",\"approaching\":" << c.parking << ",\"visited\":" << c.arrived
        << ",\"stand\":" << (stand ? int(stand->site.node) : -1)
        << ",\"collection\":" << (g.collection() ? int(g.collection()->node) : -1)
        << ",\"title\":" << g.title().bits() << ",\"employees\":" << g.roster().employees(1)
        << ",\"models_peak\":" << c.street_peak << ",\"moving_peak\":" << c.moving_peak
        << ",\"streak\":" << g.consecutive_wins() << ",\"workers\":[";
    bool first=true;
    for (const auto& a:g.carriers(fleet)) {
        const auto i=g.haulers().find(a.id);
        if (i==g.haulers().end()) continue;
        const auto* worker=a.account ? g.roster().find(a.account) : nullptr;
        const auto& h=i->second;
        const auto seat=g.control() && g.control()->crew.count(a.id) ? &g.control()->crew.at(a.id) : nullptr;
        const auto state=seat && seat->condition ? &*seat->condition : nullptr;
        const auto competition=c.live->races().find(a.id);
        const auto* race=competition==c.live->races().end() ? nullptr : &competition->second.field;
        const auto pose=h.run ? h.run->cab : h.transfer ? h.transfer->at(g.now()) :
            seat && seat->cab.parked ? *seat->cab.parked : TruckPose{};
        out << (first ? "" : ",") << "{\"driver\":" << a.id << ",\"account\":" << a.account
            << ",\"variant\":" << a.variant << ",\"town\":" << h.town
            << ",\"employee_mm\":" << (worker ? worker->used_mm : 0)
            << ",\"employee_cash\":" << (worker ? worker->cash : 0)
            << ",\"paid\":" << h.delivered << ",\"expired\":" << h.expired
            << ",\"pickup\":" << (h.transfer ? int(h.transfer->code) : -1)
            << ",\"pickup_mm\":" << (h.transfer ? std::llround(h.transfer->metres(g.now())*1000) : 0)
            << ",\"ready\":" << h.ready
            << ",\"due\":" << (h.run ? h.run->due : 0)
            << ",\"x_mm\":" << std::llround(pose.x*1000)
            << ",\"y_mm\":" << std::llround(pose.y*1000)
            << ",\"speed_mm_s\":" << std::llround((h.run ? h.run->speed : h.transfer ? h.transfer->speed(g.now()) : 0.)*1000)
            << ",\"odometer_mm\":" << (state ? state->odometer_mm : 0)
            << ",\"tyres_ppb\":" << (state ? state->tyres_ppb : 0)
            << ",\"rate\":" << (h.run ? std::llround(h.run->rate*1000000) : 0)
            << ",\"integrity\":" << (h.run ? std::llround(h.run->integrity*1000000) : 0)
            << ",\"ticket\":" << (h.run ? h.run->ticket : 0) << ",\"target\":" << (h.run ? int(h.run->target) : -1)
            << ",\"distance\":" << (h.run ? std::llround(h.run->metres()*1000) : 0)
            << ",\"race_tick\":" << (race ? race->tick() : 0)
            << ",\"winner\":" << (race && race->first_delivery() ? int(race->first_delivery()->driver) : -1)
            << ",\"field\":" << (race ? race->field() : 0) << ",\"rivals\":[";
        bool comma=false;
        if (race) for (const auto& r:race->drivers()) {
            out << (comma ? "," : "") << "{\"carrier\":" << r.carrier << ",\"slot\":" << r.vehicle.slot
                << ",\"start\":" << r.start << ",\"finish\":" << r.finish << ",\"retired\":" << r.retired
                << ",\"mm\":" << std::llround(r.station_m()*1000) << ",\"credit_micro\":" << r.transaction_micro << "}";
            comma=true;
        }
        out << "]}";
        first=false;
    }
    out << "],\"brokers\":[";
    bool comma=false;
    for (bool mafia:{false,true}) if (const auto q=broker(*this,mafia)) {
        out << (comma ? "," : "") << "{\"mafia\":" << int(mafia) << ",\"node\":" << q->destination.node
            << ",\"fee\":" << q->fee << ",\"stock\":[";
        bool listed=false;
        for (const auto& group:q->selection.models) for (auto v:group) {
            out << (listed ? "," : "") << v;
            listed=true;
        }
        out << "]}";
        comma=true;
    }
    out << "],\"market\":[";
    first=true;
    for (const auto& s:g.market()->stands()) {
        out << (first ? "" : ",") << "[" << s.site.node << "," << s.variant << "," << s.hire_until
            << "," << unsigned(s.site.kind) << "," << s.site.district << "]";
        first=false;
    }
    out << "],\"log\":[";
    first=true;
    for (const auto& a:c.log) {
        out << (first ? "" : ",") << "{\"tick\":" << a.tick << ",\"gate\":" << a.gate
            << ",\"action\":" << std::quoted(a.action) << ",\"result\":" << std::quoted(a.result)
            << ",\"delta\":" << a.amount << ",\"cash\":" << a.cash << ",\"ticket\":" << a.ticket
            << ",\"mm\":" << a.odometer << ",\"road\":" << a.road << ",\"live\":" << a.cars
            << ",\"slot\":" << a.slot << ",\"gear\":" << a.gear << ",\"due\":" << a.due
            << ",\"rate\":" << a.rate << ",\"integrity\":" << a.integrity
            << ",\"retained\":" << a.retained << ",\"yaw\":" << std::llround(a.yaw*1e6)
            << ",\"speed\":" << std::llround(a.speed*1000)
            << ",\"x\":" << std::llround(a.at[0]*1000) << ",\"y\":" << std::llround(a.at[1]*1000) << "}";
        first=false;
    }
    out << "]}";
}
} // namespace trip
