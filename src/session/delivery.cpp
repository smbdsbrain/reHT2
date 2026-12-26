#include <reht2/session/delivery.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/session/road_fleet.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace reht2::session {
using namespace model;
namespace {
constexpr std::array<std::string_view,4> pedals{"Release","Up","Ctrl+Up","Down"};
constexpr std::array<std::string_view,3> turns{"Centre","Left","Right"};
bool depot(const std::string& name) {
    return name.size()==4 && name.find_first_not_of("0123456789")==name.npos;
}
}

std::optional<PlayerCommand> parse_player(std::string_view line) noexcept {
    if (line.empty() || line.size()>64) return std::nullopt;
    if (line.back()=='\r') line.remove_suffix(1);
    PlayerCommand c;
    if (line=="B") { c.action=DepotAction::parking; return c; }
    if (line=="X") { c.action=DepotAction::reverse; return c; }
    if (line=="T") { c.action=DepotAction::hitch; return c; }
    if (line=="Num+" || line=="Num-") {
        c.action=line=="Num+" ? DepotAction::load : DepotAction::drop;
        return c;
    }
    const auto split=line.find(' ');
    if (split==line.npos) return std::nullopt;
    const auto count=std::from_chars(line.data(),line.data()+split,c.ticks);
    if (count.ec!=std::errc{} || count.ptr!=line.data()+split || !c.ticks ||
        c.ticks>hz*max_seconds) return std::nullopt;
    line.remove_prefix(split+1);
    const auto end=line.find(' ');
    if (end==line.npos) return std::nullopt;
    const auto key=std::find(pedals.begin(),pedals.end(),line.substr(0,end));
    const auto turn=std::find(turns.begin(),turns.end(),line.substr(end+1));
    if (key==pedals.end() || turn==turns.end()) return std::nullopt;
    c.pedal=static_cast<DriveKey>(key-pedals.begin());
    c.turn=static_cast<Turn>(turn-turns.begin());
    return c;
}

std::string player_line(const PlayerCommand& c) {
    if (c.action==DepotAction::parking) return "B";
    if (c.action==DepotAction::reverse) return "X";
    if (c.action==DepotAction::hitch) return "T";
    if (c.action!=DepotAction::none) return c.action==DepotAction::load ? "Num+" : "Num-";
    return std::to_string(c.ticks)+" "+std::string(pedals.at(static_cast<unsigned>(c.pedal)))+
           " "+std::string(turns.at(static_cast<unsigned>(c.turn)));
}

base::Result<Delivery> Delivery::create(Order order, Itinerary road, VehicleSpec vehicle,Start start_mode) {
    auto error = [](const char* reason) { return base::Diagnostic{"courier-v1",0,"order",reason}; };
    const bool named=road.receiver && !road.receiver->destination.empty();
    const auto valid_stop=[named](const std::string& key) {
        return named ? !key.empty() && key.size()<=48 &&
            key.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==key.npos : depot(key);
    };
    if (order.from==order.to || !valid_stop(order.from) || !valid_stop(order.to) ||
        order.from!=road.from || order.to!=road.to || order.closed!=road.closed ||
        order.closed.size()>64 || order.closed.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_")!=order.closed.npos)
        return error("invalid_order");
    if (road.length()<100000 || road.length()>100000000 || road.marks.front().mm ||
        road.legs.empty() || road.legs.back().end_mm!=road.length()) return error("invalid_route");
    std::uint32_t prior = 0;
    for (const auto& leg : road.legs) {
        if (leg.end_mm<=prior || leg.room.empty() || leg.room==order.closed) return error("invalid_leg");
        prior = leg.end_mm;
    }
    for (std::size_t i=0;i<road.marks.size();++i) {
        if (i && road.marks[i-1].mm>=road.marks[i].mm) return error("invalid_mark");
        for (auto v : road.marks[i].xyz) if (!(std::abs(v)<1e6)) return error("invalid_coordinates");
    }
    Delivery run;
    const auto& bill = order.bill;
    const bool bare=start_mode==Start::free_cab;
    if (start_mode!=Start::warehouse && (!bill || !bill->product)) return error("missing_contract");
    double offer_seconds = 0;
    if (road.metres!=0 && !(std::abs(road.metres*1000-road.length())<=.500001))
        return error("invalid_length");
    const double priced_m = bill && bill->contract_mm ? bill->contract_mm/1000. :
                            road.metres!=0 ? road.metres : road.length()/1000.;
    if (bill) {
        if (!road.receiver) return error("wrong_receiver");
        if (named) {
            if (road.receiver->destination!=order.to || road.receiver->store) return error("wrong_receiver");
        } else {
            std::uint32_t id=0;
            for (char digit:order.to) id=id*10+static_cast<unsigned>(digit-'0');
            if (id%100 || road.receiver->store!=id) return error("wrong_receiver");
        }
        const auto& area=*road.receiver;
        if (!(area.half_x>0 && area.half_x<=100 && area.half_y>0 && area.half_y<=100 &&
              area.half_z>0 && area.half_z<=10 && std::abs(area.c*area.c+area.s*area.s-1)<.00001))
            return error("invalid_receiver");
        const auto& goal=road.marks.back().xyz;
        if (!sim::inside(area,{goal[0],goal[1],goal[2]})) return error("receiver_off_route");
        if (vehicle.slot!=bill->slot) return error("unsupported_vehicle");
        if (bill->integrity_ppb>1000000000 || bill->opening_micro>40000000000000ull ||
            bill->ahead>1 || !(priced_m>=100 && priced_m<=100000))
            return error("invalid_waybill");
        std::optional<Shipment> lot;
        if (bill->product) {
            if (bill->product->label()!=bill->cargo || bill->quantity_micro ||
                bill->integrity_ppb!=1000000000 || bill->ahead)
                return error("invalid_offer");
            if (!road.pricing || bill->contract_mm || order.seconds) return error("invalid_terms");
            if (bare) {
                if (vehicle.trailer_type_raw) return error("unsupported_vehicle");
                lot=Shipment{};
                offer_seconds=max_seconds;
                run.empty_run_=true;
            } else {
                const auto card=start_mode==Start::roadside ? sim::roadside_quote(vehicle,*bill->product,*road.pricing) :
                                                              sim::warehouse_quote(vehicle,*bill->product,*road.pricing);
                if (!card) return error("unsupported_load");
                lot=card->lot;
                offer_seconds=card->seconds;
            }
        } else {
            // Frozen input domain for old externally measured waybill-v1 runs.
            if (bill->slot!=21) return error("unsupported_vehicle");
            if (bill->cargo!="AUTO_MECCANO" || !bill->quantity_micro || bill->quantity_micro>700000000)
                return error("invalid_waybill");
            const Product control{bill->cargo,26,Body::truck,6,.16,700,.75,.75};
            lot=sim::specified(control,bill->quantity_micro/1e6,priced_m);
            if (!lot) return error("invalid_waybill");
        }
        run.lot_=*lot;
        run.integrity_=bill->integrity_ppb/1e9;
        run.ahead_=bill->ahead!=0;
        if (!bill->product && run.gross()<run.charge()) return error("unsupported_loss");
        run.state_.balance=whole_cents(static_cast<std::int64_t>(bill->opening_micro));
        order.kilograms=static_cast<std::uint32_t>(std::round(lot->kg));
    }
    if ((!bare && !order.kilograms) || (!bill && order.kilograms>1000)) return error("payload_out_of_range");
    if (order.instruction>Instruction::hold ||
        ((order.instruction==Instruction::none)!=(order.at==0))) return error("unsupported_event");
    const double duration = offer_seconds ? offer_seconds : order.seconds ? order.seconds :
        bill ? priced_m/10.+3 : (road.length()+8999)/9000+90;
    if (duration>max_seconds || order.at>duration*hz) return error("invalid_deadline");
    if ((!bill && vehicle.slot!=0) || !sim::initial_drive(vehicle,{},0)) return error("unsupported_vehicle");
    run.pedals_ = KeyPedals::for_load(vehicle,order.kilograms,Keyboard::v2);
    vehicle.mass_kg += static_cast<float>(order.kilograms);
    const auto start = sim::initial_drive(vehicle,{},0);
    if (!start) return error("invalid_loaded_mass");
    run.state_.drive = *start;
    if (bill) run.state_.drive.rpm=sim::tachometer(vehicle,run.state_.drive,{});
    if (bill) {
        const auto& a=road.marks.front().xyz;
        const auto& b=road.marks[1].xyz;
        auto& cab=run.state_.cab;
        cab={a[0],a[1],a[2],std::atan2(b[1]-a[1],b[0]-a[0])};
        if (!sim::project(road,cab,run.state_.road) || sim::inside(*road.receiver,cab))
            return error("invalid_spawn");
    } else if (road.receiver) return error("unexpected_receiver");
    run.duration_ = duration;
    run.deadline_ = static_cast<std::uint32_t>(duration*hz);
    if (!bill) {
        const auto work = static_cast<std::uint64_t>(road.length())*order.kilograms;
        run.courier_fee_ = 2500 + static_cast<std::uint32_t>((work+99999)/100000);
    }
    auto seed = order.seed;
    for (unsigned i=0;i<3;++i) {
        seed = 1664525u*seed+1013904223u;
        const auto part = road.length()/100;
        run.cars_[i] = {part*(8+10*i),part*(30+25*i),9000+3000*i+(seed>>16)%2001};
    }
    run.loaded_ = std::move(vehicle);
    run.radio_seed_=run.help_seed_=order.seed;
    run.order_ = std::move(order);
    run.route_ = std::move(road);
    run.events_.push_back({0,"offered"});
    return run;
}

bool Delivery::enable_manifest(sim::DepotBoard board,DepotMap map,std::optional<unsigned> face_gate) {
    if (manifest_ || state_.phase!=Phase::offered || !order_.bill || !order_.bill->product) return false;
    auto empty=loaded_;
    empty.mass_kg-=static_cast<float>(order_.kilograms);
    auto book=sim::Manifest::start(std::move(board),std::move(map),std::move(empty),position());
    if (!book) return false;
    const auto& c=book->cargo().front();
    if (sim::depot_code(c.post.code)!=order_.from || sim::depot_code(100*c.post.target)!=order_.to ||
        c.post.goods.id!=order_.bill->product->id || c.post.goods.key!=order_.bill->product->key ||
        c.post.goods.label()!=order_.bill->cargo || book->kilograms()!=order_.kilograms ||
        std::abs(lot_.rate-c.terms.lot.rate)>1e-6 || std::abs(duration_-c.terms.seconds)>1e-6) return false;
    if (face_gate) {
        const auto& sites=book->map().sites;
        const auto it=std::find_if(sites.begin(),sites.end(),[&](const auto& s) {
            return s.action==17 && s.has_way && s.code==*face_gate;
        });
        if (it==sites.end() || *face_gate==c.post.code || *face_gate/100!=c.post.code/100) return false;
        const auto& point=it->area.centre;
        state_.cab.yaw=std::atan2(point[1]-state_.cab.y,point[0]-state_.cab.x);
    }
    manifest_=std::move(book);
    return true;
}

bool Delivery::enable_train(sim::Train train,bool roadside,double gap) {
    if (!(gap>=0 && gap<=100) || (!roadside && gap!=0)) return false;
    auto parked=train.aligned(state_.cab);
    parked.x-=gap*std::cos(parked.yaw);
    parked.y-=gap*std::sin(parked.yaw);
    if (!manifest_ || train_ || state_.phase!=Phase::offered || race_ || wheels_ ||
        manifest_->cargo().empty() || train.tanker()!=manifest_->cargo().front().post.goods.fuel)
        return false;
    const auto v=train.combined();
    const auto& base=manifest_->vehicle();
    if (base.slot!=v.slot || base.mass_kg!=v.mass_kg || base.body!=v.body || base.attached!=v.attached ||
        base.capacity.kg!=v.capacity.kg || base.capacity.m3!=v.capacity.m3 ||
        !train.park(parked) ||
        sim::hitch_check(train.link(),state_.cab,train.aligned(state_.cab))!=sim::HitchResult::ready) return false;
    if (!roadside && train.connect(1,state_.cab)!=sim::HitchResult::connected) return false;
    roadside_=waiting_=roadside;
    train_=std::move(train);
    return true;
}

bool Delivery::tow_world(const sim::Train& t) {
    if (train_ || !t.attached() || t.owner()!=1 || manifest_ || state_.phase!=Phase::offered || race_) return false;
    const auto combined=t.combined();
    if (loaded_.slot!=combined.slot || loaded_.attached!=combined.attached ||
        std::abs(double(loaded_.mass_kg)-combined.mass_kg-order_.kilograms)>.01 ||
        loaded_.capacity.m3!=combined.capacity.m3 || loaded_.capacity.kg!=combined.capacity.kg) return false;
    train_=t;
    return true;
}

bool Delivery::park_train() {
    if (!joined_ || !train_ || !train_->attached() || finished() || (stations_ && stations_->visit().open())) return false;
    toggle_hitch();
    return !train_->attached();
}
bool Delivery::reattach() {
    if (!joined_ || !train_ || train_->attached() || finished() || (stations_ && stations_->visit().open())) return false;
    toggle_hitch();
    return train_->attached();
}

void Delivery::toggle_hitch() {
    auto& t=*train_;
    const auto result=t.attached() ? t.disconnect(1,state_.tick) :
                                     t.connect(1,state_.cab,state_.drive.speed_m_s);
    if (result==sim::HitchResult::connected || result==sim::HitchResult::released) {
        sync_cargo();
        events_.push_back({state_.tick,t.attached() ? "coupled" : "uncoupled"});
        if (waiting_ && t.attached()) {
            waiting_=false;
            events_.push_back({state_.tick,"accepted"});
            events_.push_back({state_.tick,"loaded"});
        }
    } else events_.push_back({state_.tick,"hitch_refused"});
}

void Delivery::rear_hit(double strength) {
    if (!train_ || !train_->attached()) return;
    events_.push_back({state_.tick,"trailer_contact"});
    if (train_->strike(state_.tick,strength)) events_.push_back({state_.tick,"tank_ignited"});
}

void Delivery::move_trailer() {
    auto& t=*train_;
    auto& s=state_;
    const auto before=t.fire();
    const bool towing=t.attached();
    const auto x=s.cab.x,y=s.cab.y;
    const auto pitch=wheels_ ? wheels_->motion().pitch : 0.;
    const auto roll=wheels_ ? wheels_->motion().roll : 0.;
    if (!t.step(s.cab,s.drive.speed_m_s,s.tick,manifest_ ? manifest_->kilograms() : order_.kilograms,
                race_ && !towing ? &race_->fences() : nullptr,pitch,roll))
        return change(Phase::failed,"unsafe_trailer");
    if (towing && !t.attached()) {
        sync_cargo();
        events_.push_back({s.tick,"hitch_broken"});
    }
    if (s.cab.x!=x || s.cab.y!=y) {
        s.drive.position_m+=(s.cab.x-x)*std::cos(s.cab.yaw)+(s.cab.y-y)*std::sin(s.cab.yaw);
        if (joined_) {
            if (!sim::nearest_station(driver_route(),s.cab,s.road)) return change(Phase::failed,"unsafe_trailer");
        } else {
            if (!sim::project(driver_route(),s.cab,s.road)) return change(Phase::failed,"unsafe_trailer");
            s.cab.z=s.road.height;
        }
    }
    const auto& fire=t.fire();
    if (fire.lit && !before.lit) events_.push_back({s.tick,"tank_ignited"});
    if (fire.flashes!=before.flashes) events_.push_back({s.tick,"tank_flash"});
    if (fire.kicks!=before.kicks) events_.push_back({s.tick,"tank_kick"});
    if (fire.cluster && !before.cluster) events_.push_back({s.tick,"tank_fires"});
    if (fire.spent && !before.spent) events_.push_back({s.tick,"tank_spent"});
    if (usage_ && t.tanker() && usage_->near_fire(fire.lit ? t.heat_distance2(s.cab) : 10.))
        events_.push_back({s.tick,"cab_ignited"});
    if (t.impact()>0 && t.attached()) damage(t.impact());
}

bool Delivery::next_destination(RoadField field) {
    if (!manifest_ || manifest_->cargo().empty() || state_.phase!=Phase::driving ||
        field.dataset!=route_.dataset || field.closed!=route_.closed || field.to==driver_route().to ||
        field.to!=sim::depot_code(100*manifest_->cargo().front().post.target)) return false;
    auto road=sim::retrace(field,state_.cab);
    if (!road) return false;
    auto& leg=road->road;
    const auto* site=manifest_->receiver(manifest_->cargo().front().post.target);
    if (!site || leg.legs.empty()) return false;
    leg.receiver=site->area;
    const auto p=leg.marks.back().xyz;
    if (!sim::inside(*leg.receiver,{p[0],p[1],p[2]})) {
        const auto& c=leg.receiver->centre;
        const auto d=std::hypot(p[0]-c[0],p[1]-c[1],p[2]-c[2]);
        if (!(d>.001 && d<=10 && std::abs(c[2]-p[2])<=leg.receiver->half_z)) return false;
        leg.metres+=d;
        leg.marks.push_back({c,static_cast<std::uint32_t>(std::llround(1000*leg.metres))});
        leg.legs.push_back({leg.legs.back().room,leg.length(),true});
    }
    RoadPosition road_pos{};
    if (!sim::project(leg,state_.cab,road_pos)) return false;
    leg.edition=route_.edition;
    if (!onward_) race_mm_=state_.road.mm;
    onward_=std::move(leg);
    state_.road=road_pos;
    if (field_) field_=std::move(field);
    automatic_=WaybillPlayer{};
    return true;
}

std::uint32_t Delivery::deadline() const noexcept {
    return manifest_ && !manifest_->cargo().empty() ? manifest_->deadline(manifest_->cargo().front()) : deadline_;
}

void Delivery::sync_cargo() {
    auto& s=state_;
    if (!manifest_) {
        loaded_=train_->attached() ? train_->combined() : train_->tractor();
        s.cargo=carrying() ? order_.kilograms : 0;
        pedals_.change_load(loaded_,s.cargo);
        loaded_.mass_kg+=static_cast<float>(s.cargo);
        return;
    }
    const auto& book=*manifest_;
    if (!book.cargo().empty()) integrity_=book.cargo().front().integrity;
    else if (!book.receipts().empty()) integrity_=book.receipts().back().card.integrity;
    s.cargo=carrying() ? book.kilograms() : 0;
    s.received=book.received();
    const auto& base=carrying() ? book.vehicle() : train_->tractor();
    loaded_.mass_kg=base.mass_kg+static_cast<float>(s.cargo);
    loaded_.brake_power_raw=base.brake_power_raw;
    pedals_.change_load(base,s.cargo);
    transaction_=book.posted();
    s.balance=whole_cents(balance_micro());
}

void Delivery::remove_cargo(const char* event) {
    sync_cargo();
    if (manifest_->cargo().empty()) change(Phase::failed,event);
    else events_.push_back({state_.tick,event});
}

void Delivery::accept_more() {
    const auto result=manifest_->pickup(position());
    if (result==sim::DepotResult::loaded) {
        sync_cargo();
        events_.push_back({state_.tick,"loaded_more"});
    } else if (result==sim::DepotResult::full) events_.push_back({state_.tick,"not_enough_space"});
    else if (result==sim::DepotResult::tanker) events_.push_back({state_.tick,"requires_tanker"});
}

void Delivery::deliver_cargo(const TruckPose& before) {
    auto& s=state_;
    // Resolve a same-tick finish in favour of the player. A partial
    // settlement already counts as an arrival for the common start grid.
    const bool ready=s.tick>=s.hold_until;
    if (race_ && !ahead_ && race_->finishers(s.tick)) mark_arrival();
    if (ready && manifest_->receive(before,s.cab,ahead_)) {
        paid_this_tick_=true;
        entered_=true;
        sync_cargo();
        if (manifest_->cargo().empty()) {
            if (order_.bill->product->fuel) events_.push_back({s.tick,"fuel_unloaded"});
            change(Phase::unloading,"arrived");
            change(Phase::delivered,"delivered");
            change(Phase::paid,"paid");
        } else {
            events_.push_back({s.tick,"partial_delivery"});
            events_.push_back({s.tick,"partial_payment"});
        }
    }
    if (race_ && !finished() && !ahead_ && race_->finishers(s.tick+1)) mark_arrival();
}

double Delivery::gross() const noexcept {
    if (manifest_) return manifest_->settled().gross+manifest_->outstanding(ahead_).gross;
    return sim::forecast(lot_,integrity_,ahead_).gross;
}

double Delivery::charge() const noexcept {
    if (manifest_) return manifest_->settled().damage+manifest_->outstanding(ahead_).damage;
    return sim::forecast(lot_,integrity_,ahead_).damage;
}

std::int64_t Delivery::credit() const noexcept {
    if (!order_.bill) return static_cast<std::int64_t>(courier_fee_)*10000;
    // A free cab has neither a freight quote nor a trailer manifest.
    if (!carrying()) return manifest_ ? manifest_->posted() : 0;
    if (manifest_) return manifest_->posted()+std::llround(manifest_->outstanding(ahead_).net()*1e6);
    // Round only the final entry. Displayed receipt lines are independently truncated.
    return std::llround(sim::forecast(lot_,integrity_,ahead_).net()*1e6);
}

void Delivery::forfeit(double amount, const char* event) {
    const auto debit=std::llround(amount*1e6);
    if (!order_.bill->product && opening_micro()<debit)
        return change(Phase::failed,"unsupported_debt");
    transaction_=-debit;
    state_.balance=whole_cents(balance_micro());
    state_.cargo=0;
    change(Phase::failed,event);
}

bool Delivery::set_lead_speed(std::uint32_t speed) {
    if (race_ || state_.phase!=Phase::offered || speed<1000 || speed>40000) return false;
    cars_[0].mm_s=speed;
    return true;
}

bool Delivery::enable_traffic(const std::vector<VehicleSpec>& fleet,const std::vector<Variant>& variants,
                              unsigned density,std::optional<TrafficNetwork> map) {
    return race_ && state_.phase==Phase::offered &&
           race_->enable_traffic(route_,fleet,variants,order_.seed,density,std::move(map));
}

bool Delivery::wanted_car(const Variant& car) {
    if (!race_ || !race_->stream() || !race_->stream()->patrols().deployed || race_->stream()->wanted() ||
        state_.phase!=Phase::offered || !order_.bill || car.slot!=order_.bill->slot || !car.price) return false;
    race_->wanted(car.price);
    return true;
}

bool Delivery::enable_gang(const std::vector<VehicleSpec>& fleet,const std::vector<Variant>& variants,
                           std::optional<sim::PatrolStart> at) {
    return race_ && state_.phase==Phase::offered && race_->enable_gang(route_,fleet,variants,at);
}

bool Delivery::enable_access(AccessMap map) {
    if (state_.tick || !race_ || !gates_.empty() || map.size()>2048) return false;
    for (const auto& [key,zone]:map)
        if (key.empty() || zone.marker>3 || (!zone.marker && !zone.tunnel)) return false;
    gates_=std::move(map);
    return true;
}

bool Delivery::entry_permit() const noexcept {
    if (empty_run_ || state_.phase!=Phase::driving || !state_.cargo) return false;
    if (manifest_) return sim::Access::permits(*manifest_,state_.tick);
    return state_.tick<=deadline() && sim::Access::destination(order_.to);
}

void Delivery::check_load() {
    if (!race_->stream()) return;
    std::int64_t illicit=0;
    double value=0;
    if (state_.cargo && carrying()) {
        if (manifest_) {
            for (const auto& card:manifest_->cargo()) {
                illicit+=sim::illicit_cost(card.post.goods);
                value+=card.terms.lot.full_value*card.integrity;
            }
        } else {
            if (order_.bill && order_.bill->product) illicit=sim::illicit_cost(*order_.bill->product);
            value=lot_.full_value*integrity_;
        }
    }
    race_->consignment(illicit,value);
}

void Delivery::enforcement(std::int64_t prior) {
    const auto& stream=race_->stream();
    if (!stream) return;
    const auto& street=stream->street();
    if (police_spent_micro()!=prior) {
        state_.balance=whole_cents(balance_micro());
        events_.push_back({state_.tick,"police_fine"});
        if (stream->law().receipt().illicit && state_.cargo) {
            if (manifest_) {
                if (manifest_->confiscate()) remove_cargo("seized");
            } else if (order_.bill && order_.bill->product && order_.bill->product->disguised()) {
                forfeit(0.,"seized");
            }
        }
    }
    if (street.robberies>prior_robberies_ && !robbery_handled_) {
        robbery_handled_=true;
        state_.balance=whole_cents(balance_micro());
        if (!street.confiscated || !state_.cargo) events_.push_back({state_.tick,"robbed"});
        else if (manifest_) {
            manifest_->surrender();
            remove_cargo("robbed");
        } else forfeit(0.,"robbed");
    }
}

bool Delivery::enable_patrols(const std::vector<VehicleSpec>& fleet,const std::vector<Variant>& variants,
                              const std::vector<sim::PatrolStart>& grid) {
    return race_ && state_.phase==Phase::offered && race_->enable_patrols(fleet,variants,grid);
}

bool Delivery::enable_parking(const sim::Market& market,std::uint64_t now,const std::vector<VehicleSpec>& fleet,
                              const std::vector<Variant>& variants) {
    return race_ && state_.phase==Phase::offered && race_->enable_parking(market,now,fleet,variants);
}

bool Delivery::enable_race(std::vector<Fence> walls, std::vector<sim::Entrant> grid,
                           std::optional<sim::Dispatch> dispatch,unsigned previous_wins) {
    if (race_ || state_.phase!=Phase::offered || !order_.bill || !order_.bill->product) return false;
    sim::Race race;
    if (!race.prepare(route_,*order_.bill->product,lot_,std::move(walls),std::move(grid),
                      cars_,deadline(),dispatch,previous_wins)) return false;
    race_=std::move(race);
    return true;
}

bool Delivery::enable_navigation(RoadField field,bool require_navigator) {
    if (!race_ || field_ || state_.phase!=Phase::offered || field.dataset!=route_.dataset ||
        field.to!=route_.to || field.closed!=route_.closed || field.links.empty()) return false;
    if (field.goal!=route_.marks.back().xyz) {
        // Only a short, same-level connector at an offset depot is accepted.
        const auto& end=route_.marks.back().xyz;
        const auto& p=field.goal;
        // A single career order can also finish at a B3D gate displaced
        // from the last WAY node. Accept only the explicit terminal leg
        // created by connect_depots, never a nearby unrelated graph.
        const bool depot_link=route_.receiver && route_.legs.back().joint && route_.marks.size()>=2 &&
            route_.receiver->centre==end && route_.marks[route_.marks.size()-2].xyz==p;
        if ((!manifest_ && !depot_link) || !route_.receiver || !(std::abs(p[2]-end[2])<=route_.receiver->half_z &&
            std::hypot(p[0]-end[0],p[1]-end[1],p[2]-end[2])<=10)) return false;
    }
    require_navigator_=require_navigator;
    field_=std::move(field);
    return true;
}

std::optional<Guidance> Delivery::guidance() const noexcept {
    if (!navigating()) return {};
    return sim::navigate(*field_,{state_.cab.x,state_.cab.y,state_.cab.z});
}

unsigned Delivery::place() const noexcept {
    if (!race_) return 1;
    if (state_.phase==Phase::driving && road_place_) return road_place_;
    return race_->place(race_tick(),progress(),state_.phase==Phase::paid);
}

void Delivery::refresh_place() noexcept {
    if (!navigating() || onward_) { road_place_=0; return; }
    if (state_.phase!=Phase::driving) return;
    const auto previous=std::exchange(road_place_,0u);
    const auto player=guidance();
    if (!player) return;
    sim::RoadRank rank(player->remaining_mm);
    unsigned finished=0;
    for (const auto& r:race_->drivers()) {
        if (r.finish) { ++finished; continue; }
        if (!r.running(race_tick())) continue;
        // A lane follower knows its road. Its side shift during a pass
        // does not move it to the opposite carriageway of the graph.
        const auto mm=static_cast<std::uint32_t>(std::llround(r.drive.position_m*1000));
        const auto rival=sim::navigate(*field_,sim::locate(r.course(route_),mm));
        if (!rival) return;
        rank.opponent(rival->remaining_mm);
    }
    road_place_=rank.place(finished,previous);
}

bool Delivery::enable_wheels(WheelRig r,Grip table,std::vector<RoadFace> faces,bool wet) {
    if (!race_ || wheels_ || state_.phase!=Phase::offered || r.slot!=loaded_.slot ||
        std::abs(loaded_.mass_kg-r.empty_kg-order_.kilograms-(train_ ? train_->trailer().mass_kg : 0.f))>.01) return false;
    sim::RunningGear gear;
    if (!gear.prepare(r,table,std::move(faces),wet)) return false;
    wheels_=std::move(gear);
    return true;
}

bool Delivery::enable_water(RoadWater water) {
    if (!race_ || water_ || state_.phase!=Phase::offered || route_.legs.empty()) return false;
    water.lower=false; // Player cab uses the unadjusted room level.
    water_=std::move(water);
    return true;
}

bool Delivery::ignite() {
    if (state_.phase!=Phase::driving || !usage_ || !usage_->ignite()) return false;
    events_.push_back({state_.tick,"fire"});
    return true;
}

bool Delivery::horn(bool pressed) noexcept {
    if (state_.phase!=Phase::driving || !usage_) return false;
    horn_=pressed;
    return true;
}

DevicePanel Delivery::devices() const noexcept {
    if (!usage_) return {};
    auto p=usage_->devices();
    const auto& eq=usage_->equipment();
    const auto signal=checks_ && checks_->warning(state_.tick) ? .5 : race_ ? race_->signal() : 0.;
    p.detector=eq.signal(signal);
    p.horn=eq.horn(manifest_ ? manifest_->vehicle().mass_kg : static_cast<double>(loaded_.mass_kg)-order_.kilograms,horn_,false,state_.phase!=Phase::driving);
    p.scanner=eq.has(Part::scanner) && order_.bill && order_.bill->product &&
              (manifest_ && !manifest_->cargo().empty() ? manifest_->cargo().front().post.goods.disguised() :
               order_.bill->product->disguised()) &&
              (state_.phase==Phase::driving || state_.phase==Phase::offered);
    return p;
}

bool Delivery::enable_radars(std::vector<SpeedCamera> cameras) {
    if (!race_ || checks_ || state_.phase!=Phase::offered) return false;
    sim::SpeedChecks checks;
    if (!checks.prepare(std::move(cameras),route_.length())) return false;
    checks_=std::move(checks);
    return true;
}

bool Delivery::enable_fuel(double fraction,sim::Equipment options) {
    return install(sim::VehicleUse::create(loaded_,fraction,options));
}

bool Delivery::resume_fuel(const sim::Condition& condition) {
    return install(sim::VehicleUse::resume(loaded_,condition));
}

bool Delivery::enable_stations(model::Stations data,sim::ShopMode mode) {
    if (!usage_ || stations_ || data.sites.empty() || state_.phase!=Phase::offered) return false;
    stations_.emplace(std::move(data),mode);
    return true;
}

sim::ShopResult Delivery::shop(sim::ShopKey key) {
    // The driving clock, including opponents and deadlines, owns pump time.
    if (!stations_ || state_.phase!=Phase::driving || key.action==sim::ShopAction::wait)
        return shop_result_=sim::ShopResult::unavailable;
    update_station(key);
    return shop_result_;
}

void Delivery::update_station(std::optional<sim::ShopKey> key) {
    const auto& visit=stations_->visit();
    const auto before=visit.spent();
    auto& s=state_;
    const auto funds=company_balance_.value_or(balance_micro());
    if (key) shop_result_=stations_->press(*key,*usage_,funds);
    else {
        shop_result_=stations_->approach(position(),s.drive.speed_m_s,*usage_,funds);
        if (visit.phase()==sim::ShopPhase::pumping)
            shop_result_=stations_->press({sim::ShopAction::wait,1},*usage_,funds);
    }
    if (shop_result_==sim::ShopResult::paid) {
        service_spent_+=visit.spent()-before;
        if (company_balance_) *company_balance_-=visit.spent()-before;
        s.balance=whole_cents(balance_micro());
        if (!usage_->empty() && !usage_->burnt() && !s.drive.rpm) s.drive.rpm=sim::tachometer(loaded_,s.drive,{});
        if (require_navigator_) refresh_place();
        events_.push_back({s.tick,visit.rate() ? "refuel" : "workshop"});
    }
}

bool Delivery::install(std::optional<sim::VehicleUse> u) {
    if (!race_ || usage_ || state_.phase!=Phase::offered || !u) return false;
    race_->enable_yard_braking();
    usage_=*u;
    initial_condition_=u->condition();
    reset_pedals();
    if (u->empty() || u->burnt()) state_.drive.rpm=0;
    if (u->burnt()) state_.drive.ignition_off=true;
    return true;
}

void Delivery::reset_pedals() {
    if (joined_ && train_ && !train_->attached()) pedals_=KeyPedals::for_load(train_->tractor(),0,Keyboard::freight);
    else if (manifest_) pedals_=KeyPedals::for_load(manifest_->vehicle(),manifest_->kilograms(),Keyboard::freight);
    else {
        auto empty=loaded_;
        empty.mass_kg-=static_cast<float>(order_.kilograms);
        pedals_=KeyPedals::for_load(empty,order_.kilograms,Keyboard::freight);
    }
}

bool Delivery::can_service() const noexcept {
    return usage_ && (!stations_ || !stations_->visit().open()) &&
           state_.phase==Phase::driving && (calls_.empty() || calls_.back().tick!=state_.tick);
}

bool Delivery::rescue() {
    if (!can_service()) return false;
    service(*usage_->quote(sim::Help::emergency),0);
    return true; // An attempted but unaffordable call is also logged.
}

bool Delivery::service(const sim::Repair& quote,std::uint32_t helper) {
    auto& s=state_;
    help_.reset();
    const auto initial=usage_->fuel();
    const auto place=race_->recovery(driver_route(),s.road.mm);
    if (place) {
        s.cab=place->first;
        s.road=place->second;
        s.drive.gear=1;
        s.drive.speed_m_s=0;
        s.drive.events=0;
        if (train_ && train_->attached() && joined_) {
            train_->disconnect(1,s.tick);
            train_->park(train_->aligned(s.cab));
            train_->connect(1,s.cab);
        }
        entered_=false;
        reset_pedals();
        automatic_=WaybillPlayer{};
    }
    const bool paid=usage_->repair(quote,company_balance_.value_or(balance_micro()));
    const auto debit=paid ? quote.price_micro : 0;
    service_spent_+=debit;
    if (company_balance_) *company_balance_-=debit;
    s.balance=whole_cents(balance_micro());
    if (place || paid) s.drive.rpm=usage_->empty() || usage_->burnt() ? 0 : sim::tachometer(loaded_,s.drive,{});
    if (pending_) expire_offer();
    calls_.push_back({s.tick,quote.price_micro,debit,initial,usage_->fuel(),place.has_value(),helper});
    const auto event=helper ? (paid ? "motorist" : "motorist_funds") : (paid ? "rescue" : "rescue_funds");
    events_.push_back({s.tick,event});
    if (place) refresh_place();
    return paid;
}

bool Delivery::finish_race() {
    if (!success() || !race_) return false;
    while (!race_->complete() && race_->tick()<deadline_) {
        if (!race_->step(route_,race_->tick()+1,nullptr)) return false;
        race_->settle(false,order_.seed);
    }
    return race_->complete();
}

bool Delivery::rival_arrived() {
    return !race_ && mark_arrival();
}

bool Delivery::mark_arrival() {
    if (state_.phase!=Phase::driving || !order_.bill || !order_.bill->product || ahead_) return false;
    ahead_=true;
    events_.push_back({state_.tick,"rival_arrived"});
    return true;
}

bool Delivery::impact(double strength) {
    if (race_) return false;
    const bool fire=train_ && train_->attached() && state_.phase==Phase::driving && train_->strike(state_.tick,strength);
    if (fire) events_.push_back({state_.tick,"tank_ignited"});
    return damage(strength) || fire;
}

bool Delivery::damage(double strength) {
    if (state_.phase!=Phase::driving || !order_.bill || !order_.bill->product) return false;
    if (!carrying()) return false;
    if (usage_) strength=usage_->equipment().cargo_impulse(strength);
    if (manifest_) {
        const auto count=manifest_->cargo().size();
        if (!manifest_->impact(strength)) return false;
        events_.push_back({state_.tick,"damaged"});
        if (manifest_->cargo().size()!=count) remove_cargo("lost");
        else integrity_=manifest_->cargo().front().integrity;
        return true;
    }
    const auto next=sim::after_impact(integrity_,lot_.resistance,strength);
    if (next==integrity_) return false;
    integrity_=next;
    events_.push_back({state_.tick,"damaged"});
    if (sim::cargo_lost(integrity_)) forfeit(charge(),"lost");
    return true;
}

void Delivery::change(Phase phase, const char* event) {
    state_.phase = phase;
    state_.since = state_.tick;
    events_.push_back({state_.tick,event});
}

bool Delivery::receiving() const noexcept {
    if (!order_.bill) return sim::at_dock(route_,state_.drive);
    return entered_;
}

namespace {
// The reference feedback driver samples at roughly 54 ms. Seven physics
// ticks is the first whole interval no shorter than one such observation.
constexpr std::uint32_t decision_ticks=7;
// Estimate the tightest upcoming bend. Allow the truck time and space to
// shed speed before the bend, including the keyboard brake delay.
double corner_speed(const Itinerary& route, std::uint32_t mm,double limit) {
    auto a=sim::locate(route,mm);
    auto b=sim::locate(route,mm+7000);
    for (unsigned j=7;j<112 && mm+1000*j<route.length();j+=7) {
        const auto c=sim::locate(route,mm+1000*(j+7));
        const double x=b[0]-a[0], y=b[1]-a[1], u=c[0]-b[0], v=c[1]-b[1];
        const double angle=std::abs(std::atan2(x*v-y*u,x*u+y*v));
        const auto radius=7/std::max(.001,angle);
        limit=std::min(limit,std::sqrt(2.6*radius+std::max(0.,j-18.)*4.5));
        a=b;
        b=c;
    }
    return std::max(3.,limit);
}
}

Turn WaybillPlayer::turn(const Delivery& game) noexcept {
    const auto& s=game.state();
    if (s.phase!=Phase::driving || !game.driver_route().receiver) return Turn::centre;
    if (s.tick<steering_tick_) return steering_;
    steering_tick_=s.tick+decision_ticks;
    const auto& route=game.driver_route();
    const auto& cab=s.cab;
    const auto look=s.road.mm+static_cast<std::uint32_t>(5200+620*s.drive.speed_m_s);
    auto target=sim::locate(route,look);
    const auto to=sim::locate(route,look+3000);
    const auto from=sim::locate(route,look-3000);
    const double x=to[0]-from[0], y=to[1]-from[1], norm=std::sqrt(x*x+y*y);
    const auto leg=std::lower_bound(route.marks.begin(),route.marks.end(),look,
        [](const RoadMark& a,auto b){ return a.mm<b; });
    const double remaining=(route.length()-s.road.mm)*.001;
    if (leg!=route.marks.end() && norm>.01) {
        const auto aim=game.race() && game.race()->stream() ?
            -game.race()->stream()->right(route,std::min(look,route.length())*.001) :
            std::clamp((leg->width_m-4.)*.23,0.,3.2);
        const auto lane=aim*
                        std::clamp((remaining-45.)/45,0.,1.);
        target[0]+=lane*y/norm;
        target[1]-=lane*x/norm;
    }
    // The WAY endpoint may lie exactly on a boundary of the receiving bay.
    // Aim into the bay, then use the same steering keys as on the road.
    const auto blend=std::clamp((35.-remaining)/22.,0.,1.);
    for (unsigned i=0;i<2;++i)
        target[i]+=.5*blend*(route.receiver->centre[i]-route.marks.back().xyz[i]);
    const auto error=std::remainder(std::atan2(target[1]-cab.y,target[0]-cab.x)-cab.yaw,
                                     6.283185307179586);
    const double request=error-.23*cab.yaw_rate-.12*cab.wheel;
    if (std::abs(request)<.020) return steering_=Turn::centre;
    return steering_=request>0 ? Turn::left : Turn::right;
}

DriveKey WaybillPlayer::decide(const Delivery& game) noexcept {
    const auto& s = game.state();
    if (s.phase!=Phase::driving) return last_ = DriveKey::release;
    if (s.tick<pedal_tick_) return last_;
    pedal_tick_=s.tick+decision_ticks;
    const auto left = (game.driver_route().length()-game.progress())*.001;
    // Leave room for keyboard lag. Avoid alternating Down/Release each
    // tick, which would keep resetting brake pressure.
    const auto cruise=game.vehicle_use() ? 22. : 20.;
    double target = std::min(corner_speed(game.driver_route(),game.progress(),cruise),
                             sim::yard_speed(left,sim::YardControl::keyboard));
    if (game.race() && game.race()->stream()) {
        const auto follow=[&](const TruckPose& p,double speed) {
            const auto view=sim::traffic_sight(s.cab,p);
            if (view.lead)
                target=std::min(target,sim::following_limit(speed,view.forward,s.drive.speed_m_s,18.));
        };
        const auto lane=[&](double distance,double speed) {
            const auto gap=distance-game.progress()*.001;
            if (gap>0 && gap<85.)
                target=std::min(target,sim::following_limit(speed,gap,s.drive.speed_m_s,18.));
        };
        const auto& flow=game.race()->flow();
        const sim::RoadUser user{s.cab,s.drive.speed_m_s,game.progress()*.001};
        target=std::min(target,game.race()->stream()->signal_limit(game.driver_route(),user,s.tick+1));
        target=std::min(target,game.race()->stream()->work_limit(user.cab));
        for (std::size_t i=0;i<flow.size();++i) {
            const auto& car=flow[i];
            if (!car.physical() || (!car.route && car.reverse)) continue;
            if (const auto gap=game.race()->stream()->crossing(game.driver_route(),user,car,i))
                target=std::min(target,sim::stopping_limit(*gap,2.,9.));
            follow(car.cab,car.speed);
            if (car.delivery_m && car.offset()<3.3) lane(*car.delivery_m,car.speed);
        }
        for (const auto& rival:game.race()->drivers()) if (rival.running(game.race_tick())) {
            follow(rival.cab,rival.drive.speed_m_s);
            if (!rival.on_branch()) lane(rival.station_m(),rival.drive.speed_m_s);
        }
    } else {
        const auto positions = game.traffic();
        for (std::size_t i=0;i<positions.size();++i) {
            const auto& car = game.cars()[i];
            if (positions[i]<car.exit_mm && (!game.race() || positions[i]>game.progress()) &&
                positions[i]*.001-game.progress()*.001<55)
                target=std::min(target,car.mm_s*.001);
        }
    }
    const auto v = s.drive.speed_m_s;
    if (game.vehicle_use()) {
        // Follow the reference driver's filtered speed, cruise limit and
        // kickdown rule. Keep the pedal held through the hysteresis band.
        observed_speed_+=(v-observed_speed_)*std::min(1.,3.1*decision_ticks/hz);
        const auto braking=last_==DriveKey::down;
        const auto pushing=last_==DriveKey::up || last_==DriveKey::kickdown;
        if (s.tick<s.hold_until || observed_speed_>target+(braking ? 0. : 1.3))
            return last_=DriveKey::down;
        if (observed_speed_<target-(pushing ? 0. : .35))
            return last_=target>=10 ? DriveKey::kickdown : DriveKey::up;
        return last_=DriveKey::release;
    }
    if (s.tick<s.hold_until || v>target+(last_==DriveKey::down ? 0. : .6))
        return last_=DriveKey::down;
    if (v<target-(last_==DriveKey::up || last_==DriveKey::kickdown ? 0. : .35))
        return last_=target>12 && v<target-2 ? DriveKey::kickdown : DriveKey::up;
    return last_=DriveKey::release;
}

bool Delivery::enable_weather(sim::Weather sky) {
    if (weather_ || state_.tick || state_.phase!=Phase::offered || !order_.bill) return false;
    weather_.emplace(std::move(sky));
    return true;
}

bool Delivery::sky_command(sim::SkyCommand command) {
    return weather_ && !finished() && weather_->command(command);
}

struct Delivery::WorldStep {
    const Passage& road;
    const TripState& previous;
    TripState next;
    TripInput keys;
    sim::Strike wall{};
    double height(const VehicleSpec& v) const noexcept {
        return next.z-v.wheel_radius_m-ride;
    }
};

bool Delivery::enable_world_wheels(WheelRig r,Grip table) {
    if (!race_ || wheels_ || state_.phase!=Phase::offered || r.slot!=loaded_.slot ||
        std::abs(loaded_.mass_kg-r.empty_kg-order_.kilograms-(train_ ? train_->trailer().mass_kg : 0.f))>.01) return false;
    sim::RunningGear gear;
    if (!gear.prepare_world(r,table,false)) return false;
    wheels_=std::move(gear);
    in_world_=true;
    return true;
}

bool Delivery::step_world(Trip& trip,const TripInput& keys,DepotAction action,double wet) {
    return advance_world(trip,keys,action,wet,nullptr);
}

bool Delivery::advance_world(Trip& trip,const TripInput& keys,DepotAction action,double wet,RoadFleet* road) {
    const auto& t=trip.current_;
    if (!trip.road_.world || !race_ || !order_.bill || !order_.bill->product || (shared_road_ && !road) ||
        manifest_ || (train_ && !joined_) || weather_ || finished() || !t.free_drive ||
        t.drive.tick!=state_.tick || trip.spec_.slot!=loaded_.slot ||
        std::abs(double(trip.spec_.mass_kg)+(train_ && train_->attached() ? train_->trailer().mass_kg : 0.f)+
                 (carrying() ? order_.kilograms : 0u)-loaded_.mass_kg)>.01 ||
        !keys.pedals.valid() || keys.steer< -1000 || keys.steer>1000 || !(wet>=0 && wet<=1) ||
        (action!=DepotAction::none && action!=DepotAction::load && action!=DepotAction::drop) ||
        std::hypot(t.x-state_.cab.x,t.y-state_.cab.y)>.001) return false;
    if (!state_.tick && !joined_) {
        const auto* cell=trip.road_.world->find(t.region);
        if (!cell || route_.legs.empty() || cell->name!=route_.legs.front().room ||
            std::abs(t.z-loaded_.wheel_radius_m-ride-state_.cab.z)>1.2 ||
            std::abs(std::remainder(t.yaw-pickup_heading(route_),6.283185307179586))>.001 ||
            t.drive.speed_m_s!=0) return false;
    }
    in_world_=true;
    if (state_.phase==Phase::offered && action!=DepotAction::load) return true;
    if (stations_ && stations_->visit().phase()==sim::ShopPhase::order && action!=DepotAction::drop)
        return true;
    if (wheels_) wheels_->moisture(wet);
    WorldStep frame{trip.road_,t,t,keys};
    frame.next.events=0;
    state_.cab.z=frame.height(loaded_);
    state_.cab.yaw=t.yaw;
    step_with(action,std::nullopt,Turn::centre,road,&frame);
    // Acceptance, cancellation and timeout are steps of the same clock, even
    // when the engine did not get a chance to move the truck.
    state_.drive.tick=state_.tick;
    frame.next.drive=state_.drive;
    auto& p=state_.cab;
    if (frame.next.x!=p.x || frame.next.y!=p.y || frame.next.yaw!=p.yaw) {
        frame.next.x=p.x; frame.next.y=p.y; frame.next.yaw=p.yaw;
        if (!sim::reposition(loaded_,trip.road_,t,frame.next)) return false;
    }
    trip.previous_=t;
    trip.current_=frame.next;
    return true;
}

void Delivery::step(DepotAction action, std::optional<DriveKey> command, Turn turn) {
    step_with(action,command,turn,nullptr);
}

void Delivery::step_with(DepotAction action,std::optional<DriveKey> command,Turn turn,RoadFleet* road,WorldStep* world) {
    if (in_world_ && !world) return;
    if (shared_road_ && !road) return;
    if (road) shared_road_=true;
    paid_this_tick_=false;
    advance(action,command,turn,road,world);
    if (race_ && race_->tick()==race_tick()) race_->settle(!(roadside_ && joined_) && (paid_this_tick_ || state_.phase==Phase::paid),order_.seed);
    refresh_place();
    if (pending_ || help_ || deal_) expire_offer();
}

void Delivery::advance(DepotAction action, std::optional<DriveKey> command, Turn turn,RoadFleet* road,WorldStep* world) {
    if (finished()) return;
    auto& s = state_;
    // Contract time starts with the load command. Repeated key presses in
    // transit cannot accept the same order a second time.
    if (order_.bill && s.phase==Phase::offered) {
        if (roadside_ && manifest_) {
            if (action!=DepotAction::none && action!=DepotAction::hitch &&
                action!=DepotAction::reverse && action!=DepotAction::parking) return;
            change(Phase::driving,"approach_trailer");
            sync_cargo();
        } else if (action!=DepotAction::load) return;
    }
    ++s.tick;
    if (weather_) {
        weather_->step(s.drive.speed_m_s);
        if (wheels_) wheels_->moisture(weather_->frame().wet);
    }
    if (manifest_) {
        const auto n=manifest_->cargo().size();
        const auto ok=waiting_ ? manifest_->wait_for_tractor(s.tick) : manifest_->advance(s.tick,!carrying());
        if (!ok) return change(Phase::failed,"market_clock");
        if (n!=manifest_->cargo().size()) {
            remove_cargo(carrying() ? "expired" : "abandoned");
            if (finished()) return;
        }
    } else if (!empty_run_ && s.phase!=Phase::delivered && s.tick>deadline()) {
        if (order_.bill && order_.bill->product && s.phase==Phase::driving)
            return forfeit(lot_.full_value,"expired");
        return change(Phase::failed,"expired");
    }
    if (order_.bill && carrying() && s.phase==Phase::driving && (action==DepotAction::drop ||
        (s.tick==order_.at && order_.instruction==Instruction::cancel))) {
        if (manifest_) {
            manifest_->cancel();
            return remove_cargo("forfeited");
        }
        return forfeit(lot_.full_value,"forfeited");
    }
    if (s.tick==order_.at) {
        if (order_.instruction==Instruction::cancel && s.phase!=Phase::delivered)
            return change(Phase::failed,"cancelled");
        if (order_.instruction!=Instruction::hold || s.phase!=Phase::driving)
            return change(Phase::failed,"event_out_of_phase");
        s.hold_until = s.tick+30*hz;
        events_.push_back({s.tick,"hold"});
    }
    switch (s.phase) {
    case Phase::offered:
        change(Phase::accepted,"accepted");
        if (!order_.bill) return;
        [[fallthrough]];
    case Phase::accepted:
        if (order_.bill || s.tick-s.since>=hz) {
            if (manifest_) sync_cargo();
            else s.cargo = order_.kilograms;
            change(Phase::driving,"loaded");
            if (race_ && !road && !race_->step(route_,s.tick,nullptr))
                return change(Phase::failed,"unsafe_motion");
            if (road) {
                sim::Motion motion{s.cab,s.cab,loaded_.mass_kg,0,loaded_.body};
                if (train_) motion.rear=train_->sweep(motion);
                if (!road->move(*this,motion)) return change(Phase::failed,"unsafe_road_fleet");
                if (road->peak_ || race_->damage_speed()>0) {
                    s.cab=motion.to;
                    s.drive.speed_m_s=motion.speed;
                    if (!sim::project(driver_route(),s.cab,s.road)) return change(Phase::failed,"unsafe_motion");
                    s.cab.z=s.road.height;
                    if (road->peak_) events_.push_back({s.tick,"fleet_contact"});
                    const auto& peak=road->peak_.impulse>race_->damage_contact().impulse ?
                                     road->peak_ : race_->damage_contact();
                    if (peak.rear_a) rear_hit(peak.impulse/motion.mass);
                    else if (usage_) FleetStep::strike(*usage_,motion,peak);
                    damage(peak.impulse/motion.mass);
                }
            }
        }
        break;
    case Phase::driving: {
        if (!world && order_.bill && action==DepotAction::parking) {
            parked_=!parked_;
            events_.push_back({s.tick,parked_ ? "parking_on" : "parking_off"});
        }
        if (train_ && action==DepotAction::hitch) toggle_hitch();
        if (action==DepotAction::reverse && order_.bill) {
            if (s.drive.speed_m_s==0.) {
                reverse_=!reverse_;
                events_.push_back({s.tick,reverse_ ? "reverse" : "forward"});
            } else events_.push_back({s.tick,"gear_refused"});
        }
        if (manifest_ && carrying() && action==DepotAction::load) accept_more();
        if (s.tick==s.hold_until) events_.push_back({s.tick,"released"});
        std::optional<DriverInput> input;
        const auto before=s.cab;
        if (world) {
            input=world->keys.pedals;
            if (world->next.tip.tipped()) {
                input->ignition_off=true;
                input->selector=Selector::neutral;
                input->throttle=input->manual=0;
            }
            if (usage_ && (usage_->empty() || usage_->burnt())) {
                if (usage_->burnt()) input->ignition_off=true;
                input->throttle=0;
                input->selector=Selector::neutral;
            }
            if (s.tick<s.hold_until || (stations_ && stations_->visit().phase()==sim::ShopPhase::pumping)) {
                input->brake=1000;
                input->throttle=0;
                input->selector=Selector::neutral;
            }
            world->keys.pedals=*input;
        } else if (order_.bill) {
            if (!command) {
                turn=automatic_.turn(*this);
                command=automatic_.decide(*this);
            }
            const auto stopped=usage_ && (usage_->empty() || usage_->burnt());
            input=pedals_.step(parked_ || (stopped && *command!=DriveKey::down) ? DriveKey::release : *command,
                               reverse_ ? -s.drive.speed_m_s : s.drive.speed_m_s);
            if (reverse_) input->selector=Selector::reverse;
            if (stopped) {
                input->selector=Selector::neutral;
                input->throttle=0;
                input->ignition_off=usage_->burnt();
            }
            if (parked_) hold_parking_brake(*input);
        }
        const auto player_mm=onward_ ? race_mm_ : s.road.mm;
        const auto previous_m=s.drive.position_m;
        std::optional<sim::RoadLoad> load;
        if (usage_) load=usage_->load(s.road.grade);
        if (wheels_) {
            if (!load) load=sim::RoadLoad{s.road.grade};
            if (world) wheels_->sample_world(before,std::tan(world->next.pitch),*world->road.world,world->next.region);
            else wheels_->sample(before,s.road.grade);
            if (train_ && train_->attached()) {
                const auto share=train_->trailer().brake_power_raw/static_cast<double>(loaded_.brake_power_raw);
                if (!wheels_->couple(train_->rig(),train_->pose(),s.road.grade,train_->mass(s.cargo).trailer,
                                     train_->speed(),share)) return change(Phase::failed,"unsafe_trailer");
            }
            load->running=&*wheels_;
        }
        const bool stealth=usage_ && usage_->equipment().has(Part::paint);
        if (world) {
            if (!load) load=sim::RoadLoad{};
            // The semitrailer supports its own axles. Only the kingpin acts on the tractor.
            if (train_ && train_->attached())
                load->payload_ratio=train_->mass(s.cargo).saddle/train_->tractor().mass_kg;
            else if (s.cargo)
                load->payload_ratio=s.cargo/(double(loaded_.mass_kg)-s.cargo);
            auto& t=world->next;
            if (!sim::step_trip(loaded_,world->road,world->keys,t,&*load,&world->wall))
                return change(Phase::failed,"unsafe_physics");
            s.drive=t.drive;
            s.cab={t.x,t.y,world->height(loaded_),t.yaw,t.steering,(t.yaw-before.yaw)*hz};
            if (!sim::project(driver_route(),s.cab,s.road) && !sim::nearest_station(driver_route(),s.cab,s.road))
                return change(Phase::failed,"unsafe_projection");
        } else if (!sim::advance_van(loaded_,driver_route(),cars_,s,input,turn,!race_ && !onward_ && !train_,load))
            return change(Phase::failed,"unsafe_motion");
        if (race_) {
            sim::Motion motion{before,s.cab,loaded_.mass_kg,s.drive.speed_m_s,loaded_.body};
            if (train_) motion.rear=train_->sweep(motion);
            const auto* region=world ? world->road.world->find(world->next.region) : nullptr;
            RoadAccess area{};
            if (region) area={region->entry,region->tunnel};
            else if (!world && !gates_.empty()) {
                const auto& legs=driver_route().legs;
                const auto leg=std::lower_bound(legs.begin(),legs.end(),s.road.mm,
                    [](const auto& l,auto mm) { return l.end_mm<mm; });
                if (leg!=legs.end()) {
                    auto found=gates_.find(leg->room);
                    if (found!=gates_.end()) area=found->second;
                }
            }
            race_->shelter(area.tunnel);
            if (area.marker || race_->patrols().restricted()) {
                using Event=sim::Access::Event;
                // Approximate the original aggregate damage with the cab and fire state.
                const bool disabled=usage_ && (usage_->burnt() ||
                    usage_->condition().damage_ppb[sim::VehicleUse::cab_job]>990000000u);
                switch (race_->boundary(area.marker,entry_permit(),disabled)) {
                case Event::warn: events_.push_back({s.tick,"entry_warning"}); break;
                case Event::enter: events_.push_back({s.tick,"entry_violation"}); break;
                case Event::clear: events_.push_back({s.tick,"entry_clear"}); break;
                case Event::disabled: events_.push_back({s.tick,"entry_disabled"}); break;
                case Event::admit: events_.push_back({s.tick,"entry_granted"}); break;
                case Event::none: break;
                }
            }
            race_->paint(stealth);
            check_load();
            const auto prior=police_spent_micro();
            if (road) {
                if (!road->move(*this,motion,player_mm)) return change(Phase::failed,"unsafe_road_fleet");
            } else if (!race_->step(route_,s.tick,&motion,player_mm,manifest_.has_value()))
                return change(Phase::failed,"unsafe_motion");
            enforcement(prior);
            if (finished()) return;
            if (motion.to.x!=s.cab.x || motion.to.y!=s.cab.y) {
                const auto projected=(motion.to.x-before.x)*std::cos(before.yaw)+
                                     (motion.to.y-before.y)*std::sin(before.yaw);
                s.drive.position_m=previous_m+projected;
                s.cab=motion.to;
                if (!sim::project(driver_route(),s.cab,s.road) &&
                    (!world || !sim::nearest_station(driver_route(),s.cab,s.road)))
                    return change(Phase::failed,"unsafe_motion");
                s.cab.z=world ? world->height(loaded_) : s.road.height;
            }
            s.cab.yaw=motion.to.yaw;
            s.cab.yaw_rate=motion.to.yaw_rate;
            s.drive.speed_m_s=motion.speed;
            {
                const auto& shot=race_->pursuit().shot;
                if (shot.gun!=sim::Gun::none) events_.push_back({s.tick,
                    shot.gun==sim::Gun::gang ? "gang_fire" : shot.gun==sim::Gun::police ? "police_fire" : "air_fire"});
                if (shot.hit) {
                    events_.push_back({s.tick,"bullet"});
                    const double force=shot.power*(usage_ ? usage_->equipment().glass_factor() : 1.);
                    const double impulse=force*1500./loaded_.mass_kg;
                    s.drive.speed_m_s-=std::copysign(std::min(std::abs(s.drive.speed_m_s),impulse),s.drive.speed_m_s);
                    if (world) sim::dent(world->next,{2.+force,shot.forward,shot.left});
                    if (usage_ && usage_->bullet(shot.power,shot.roll)) events_.push_back({s.tick,"fire"});
                    if (shot.forward<0) damage(2.+force);
                    if (finished()) return;
                }
            }
            const auto fleet_hit=road && road->peak_;
            if (fleet_hit) events_.push_back({s.tick,"fleet_contact"});
            const auto remote=fleet_hit ? road->peak_.impulse/motion.mass : 0.;
            const auto strength=std::max(remote,race_->damage_speed());
            if (world && world->wall.speed>0) events_.push_back({s.tick,"wall"});
            const double wall=world ? world->wall.speed : 0.;
            if (strength>0 || wall>0) {
                const auto& hit=remote>race_->damage_speed() ? road->peak_ : race_->damage_contact();
                const auto x=hit.x-before.x,y=hit.y-before.y;
                const auto c=std::cos(before.yaw),sn=std::sin(before.yaw);
                sim::Strike strike{strength,x*c+y*sn,y*c-x*sn};
                const bool rear=hit.rear_a && strength>wall;
                if (rear) rear_hit(strength);
                if (world && wall>=strength) strike=world->wall;
                else if (world) {
                    if (!wall && !rear) sim::dent(world->next,strike);
                    world->next.events|=model::impact;
                    events_.push_back({s.tick,"contact"});
                }
                if (usage_ && !rear) {
                    const auto& eq=usage_->equipment();
                    usage_->hit(eq.cab_damage(strike.speed),strike.along,strike.left);
                    if (eq.body_impulse(strike.speed)>35.) ignite();
                }
                if (world && !rear) sim::overturn(world->next,loaded_.body,0.,&strike);
                damage(strike.speed);
            }
            if (finished()) return;
        }
        if (world && world->next.tip.tipped()) {
            const auto& roll=world->next.tip;
            s.drive.ignition_off=true;
            s.drive.gear=1;
            s.drive.automatic_from=s.drive.target=s.drive.shift_left=0;
            s.drive.rpm=0.;
            if (input) input->ignition_off=true;
            if (!world->previous.tip.tipped()) {
                events_.push_back({s.tick,roll.roof() ? "roll_roof" : "roll_side"});
                damage(roll.roof() ? 12. : 6.);
                if (finished()) return;
            }
        }
        if (train_) {
            move_trailer();
            if (finished()) return;
        }
        if (world) {
            // The currently loaded B3D room and switch frame are authoritative,
            // including off-route travel with no traffic network.
            const auto* cell=world->road.world->find(world->next.region);
            if (cell && (cell->submerged(s.cab) || (!cell->water_profile && water_ && water_->submerged(cell->name,s.cab))))
                return forfeit(carrying() ? lot_.full_value : 0.,"submerged");
        } else if (water_) {
            const auto& course=driver_route();
            const auto leg=std::lower_bound(course.legs.begin(),course.legs.end(),s.road.mm,
                [](const auto& l,auto mm) { return l.end_mm<mm; });
            if (leg!=course.legs.end() && water_->submerged(leg->room,s.cab))
                return change(Phase::failed,"submerged");
        }
        if (checks_) {
            const auto prior=checks_->spent();
            checks_->observe(s.tick,s.cab,s.road.mm,s.drive.speed_m_s,stealth);
            if (checks_->spent()!=prior) {
                s.balance=whole_cents(balance_micro());
                if (race_) race_->report_violation();
                events_.push_back({s.tick,"speeding"});
            }
        }
        // The dashboard receives the filtered tachometer. Fuel consumption
        // still follows the physical shaft after any collision response.
        const bool filtered=world && wheels_ && wheels_->history().count;
        if (input && !filtered) s.drive.rpm=sim::tachometer(loaded_,s.drive,*input);
        if (stations_ && stations_->visit().phase()==sim::ShopPhase::order)
            update_station(sim::ShopKey{sim::ShopAction::cancel});
        if (input && usage_ && !(stations_ && stations_->visit().phase()==sim::ShopPhase::pumping)) {
            const bool running=!usage_->empty();
            const bool burning=usage_->burning();
            auto shaft=s.drive;
            if (filtered) shaft.rpm=sim::tachometer(loaded_,s.drive,*input);
            if (!usage_->step(shaft,*input,s.drive.position_m-previous_m,(world || parked_) ? input->brake*.001 : pedals_.brake_pressure()))
                return change(Phase::failed,"unsafe_motion");
            if (burning && !usage_->burning()) {
                const auto event=usage_->fire()==Fire::burnt ? "burnt" :
                                 usage_->charges() ? "suppressed" : "suppression_empty";
                events_.push_back({s.tick,event});
            }
            if (usage_->burnt()) {
                s.drive.ignition_off=true;
                s.drive.rpm=0;
            }
            if (usage_->empty()) {
                s.drive.rpm=0;
                if (running) events_.push_back({s.tick,"fuel_empty"});
            }
        }
        if (stations_) update_station();
        if (!carrying()) return;
        if (manifest_) return deliver_cargo(before);
        if (order_.bill) entered_=sim::crosses(*route_.receiver,before,s.cab);
        if (race_ && !ahead_ && race_->finishers(race_tick()+(entered_ && s.tick>=s.hold_until ? 0u : 1u)))
            mark_arrival();
        if (s.tick<s.hold_until || !receiving()) return;
        change(Phase::unloading,"arrived");
        if (!order_.bill) return;
    }
        [[fallthrough]];
    case Phase::unloading:
        if (!order_.bill && s.tick-s.since<hz) return;
        if (s.cargo!=order_.kilograms || !receiving())
            return change(Phase::failed,"unload_failed");
        s.received = s.cargo;
        s.cargo = 0;
        change(Phase::delivered,"delivered");
        if (!order_.bill) return;
        [[fallthrough]];
    case Phase::delivered:
        if (s.received!=order_.kilograms || s.cargo || s.balance!=whole_cents(balance_micro()))
            return change(Phase::failed,"receipt_mismatch");
        transaction_=credit();
        s.balance=whole_cents(balance_micro());
        change(Phase::paid,"paid");
        break;
    default: break;
    }
}

bool Delivery::finished() const noexcept {
    return state_.phase==Phase::paid || state_.phase==Phase::failed;
}

bool Delivery::success() const noexcept {
    if (manifest_) return state_.phase==Phase::paid && manifest_->cargo().empty() && state_.received>0 &&
        state_.received==manifest_->received() && !state_.cargo && transaction_==manifest_->posted() &&
        state_.balance==whole_cents(balance_micro()) && receiving();
    return state_.phase==Phase::paid && state_.received==order_.kilograms && !state_.cargo &&
           transaction_==credit() && state_.balance==whole_cents(balance_micro()) && receiving();
}

std::uint32_t Delivery::progress() const noexcept {
    if (order_.bill) return state_.road.mm;
    return static_cast<std::uint32_t>(state_.drive.position_m*1000+.5);
}
Location Delivery::position() const {
    if (!order_.bill) return sim::locate(route_,progress());
    const auto& p=state_.cab;
    return {p.x,p.y,p.z};
}
std::array<std::uint32_t,3> Delivery::traffic() const noexcept {
    std::array<std::uint32_t,3> mm{};
    for (unsigned i=0;i<3;++i)
        mm[i]=race_ ? static_cast<std::uint32_t>(std::llround(race_->flow()[i].station*1000)) :
                      sim::car_position(cars_[i],state_.drive.tick);
    return mm;
}
} // namespace reht2::session
