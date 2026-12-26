#include "trip.hpp"
#include <reht2/assets/atlas.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/sim/depot.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/session/load_sheet.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <stdexcept>

namespace trip {
using namespace reht2;
using namespace model;

void Journey::prepare(const ports::IReadStore& source,const Options& opts,bool onward) {
    const auto& config=opts.freight;
    const auto slot=*opts.vehicle;
    const auto* local=opts.contract();
    const auto data=local ? std::vector<std::uint8_t>{} : adapters::read_file(config.goods,formats::goods_limit);
    const auto edition=local ? local->road.edition : checked(assets::edition_key(source));
    if (!onward) setup(source,opts,data,edition);
    else ++leg;
    if (career) return;
    const auto& contract=leg ? config.next.at(leg-1) : static_cast<const Leg&>(config);
    Order o;
    o.from=contract.pickup;
    o.to=contract.destination;
    o.seed=config.seed+static_cast<unsigned>(leg);
    const auto list=local ? std::vector<Product>{local->product} :
        checked(assets::load_goods(config.goods.u8string(),{data.data(),data.size()}));
    const auto product=std::find_if(list.begin(),list.end(),[&](const auto& p){return p.key==contract.product;});
    if (product==list.end()) throw std::invalid_argument("unknown product");
    const auto cash=shift ? static_cast<std::uint64_t>(shift->cash()) : local ? local->opening : config.opening;
    o.bill=Waybill{product->key,slot,0,1000000000,cash,0,0,*product};
    job=make_job(source,opts,*product,o,slot,shift ? &shift->company() : nullptr,true,false);
    if (shift && !shift->open(*job)) throw std::runtime_error("incompatible next contract");
    traffic.clear();
    overturned=false;
    desk={};
    rivals.clear();
    peak_drivers=0;
    rivals.resize(job->race()->drivers().size());
    action=opts.replay ? DepotAction::load : DepotAction::none;
}

std::unique_ptr<session::Delivery> Journey::make_job(const ports::IReadStore& source,const Options& opts,
        const Product& product,Order o,unsigned slot,const session::Employment* company,bool first,bool empty,Trail* staged,const Itinerary* original,const sim::Train* tow,bool roadside) {
    const auto& config=opts.freight;
    const auto edition=inputs.edition;
    const auto* local=opts.contract();
    auto course=original ? *original : local ? local->road : checked(assets::plan(catalog,o,edition));
    if (local) {
        enter(course.legs.front().room);
    } else if (first) {
        const auto depots=career ? career->depots : checked(assets::depot_map(source,catalog));
        if (!sim::connect_depots(course,depots)) throw std::invalid_argument("unreachable loading or receiving gate");
        enter(course.legs.front().room);
        Passage driveway;
        driveway.world=frame.road;
        if (!session::place_at_depot(course,depots,catalog.vehicles.at(slot),driveway))
            throw std::invalid_argument("loading gate has no clear start");
    } else if (!original && (!career || !sim::connect_depots(course,career->depots))) {
        throw std::invalid_argument("unreachable depot");
    }
    const auto vehicle=tow ? tow->combined() : catalog.vehicles.at(slot);
    using Start=session::Delivery::Start;
    const auto mode=roadside ? Start::roadside : empty && (tow || vehicle.body==Body::none) ? Start::free_cab : Start::warehouse;
    auto game=checked(session::Delivery::create(o,std::move(course),vehicle,mode));
    if (tow) {
        auto prepared=*tow;
        if (first && (!prepared.park(prepared.aligned(game.state().cab)) ||
            prepared.connect(1,game.state().cab)!=sim::HitchResult::connected))
            throw std::invalid_argument("invalid departure coupling");
        if (!game.tow_world(prepared)) throw std::invalid_argument("incompatible road train");
    }
    const auto& route=game.route();
    auto line=session::freight_trail(route,!config.centre_line);
    if (!line) throw std::runtime_error("invalid delivery path");
    if (staged) *staged=std::move(*line);
    else {
        path=std::move(*line);
        if (!empty) itinerary(config);
        else { visited=0; stops.clear(); }
    }
    std::vector<sim::Entrant> grid;
    auto ids=config.rivals;
    std::optional<sim::Dispatch> dispatch;
    // A staged handover inherits an existing field or an employee's
    // individual bill. Neither starts another warehouse competition.
    if (empty || roadside || staged) ids.clear();
    else if (ids.empty() && !config.solo) {
        if (career) {
            auto pool=company->carriers(fleet);
            if (career->live && !career->live->reserve(pool)) throw std::runtime_error("conflicting carrier assignments");
            grid=sim::select_carriers(catalog.vehicles,fleet,pool,product,*route.pricing,o.seed);
        }
        else ids=sim::select_rivals(catalog.vehicles,slot,product,*route.pricing,o.seed);
        if (!ids.empty() || !grid.empty()) dispatch=sim::Dispatch{0,o.seed};
    }
    for (auto k:ids) {
        if (k>=catalog.vehicles.size()) throw std::invalid_argument("unknown rival");
        grid.push_back({catalog.vehicles.at(k)});
    }
    std::optional<TrafficNetwork> network;
    std::vector<std::string> rooms;
    if (config.density) {
        network=checked(assets::traffic_network(catalog,route.closed));
        for (const auto& link:network->links) rooms.push_back(link.room);
    }
    std::vector<SpeedCamera> cameras;
    auto walls=local ? std::vector<Fence>{} : checked(assets::route_fences(source,catalog,route,config.radars ? &cameras : nullptr,rooms,
                                            network ? &network->signals : nullptr,network ? &network->water : nullptr));
    if (!game.enable_race(std::move(walls),std::move(grid),dispatch,company ? company->consecutive_wins() : 0))
        throw std::runtime_error("invalid rival grid");
    if (network) {
        network->signals.offset=company ? static_cast<unsigned>(company->now()%sim::SignalClock::period) : 0;
        if (!game.enable_water(network->water) ||
            !game.enable_traffic(catalog.vehicles,fleet,config.density,std::move(network)))
            throw std::runtime_error("invalid road traffic");
        if (config.post) {
            const auto& roads=*game.race()->stream()->network();
            bool placed=false;
            for (const auto& segment:route.legs) {
                if (placed) break;
                if (segment.joint || segment.link>=roads.links.size()) continue;
                const auto length=roads.links[segment.link].length();
                for (const double gap:{35.,25.,60.}) {
                    if (length<=gap) continue;
                    const auto at=segment.forward ? gap : length-gap;
                    for (unsigned g=0;g<roads.goals.size();++g) {
                        sim::TrafficPath lane;
                        if (!lane.start(roads,segment.link,at,g) || lane.position(0).forward!=segment.forward) continue;
                        placed=game.enable_patrols(catalog.vehicles,fleet,{{segment.link,g,at,0.,config.post}});
                        if (placed) break;
                    }
                    if (placed) break;
                }
                if (segment.end_mm>200000) break;
            }
            if (!placed) throw std::runtime_error("no clear post at departure");
        } else if (config.patrols && !game.enable_patrols(catalog.vehicles,fleet)) throw std::runtime_error("invalid patrols");
        if (config.gang && !game.enable_gang(catalog.vehicles,fleet)) throw std::runtime_error("invalid street gang");
    }
    if (config.radars && !game.enable_radars(std::move(cameras))) throw std::runtime_error("invalid speed cameras");
    if (company && company->condition()) {
        if (!game.resume_fuel(*company->condition())) throw std::runtime_error("invalid truck condition");
    } else if (!game.enable_fuel(career && !first ? 1. : config.fuel*.01)) throw std::runtime_error("invalid vehicle fuel");
    if ((sites || game.vehicle_use()->equipment().navigator()) &&
        !game.enable_navigation(checked(assets::road_field(catalog,route.to,route.closed)),true))
        throw std::runtime_error("invalid navigation network");
    if (sites && !game.enable_stations(*sites,*config.stations)) throw std::runtime_error("invalid service sites");
    if (!config.grip.empty()) {
        auto buffer=adapters::read_file(config.grip,formats::grip_size);
        auto table=checked(assets::grip_table(config.grip.u8string(),{buffer.data(),buffer.size()}));
        auto rig=checked(assets::wheel_rigs(source,catalog)).at(slot);
        if (!game.enable_world_wheels(rig,table)) throw std::runtime_error("invalid wheel profile");
    }
    return std::make_unique<session::Delivery>(std::move(game));
}

bool Journey::fit(const ports::IReadStore& source,Actor& actor,unsigned slot,
                  std::optional<unsigned> variant,double metres) {
    const auto& v=catalog.vehicles.at(slot);
    const auto level=assets::fleet_level(metres,actor.level);
    const auto paint=variant && *variant<fleet.size() && fleet[*variant].slot==slot ? fleet[*variant].color : 0u;
    if (actor.level==level && actor.paint==paint) return false;
    assets::Selection pick;
    pick.root=v.key;
    pick.live_lights=true;
    pick.level=level;
    pick.paint=paint;
    if (provider->contract()) {
        actor.model=provider->vehicle(v,2,pick).exterior;
    } else {
        if (!exteriors) exteriors=std::make_unique<Exteriors>(source);
        actor.model=checked(assets::bake(exteriors->body,pick));
    }
    actor.rig={};
    actor.rig.radius=v.wheel_radius_m;
    actor.level=level;
    actor.paint=paint;
    return true;
}

bool Journey::load_drivers(const ports::IReadStore& source) {
    const auto& s=job->state();
    bool changed=false;
    unsigned nearby=0;
    for (std::size_t i=0;i<rivals.size();++i) {
        auto& actor=rivals[i];
        const auto& a=job->race()->drivers()[i];
        if (!a.running(job->race_tick())) continue;
        const auto d=std::hypot(a.cab.x-s.cab.x,a.cab.y-s.cab.y);
        if (d<220.) ++nearby;
        if (d<=250. && fit(source,actor,a.vehicle.slot,a.variant,d)) changed=true;
    }
    peak_drivers=std::max(peak_drivers,nearby);
    const auto& flow=job->race()->flow();
    // Models belong to live actors. Reused traffic slots can change vehicle
    // and material between appearances, even within a single room.
    const auto visible=[&](const auto& car) {
        return car.physical() && std::hypot(car.cab.x-s.cab.x,car.cab.y-s.cab.y)<220.;
    };
    if (job->race()->stream() && s.tick%hz==0) {
        ++samples;
        for (const auto& c:flow) if (c.live())
            ++sample_total[c.parked() ? 3 : c.patrol ? 1 : c.gang ? 2 : 0];
    }
    const auto old=traffic.size();
    traffic.erase(std::remove_if(traffic.begin(),traffic.end(),[&](const TrafficModel& a){
        return a.index>=flow.size() || flow[a.index].slot!=a.slot || !visible(flow[a.index]);
    }),traffic.end());
    changed=changed || old!=traffic.size();
    for (std::size_t i=0;i<flow.size();++i) {
        const auto& c=flow[i];
        if (!visible(c)) continue;
        auto at=std::find_if(traffic.begin(),traffic.end(),[i](const auto& a){return a.index==i;});
        if (at==traffic.end()) {
            traffic.push_back({i,c.slot,{}});
            at=traffic.end()-1;
        }
        if (fit(source,at->actor,c.slot,c.variant,std::hypot(c.cab.x-s.cab.x,c.cab.y-s.cab.y))) changed=true;
    }
    if (!provider->contract() && helicopter.model.scene.meshes.empty() && job->race()->pursuit().air.flying()) {
        assets::Selection pick;
        pick.root="k50";
        helicopter.model=checked(assets::load_visual(source,"common/trucks",2,pick));
        changed=true;
    }
    if (career && load_locals(source)) changed=true;
    peak_flow=std::max(peak_flow,static_cast<unsigned>(traffic.size()));
    return changed;
}

void Journey::compose(Scene& scene) {
    if (!helicopter.model.scene.meshes.empty()) {
        helicopter.rig.outside.clear();
        presentation::install_vehicle(scene,helicopter.rig,helicopter.model,{});
    }
    for (auto& actor:rivals) {
        if (actor.model.scene.meshes.empty()) continue;
        actor.rig.outside.clear();
        presentation::install_vehicle(scene,actor.rig,actor.model,{});
    }
    for (auto& car:traffic) {
        auto& actor=car.actor;
        actor.rig.outside.clear();
        presentation::install_vehicle(scene,actor.rig,actor.model,{});
    }
    for (auto& car:locals) {
        auto& actor=car.actor;
        actor.rig.outside.clear();
        presentation::install_vehicle(scene,actor.rig,actor.model,{});
    }
    const auto& order=job->order();
    panel={};
    if (!job->empty_run()) panel=presentation::append_bill(scene,job->roadside() ? "ROAD" : order.from,order.to,order.kilograms,units.euro);
    road_panel=presentation::append_road_panel(scene,units.euro);
    if (page==3) page_mesh=presentation::append_card(scene,card());
    else if (page) page_mesh=presentation::append_page(scene,lines());
}

void Journey::display(presentation::TruckFrame& f,const Scene& scene,float aspect) {
    const auto& s=job->state();
    if (!helicopter.rig.outside.empty()) {
        const auto& race=*job->race();
        const auto& air=race.pursuit().air;
        presentation::show_driver(f,scene,helicopter.rig,air.cab,
            (race.road_tick(race.tick())%hz)*25.132741228718345/hz,
            air.flying() && !race.pursuit().shelter,0);
    }
    unsigned active=0;
    for (std::size_t i=0;i<rivals.size();++i) {
        const auto& driver=job->race()->drivers().at(i);
        const auto& p=driver.cab;
        if (!driver.retired) ++active;
        const bool near_player=driver.running(job->race_tick()) && std::hypot(p.x-s.cab.x,p.y-s.cab.y)<220.;
        const auto lamps=(profile.night ? VisualModel::running : 0u)|(driver.drive.gear==0 ? VisualModel::reverse : 0u);
        presentation::show_driver(f,scene,rivals[i].rig,p,driver.drive.position_m,near_player,lamps);
    }
    for (const auto& actor:traffic) {
        const auto& car=job->race()->flow().at(actor.index);
        const auto lamps=(profile.night ? VisualModel::running : 0u)|(car.speed<0 ? VisualModel::reverse : 0u);
        presentation::show_driver(f,scene,actor.actor.rig,car.cab,car.station,true,lamps);
    }
    for (const auto& car:locals) {
        const auto lights=profile.night && car.travel>0 ? VisualModel::running : 0u;
        presentation::show_driver(f,scene,car.actor.rig,car.cab,car.travel,true,lights);
    }
    presentation::show_road_panel(f,road_panel,reading(),aspect);
    if (page) presentation::show_page(f,page_mesh,aspect);
    if (!job->empty_run()) presentation::show_bill(f,panel,bill_reading(active),aspect);
}

presentation::BillReading Journey::bill_reading(unsigned active) const {
    const auto& s=job->state();
    auto amount=job->finished() ? job->transaction_micro()/1000000 : job->fee()/100;
    if (career && !job->finished() && !career->board().cargo().empty()) {
        const session::LoadStatus live{job->integrity(),job->place(),job->ahead(),s.tick,job->deadline()};
        amount=session::load_estimate(career->board().cargo().front().terms.lot,job->capacity(),live).net/1000000;
    }
    return {s.phase,job->place(),active+1,s.tick,job->deadline(),amount,
        job->vehicle_use()->fuel(),job->integrity(),double(job->progress())/job->route().length()};
}

void Journey::report_job(std::ostream& out) const {
    if (!job) return;
    const auto& d=*job;
    const auto& r=d.route();
    const auto& s=d.state();
    const auto& v=*d.vehicle_use();
    const auto& race=*d.race();
    const auto& bill=*d.order().bill;
    constexpr const char* phases[]={"offered","accepted","driving","unloading","delivered","paid","failed"};
    out << ",\"job\":{\"from\":" << std::quoted(r.from) << ",\"to\":" << std::quoted(r.to)
        << ",\"product\":" << std::quoted(d.empty_run() ? std::string{} : bill.cargo) << ",\"phase\":" << std::quoted(d.empty_run() ? "empty" : phases[unsigned(s.phase)])
        << ",\"tick\":" << s.tick << ",\"deadline\":" << d.deadline()
        << ",\"length_mm\":" << r.length() << ",\"progress_mm\":" << d.progress()
        << ",\"kg\":" << d.order().kilograms << ",\"mass_kg\":" << d.loaded().mass_kg
        << ",\"cargo\":" << s.cargo << ",\"received\":" << s.received
        << ",\"integrity_ppb\":" << std::llround(d.integrity()*1e9)
        << ",\"place\":" << d.place() << ",\"ahead\":" << d.ahead()
        << ",\"opening_micro\":" << d.opening_micro() << ",\"credit_micro\":" << d.transaction_micro()
        << ",\"balance_micro\":" << d.balance_micro() << ",\"fee_cents\":" << d.fee()
        << ",\"fuel_ml\":" << std::llround(v.fuel()*v.capacity()*1000) << ",\"used_ml\":" << std::llround(v.used_l()*1000)
        << ",\"odometer_mm\":" << std::llround(v.trip_m()*1000)
        << ",\"tyres_ppb\":" << std::llround(v.tyres()*1e9) << ",\"brakes_ppb\":" << std::llround(v.brakes()*1e9)
        << ",\"mounts\":" << (d.wheels()?d.wheels()->frame().count:0)
        << ",\"actors\":" << rivals.size() << ",\"nearby_peak\":" << peak_drivers
        << ",\"panel\":" << (panel.end>panel.base)
        << ",\"winner\":" << (race.first_delivery() ? int(race.first_delivery()->driver) : -1)
        << ",\"field\":" << race.field() << ",\"gross_micro\":" << std::llround(d.gross()*1000000)
        << ",\"race_tick\":" << race.tick() << ",\"collisions\":" << race.collisions() << ",\"rivals\":[";
    bool first=true;
    for (const auto& a:race.drivers()) {
        out << (first?"":",") << "{\"slot\":" << a.vehicle.slot << ",\"start\":" << a.start
            << ",\"carrier\":" << a.carrier << ",\"retired\":" << a.retired
            << ",\"finish\":" << a.finish << ",\"mm\":" << std::llround(a.station_m()*1000)
            << ",\"credit_micro\":" << a.transaction_micro << "}";
        first=false;
    }
    out << "],\"events\":[";
    first=true;
    for (const auto& e:d.events()) {
        out << (first?"":",") << "[" << e.tick << "," << std::quoted(e.name) << "]";
        first=false;
    }
    out << "]}";
    diary.report(out);
    report_shift(out);
}
} // namespace trip
