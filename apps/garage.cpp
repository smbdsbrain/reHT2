#include "delivery_io.hpp"
#include "depot.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/dealers.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/oil.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/formats/supply.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/assets/station.hpp>
#include <cmath>
#include <iomanip>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/radio.hpp>

#include <filesystem>
#include <iostream>
#include <set>

namespace delivery_io {
using namespace reht2;
namespace {
namespace fs=std::filesystem;
using session::Employment;
using sim::Deal;
using sim::DealStatus;

struct Options {
    fs::path data,goods,vehicles,load,save,vd,prices;
    std::optional<std::uint32_t> order;
    bool mafia=false,drop_load=false;
    std::optional<std::uint32_t> owned;
    std::optional<sim::Money> opening;
    std::optional<sim::DealRequest> request;
    std::optional<std::uint32_t> seed,trace,economy;
    std::optional<std::uint64_t> wait;
    std::optional<model::Location> near,observe;
    std::optional<std::pair<sim::DriverId,unsigned>> dispatch,send;
    std::optional<sim::DriverId> swap;
    std::optional<unsigned> collect,drive;
    session::CabInput input;
    fs::path supply;
    bool buy=false,call=false,firm=false;
    std::optional<sim::DriverId> dismiss;
    std::optional<sim::Money> hire;
    std::string keys;
};

Options options(const std::vector<std::string>& args) {
    Options o;
    std::set<std::string> seen;
    for (std::size_t i=1;i<args.size();++i) {
        const auto& key=args[i];
        if (!seen.insert(key).second) throw std::invalid_argument("duplicate_option");
        const auto value=[&]() -> const std::string& {
            if (++i==args.size() || args[i].empty()) throw std::invalid_argument("missing_option_value");
            return args[i];
        };
        if (key=="--garage") o.vd=fs::u8path(value());
        else if (key=="--data") o.data=fs::u8path(value());
        else if (key=="--goods") o.goods=fs::u8path(value());
        else if (key=="--vehicles") o.vehicles=fs::u8path(value());
        else if (key=="--company-load") o.load=fs::u8path(value());
        else if (key=="--company-save") o.save=fs::u8path(value());
        else if (key=="--opening-micro") o.opening=number<sim::Money>(value());
        else if (key=="--owned") o.owned=number(value());
        else if (key=="--populate") o.seed=number(value());
        else if (key=="--market-trace") o.trace=number(value());
        else if (key=="--firm") o.firm=true;
        else if (key=="--economy") o.economy=number(value());
        else if (key=="--wait-ticks") o.wait=number<std::uint64_t>(value());
        else if (key=="--supply") o.supply=fs::u8path(value());
        else if (key=="--exchange") o.swap=number(value());
        else if (key=="--collect-load") o.collect=number(value());
        else if (key=="--send") {
            const auto id=number(value());
            o.send.emplace(id,number(value()));
        } else if (key=="--drive") {
            o.drive=number(value());
            const auto& gear=value();
            if (gear=="D") o.input.pedals.selector=model::Selector::drive;
            else if (gear=="R") o.input.pedals.selector=model::Selector::reverse;
            else if (gear!="N") throw std::invalid_argument("invalid_selector");
            o.input.pedals.throttle=number(value());
            o.input.pedals.brake=number(value());
            const auto& wheel=value();
            if (wheel=="L") o.input.wheel=model::Turn::left;
            else if (wheel=="R") o.input.wheel=model::Turn::right;
            else if (wheel!="C") throw std::invalid_argument("invalid_steering");
        }
        else if (key=="--dispatch") {
            const auto id=number(value());
            o.dispatch.emplace(id,number(value()));
        }
        else if (key=="--dismiss") o.dismiss=number(value());
        else if (key=="--call-dealer" || key=="--call-mafia") {
            if (o.call) throw std::invalid_argument("duplicate_channel");
            o.call=true;
            o.mafia=key=="--call-mafia";
        } else if (key=="--order-car") {
            if (o.order) throw std::invalid_argument("duplicate_order");
            o.order=number(value());
        } else if (key=="--shop-table") o.prices=fs::u8path(value());
        else if (key=="--accept-loss") o.drop_load=true;
        else if (key=="--buy-here") o.buy=true;
        else if (key=="--hire-here") {
            const auto& amount=value();
            if (amount=="auto") o.hire=0;
            else {
                o.hire=number<sim::Money>(amount);
                if (*o.hire<=0) throw std::invalid_argument("invalid_fee");
            }
        } else if (key=="--near" || key=="--observe") {
            auto& position=key=="--near" ? o.near : o.observe;
            position.emplace();
            for (auto& x:*position) {
                x=number<double>(value());
                if (!std::isfinite(x) || std::abs(x)>1e6) throw std::invalid_argument("invalid_position");
            }
        }
        else if (key=="--browse") o.keys=value();
        else if (key=="--trade" || key=="--reserve" || key=="--collect") {
            if (o.request) throw std::invalid_argument("multiple_deals");
            if (key=="--collect") o.request=sim::DealRequest{Deal::collect};
            else {
                const auto variant=number(value());
                if (key=="--trade") o.request=sim::DealRequest{Deal::trade,variant};
                else o.request=sim::DealRequest{Deal::reserve,variant,number<sim::Money>(value())};
            }
        } else throw std::invalid_argument("unknown_option");
    }
    if (o.data.empty() || o.goods.empty() || o.vehicles.empty() || o.vd.empty() ||
        (o.dismiss && (o.load.empty() || o.near || o.seed || o.request || !o.keys.empty())) ||
        ((o.firm || o.economy || o.wait) && o.trace) ||
        ((o.observe || o.dispatch || o.send) && !o.wait) ||
        (!o.supply.empty() && !o.wait && !o.collect) || ((o.dispatch || o.send || o.collect) && o.supply.empty()) ||
        ((o.send || o.swap || o.drive || o.collect) &&
            (o.trace || o.near || o.request || o.dismiss || !o.keys.empty() || o.seed)) ||
        (o.wait && (o.near || o.request || o.dismiss || !o.keys.empty())) ||
        (o.trace ? (!o.load.empty() || !o.save.empty() || o.owned || o.opening || o.seed ||
                    o.near || o.request || !o.keys.empty()) :
                   (o.load.empty() ? (!o.owned || !o.opening) : (o.owned || o.opening))) ||
        (o.order && (!o.call || o.request || !o.keys.empty())) || (o.mafia && o.request) ||
        (o.drop_load && !o.buy) ||
        ((o.buy || o.hire) && (!o.near || (o.hire && o.buy))) ||
        (o.call && (!o.near || o.buy || o.hire || (o.request && o.request->action!=Deal::reserve))) ||
        (!o.call && o.near && (o.request || !o.keys.empty())) ||
        (o.request && !o.keys.empty()) || o.keys.size()>4096 ||
        o.keys.find_first_not_of("NP+-")!=std::string::npos)
        throw std::invalid_argument("incompatible_options");
    return o;
}

void card(const model::Variant& v) {
    std::cout << "{\"id\":" << v.id << ",\"slot\":" << v.slot << ",\"color\":" << v.color
              << ",\"price\":" << v.price << ",\"hp\":" << v.horsepower
              << ",\"capacity_kg\":" << (v.kind==model::VehicleKind::tractor ? 0.0 : v.capacity.kg)
              << '}';
}

void print_firm(const Employment& game,const assets::Variants& fleet,sim::DriverId event,bool failed) {
    const auto& accounts=game.roster();
    const auto* player=accounts.find(Employment::player);
    const auto table=game.table(fleet);
    std::cout << ",\"firm\":{\"champion\":" << game.champion()
              << ",\"event\":" << (event || failed ? 12 : 0) << ",\"logo\":" << player->logo
              << ",\"cash_micro\":" << player->cash << ",\"licences\":" << player->licences.count();
    contact_fields(std::cout,game.contacts());
    if (table) {
        std::cout << ",\"total_g\":" << table->total << ",\"leaders\":[";
        bool comma=false;
        for (const auto& f:table->leaders) {
            std::cout << (comma ? ",[" : "[") << f.id << ',' << f.logo << ',' << f.vehicles << ','
                      << f.grams << ',' << std::llround(table->share(f.id)*1e9) << ']';
            comma=true;
        }
        std::cout << ']';
    }
    std::cout << ",\"staff\":[";
    bool comma=false;
    for (const auto& pair:accounts.accounts()) {
        const auto& a=pair.second;
        if (a.employer!=Employment::player) continue;
        std::cout << (comma ? ",{" : "{") << "\"driver\":" << pair.first
                  << ",\"variant\":" << a.terms.vehicle.id << ",\"slot\":" << a.terms.vehicle.slot
                  << ",\"advance_micro\":" << a.terms.fee << ",\"remaining_mm\":"
                  << sim::Companies::period_mm-a.used_mm << ",\"asset_micro\":" << *a.terms.cost()-a.terms.fee
                  << ",\"cash_micro\":" << a.cash << '}';
        comma=true;
    }
    std::cout << "],\"map\":[";
    comma=false;
    for (const auto& m:game.markers(fleet)) {
        std::cout << (comma ? ",{" : "{") << "\"driver\":" << m.driver << ",\"carrier\":" << m.carrier
                  << ",\"variant\":" << m.variant << ",\"logo\":" << m.logo
                  << ",\"controlled\":" << (m.controlled ? "true":"false") << ",\"speed_mm_s\":" << std::llround(m.speed*1000);
        if (const auto* rear=game.coupled(m.carrier,m.variant))
            std::cout << ",\"trailer\":" << rear->id << ",\"trailer_slot\":" << rear->slot;
        if (m.pose) {
            const auto& p=*m.pose;
            std::cout << ",\"xyz_mm\":[" << std::llround(p.x*1000) << ',' << std::llround(p.y*1000)
                      << ',' << std::llround(p.z*1000) << "],\"yaw_urad\":" << std::llround(p.yaw*1e6)
                      << ",\"wheel_urad\":" << std::llround(p.wheel*1e6);
        }
        if (m.cargo) std::cout << ",\"cargo\":" << *m.cargo << ",\"due\":" << m.due;
        std::cout << '}';
        comma=true;
    }
    if (game.control()) {
        const auto& control=*game.control();
        std::cout << "],\"cab\":{\"gear\":" << control.human.gear;
        if (const auto& h=control.order)
            std::cout << ",\"code\":" << h->code << ",\"target\":" << h->target
                      << ",\"ticket\":" << h->ticket << ",\"progress\":" << h->progress
                      << ",\"travel\":" << h->travel << ",\"integrity_ppb\":" << std::llround(h->integrity*1.e9)
                      << ",\"rate_micro\":" << std::llround(h->rate*1.e6)
                      << ",\"quantity_micro\":" << std::llround(h->quantity*1.e6);
        if (game.condition()) std::cout << ",\"fuel_ppb\":" << game.condition()->fuel_ppb
                                        << ",\"odometer_mm\":" << game.condition()->odometer_mm;
        std::cout << '}';
    } else std::cout << ']';
    std::cout << ",\"bankrupt\":" << game.debt().bankrupt << ",\"debt_due\":[";
    comma=false;
    for (auto tick:game.debt().checks) {
        std::cout << (comma ? "," : "") << tick;
        comma=true;
    }
    std::cout << "],\"payroll\":[";
    comma=false;
    if (table) for (const auto& pair:accounts.accounts()) {
        const auto& a=pair.second;
        if (!a.terms.indexed || a.employer!=Employment::player) continue;
        const auto rate=table->advance(a.terms.vehicle);
        if (!rate) continue;
        std::cout << (comma ? ",[" : "[") << pair.first << ',' << *rate << ',' << a.credit << ','
                  << a.credit/static_cast<std::uint64_t>(*rate) << ']';
        comma=true;
    }
    std::cout << ']';
    if (const auto& rivals=game.competition()) {
        std::cout << ",\"next_hire\":" << rivals->next << ",\"rivals\":[";
        comma=false;
        for (const auto& pair:rivals->firms.accounts()) {
            const auto& a=pair.second;
            std::cout << (comma ? ",[" : "[") << pair.first << ',' << a.terms.vehicle.id << ','
                      << a.employer << ',' << a.logo << ',' << a.cash << ',' << a.licences.count() << ','
                      << (rivals->wins.count(pair.first) ? rivals->wins.at(pair.first) : 0) << ']';
            comma=true;
        }
        std::cout << ']';
        if (game.supply()) std::cout << ",\"supply\":" << game.supply();
        std::cout << ",\"haulers\":[";
        comma=false;
        for (const auto& pair:game.haulers()) {
            const auto& h=pair.second;
            std::cout << (comma ? ",{" : "{") << "\"driver\":" << pair.first << ",\"town\":" << h.town
                      << ",\"delivered\":" << h.delivered << ",\"expired\":" << h.expired << ",\"ready\":" << h.ready;
            if (const auto& r=h.run) {
                std::cout << ",\"code\":" << r->code << ",\"target\":" << r->target << ",\"cargo\":" << r->cargo
                          << ",\"ticket\":" << r->ticket << ",\"quantity\":" << r->quantity << ",\"rate\":" << r->rate
                          << ",\"quantity_micro\":" << std::llround(r->quantity*1.e6) << ",\"rate_micro\":" << std::llround(r->rate*1.e6)
                          << ",\"integrity_ppb\":" << std::llround(r->integrity*1.e9)
                          << ",\"integrity\":" << r->integrity << ",\"due\":" << r->due
                          << ",\"arrival_mm\":" << r->arrival_mm << ",\"progress\":" << r->progress
                          << ",\"travel\":" << r->travel << ",\"local\":" << (r->motion.local() ? "true":"false")
                          << ",\"entries\":" << r->motion.entries << ",\"exits\":" << r->motion.exits
                          << ",\"position\":[" << r->cab.x << ',' << r->cab.y << ',' << r->cab.z << ']';
            }
            std::cout << '}';
            comma=true;
        }
        std::cout << ']';
    }
    std::cout << '}';
}

void print_sites(const sim::Market& market,std::uint64_t clock,bool details) {
    std::cout << '[';
    bool comma=false;
    for (const auto& s:market.stands()) {
        if (comma) std::cout << ',';
        comma=true;
        const auto role=s.ordered ? "reserved" : s.hire_until ? (s.available(clock) ? "hire" : "expired") : "sale";
        std::cout << '[' << s.site.node << ',' << s.variant << ",\"" << role << '"';
        if (details) {
            for (const auto x:s.site.position) std::cout << ',' << std::setprecision(17) << x;
            std::cout << ',' << s.hire_until;
        }
        std::cout << ']';
    }
    std::cout << ']';
}

// Text protocol for controlled runs. Only initial node IDs, variants, deadlines,
// subsequent clocks and player positions are inputs, never the positions of sellers.
int market_trace(const model::ParkingSites& sites,const assets::Variants& fleet,std::uint32_t seed) {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_market_trace");
        return s;
    };
    const auto count=number(token());
    if (!count || count>sim::Market::limit) throw std::invalid_argument("invalid_market_count");
    std::vector<sim::Placement> rows;
    for (std::uint32_t i=0;i<count;++i)
        rows.push_back({number(token()),number(token()),number<std::uint64_t>(token())});
    auto m=sim::Market::place(sites,fleet,seed,rows);
    if (!m) throw std::invalid_argument("invalid_market_placement");
    const auto samples=number(token());
    if (!samples || samples>512) throw std::invalid_argument("invalid_market_samples");
    struct Sample { std::uint64_t clock,local; model::Location position; };
    std::vector<Sample> frames;
    for (std::uint32_t i=0;i<samples;++i) {
        Sample frame{number<std::uint64_t>(token()),number<std::uint64_t>(token()),{}};
        if (frame.local>frame.clock || (i && frame.clock<=frames.back().clock))
            throw std::invalid_argument("invalid_market_clock");
        for (auto& x:frame.position) {
            x=number<double>(token());
            if (!std::isfinite(x) || std::abs(x)>1e6) throw std::invalid_argument("invalid_market_position");
        }
        frames.push_back(frame);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_market_tail");
    std::cout << "{\"profile\":\"market-v1\",\"sites\":" << sites.size() << ",\"initial\":";
    print_sites(*m,frames.front().clock,true);
    std::cout << ",\"samples\":[";
    bool comma=false;
    for (const auto& frame:frames) {
        m->visit(frame.local,frame.position);
        if (comma) std::cout << ',';
        comma=true;
        print_sites(*m,frame.clock,false);
    }
    std::cout << "]}\n";
    return std::cout ? 0 : 1;
}

const char* status_name(DealStatus status) {
    switch (status) {
        case DealStatus::bought: return "bought";
        case DealStatus::reserved: return "reserved";
        case DealStatus::declined: return "declined";
        case DealStatus::unavailable: return "unavailable";
        case DealStatus::pending: return "pending";
        case DealStatus::missing: return "missing";
        case DealStatus::funds: return "funds";
        case DealStatus::overflow: return "overflow";
        case DealStatus::scammed: return "scammed";
    }
    throw std::runtime_error("unknown_status");
}
} // namespace

int garage_command(const std::vector<std::string>& args) {
    const auto opts=options(args);
    const auto source=checked(adapters::open_directory(opts.data));
    const auto data=checked(assets::load_catalog(*source));
    const auto vehicles=adapters::read_file(opts.vehicles,formats::variants_limit);
    const auto fleet=checked(assets::load_variants(opts.vehicles.u8string(),
                                                  {vehicles.data(),vehicles.size()},data));
    const auto goods=adapters::read_file(opts.goods,formats::goods_limit);
    const auto products=checked(assets::load_goods(opts.goods.u8string(),{goods.data(),goods.size()}));
    const auto vd=adapters::read_file(opts.vd,formats::dealers_limit);
    const auto catalog=checked(assets::load_dealers(opts.vd.u8string(),{vd.data(),vd.size()},fleet));
    const session::CompanyInputs inputs{data.dataset_id,checked(assets::edition_key(*source)),
                                        table_key(vehicles),table_key(goods)};
    const auto sites=assets::parking_sites(data);
    if (opts.trace) return market_trace(sites,fleet,*opts.trace);
    std::optional<Employment> game;
    if (opts.owned) {
        if (*opts.owned>=fleet.size()) throw std::invalid_argument("unknown_variant");
        game=Employment::start(fleet[*opts.owned],*opts.opening);
        if (!game) throw std::invalid_argument("invalid_owner_vehicle");
    } else {
        const auto file=adapters::read_file(opts.load,session::company_limit);
        game=checked(Employment::load({file.data(),file.size()},inputs,fleet,sites));
        if (!game->garage() && ((!opts.firm && !opts.dismiss) || opts.request || opts.seed || opts.near ||
                                !opts.keys.empty())) throw std::invalid_argument("missing_garage");
    }
    const auto bankrupt=game->debt().bankrupt;
    if (bankrupt && (opts.wait || opts.dismiss || opts.near || opts.request || opts.economy || opts.seed))
        throw std::invalid_argument("bankrupt");
    if ((opts.economy || ((opts.swap || opts.send || opts.collect) && !game->competition())) &&
        !game->open_competition(fleet,opts.economy.value_or(42)))
        throw std::invalid_argument("invalid_competition");
    if (opts.dispatch && !game->dispatch(opts.dispatch->first,opts.dispatch->second,fleet,opts.economy.value_or(42)))
        throw std::invalid_argument("invalid_dispatch");
    const auto initial=game->roster().find(Employment::player)->cash;
    const auto prior=game->garage() ? game->garage()->owned.id : 0u;
    if (opts.send && !game->send(opts.send->first,opts.send->second,fleet,opts.economy.value_or(42)))
        throw std::invalid_argument("invalid_employee");
    if (opts.wait || opts.collect) {
        const auto* observer=opts.observe ? &*opts.observe : nullptr;
        std::optional<model::DepotMap> map;
        std::optional<sim::FreightDesk> desk;
        if (!opts.supply.empty()) {
            auto bytes=adapters::read_file(opts.supply,formats::supply_limit);
            auto table=checked(formats::supply_table(opts.supply.u8string(),{bytes.data(),bytes.size()}));
            if (table.catalogue!=inputs.goods || table.count!=products.size())
                throw std::invalid_argument("foreign_depot_supply");
            auto board=sim::DepotBoard::create(products,std::move(table.stock),game->population_seed(42),0,table_key(bytes));
            if (!board) throw std::invalid_argument("invalid_depot_supply");
            map=game->populated() ? checked(assets::oil_map(*source,data)) : checked(assets::depot_map(*source,data));
            desk.emplace(freight_desk(std::move(*board),*map,data,inputs.edition));
        }
        if (opts.wait && !game->wait(*opts.wait,fleet,desk ? &*desk : nullptr,observer))
            throw std::invalid_argument("invalid_wait");
        if (opts.collect && !game->collect(*opts.collect,*desk)) throw std::invalid_argument("invalid_pickup");
    }
    if (opts.swap && !game->exchange(*opts.swap,fleet)) throw std::invalid_argument("invalid_exchange");
    if (opts.drive) {
        std::optional<std::vector<model::WheelRig>> rigs;
        if (game->populated()) rigs=checked(assets::wheel_rigs(*source,data));
        if (!game->drive(opts.input,*opts.drive,fleet,data.vehicles,products,rigs ? &*rigs : nullptr))
            throw std::invalid_argument("invalid_control");
    }
    if (opts.seed && !game->populate(sites,fleet,*opts.seed))
        throw std::invalid_argument("cannot_populate_market");
    if (opts.near && !game->market()) throw std::invalid_argument("missing_market");
    const auto before=opts.drive || opts.swap || opts.collect ? initial : game->roster().find(Employment::player)->cash;
    const auto& garage=game->garage();
    const auto old=prior;
    std::optional<model::ShopTable> prices;
    const auto price_path=opts.prices.empty() ? opts.vd.parent_path()/"restable.txt" : opts.prices;
    if (!opts.prices.empty() || (game->condition() && game->condition()->equipment.buttons() &&
        fs::is_regular_file(price_path))) {
        const auto bytes=adapters::read_file(price_path,formats::shop_limit);
        prices=assets::shop_table(checked(formats::parse_shop(price_path.u8string(),{bytes.data(),bytes.size()})));
    }
    const auto* table=prices ? &*prices : nullptr;
    const auto old_value=game->valuation(table);
    std::optional<sim::CarOffer> dispatch;
    std::optional<sim::Valuation> asking;
    const char* status=game->debt().bankrupt ? "bankrupt" : opts.wait ? "waited" : opts.firm || opts.economy ? "firm" : "browsing";
    if (!game->debt().bankrupt) {
        if (opts.collect) status="collected";
        if (opts.swap) status="exchanged";
        if (opts.drive) status=game->control()->order ? "driving" : "ended";
    }
    if (opts.dismiss) {
        switch (game->dismiss(*opts.dismiss).status) {
            case sim::ReleaseStatus::released: status="dismissed"; break;
            case sim::ReleaseStatus::overflow: status="overflow"; break;
            default: status="not_employee"; break;
        }
    }
    std::optional<sim::Money> quote;
    if (!opts.call && opts.request) status=status_name(game->deal(catalog,fleet,*opts.request,table));
    std::optional<sim::Stand> focus;
    bool hired=false;
    std::optional<sim::Signal> dealer;
    if (opts.call) {
        sim::Radio radio;
        sim::Radio::Peers peers;
        session::radio_peers(peers,nullptr,&*game->market(),game->now());
        const auto reply=session::call_dealer(radio,*opts.near,peers,
            opts.mafia ? sim::Channel::mafia : sim::Channel::dealer);
        if (reply==sim::Reception::ok) {
            dealer=radio.selected();
            if (opts.request)
                status=status_name(session::radio_order(*game,radio,*opts.near,catalog,fleet,*opts.request));
            else {
                const auto desk=session::sales_desk(radio,*opts.near,peers);
                if (desk) dispatch=sim::catalogue(*game->market(),*desk,catalog,fleet);
                if (!dispatch) status="unavailable";
                else if (opts.order) status=status_name(game->order_vehicle(*desk,*opts.order,catalog,fleet));
            }
        } else status=reply==sim::Reception::empty ? "empty" : "unavailable";
    } else if (opts.near) {
        const auto* s=game->approach(*opts.near);
        if (s) {
            focus=*s;
            if (!s->hire_until) {
                const auto title=s->ordered ? game->collection()->title : sim::Title::at(s->site.kind);
                asking=sim::appraise(fleet.at(s->variant),title);
            }
            if (s->hire_until) {
                const auto t=game->table(fleet);
                if (t) quote=t->advance(fleet.at(s->variant));
            }
        }
        if (opts.buy) status=status_name(game->buy_here(*opts.near,catalog,fleet,table,opts.drop_load));
        else if (opts.hire) {
            const auto outcome=game->hire_here(*opts.near,fleet,*opts.hire ? *opts.hire : quote.value_or(0),!*opts.hire);
            status=hire_status(outcome);
            hired=outcome==sim::HireStatus::hired;
        }
        else status=!s ? "outside" : s->hire_until ? "candidate" : "seller";
    }
    const auto winner=game->update_standings(fleet);
    const auto* owner=game->roster().find(Employment::player);
    if (!opts.save.empty()) {
        const auto file=game->save(inputs);
        if (file.empty()) throw std::runtime_error("company_save_too_large");
        adapters::publish(opts.data,opts.save,{file.data(),file.size()},session::valid_company_file,
                          session::company_limit);
    }
    std::cout << "{\"profile\":\"dealer-v1\",\"status\":\"" << status << "\",\"tick\":" << game->now()
              << ",\"opening_micro\":" << before << ",\"balance_micro\":" << owner->cash
              << ",\"transaction_micro\":" << owner->cash-before << ",\"previous\":" << old
              << ",\"models\":" << catalog.models.size() << ",\"owned\":";
    if (garage) card(garage->owned);
    else std::cout << "null";
    std::cout << ",\"fee_micro\":" << (garage ? garage->paid_fee : 0) << ",\"reserved\":";
    if (garage && garage->reserved) card(*garage->reserved);
    else std::cout << "null";
    if (quote) std::cout << ",\"advance_micro\":" << *quote;
    if (opts.firm || opts.dismiss || opts.economy || opts.wait || opts.swap || opts.collect || opts.drive || winner)
        print_firm(*game,fleet,winner,!bankrupt && game->debt().bankrupt);
    if (const auto* rear=game->player_trailer())
        std::cout << ",\"trailer\":" << rear->id << ",\"joint_urad\":" << std::llround(game->articulation()*1.e6);
    if (game->market()) {
        std::cout << ",\"market\":";
        print_sites(*game->market(),game->now(),true);
        std::cout << ",\"employees\":" << game->roster().employees(Employment::player)
                  << ",\"licences\":" << owner->licences.count();
        if (hired)
            std::cout << ",\"last_driver\":" << game->roster().accounts().rbegin()->first;
    }
    const auto valuation=game->valuation(table);
    std::cout << ",\"title\":" << game->title().bits() << ",\"value_micro\":" << valuation.total()
              << ",\"parts_micro\":" << valuation.parts << ",\"damage_micro\":" << valuation.damage
              << ",\"quote_complete\":" << (valuation.complete ? "true" : "false");
    if (asking) {
        std::cout << ",\"ask_micro\":" << asking->total();
        if (old_value.complete) std::cout << ",\"difference_micro\":" << asking->total()-old_value.total();
    }
    if (dispatch) {
        const auto& d=dispatch->destination;
        std::cout << ",\"dispatch\":{\"fee_micro\":" << dispatch->fee << ",\"node\":" << d.node
                  << ",\"district\":" << d.district << ",\"flags\":" << dispatch->title.bits()
                  << ",\"position\":[" << std::setprecision(17) << d.position[0] << ',' << d.position[1]
                  << ',' << d.position[2] << "],\"variants\":[";
        bool comma=false;
        for (const auto& model:dispatch->selection.models) for (auto id:model) {
            if (comma) std::cout << ',';
            std::cout << id;
            comma=true;
        }
        std::cout << "]}";
    }
    if (const auto& ticket=game->collection())
        std::cout << ",\"collection\":{\"node\":" << ticket->node << ",\"issued\":" << ticket->issued
                  << ",\"flags\":" << ticket->title.bits() << '}';
    sim::Showroom cursor(dispatch ? dispatch->selection : catalog);
    for (char key:opts.keys) {
        if (key=='N' || key=='P') cursor.change_model(key=='N');
        else cursor.change_color(key=='+');
    }
    if (dealer)
        std::cout << ",\"node\":" << (dealer->id&0x7fffffffu) << ",\"seller\":" << dealer->revision
                  << ",\"range_mm\":" << std::llround(dealer->metres*1000);
    if (focus) {
        std::cout << ",\"node\":" << focus->site.node << ",\"selected\":";
        card(fleet.at(focus->variant));
    } else if (!opts.dismiss && !opts.firm && (!opts.near || dispatch) && !opts.request && !opts.order && cursor.current()) {
        std::cout << ",\"selected\":";
        card(fleet.at(*cursor.current()));
    }
    std::cout << "}\n";
    return std::cout ? 0 : 1;
}
} // namespace delivery_io
