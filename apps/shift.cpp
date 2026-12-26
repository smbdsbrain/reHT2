#include "trip.hpp"
#include "pursuit.hpp"
#include <reht2/presentation/pager.hpp>
#include "delivery_io.hpp"
#include "station.hpp"
#include <reht2/assets/variants.hpp>
#include <reht2/assets/dealers.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/map_save.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/adapters/output.hpp>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <stdexcept>

namespace trip {
using namespace reht2;
using namespace model;

void Freight::validate() const {
    if (!requested && (!map_load.empty() || !map_save.empty()))
        throw std::invalid_argument("shortcut memory requires --job or --career");
    if ((!profiles.empty() && (!driver || !load.empty())) || (driver && profiles.empty()) ||
        ((portrait || emblem) && !driver)) throw std::invalid_argument("specify --profiles and --driver together without --company-load");
    if (variant && !load.empty()) throw std::invalid_argument("saved vehicle cannot be changed here");
    if (page && !requested) throw std::invalid_argument("--page requires --job");
    if ((!resume.empty() || !checkpoint.empty()) && (!requested || !next.empty()))
        throw std::invalid_argument("journey journal expects a single contract");
    if (!requested && (!fleet.empty() || !dealers.empty() || !commands.empty() || stations || radars))
        throw std::invalid_argument("road services require --job");
    if (fleet.empty() && (!dealers.empty() || !load.empty() || !save.empty() || !next.empty() || density || variant || driver))
        throw std::invalid_argument("career and traffic require --fleet");
    if (!load.empty() && fuel!=100) throw std::invalid_argument("saved fuel is part of the company");
    if ((patrols || gang) && !density) throw std::invalid_argument("patrols and gang require --traffic");
    if (!stops.empty() && (!stations || *stations!=sim::ShopMode::manual))
        throw std::invalid_argument("service stops require --stations manual");
    if (!stations && (!stock.empty() || !prices.empty())) throw std::invalid_argument("missing --stations");
    if (opening!=40000000000ull && (!gate || driver || !load.empty()))
        throw std::invalid_argument("--cash only applies to a new career");
    if (section() && (!gate || !free || nearby || stand || visit))
        throw std::invalid_argument("--section needs --career --free as the only start");
    if ((nearby && (!free || stand || !*nearby)) || ((nearby || list_roadside) && !gate))
        throw std::invalid_argument("--near-find needs --career --free without --stand, --list-finds needs --career");
    if (gate) {
        if (!resume.empty() && (!load.empty() || variant || opening!=40000000000ull))
            throw std::invalid_argument("the career journal contains the initial company");
        if (supply.empty() || fleet.empty() || !next.empty() ||
            gate/100>=freight_towns || gate%100<1 || gate%100>4 || (stand && !free) || (free && !bays.empty()))
            throw std::invalid_argument("career requires a loading gate, --supply and --fleet, --stand requires --free");
        for (auto bay:bays) if (bay/100>=freight_towns || !(bay%100) || bay%100>4)
            throw std::invalid_argument("invalid loading gate");
        unsigned last_tick=0;
        for (const auto& event:business) {
            if (!event.tick || event.tick<last_tick) throw std::invalid_argument("unordered business command");
            last_tick=event.tick;
        }
    } else if (!supply.empty() || free || stand || visit || !bays.empty() || !business.empty() || page>4)
        throw std::invalid_argument("expected --career");
    std::string last=destination;
    for (const auto& step:next) {
        if (!session::Shift::connects(last,step.pickup)) throw std::invalid_argument("next pickup must be in receiving town");
        last=step.destination;
    }
    unsigned previous=0;
    for (const auto& cmd:commands) {
        if (!cmd.first || cmd.first<previous) throw std::invalid_argument("unordered road command");
        if (std::holds_alternative<sim::ShopKey>(cmd.second) && !stations) throw std::invalid_argument("shop requires --stations");
        previous=cmd.first;
    }
}

void Journey::setup(const ports::IReadStore& source,const Options& opts,const std::vector<std::uint8_t>& goods,
                    std::uint64_t edition) {
    const auto& config=opts.freight;
    archive.reset();
    reading_archive=false;
    if (config.gate && !config.resume.empty()) {
        auto buffer=adapters::read_file(config.resume,session::CareerTape::limit);
        archive=session::CareerTape::read({buffer.data(),buffer.size()});
        if (!archive) throw std::invalid_argument("invalid career journal");
    }
    locals.clear();
    career.reset();
    save_clock=0;
    leg=next_button=0;
    past_ticks=peak_flow=samples=0;
    sample_total={};
    units=opts.panel_units();
    page=config.page;
    opened=page ? 1u<<(page-1) : 0;
    book.reset();
    book_key=0;
    if (config.stations && !sites) sites=delivery_io::load_stations(source,catalog,config.prices,config.stock);
    inputs={catalog.dataset_id,edition,0,opts.contract() ? edition : delivery_io::table_key(goods)};
    diary.start(opts.contract() ? opts.contract()->survey : checked(assets::road_survey(catalog)));
    chart.reset();
    if (!config.map_load.empty()) {
        const auto bytes=adapters::read_file(config.map_load,session::map_save_limit);
        if (!session::load_map(diary.roads(),edition,{bytes.data(),bytes.size()}))
            throw std::invalid_argument("incompatible road map");
    }
    if (!config.grip.empty())
        grip_key=delivery_io::table_key(adapters::read_file(config.grip,formats::grip_size));
    if (config.fleet.empty()) return;
    if (!opts.menu_fleet.empty()) {
        fleet=opts.menu_fleet;
        inputs.vehicles=opts.menu_key;
    } else {
        const auto bytes=adapters::read_file(config.fleet,formats::variants_limit);
        fleet=checked(assets::load_variants(config.fleet.u8string(),{bytes.data(),bytes.size()},catalog));
        inputs.vehicles=delivery_io::table_key(bytes);
    }
    names={};
    if (!config.gate && !config.dealers.empty()) {
        const auto rows=adapters::read_file(config.dealers,formats::dealers_limit);
        names=checked(assets::load_dealers(config.dealers.u8string(),{rows.data(),rows.size()},fleet));
    }
    std::optional<session::Employment> game;
    if (config.driver) {
        book.emplace(inputs);
        if (std::filesystem::exists(config.profiles)) {
            const auto prior=adapters::read_file(config.profiles,session::ProfileBook::limit);
            book=session::ProfileBook::decode({prior.data(),prior.size()});
            if (!book || !book->accepts(inputs)) throw std::invalid_argument("incompatible profile book");
            book_key=delivery_io::table_key(prior);
        }
        if (!book->select(*config.driver) && !book->add(*config.driver))
            throw std::invalid_argument("invalid driver name or full profile book");
        auto info=book->current()->options;
        if (config.emblem) info.emblem=*config.emblem;
        if (config.portrait) info.portrait=*config.portrait;
        if (!book->configure(info,true)) throw std::invalid_argument("invalid driver options");
        if (const auto* snapshot=book->quick(); snapshot && !archive) {
            const auto& buf=snapshot->data;
            game=checked(session::Employment::load({buf.data(),buf.size()},inputs,fleet,assets::parking_sites(catalog)));
            if (config.fuel!=100 || (config.variant && (!game->garage() || game->garage()->owned.id!=*config.variant)))
                throw std::invalid_argument("changing a saved truck requires a purchase");
        }
    }
    if (archive) {
        const auto& buf=archive->opening();
        game=checked(session::Employment::load({buf.data(),buf.size()},inputs,fleet,assets::parking_sites(catalog)));
    } else if (!config.load.empty()) {
        const auto saved=adapters::read_file(config.load,session::company_limit);
        game=checked(session::Employment::load({saved.data(),saved.size()},inputs,fleet,assets::parking_sites(catalog)));
    } else if (!game) {
        const auto car=std::find_if(fleet.begin(),fleet.end(),[&](const Variant& v){
            return v.slot==*opts.vehicle && driveable(v) && (!config.variant || *config.variant==v.id);
        });
        if (car!=fleet.end()) game=session::Employment::start(*car,static_cast<sim::Money>(config.opening));
    }
    if (!game) throw std::invalid_argument("no playable fleet variant for truck");
    if (config.gate) {
        begin_career(source,opts,std::move(*game),goods);
        return;
    }
    shift=session::Shift::begin(std::move(*game),*opts.vehicle);
    if (!shift) throw std::invalid_argument("expected solvent owner-driver company for this vehicle");
}

void Journey::press(session::Trip& trip,const session::RoadKey& button) {
    if (!job || job->state().phase!=Phase::driving) return;
    if (!desk.press(*job,trip,button)) throw std::runtime_error("invalid service input");
    diary.command(past_ticks+job->state().tick,desk.log().back());
    if (archive) remember("road/"+session::road_name(button));
    if (desk.log().back().moved) pilot.rejoin(job->progress());
}

void Journey::itinerary(const Freight& config) {
    stops.clear();
    visited=0;
    if (leg) return;
    for (const auto& target:config.stops) {
        auto stop=session::approach(path,*sites,target.first,target.second);
        if (!stop || (!stops.empty() && stop->at<stops.back().at+48))
            throw std::invalid_argument("unreachable or unordered service stop");
        stops.push_back(*stop);
    }
}

void Journey::settle(const Freight& config,session::Trip& trip) {
    if (!job->finished()) {
        if (career && career->company().debt().bankrupt) {
            finished=true;
            career->record(*job,"debt","bankrupt");
            return;
        }
        if (visited<stops.size()) {
            const auto& stop=stops[visited];
            const auto& visit=job->stations()->visit();
            if (pilot.progress()+4>=stop.at && std::abs(trip.state().drive.speed_m_s)<.05 &&
                visit.site()==stop.site && visit.phase()==sim::ShopPhase::nearby) {
                press(trip,sim::ShopKey{sim::ShopAction::open});
                press(trip,stop.key);
                press(trip,sim::ShopKey{sim::ShopAction::pay});
                if (session::RoadDesk::ordering(*job)) press(trip,sim::ShopKey{sim::ShopAction::cancel});
                remember("visited");
                ++visited;
            }
        }
        while (next_button<config.commands.size() && config.commands[next_button].first<past_ticks+job->state().tick)
            ++next_button;
        while (next_button<config.commands.size() && config.commands[next_button].first==past_ticks+job->state().tick)
            press(trip,config.commands[next_button++].second);
        return;
    }
    if (career) { update_career(config); return; }
    if (shift && !shift->close(*job)) throw std::runtime_error("unsettled delivery, company unchanged");
    finished=!job->success() || leg==config.next.size() || !shift || !shift->ready();
}

void Run::onward() {
    if (!world || !world->job || world->finished || !world->job->success()) return;
    world->past_ticks+=world->job->state().tick;
    while (world->next_button<options.freight.commands.size() &&
           options.freight.commands[world->next_button].first<=world->past_ticks) ++world->next_button;
    world->pilot={};
    world->prepare(source,options,true);
    Passage road;
    road.world=world->frame.road;
    auto departure=session::Trip::create(session.vehicle(),std::move(road),world->path.start);
    if (!departure) throw std::runtime_error("invalid next departure");
    session=std::move(*departure);
    player.reset();
    bind();
    ++loads;
}

void Journey::save(const Options& opts) {
    if (!opts.freight.map_save.empty()) {
        const auto data=session::save_map(diary.roads(),inputs.edition);
        adapters::publish(opts.data,opts.freight.map_save,{data.data(),data.size()},session::valid_map_file,session::map_save_limit);
    }
    const auto& file=opts.freight.save;
    if (!career && (!shift || shift->receipts().empty())) return;
    if (career && career->live && job->empty_run()) {
        auto checkpoint=career->live->checkpoint(*job,book || !file.empty());
        if (checkpoint) career->ledger=std::move(checkpoint);
    }
    // Never turn a live employee invoice into a free truck on disk.
    // Racing fields and roadside pickups still require the full RHTK.
    std::optional<session::Employment> active;
    if (career && career->live && !job->finished() && !job->empty_run() &&
        career->live->individual() && (book || !file.empty())) {
        active=career->live->working_copy(*job);
        if (!active)
            throw std::runtime_error("use a career journal for this active bill");
    }
    const auto& snapshot=active ? *active : career ? *career->ledger : shift->company();
    save_clock=snapshot.now();
    if (book) {
        const auto& destination=opts.freight.profiles;
        if (book->quick_save(snapshot)!=session::StoreResult::saved) throw std::runtime_error("profile store failed");
        const auto data=book->encode();
        if (data.empty() || (book_key && delivery_io::table_key(adapters::read_file(destination,session::ProfileBook::limit))!=book_key))
            throw std::runtime_error("profile book changed");
        adapters::publish(opts.data,destination,{data.data(),data.size()},book_key ? session::ProfileBook::valid_file : nullptr,
                          session::ProfileBook::limit);
    }
    if (file.empty()) return;
    // Racing invoices are not settled by saving the company.
    const auto bytes=snapshot.save(inputs);
    if (bytes.empty()) throw std::runtime_error("company save failed");
    adapters::publish(opts.data,file,{bytes.data(),bytes.size()},session::valid_company_file,session::company_limit);
}

void Journey::show_page(unsigned number) {
    if (!job || number>(career ? 7u : 4u)) return;
    page=page==number ? 0u : number;
    if (page) opened|=1u<<(page-1);
    if (page==6 && career) change_listing(false,0);
    if (page==7 && career) career->member(fleet);
    enter(history.back());
}

std::string Journey::vehicle_name(const Variant& car) const {
    // The label is presentation only. Two colours can share the same name.
    const auto& rows=career ? career->dealers.rows : names.rows;
    for (const auto& row:rows)
        if (row.variant==car.id && row.key==car.key) return row.label;
    return car.key;
}

presentation::TruckCard Journey::card() const {
    const auto& d=*job;
    const auto* employer=(shift || career) ? &accounts() : nullptr;
    presentation::TruckInfo item;
    item.panel=session::dashboard(d,employer);
    item.truck=d.loaded().name;
    if (employer && employer->garage()) {
        const auto& vehicle=employer->garage()->owned;
        if (vehicle.slot==d.loaded().slot) {
            item.horsepower=vehicle.horsepower;
            item.truck=vehicle_name(vehicle);
        }
    }
    item.capacity=d.capacity();
    item.paid=d.finished();
    item.settlement=d.transaction_micro();
    if (d.carrying() && d.order().bill) {
        const auto& order=d.order();
        const auto& bill=*order.bill;
        item.route=(d.roadside() ? (units.english ? "ROAD" : "ПУТЬ") : order.from)+" > "+order.to;
        item.cargo=bill.product ? bill.product->label() : bill.cargo;
        if (d.state().phase==Phase::offered) {
            auto& o=item.panel.order.emplace();
            o.capacity=item.capacity;
            o.load={d.shipment().kg,d.shipment().m3};
            o.estimate_micro=o.maximum_micro=d.fee()*10000;
            o.left_ticks=d.deadline();
        }
    }
    return presentation::truck_card(item,units);
}

std::vector<std::string> Journey::lines() const {
    using std::to_string;
    const auto& d=*job;
    const auto& v=d.loaded();
    const auto& s=d.state();
    const auto money=[this](auto value){return presentation::currency(value,units.euro);};
    const auto balance=d.company_balance().value_or(d.balance_micro());
    if (career && page>=5) return career_lines(page);
    if (page==1 && !controls.empty()) return controls;
    if (page==1) return {
        "01 / CONTROLS",
        "ARROWS    DRIVE AND STEER",
        "CTRL UP   KICKDOWN     B   PARK",
        "ENTER     LOAD         BACKSPACE DROP",
        career ? "I WAREHOUSE   Y MARKET   F4 / J STAFF" : "TAB       MAP          V   CAMERA",
        career ? "F2 F3  FIRM / TRUCK  SHIFT F4 ACCOUNTS" : "F2 F3 F4  COMPANY / TRUCK / ACCOUNTS",
        "F5        CB RADIO     F6  CALL",
        "NUM - / + TUNE         0   ASK HELP",
        "1 2 RIVAL    3 4 5 6 POLICE    7 8 GANG",
        "F8 SERVICE    F9 FULL / FIX    F10 PAY",
        "F11 CONFIRM   F7 BACK          F12 SOS",
        "P PAUSE       R RESTART        H HORN"
    };
    if (page==2) {
        std::vector<std::string> rows{"02 / COMPANY",book ? book->active() : "DRIVER",v.key,
            "VEHICLE SLOT      "+to_string(v.slot)};
        if (book) {
            rows.push_back("EMBLEM            "+to_string(book->current()->options.emblem));
            rows.push_back("PORTRAIT          "+to_string(book->current()->options.portrait));
        }
        if (shift || career) {
            const auto& c=accounts();
            rows[2]=vehicle_name(c.garage()->owned);
            rows.push_back("FLEET ID          "+to_string(c.garage()->owned.id));
            rows.push_back("WINS IN A ROW     "+to_string(c.consecutive_wins()));
            auto permits=c.roster().find(1)->licences;
            permits.expire(c.now()+(d.finished() || career ? 0u : s.tick));
            rows.push_back("LICENCES          "+to_string(permits.count()));
            rows.push_back("EMPLOYEES         "+to_string(c.roster().employees(1)));
            if (career) {
                if (const auto table=c.table(fleet)) {
                    const auto points=table->total ? table->leaders.front().grams*10000/table->total : 0;
                    rows.push_back("MARKET SHARE      "+to_string(points/100)+"."+
                                   (points%100<10 ? "0" : "")+to_string(points%100)+"% / 51%");
                }
                if (c.champion()) {
                    rows.front()=c.champion()==1 ? "02 / COMPANY VICTORY" : "02 / RIVAL WON";
                    rows.push_back("CHAMPION          "+to_string(c.champion()));
                }
            }
        }
        rows.push_back("CASH              "+money(balance));
        return rows;
    }
    std::vector<std::string> rows{"04 / ACCOUNTS","START             "+money(d.opening_micro()),
        "SERVICE           "+money(d.service_spent_micro()),"RADIO             "+money(d.radio_spent_micro()),
        "POLICE AND RADAR  "+money(d.police_spent_micro()+(d.speed_checks() ? d.speed_checks()->spent() : 0)),
        "STOLEN            "+money(d.stolen_micro()),"FREIGHT           "+money(d.transaction_micro()),
        "CASH              "+money(balance)};
    for (const auto& notice:diary.pager().history()) {
        if (rows.size()==10) break;
        rows.push_back("MSG  "+notice.text);
    }
    if (shift || career) {
        const auto& history_rows=career ? career->receipts : shift->receipts();
        for (auto i=history_rows.size();i>0 && rows.size()<12;--i) {
            const auto& r=history_rows[i-1];
            rows.push_back(r.from+" > "+r.to+"    NET   "+money(r.balance-r.opening));
        }
    }
    return rows;
}

presentation::RoadReading Journey::reading() const {
    presentation::RoadReading r;
    r.cash=job->company_balance().value_or(job->balance_micro())/1000000;
    r.amount=session::RoadDesk::quote(*job)/1000000;
    if (job->finished() && diary.panel(r,*job)) return r;
    const auto& radio=job->radio();
    if (radio.mode()!=sim::RadioMode::off) {
        r.visible=true;
        r.title=static_cast<unsigned>(radio.mode())-1;
        r.value=static_cast<unsigned>(radio.count());
        if (radio.selected()) {
            r.role=static_cast<unsigned>(radio.selected()->channel);
            r.value=static_cast<unsigned>(radio.selected()->metres);
        }
        if (radio.mode()==sim::RadioMode::talking) {
            r.hint=r.role==0 ? 8u : r.role==1 ? 9u : r.role==2 ? 7u : 1u;
            if (job->pending_offer() || job->pending_help() || job->street_offer()) r.hint=6;
        }
    }
    if (!desk.log().empty() && job->state().tick-desk.log().back().tick<360) {
        const auto& last=desk.log().back();
        constexpr std::string_view labels[]={"ok","empty","lost","unavailable","refused","funds","paid",
            "moving","cancelled","unchanged","no_ground"};
        r.reply=static_cast<unsigned>(std::find(std::begin(labels),std::end(labels),last.result)-std::begin(labels));
        if (last.debit) r.amount=last.debit/1000000;
        if (std::holds_alternative<session::Rescue>(last.key)) {
            r.visible=true; r.title=9; r.role=10; r.hint=5;
            r.amount=last.quote/1000000;
        }
    }
    if (job->stations()) {
        const auto& v=job->stations()->visit();
        if (v.site() && (v.open() || !r.visible)) {
            r.visible=true;
            const bool pump=v.rate()!=0;
            r.title=pump ? 3u : 4u;
            if (v.phase()==sim::ShopPhase::order) r.title+=2;
            if (v.phase()==sim::ShopPhase::completed) { r.title=8; r.amount=v.quote()/1000000; }
            r.hint=pump ? 2u : 3u;
            r.value=pump ? v.target() : desk.option();
            r.role=pump ? 6u : (v.options()&(1u<<desk.option())) ? 7u : 8u;
            if (v.phase()==sim::ShopPhase::pumping) {
                r.title=7; r.hint=4; r.role=9; r.value=(v.remaining()+hz-1)/hz;
            }
        }
    }
    if (!r.visible && job->vehicle_use() && job->vehicle_use()->burnt()) {
        r.visible=true; r.title=22; r.hint=18; r.role=10;
    }
    if (!r.visible && overturned) {
        r.visible=true; r.title=25; r.role=10; r.hint=18;
    }
    if ((r.title==22 || r.title==25) && job->vehicle_use()) {
        if (const auto price=job->vehicle_use()->quote(sim::Help::emergency)) r.amount=price->price_micro/1000000;
    }
    if (!r.visible && job->finished() && !job->events().empty() && job->events().back().name=="submerged") {
        r.visible=true; r.title=33; r.hint=16; r.role=16;
        r.amount=-job->transaction_micro()/1000000;
    }
    if (!r.visible && job->race()) {
        const auto& race=*job->race();
        if (race.patrols().restricted() || (race.access().notice() && !job->entry_permit())) {
            r.visible=true;
            r.title=race.patrols().restricted() ? 32u : 31u;
            r.hint=23; r.role=0;
            r.value=race.pursuit().hits;
        }
    }
    if (!r.visible && job->race() && job->race()->stream()) {
        const auto& flow_state=*job->race()->stream();
        const auto& street=flow_state.street();
        const auto& chase=flow_state.pursuit();
        for (auto i=job->events().rbegin();i!=job->events().rend() && job->state().tick-i->tick<3*hz;++i) {
            if (i->name=="seized" || i->name=="robbed") {
                const bool seized=presentation::cargo_notice(i->name)=="LOAD_SEIZED";
                r.visible=true; r.title=seized ? 21u : 23u;
                r.role=seized ? 0u : 1u; r.hint=5;
                break;
            }
        }
        const auto gun=chase.under_fire(flow_state.elapsed(),flow_state.patrols(),street);
        if (!r.visible && gun!=sim::Gun::none) {
            const bool gang=gun==sim::Gun::gang;
            r.visible=true; r.title=19; r.role=gang ? 19u : 0u;
            r.hint=gang ? 19u : 17u; r.value=chase.hits;
            r.amount=(gang ? street.demand : flow_state.law().pending().amount())/1000000;
        }
        if (!r.visible && flow_state.patrols().warning) {
            r.visible=true; r.title=chase.air.sight ? 20u : 24u; r.hint=17; r.role=0;
            r.amount=flow_state.law().pending().amount()/1000000; r.value=flow_state.patrols().warning;
        }
        if (!r.visible && street.challenger) {
            r.visible=true; r.title=18; r.role=19; r.hint=19;
            r.amount=street.demand/1000000;
            const auto dt=flow_state.elapsed()-street.since;
            if (dt<street.grace) r.value=(street.grace-dt+hz-1)/hz;
        }
    }
    if (!r.visible && diary.panel(r,*job)) return r;
    if (!r.visible && job->navigating() && job->state().phase==Phase::driving) {
        r.visible=true;
        r.title=12; r.hint=12;
        if (auto g=job->guidance()) {
            const auto& p=job->state().cab;
            const auto a=std::remainder(std::atan2(g->next[1]-p.y,g->next[0]-p.x)-p.yaw,6.283185307179586);
            r.title=11; r.hint=11;
            r.role=std::abs(a)>2.6 ? 15u : a>.3 ? 12u : a<-.3 ? 13u : 14u;
            r.value=static_cast<unsigned>(std::max<std::int64_t>(0,g->remaining_mm+99999)/100000);
        }
    }
    if (career && !r.visible && job->train() && !job->empty_run() && job->train()->attached()) {
        r.visible=true; r.title=27; r.hint=22; r.role=11; r.value=static_cast<unsigned>(std::stoul(job->order().to)/100);
        r.amount=job->fee()/100;
    }
    if (career && !r.visible && job->train() && !job->train()->attached()) {
        r.visible=true; r.title=30; r.hint=21; r.role=18; r.value=job->train()->trailer().slot;
    }
    if (career && !r.visible && job->empty_run()) {
        r.visible=true;
        r.title=13; r.role=16; r.hint=13;
        const auto* site=sim::depot_at(career->depots,job->position());
        if (accounts().debt().bankrupt) {
            r.title=17; r.hint=16;
        } else if (site && site->action==17 && site->code%100) {
            r.title=14; r.hint=14; r.role=17; r.value=site->code%100;
            const auto card=career->board().preview(career->depots,job->loaded(),site->code);
            if (card) {
                r.amount=std::llround(card->terms.lot.rate);
                if (card->post.goods.fuel) { r.role=11; r.value=pump_number(card->post.target); }
            }
        } else if (const auto* crate=career->yard->near(job->position(),false,sim::Roadside::cargo_range)) {
            r.title=26; r.hint=20; r.role=11; r.value=crate->target;
        } else if (job->train()) {
            r.title=27; r.hint=22; r.role=18; r.value=job->train()->trailer().slot;
        } else if (const auto* trailer=career->yard->near(job->position(),true,sim::HitchLimits::range)) {
            r.title=trailer->cargo() ? 28u : 29u; r.role=trailer->cargo() ? 11u : 18u;
            r.value=trailer->cargo() ? trailer->target : trailer->model; r.hint=21;
        } else if (const auto* stand=accounts().market()->nearest(job->position(),accounts().now())) {
            r.title=stand->hire_until ? 16u : 15u;
            r.hint=15; r.role=18; r.value=stand->variant;
            const auto& vehicle=fleet.at(stand->variant);
            if (stand->hire_until) {
                if (auto t=accounts().table(fleet))
                    r.amount=vehicle.price+t->advance(vehicle).value_or(0)/1000000;
            } else {
                const auto title=stand->ordered && accounts().collection() ?
                    accounts().collection()->title : sim::Title::at(stand->site.kind);
                r.amount=sim::appraise(vehicle,title).total()/1000000;
            }
        }
    }
    if (!career && job->success() && !finished) {
        r.visible=true; r.title=10; r.hint=10; r.role=11; r.value=static_cast<unsigned>(leg)+2;
    }
    return r;
}

void Journey::report_shift(std::ostream& out) const {
    const auto& d=*job;
    const auto state=d.vehicle_use()->condition();
    const auto* street=d.race()->stream() ? &d.race()->stream()->street() : nullptr;
    out << ",\"road\":{\"pages\":" << opened << ",\"samples\":" << samples
        << ",\"occupancy\":[" << sample_total[0] << "," << sample_total[1] << "," << sample_total[2] << "," << sample_total[3] << "]"
        << ",\"truce_until\":" << (street ? street->truce_until : 0) << ",\"demands\":" << (street ? street->demands : 0)
        << ",\"service_micro\":" << d.service_spent_micro()
        << ",\"radio_micro\":" << d.radio_spent_micro() << ",\"police_micro\":" << d.police_spent_micro()
        << ",\"stolen_micro\":" << d.stolen_micro()
        << ",\"camera_micro\":" << (d.speed_checks() ? d.speed_checks()->spent() : 0)
        << ",\"cameras\":" << (d.speed_checks() ? d.speed_checks()->cameras().size() : 0)
        << ",\"slots\":" << d.race()->flow().size() << ",\"traffic\":" << traffic.size()
        << ",\"visible_peak\":" << peak_flow << ",\"calls\":" << d.calls().size()
        << ",\"radio\":" << static_cast<unsigned>(d.radio().mode()) << ",\"signals\":" << d.radio().count()
        << ",\"peer\":" << (d.radio().selected() ? d.radio().selected()->id : 0)
        << ",\"navigator\":" << int(d.navigating()) << ",\"gps_mm\":" << (d.guidance() ? d.guidance()->remaining_mm : -1)
        << ",\"stops\":" << visited << ",\"odometer_mm\":" << state.odometer_mm << ",\"equipment\":" << state.equipment.buttons()
        << ",\"fuel_ppb\":" << state.fuel_ppb << ",\"initial_ppb\":" << d.initial_condition()->fuel_ppb
        << ",\"initial_mm\":" << d.initial_condition()->odometer_mm
        << ",\"commands\":[";
    bool first=true;
    for (const auto& event:desk.log()) {
        out << (first ? "" : ",") << "{\"tick\":" << event.tick
            << ",\"key\":" << std::quoted(session::road_name(event.key))
            << ",\"result\":" << std::quoted(std::string(event.result)) << ",\"peer\":" << event.peer
            << ",\"quote\":" << event.quote << ",\"debit\":" << event.debit << ",\"tow\":" << int(event.moved) << "}";
        first=false;
    }
    out << "]";
    {
        const auto& race=*d.race();
        const auto& zone=race.access();
        out << ",\"access\":{\"permit\":" << int(d.entry_permit())
            << ",\"markers\":[" << zone.earlier() << "," << zone.previous() << "," << zone.current() << "]"
            << ",\"since\":" << zone.since() << ",\"changes\":" << zone.changes()
            << ",\"warnings\":" << zone.warnings() << ",\"admitted\":" << zone.admitted()
            << ",\"violations\":" << zone.violations() << ",\"cleared\":" << zone.cleared()
            << ",\"disabled\":" << zone.disabled() << ",\"active\":" << int(race.patrols().restricted())
            << ",\"message\":" << (zone.notice() && !d.entry_permit() ? sim::Access::message : 0)
            << ",\"panel\":" << reading().title << "}";
        delivery_io::pursuit(out,race);
        if (race.pursuit().air.sorties || race.pursuit().fired || race.pursuit().cut_ins) {
            const auto& m=helicopter.model;
            out << ",\"air_triangles\":" << m.triangles << ",\"rotors\":"
                << int(m.mounted[VisualModel::lower_rotor])+int(m.mounted[VisualModel::upper_rotor])
                << ",\"cab_ppb\":" << state.damage_ppb[sim::VehicleUse::cab_job]
                << ",\"fire\":" << static_cast<unsigned>(state.fire) << ",\"notice\":" << reading().title;
        }
    }
    if (const auto& stations=d.stations()) {
        const auto& v=stations->visit();
        out << ",\"stations\":" << stations->data().sites.size() << ",\"receipts\":" << v.receipts()
            << ",\"site\":" << (v.site() ? static_cast<int>(*v.site()) : -1)
            << ",\"phase\":" << static_cast<unsigned>(v.phase()) << ",\"due\":" << v.quote()
            << ",\"dispensed_ml\":" << std::llround(v.dispensed()*1000) << ",\"remaining\":" << v.remaining();
    }
    out << "}";
    if (career) report_career(out);
    if (!shift && !career) return;
    if (book) {
        out << ",\"profile_driver\":{\"name\":";
        delivery_io::string_value(out,book->active());
        out << ",\"portrait\":" << book->current()->options.portrait << ",\"emblem\":" << book->current()->options.emblem
            << ",\"count\":" << book->profiles().size() << "}";
    }
    const auto& company=accounts();
    out << ",\"company\":{\"cash\":" << (career ? job->company_balance().value_or(job->balance_micro()) : shift->cash()) << ",\"clock\":" << company.now()
        << ",\"slot\":" << company.garage()->owned.slot << ",\"variant\":" << company.garage()->owned.id
        << ",\"wins\":" << company.consecutive_wins()
        << ",\"licences\":" << company.roster().find(session::Employment::player)->licences.count()
        << ",\"leg\":" << leg+1 << ",\"receipts\":[";
    first=true;
    for (const auto& r:career ? career->receipts : shift->receipts()) {
        out << (first ? "" : ",") << "{\"from\":" << std::quoted(r.from) << ",\"to\":" << std::quoted(r.to)
            << ",\"result\":" << std::quoted(r.reason) << ",\"ticks\":" << r.ticks << ",\"place\":" << r.place
            << ",\"opening\":" << r.opening << ",\"freight\":" << r.freight << ",\"expenses\":" << r.expenses
            << ",\"balance\":" << r.balance << ",\"fuel_ppb\":" << r.truck.fuel_ppb
            << ",\"odometer_mm\":" << r.truck.odometer_mm << "}";
        first=false;
    }
    out << "]}";
}
} // namespace trip
