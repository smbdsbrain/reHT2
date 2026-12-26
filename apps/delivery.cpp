#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/oil.hpp>
#include "depot.hpp"
#include "weather.hpp"
#include <reht2/assets/wheels.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/assets/variants.hpp>
#include <reht2/assets/parking.hpp>
#include "delivery_io.hpp"
#include "rockfall.hpp"
#include "travel.hpp"
#include "circuit.hpp"
#include "station.hpp"
#include <reht2/session/freight_save.hpp>
#include <reht2/session/road_save.hpp>
#include "radio.hpp"
#include "hud.hpp"
#include "race_report.hpp"
#include <reht2/session/road_fleet.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/presentation/hud.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/session/checkpoint.hpp>

#include "view.hpp"
#include "delivery_report.hpp"

#include <array>
#include <algorithm>
#include "pursuit.hpp"
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
using namespace reht2;
namespace fs = std::filesystem;
using session::Delivery;
using namespace delivery_io;
using Clock = std::chrono::steady_clock;

struct Options {
    sky_io::Options weather;
    model::Order order;
    fs::path data,save,resume,report,goods,vehicles;
    fs::path company_in,company_out,road_load,road_save;
    std::optional<std::uint32_t> hire,worker;
    sim::Money fee=0;
    RadioProgram radio;
    PanelOptions panel;
    bool live_radio=false;
    bool traffic=false,signals=false,parking=false,patrols=false,roadworks=false,gang=false;
    std::optional<std::uint32_t> wanted;
    std::optional<unsigned> signal_offset;
    std::optional<std::uint32_t> lead_speed,density;
    bool hud=false, mph=false, radars=false, navigation=false;
    bool fuel=false,auto_rescue=false,extra_tank=false;
    std::optional<std::uint32_t> fuel_ppm;
    std::optional<sim::Equipment> equipment;
    struct Risk { unsigned progress,roll,pick; };
    std::optional<Risk> cargo_risk;
    std::vector<std::uint32_t> fires;
    bool water=false,wet=false;
    fs::path grip;
    DepotOptions depot;
    std::optional<sim::ShopMode> stations;
    fs::path shop_table,stock;
    std::vector<std::uint32_t> rescues;
    bool work=false;
    bool offer = false, race = false, solo = false;
    struct Start {
        std::uint32_t tick;
        model::Location at;
        std::optional<double> heading;
    };
    std::vector<Start> starts;
    std::optional<std::uint64_t> opening, world_tick;
    std::vector<std::uint32_t> competitors;
    std::vector<std::pair<std::uint32_t,double>> hits;
    std::uint32_t rival_tick = 0;
    std::uint32_t at = 0;
    bool plan_only = false, pilot = false, player = false, trajectory = false, help = false;
};

Options parse(const std::vector<std::string>& args) {
    Options opts;
    bool custom = false, explicit_load = false, from = false, to = false;
    std::uint32_t contract_mm = 0;
    for (std::size_t i=1;i<args.size();++i) {
        const auto& key = args[i];
        if (opts.weather.accept(args,i)) continue;
        if (key=="--help") { opts.help=true; return opts; }
        if (key=="--cb-live") { opts.live_radio=true; continue; }
        if (key=="--wet") { opts.wet=true; continue; }
        if (key=="--water") { opts.water=true; continue; }
        if (key=="--fuel") { opts.fuel=true; continue; }
        if (key=="--extra-tank") { opts.fuel=opts.extra_tank=true; continue; }
        if (key=="--auto-rescue") { opts.fuel=opts.auto_rescue=true; continue; }
        if (key=="--hud") { opts.hud=true; continue; }
        if (key=="--mph") { opts.hud=opts.mph=true; continue; }
        if (key=="--navigation") { opts.navigation=true; continue; }
        if (key=="--radars") { opts.radars=true; continue; }
        if (key=="--race") { opts.race=true; continue; }
        if (key=="--work") { opts.work=true; continue; }
        if (key=="--solo") { opts.solo=true; continue; }
        if (key=="--parking") {
            if (opts.parking) throw std::invalid_argument("duplicate_parking");
            opts.parking=true;
            continue;
        }
        if (key=="--signals") {
            if (opts.signals) throw std::invalid_argument("duplicate_signals");
            opts.signals=true;
            continue;
        }
        if (key=="--roadworks") {
            if (opts.roadworks) throw std::invalid_argument("duplicate_roadworks");
            opts.roadworks=true;
            continue;
        }
        if (key=="--gang") {
            if (opts.gang) throw std::invalid_argument("duplicate_gang");
            opts.gang=true;
            continue;
        }
        if (key=="--patrols") {
            if (opts.patrols) throw std::invalid_argument("duplicate_patrols");
            opts.patrols=true;
            continue;
        }
        if (key=="--traffic") {
            if (opts.traffic) throw std::invalid_argument("duplicate_traffic");
            opts.traffic=true;
            continue;
        }
        if (key=="--pilot") { opts.pilot=true; continue; }
        if (key=="--player") { opts.player=true; continue; }
        if (key=="--trajectory") { opts.trajectory=true; continue; }
        if (key=="--plan") { opts.plan_only=true; continue; }
        if (++i==args.size()) throw std::invalid_argument("missing_option_value");
        const auto& value = args[i];
        if (value.empty()) throw std::invalid_argument("empty_option_value");
        if (key=="--data") opts.data=fs::u8path(value);
        else if (key=="--save") opts.save=fs::u8path(value);
        else if (key=="--resume") opts.resume=fs::u8path(value);
        else if (key=="--report") opts.report=fs::u8path(value);
        else if (key=="--at") {
            opts.at=number(value);
            if (!opts.at) throw std::invalid_argument("invalid_checkpoint_tick");
        } else {
            custom=true;
            auto& o = opts.order;
            if (key=="--from") { o.from=value; from=true; }
            else if (key=="--to") { o.to=value; to=true; }
            else if (key=="--close") o.closed=value;
            else if (key=="--kg") { o.kilograms=number(value); explicit_load=true; }
            else if (key=="--seed") o.seed=number(value);
            else if (key=="--lead-speed") {
                if (opts.lead_speed) throw std::invalid_argument("duplicate_speed");
                opts.lead_speed=number(value);
            } else if (key=="--density") {
                if (opts.density) throw std::invalid_argument("duplicate_density");
                opts.density=number(value);
            }
            else if (key=="--deadline") { o.seconds=number(value); explicit_load=true; }
            else if (key=="--contract-mm") {
                if (contract_mm || !(contract_mm=number(value))) throw std::invalid_argument("invalid_distance");
            } else if (key=="--depot") {
                if (o.bill || value.empty() || i+1>=args.size()) throw std::invalid_argument("invalid_depot");
                opts.depot.supply=fs::u8path(value);
                opts.offer=true;
                o.bill=model::Waybill{"",number(args[++i]),0,1000000000,40000000000ull,0};
            } else if (key=="--trailer-gap-mm") {
                if (opts.depot.gap || number(value)>100000) throw std::invalid_argument("invalid_trailer_gap");
                opts.depot.gap=number(value);
            } else if (key=="--trailer" || key=="--pickup-trailer") {
                if (opts.depot.trailer) throw std::invalid_argument("duplicate_trailer");
                opts.depot.trailer=number(value);
                opts.depot.roadside=key=="--pickup-trailer";
            } else if (key=="--face-gate") {
                if (opts.depot.face_gate) throw std::invalid_argument("duplicate_gate");
                opts.depot.face_gate=number(value);
            } else if (key=="--ticket") {
                if (opts.depot.ticket) throw std::invalid_argument("duplicate_ticket");
                opts.depot.ticket=number<std::uint64_t>(value);
            } else if (key=="--progress-ppm") {
                if (opts.depot.progress || number(value)>1000000) throw std::invalid_argument("invalid_progress");
                opts.depot.progress=number(value);
            } else if (key=="--offer") {
                if (o.bill || i+1>=args.size()) throw std::invalid_argument("invalid_offer");
                opts.offer=true;
                o.bill=model::Waybill{value,number(args[++i]),0,1000000000,40000000000ull,0};
            } else if (key=="--goods") {
                if (!opts.goods.empty()) throw std::invalid_argument("duplicate_goods");
                opts.goods=fs::u8path(value);
            } else if (key=="--opening-micro") {
                if (opts.opening) throw std::invalid_argument("duplicate_opening");
                opts.opening=number<std::uint64_t>(value);
            } else if (key=="--company-save" || key=="--company-load") {
                auto& file=key=="--company-save" ? opts.company_out : opts.company_in;
                if (!file.empty()) throw std::invalid_argument("duplicate_company_file");
                file=fs::u8path(value);
            } else if (key=="--worker") {
                if (opts.worker) throw std::invalid_argument("duplicate_worker");
                opts.worker=number(value);
                opts.work=true;
            } else if (key=="--vehicles") {
                if (!opts.vehicles.empty()) throw std::invalid_argument("duplicate_vehicles");
                opts.vehicles=fs::u8path(value);
            } else if (key=="--hire") {
                if (opts.hire || i+1>=args.size()) throw std::invalid_argument("invalid_candidate");
                opts.hire=number(value);
                const auto& fee=args[++i];
                if (fee!="auto") {
                    opts.fee=number<sim::Money>(fee);
                    if (opts.fee<=0) throw std::invalid_argument("invalid_fee");
                }
            } else if (key=="--stations") {
                if (opts.stations) throw std::invalid_argument("duplicate_stations");
                opts.stations=station_mode(value);
                opts.fuel=true;
            } else if (key=="--shop-table") {
                opts.shop_table=fs::u8path(value);
            } else if (key=="--stock") {
                opts.stock=fs::u8path(value);
            } else if (key=="--grip") {
                if (!opts.grip.empty() || value.empty()) throw std::invalid_argument("invalid_grip_table");
                opts.grip=fs::u8path(value);
                opts.fuel=true;
            } else if (key=="--equipment") {
                if (opts.equipment || !(opts.equipment=sim::Equipment::from_buttons(number(value))))
                    throw std::invalid_argument("invalid_equipment");
                opts.fuel=true;
            } else if (key=="--cargo-risk") {
                if (opts.cargo_risk || i+2>=args.size() || number(value)>1000000)
                    throw std::invalid_argument("invalid_cargo_risk");
                opts.cargo_risk=Options::Risk{number(value),number(args[++i]),number(args[++i])};
            } else if (key=="--fire-at") {
                const auto tick=number(value);
                if (!tick || tick>model::hz*model::max_seconds ||
                    (!opts.fires.empty() && tick<=opts.fires.back()))
                    throw std::invalid_argument("invalid_fire_tick");
                opts.fuel=true;
                opts.fires.push_back(tick);
            } else if (key=="--fuel-ppm") {
                if (opts.fuel_ppm || number(value)>1000000) throw std::invalid_argument("invalid_fuel");
                opts.fuel=true;
                opts.fuel_ppm=number(value);
            } else if (key=="--rescue-at") {
                const auto tick=number(value);
                if (!tick || tick>model::hz*model::max_seconds ||
                    (!opts.rescues.empty() && tick<=opts.rescues.back()))
                    throw std::invalid_argument("invalid_rescue_tick");
                opts.fuel=true;
                opts.rescues.push_back(tick);
            } else if (key=="--cb") {
                schedule(opts.radio,value);
            } else if (key=="--wanted-car") {
                if (opts.wanted) throw std::invalid_argument("duplicate_wanted_car");
                opts.wanted=number(value);
            } else if (key=="--signal-offset") {
                if (opts.signal_offset) throw std::invalid_argument("duplicate_signal_offset");
                opts.signal_offset=number(value);
            } else if (key=="--messages") {
                if (!opts.panel.messages.empty() || value.empty()) throw std::invalid_argument("invalid_messages");
                opts.panel.messages=fs::u8path(value);
            } else if (key=="--panel") {
                panel_key(opts.panel,value);
            } else if (key=="--map-save" || key=="--map-load") {
                auto& file=key=="--map-save" ? opts.panel.save : opts.panel.load;
                if (!file.empty() || value.empty()) throw std::invalid_argument("invalid_map_file");
                file=fs::u8path(value);
            } else if (key=="--road-save" || key=="--road-load") {
                auto& file=key=="--road-save" ? opts.road_save : opts.road_load;
                if (!file.empty() || value.empty()) throw std::invalid_argument("invalid_road_file");
                file=fs::u8path(value);
            } else if (key=="--world-tick") {
                if (opts.world_tick) throw std::invalid_argument("duplicate_world_tick");
                opts.world_tick=number<std::uint64_t>(value);
            } else if (key=="--entrant" || key=="--entrant-pose") {
                if (i+4>=args.size() || opts.starts.size()>=12) throw std::invalid_argument("invalid_entrant");
                opts.competitors.push_back(number(value));
                auto tick=number(args[++i]);
                model::Location at{};
                for (auto& x:at) {
                    x=number<double>(args[++i]);
                    if (!std::isfinite(x)) throw std::invalid_argument("invalid_entrant");
                }
                std::optional<double> heading;
                if (key=="--entrant-pose") {
                    if (i+1>=args.size()) throw std::invalid_argument("missing_heading");
                    heading=number<double>(args[++i]);
                    if (!(std::abs(*heading)<=4.)) throw std::invalid_argument("invalid_heading");
                    opts.navigation=true;
                }
                opts.starts.push_back({tick,at,heading});
            } else if (key=="--competitor") {
                if (opts.competitors.size()>=64) throw std::invalid_argument("too_many_competitors");
                opts.competitors.push_back(number(value));
            } else if (key=="--rival-at") {
                if (opts.rival_tick || !(opts.rival_tick=number(value)))
                    throw std::invalid_argument("invalid_rival");
            } else if (key=="--hit") {
                const auto split=value.find('@');
                if (split==value.npos || opts.hits.size()>=1024) throw std::invalid_argument("invalid_hit");
                const auto tick=number(value.substr(split+1));
                const auto strength=number<double>(value.substr(0,split));
                if (!tick || !(strength>0 && strength<=1e6) ||
                    (!opts.hits.empty() && tick<opts.hits.back().first))
                    throw std::invalid_argument("invalid_hit");
                opts.hits.emplace_back(tick,strength);
            } else if (key=="--waybill") {
                if (o.bill || i+5>=args.size()) throw std::invalid_argument("invalid_waybill");
                model::Waybill bill;
                bill.cargo=value;
                bill.slot=number(args[++i]);
                bill.quantity_micro=number(args[++i]);
                bill.integrity_ppb=number(args[++i]);
                bill.opening_micro=number<std::uint64_t>(args[++i]);
                bill.ahead=number(args[++i]);
                o.bill=std::move(bill);
            }
            else if (key=="--event") {
                if (o.instruction!=model::Instruction::none) throw std::invalid_argument("duplicate_event");
                const auto sep = value.find('@');
                const auto kind = value.substr(0,sep);
                if (sep==value.npos || (kind!="cancel" && kind!="hold"))
                    throw std::invalid_argument("unsupported_event");
                o.instruction=kind=="hold" ? model::Instruction::hold : model::Instruction::cancel;
                o.at=number(value.substr(sep+1));
            } else throw std::invalid_argument("unknown_option");
        }
    }
    if (opts.data.empty()) throw std::invalid_argument("missing_data: use --data ROOT with vehicle.tech, ENV/*.way and merchandise.sch");
    if (opts.order.bill) opts.order.bill->contract_mm=contract_mm;
    if ((!opts.depot.supply.empty() && (to || opts.cargo_risk)) ||
        (opts.depot.supply.empty() && (opts.depot.ticket || opts.depot.progress || opts.depot.face_gate || opts.depot.trailer)) ||
        (opts.depot.gap && !opts.depot.roadside) ||
        (opts.depot.roadside && !opts.player) ||
        (opts.depot.face_gate && !opts.player))
        throw std::invalid_argument("incompatible_depot");
    if (opts.offer) {
        if (!from) opts.order.from="0302";
        if (!to) opts.order.to="0900";
        if (opts.opening) opts.order.bill->opening_micro=*opts.opening;
        if (contract_mm || (opts.plan_only && opts.order.at)) throw std::invalid_argument("incompatible_options");
    }
    const bool company=opts.hire || !opts.company_in.empty() || !opts.company_out.empty();
    if ((!opts.road_load.empty() || !opts.road_save.empty()) &&
        (!opts.roadworks || (!opts.road_save.empty() && !opts.road_load.empty()) ||
          (!opts.road_load.empty() && (opts.world_tick || !opts.company_in.empty()))))
        throw std::invalid_argument("invalid_road_options");
    if (opts.roadworks && !opts.traffic) throw std::invalid_argument("roadworks_require_traffic");
    if (opts.gang && !opts.traffic) throw std::invalid_argument("gang_requires_traffic");
    if (opts.wanted && !opts.patrols) throw std::invalid_argument("wanted_requires_patrols");
    if (opts.patrols && !opts.traffic) throw std::invalid_argument("patrols_require_traffic");
    if (opts.parking && !opts.traffic) throw std::invalid_argument("parking_requires_traffic");
    if ((opts.signals && !opts.traffic) || (opts.signal_offset && (!opts.signals ||
        *opts.signal_offset>=sim::SignalClock::period))) throw std::invalid_argument("incompatible_signals");
    if ((opts.density && (!opts.traffic || *opts.density>sim::TrafficStream::capacity)) ||
        (opts.traffic && opts.lead_speed) ||
        ((opts.traffic || opts.lead_speed) && ((!opts.race && !opts.solo) || opts.plan_only)))
        throw std::invalid_argument("incompatible_traffic");
    if (((company || opts.traffic) && opts.vehicles.empty()) ||
        (!company && !opts.traffic && !opts.vehicles.empty() && !opts.race) ||
        (company && !opts.race && !opts.solo) ||
        (opts.worker && (opts.hire || opts.company_in.empty())) ||
        (opts.work && !opts.hire && !opts.worker) ||
        (!opts.company_in.empty() && (opts.world_tick || opts.opening)))
        throw std::invalid_argument("incompatible_options");
    if (!opts.report.empty() && (opts.race || opts.solo)) opts.hud=true;
    if (opts.navigation && ((!opts.race && !opts.solo) || opts.plan_only))
        throw std::invalid_argument("incompatible_navigation");
    if (opts.weather.enabled && (!opts.offer || opts.plan_only || opts.wet))
        throw std::invalid_argument("weather_requires_live_offer");
    if ((opts.wet && opts.grip.empty()) || (!opts.grip.empty() && opts.plan_only))
        throw std::invalid_argument("incompatible_wheels");
    if ((opts.cargo_risk && !opts.offer) || (opts.equipment && opts.extra_tank) ||
        (opts.water && !opts.race && !opts.solo))
        throw std::invalid_argument("incompatible_devices");
    if (opts.radars && !opts.race && !opts.solo) throw std::invalid_argument("incompatible_radars");
    if ((!opts.stations && (!opts.shop_table.empty() || !opts.stock.empty())) ||
        (opts.stations && (opts.plan_only || (opts.trajectory && opts.player))))
        throw std::invalid_argument("incompatible_stations");
    if ((opts.fuel && !opts.race && !opts.solo) ||
        (opts.auto_rescue && (!opts.pilot || !opts.rescues.empty())))
        throw std::invalid_argument("incompatible_fuel");
    if (opts.panel.active() && ((!opts.race && !opts.solo) || opts.plan_only))
        throw std::invalid_argument("incompatible_panel");
    if (opts.hud && (!opts.order.bill || opts.plan_only))
        throw std::invalid_argument("incompatible_hud");
    const bool live=opts.rival_tick || !opts.hits.empty();
    if ((!opts.radio.empty() || opts.live_radio) &&
        ((!opts.race && !opts.solo) ||
         (opts.live_radio && (!opts.player || opts.trajectory || !opts.radio.empty()))))
        throw std::invalid_argument("incompatible_radio");
    const bool journal=!opts.depot.supply.empty() && (!opts.resume.empty() || opts.at);
    if (journal && (!opts.player || opts.live_radio || opts.stations || !opts.company_out.empty() ||
                    !opts.road_save.empty() || !opts.panel.save.empty()))
        throw std::invalid_argument("invalid_journal_mode");
    if (((opts.race || opts.solo) && (!opts.offer || live || opts.plan_only || (!opts.resume.empty() && !journal))) ||
        (opts.solo && (opts.race || !opts.competitors.empty())) ||
        (opts.world_tick && opts.depot.supply.empty() && !opts.parking && (!opts.race || !opts.competitors.empty())) ||
        (!opts.starts.empty() && (!opts.race || opts.starts.size()!=opts.competitors.size())))
        throw std::invalid_argument("incompatible_options");
    if (opts.offer && opts.goods.empty()) throw std::invalid_argument("missing_goods");
    if (opts.offer && opts.opening && *opts.opening>40000000000000ull)
        throw std::invalid_argument("invalid_opening");
    if ((!opts.offer && (!opts.goods.empty() || !opts.competitors.empty() || opts.opening || live)) ||
        (opts.plan_only && live)) throw std::invalid_argument("incompatible_options");
    if (opts.save.empty()!=(opts.at==0) || opts.at>model::hz*model::max_seconds ||
        ((opts.pilot || opts.player) && (!opts.order.bill || opts.plan_only)) ||
        (opts.player && (opts.pilot || opts.order.at)) ||
        (opts.trajectory && !opts.pilot && !opts.player) ||
        (!opts.order.bill && contract_mm) ||
        (custom && !opts.resume.empty() && !journal) ||
        (opts.order.bill && (explicit_load || (opts.at && !journal) || (!opts.report.empty() && !opts.race && !opts.solo))) ||
        (opts.plan_only && (opts.at || !opts.resume.empty() || !opts.report.empty())))
        throw std::invalid_argument("incompatible_options");
    return opts;
}

bool valid_save(base::ByteView bytes) {
    return std::holds_alternative<session::Resume>(session::read_checkpoint(bytes));
}

struct Offers {
    std::optional<Travel> travel;
    std::optional<model::Stations> stations;
    std::optional<session::Employment> company;
    std::optional<session::RoadFleet> road;
    std::vector<model::Product> goods;
    std::vector<model::VehicleSpec> specs;
    std::vector<model::WheelRig> rigs;
    session::CompanyInputs inputs;
    sim::Market::Fleet personnel;
    sim::Candidate candidate{};
    model::VehicleSpec employee{};
    std::vector<model::Fence> walls;
    std::size_t goods_count = 0;
    std::optional<sim::Posting> posting;
    std::optional<sim::DepotBoard> carrier_board;
    std::optional<assets::Catalog> graph;
    model::Itinerary preview{};
    sim::Quote card{};
    std::vector<std::pair<std::uint32_t,model::Shipment>> competitors;
};

std::optional<Delivery> start(Options& opts, std::ostringstream& context, Offers& offers) {
    const auto source = checked(adapters::open_directory(opts.data));
    auto catalog = checked(assets::load_catalog(*source));
    const auto edition = checked(assets::edition_key(*source));
    if (opts.stations) offers.stations=load_stations(*source,catalog,opts.shop_table,opts.stock);
    if (opts.panel.active() || (!opts.report.empty() && (opts.race || opts.solo))) {
        offers.travel.emplace(catalog,opts.panel.messages);
        offers.travel->start_map(catalog,edition,opts.panel.load);
    }
    std::optional<assets::Variants> variants;
    if (!opts.vehicles.empty()) {
        const auto text=adapters::read_file(opts.vehicles,formats::variants_limit);
        variants=checked(assets::load_variants(opts.vehicles.u8string(),{text.data(),text.size()},catalog));
        offers.inputs={catalog.dataset_id,edition,table_key(text),0};
        if (opts.hire) {
            if (*opts.hire>=variants->size()) throw std::invalid_argument("unknown_variant");
            offers.candidate={variants->at(*opts.hire),opts.fee};
            offers.employee=catalog.vehicles.at(offers.candidate.vehicle.slot);
        }
    }
    std::optional<model::DepotMap> market_map;
    std::optional<sim::DepotBoard> active_board;
    std::optional<sim::Train> train;
    std::optional<std::vector<model::WheelRig>> rigs;
    session::Checkpoint bytes;
    if (!opts.resume.empty() && opts.depot.supply.empty()) {
        bytes=adapters::read_file(opts.resume,session::checkpoint_limit);
        const auto saved = checked(session::read_checkpoint({bytes.data(),bytes.size()}));
        if (saved.edition!=edition || saved.dataset!=catalog.dataset_id)
            throw std::runtime_error("save_dataset");
        opts.order=saved.order;
    }
    if (opts.offer) {
        const auto text=adapters::read_file(opts.goods,formats::goods_limit);
        const auto products=checked(assets::load_goods(opts.goods.u8string(),{text.data(),text.size()}));
        auto& bill=*opts.order.bill;
        if (opts.depot.supply.empty()) {
            const auto item=std::find_if(products.begin(),products.end(),
                [&bill](const auto& p){return p.key==bill.cargo;});
            if (item==products.end()) throw std::invalid_argument("unknown_product");
            if (const auto& risk=opts.cargo_risk)
                bill.product=sim::disguise(*item,products,risk->progress,risk->roll,risk->pick);
            else bill.product=*item;
        }
        offers.goods_count=products.size();
        if (variants) offers.inputs.goods=table_key(text);
        if (!opts.company_in.empty()) {
            const auto prior=adapters::read_file(opts.company_in,session::company_limit);
            offers.company=checked(session::Employment::load({prior.data(),prior.size()},offers.inputs,*variants,assets::parking_sites(catalog)));
            if (offers.company->debt().bankrupt) throw std::invalid_argument("bankrupt");
            if (offers.company->control() && offers.company->control()->order)
                throw std::invalid_argument("finish_active_haul");
            if (!offers.company->haulers().empty()) {
                offers.goods=products;
                offers.specs=catalog.vehicles;
                if (offers.company->populated()) offers.rigs=checked(assets::wheel_rigs(*source,catalog));
            }
            const auto& garage=offers.company->garage();
            if (garage && garage->owned.slot!=bill.slot)
                throw std::invalid_argument("not_owned_vehicle");
            const auto& roster=offers.company->roster();
            const auto cash=roster.find(session::Employment::player)->cash;
            if (cash<0 || cash>40000000000000ll) throw std::invalid_argument("unsupported_company_balance");
            bill.opening_micro=static_cast<std::uint64_t>(cash);
            if (opts.worker) {
                const auto* driver=roster.find(*opts.worker);
                if (!driver || driver->employer!=session::Employment::player)
                    throw std::invalid_argument("unknown_employee");
                offers.employee=catalog.vehicles.at(driver->terms.vehicle.slot);
            }
            if (opts.parking || (opts.race && opts.competitors.empty()) || !opts.depot.supply.empty())
                opts.world_tick=offers.company->now();
        }
        if (!opts.depot.supply.empty()) {
            if (bill.slot>=catalog.vehicles.size()) throw std::invalid_argument("unsupported_vehicle");
            if (const auto trailer=opts.depot.trailer) {
                if (*trailer>=catalog.vehicles.size()) throw std::invalid_argument("unknown_trailer");
                rigs=checked(assets::wheel_rigs(*source,catalog));
                train=sim::Train::make(catalog.vehicles[bill.slot],catalog.vehicles[*trailer],
                                        rigs->at(bill.slot),rigs->at(*trailer));
                if (!train || sim::hitch_check(train->link(),{},train->aligned({}))!=sim::HitchResult::ready)
                    throw std::invalid_argument("incompatible_trailer");
            }
            if ((train && train->tanker()) || (offers.company && offers.company->populated())) {
                market_map=checked(assets::oil_map(*source,catalog,opts.order.closed,
                                                  offers.stations ? &*offers.stations : nullptr));
            } else market_map=checked(assets::depot_map(*source,catalog,opts.order.closed));
            offers.posting=dispatch_from_depot(opts.depot,opts.order,train ? train->combined() : catalog.vehicles[bill.slot],
                                               *market_map,products,table_key(text),opts.world_tick.value_or(0),active_board);
        }
    }
    auto route = checked(assets::plan(catalog,opts.order,edition));
    const auto slot=opts.order.bill ? opts.order.bill->slot : 0u;
    if (slot>=catalog.vehicles.size()) throw std::invalid_argument("unsupported_vehicle");
    auto vehicle=train ? train->combined() : catalog.vehicles.at(slot);
    std::optional<sim::Market> sandbox;
    if (opts.parking) {
        const auto sites=assets::parking_sites(catalog);
        if (offers.company) {
            if (!offers.company->market() && !offers.company->populate(sites,*variants,opts.order.seed))
                throw std::invalid_argument("parking_requires_garage");
        } else {
            if (!opts.company_out.empty()) throw std::invalid_argument("parking_save_requires_garage");
            sandbox=sim::Market::create(sites,*variants,opts.order.seed,opts.world_tick.value_or(0));
            if (!sandbox) throw std::invalid_argument("invalid_parking");
        }
    }
    const auto& market=offers.company ? offers.company->market() : sandbox;
    if (opts.hire && !opts.fee) {
        auto ranks=offers.company ? offers.company->table(*variants) : std::nullopt;
        if (!ranks) {
            const auto v=std::find_if(variants->begin(),variants->end(),[&](const auto& opt) {
                return opt.slot==slot && model::driveable(opt);
            });
            if (v==variants->end()) throw std::invalid_argument("missing_player_variant");
            auto field=sim::drivers(*variants,offers.company ? &offers.company->roster() : nullptr);
            field.push_back({1,v->id});
            ranks=sim::standings(*variants,field);
        }
        offers.candidate.indexed=true;
        if (!ranks || !(offers.candidate.fee=ranks->advance(offers.candidate.vehicle).value_or(0)))
            throw std::invalid_argument("invalid_advance");
    }
    if (offers.company || opts.hire) offers.personnel=*variants;
    std::optional<sim::Dispatch> dispatch;
    std::vector<sim::Entrant> selected;
    if (opts.race && opts.competitors.empty() && !opts.order.bill->product->fuel) {
        dispatch=sim::Dispatch{opts.world_tick.value_or(0),opts.order.seed};
        if (variants) {
            if (offers.company || market) {
                const auto pool=offers.company ? offers.company->carriers(*variants,opts.worker.value_or(0)) :
                                                 sim::drivers(*variants,nullptr,&*market);
                selected=sim::select_carriers(catalog.vehicles,*variants,pool,*opts.order.bill->product,
                                              route.pricing.value(),opts.order.seed);
            } else {
                selected=sim::select_drivers(catalog.vehicles,*variants,slot,{},*opts.order.bill->product,
                                             route.pricing.value(),opts.order.seed);
            }
            for (const auto& entry:selected) opts.competitors.push_back(entry.vehicle.slot);
        } else {
            opts.competitors=sim::select_rivals(catalog.vehicles,slot,*opts.order.bill->product,
                                                route.pricing.value(),opts.order.seed);
        }
        if (opts.competitors.empty()) dispatch.reset();
    }
    if (opts.offer && (opts.plan_only || !opts.competitors.empty())) {
        const auto& product=*opts.order.bill->product;
        const auto card=sim::warehouse_quote(vehicle,product,route.pricing.value());
        if (!card) throw std::invalid_argument("unsupported_load");
        for (auto other:opts.competitors) {
            if (other>=catalog.vehicles.size()) throw std::invalid_argument("unknown_competitor");
            auto lot=sim::competitor(catalog.vehicles[other],product,card->lot);
            if (!lot) throw std::invalid_argument("unsupported_competitor");
            offers.competitors.emplace_back(other,*lot);
        }
        // A price enquiry does not require the receiving building, motion or a wallet.
        if (opts.plan_only) {
            offers.preview=std::move(route);
            offers.card=*card;
            return std::nullopt;
        }
    }
    if (market_map) {
        if (!sim::connect_depots(route,*market_map)) throw std::invalid_argument("unreachable_depot");
    } else if (opts.order.bill) route.receiver=checked(assets::warehouse(*source,catalog,route));
    if (!opts.report.empty() && offers.travel) offers.travel->draw_roads(context);
    else if (!opts.report.empty()) {
        bool first=true;
        for (const auto& map : catalog.maps) for (const auto& room : map.way.rooms)
            for (const auto& edge : room.segments) {
                if (!first) context << ',';
                first=false;
                context << '[';
                for (std::size_t i=0;i<edge.points.size();++i)
                    context << (i?",":"") << edge.points[i][0] << ',' << edge.points[i][1];
                context << ']';
            }
    }
    if (!bytes.empty()) return checked(session::restore(bytes,std::move(route),std::move(vehicle)));
    auto run=checked(Delivery::create(opts.order,std::move(route),std::move(vehicle)));
    if (opts.weather.enabled && !run.enable_weather(opts.weather.begin(*source,edition,opts.world_tick.value_or(0))))
        throw std::invalid_argument("invalid_weather");
    if (active_board && offers.company && offers.company->garage() && !train) offers.carrier_board=*active_board;
    if (active_board && !run.enable_manifest(std::move(*active_board),std::move(*market_map),opts.depot.face_gate))
        throw std::invalid_argument("invalid_manifest");
    if (train && !run.enable_train(std::move(*train),opts.depot.roadside,opts.depot.gap.value_or(0)*.001))
        throw std::invalid_argument("invalid_train");
    if (opts.race || opts.solo) {
        std::vector<model::SpeedCamera> cameras;
        std::optional<model::RoadField> field;
        const auto eq=offers.company && offers.company->condition() ?
            offers.company->condition()->equipment : opts.equipment.value_or(sim::Equipment{});
        const bool radars=opts.radars || opts.stations || eq.has(model::Part::detector) || eq.has(model::Part::paint);
        if (opts.navigation || opts.stations || eq.navigator()) field=checked(assets::road_field(catalog,run.route().to,run.route().closed));
        std::vector<std::string> extra_rooms;
        std::vector<sim::Entrant> grid;
        for (std::size_t i=0;i<opts.competitors.size();++i) {
            auto entry=selected.empty() ? sim::Entrant{catalog.vehicles.at(opts.competitors[i])} : std::move(selected[i]);
            if (!opts.starts.empty()) {
                const auto& start=opts.starts[i];
                entry.start=start.tick;
                if (start.heading) {
                    const auto& p=start.at;
                    entry.reentry=sim::retrace(*field,{p[0],p[1],p[2],*start.heading});
                    if (!entry.reentry) throw std::invalid_argument("unreachable_entrant");
                    for (const auto& leg:entry.reentry->road.legs) extra_rooms.push_back(leg.room);
                } else entry.point=start.at;
            }
            grid.push_back(std::move(entry));
        }
        std::optional<model::TrafficNetwork> network;
        if (opts.traffic) {
            network=checked(assets::traffic_network(catalog,run.route().closed,opts.parking,opts.roadworks));
            for (const auto& link:network->links) extra_rooms.push_back(link.room);
        }
        std::vector<model::RoadFace> pavement;
        model::RoadWater water;
        model::AccessMap gates;
        auto walls=checked(assets::route_fences(*source,catalog,run.route(),
                                                  radars ? &cameras : nullptr,extra_rooms,
                                                  opts.signals ? &network->signals : nullptr,
                                                  network ? &network->water : opts.water ? &water : nullptr,
                                                  opts.roadworks ? &network->events.emplace() : nullptr,
                                                  opts.grip.empty() ? nullptr : &pavement,&gates));
        if (opts.roadworks) network->events->clock=opts.world_tick.value_or(0);
        if (!opts.road_load.empty()) {
            const auto file=adapters::read_file(opts.road_load,session::road_save_size);
            auto& resume=network->events->resume;
            resume=session::read_road(*network,edition,{file.data(),file.size()});
            if (!resume) throw std::invalid_argument("invalid_road_save");
        }
        if (opts.signals) {
            if (network->signals.rooms.empty()) throw std::invalid_argument("missing_signals");
            network->signals.offset=opts.signal_offset.value_or(
                static_cast<unsigned>(opts.world_tick.value_or(0)%sim::SignalClock::period));
        }
        if (opts.work) offers.walls=walls;
        if (opts.lead_speed && !run.set_lead_speed(*opts.lead_speed))
            throw std::invalid_argument("invalid_lead_speed");
        const auto previous=offers.company ? offers.company->consecutive_wins() : 0u;
        if (!run.enable_race(std::move(walls),std::move(grid),dispatch,previous) || !run.enable_access(std::move(gates)))
            throw std::invalid_argument("invalid_race");
        if (!opts.grip.empty()) {
            const auto buffer=adapters::read_file(opts.grip,formats::grip_size);
            const auto table=checked(assets::grip_table(opts.grip.u8string(),{buffer.data(),buffer.size()}));
            if (!rigs) rigs=checked(assets::wheel_rigs(*source,catalog));
            if (!run.enable_wheels(rigs->at(slot),table,std::move(pavement),opts.wet))
                throw std::invalid_argument("invalid_running_gear");
        }
        if (opts.water && !run.enable_water(network ? network->water : std::move(water)))
            throw std::invalid_argument("invalid_water");
        if (opts.traffic && !run.enable_traffic(catalog.vehicles,*variants,opts.density.value_or(12),std::move(network)))
            throw std::invalid_argument("invalid_traffic");
        if (opts.parking) {
            if (!market || !run.enable_parking(*market,opts.world_tick.value_or(0),catalog.vehicles,*variants))
                throw std::invalid_argument("invalid_parking");
        }
        if (opts.patrols && !run.enable_patrols(catalog.vehicles,*variants))
            throw std::invalid_argument("invalid_patrols");
        if (opts.gang && !run.enable_gang(catalog.vehicles,*variants))
            throw std::invalid_argument("invalid_gang");
        if (opts.patrols && offers.company && offers.company->title().stolen) {
            if ((opts.wanted && *opts.wanted!=offers.company->garage()->owned.id) ||
                !offers.company->register_car(run)) throw std::invalid_argument("invalid_company_car");
        } else if (opts.wanted) {
            const auto v=std::find_if(variants->begin(),variants->end(),[&](const auto& car){return car.id==*opts.wanted;});
            if (v==variants->end() || !run.wanted_car(*v)) throw std::invalid_argument("invalid_wanted_car");
        }
        if (field && !run.enable_navigation(std::move(*field),!opts.navigation))
            throw std::invalid_argument("invalid_navigation");
        if (radars && !run.enable_radars(std::move(cameras)))
            throw std::invalid_argument("invalid_radars");
    }
    if (active_board) offers.graph=std::move(catalog);
    if (opts.rival_tick>run.deadline() || (!opts.hits.empty() && opts.hits.back().first>run.deadline()))
        throw std::invalid_argument("event_after_deadline");
    return run;
}

void quote(std::ostream& out,const std::string& s) {
    out << '"';
    constexpr char digits[]="0123456789abcdef";
    for (const char c : s) {
        const auto u=static_cast<unsigned char>(c);
        if (u<32 || u>126 || c=='"' || c=='\\' || c=='<' || c=='>' || c=='&')
            out << "\\u00" << digits[u>>4] << digits[u&15];
        else out << c;
    }
    out << '"';
}

void card_fields(std::ostream& out,const model::Waybill& b,const model::Itinerary& route,
                 const model::Shipment& lot,double seconds,const Offers& offers) {
    out << ",\"truck\":" << b.slot << ",\"cargo\":";
    quote(out,b.cargo);
    if (const auto& post=offers.posting)
        out << ",\"posting\":{\"ticket\":" << post->ticket << ",\"issued\":" << post->issued
            << ",\"due\":" << post->due << '}';
    if (b.product) {
        if (b.product->fuel && offers.posting)
            out << ",\"station_number\":" << model::pump_number(offers.posting->target);
        out << ",\"goods_count\":" << offers.goods_count << ",\"cargo_id\":" << b.product->shown_id(false,0)
            << ",\"quantity\":" << lot.quantity << ",\"kg_exact\":" << lot.kg
            << ",\"priced_m\":" << route.pricing->load_m << ",\"town_m\":" << route.pricing->town_m
            << ",\"limit\":\"" << (lot.limit==model::Limit::mass?"mass":"volume")
            << "\",\"full_value\":" << lot.full_value << ",\"competitors\":[";
        bool first=true;
        for (const auto& [slot,other] : offers.competitors) {
            out << (first?"":",") << "{\"slot\":" << slot << ",\"quantity\":" << other.quantity
                << ",\"rate\":" << other.rate << ",\"kg_exact\":" << other.kg << '}';
            first=false;
        }
        out << ']';
    }
    out << ",\"volume_l\":" << lot.m3*1000 << ",\"fragility_pct\":" << (1-lot.resistance)*100
        << ",\"rate\":" << lot.rate << ",\"way_metres\":" << route.metres
        << ",\"duration_s\":" << seconds << ",\"contract_mm\":" << b.contract_mm
        << ",\"maximum\":" << static_cast<std::int64_t>(lot.rate*1.5);
}

void employment(std::ostream& out,const Delivery& run,Offers& offers,const Options& opts) {
    if (!run.success()) return;
    auto& game=offers.company;
    if (offers.road) {
        if (!game || !offers.road->commit(*game,run)) throw std::runtime_error("invalid_road_receipt");
    } else if (game) {
        std::optional<sim::FreightDesk> desk;
        if (offers.carrier_board && offers.graph && run.manifest())
            desk.emplace(freight_desk(std::move(*offers.carrier_board),run.manifest()->map(),
                                      *offers.graph,offers.inputs.edition,run.route().closed));
        if (!game->receive(run,&offers.personnel,desk ? &*desk : nullptr))
            throw std::runtime_error("invalid_company_receipt");
    } else game=session::Employment::after(run,opts.world_tick.value_or(0));
    if (!game) throw std::runtime_error("invalid_company_start");
    const auto& roster=game->roster();
    const auto* owner=roster.find(session::Employment::player);
    const auto before=owner->licences.count();
    auto driver=opts.worker.value_or(0);
    sim::HireStatus status=sim::HireStatus::declined;
    out << ",\"company\":{\"profile\":\"company-v1\"";
    if (game->garage()) out << ",\"owned\":" << game->garage()->owned.id;
    if (opts.hire) {
        const auto last=roster.accounts().rbegin()->first;
        if (last==std::numeric_limits<sim::DriverId>::max()) throw std::runtime_error("driver_limit");
        driver=last+1;
        if (!game->invite(driver,offers.candidate)) throw std::runtime_error("invalid_candidate");
        status=game->hire(driver);
    }
    const auto* hired=roster.find(driver);
    if (hired) {
        const auto& v=hired->terms.vehicle;
        out << ",\"driver\":" << driver << ",\"candidate\":" << v.id
            << ",\"slot\":" << v.slot << ",\"hp\":" << v.horsepower
            << ",\"capacity_kg\":" << v.capacity.kg << ",\"price\":" << v.price
            << ",\"fee_micro\":" << hired->terms.fee;
    }
    out << ",\"status\":\"" << (opts.hire ? hire_status(status) : "continued")
        << "\",\"licences_before\":" << before << ",\"licences_after\":" << owner->licences.count()
        << ",\"after_hire_micro\":" << owner->cash;
    const bool work=opts.work && hired && hired->employer==session::Employment::player;
    if (work && !sim::warehouse_quote(offers.employee,*run.order().bill->product,*run.route().pricing)) {
        out << ",\"work\":{\"status\":\"no_order\"}";
    } else if (work) {
        auto order=run.order();
        order.bill->slot=hired->terms.vehicle.slot;
        order.bill->opening_micro=0;
        order.instruction=model::Instruction::none;
        order.at=0;
        auto job=checked(Delivery::create(std::move(order),run.route(),std::move(offers.employee)));
        if (!job.enable_race(std::move(offers.walls),{})) throw std::runtime_error("invalid_work_route");
        std::vector<session::WorkerPosition> track;
        const auto trip=game->work(driver,job,offers.travel ? &track : nullptr,&offers.personnel,run.order().bill->slot);
        if (!trip) throw std::runtime_error("invalid_work_order");
        if (offers.travel) offers.travel->worker(driver,hired->terms.vehicle,track,trip->left);
        out << ",\"work\":{\"distance_mm\":" << trip->distance_mm << ",\"renewals\":" << trip->renewals
            << ",\"wages_micro\":" << trip->wages << ",\"ticks\":" << trip->ticks
            << ",\"left\":" << trip->left << ",\"delivered\":" << trip->delivered
            << ",\"transaction_micro\":" << trip->transaction;
        if (hired->terms.indexed) out << ",\"operating_micro\":" << trip->expenses << ",\"credit\":" << hired->credit;
        if (trip->left) out << ",\"returned_micro\":" << trip->returned << ",\"notice\":\"NO_MONEY_FOR_ADVANCE\"";
        out << '}';
    }
    out << ",\"tick\":" << game->now() << ",\"balance_micro\":" << owner->cash
        << ",\"licences\":" << owner->licences.count()
        << ",\"first_expiry\":" << owner->licences.first().value_or(0)
        << ",\"employees\":" << roster.employees(session::Employment::player)
        << ",\"logo\":" << owner->logo;
    if (!offers.personnel.empty() && game->garage()) {
        const auto winner=game->update_standings(offers.personnel);
        if (winner) out << ",\"event\":12,\"winner\":" << winner;
    }
    if (hired) out << ",\"worker_micro\":" << hired->cash << ",\"used_mm\":" << hired->used_mm;
    out << '}';
}

void report_reentry(std::ostream& out,const model::Reentry& entry);

void parking_fields(std::ostream& out,const sim::TrafficStream& stream,const std::vector<sim::RoadCar>& cars) {
    constexpr const char* names[]={"offer","preparing","blocked","driving","arrived","unreachable"};
    out << '[';
    bool comma=false;
    for (const auto& c:cars) if (const auto& d=c.departure) {
        const auto p=c.route ? sim::TrafficPath::point(stream.network()->links[c.route->link],c.route->along) :
                     model::Location{c.cab.x,c.cab.y,c.cab.z};
        out << (comma ? ",[" : "[") << d->node << ',' << c.variant << ',' << d->expires
            << ",\"" << names[static_cast<unsigned>(d->phase)] << "\",";
        if (!c.route || d->phase==sim::Departure::Phase::offer) out << "null";
        else out << c.route->goal;
        out << ',' << (d->released ? *stream.parking_clock()+d->released : 0)
            << ',' << d->blocked_ticks << ',' << std::llround(c.station*1000);
        for (auto v:p) out << ',' << std::llround(v*1000);
        out << ']';
        comma=true;
    }
    out << ']';
}

static void work_point(std::ostream& out,const model::Location& p) {
    out << '[' << std::llround(p[0]*1000.) << ',' << std::llround(p[1]*1000.) << ',' << std::llround(p[2]*1000.) << ']';
}

static void work_fields(std::ostream& out,const model::TrafficNetwork& network,const sim::RoadWorks& schedule) {
    const auto& events=*network.events;
    const auto* site=events.current();
    out << "\"roadworks\":{\"active\":" << events.active << ",\"next\":" << schedule.next()
        << ",\"cycles\":" << schedule.switches() << ",\"changes\":" << schedule.events()
        << ",\"deferred\":" << schedule.deferred() << ",\"tries\":" << schedule.tries()
        << ",\"draws\":" << schedule.draws() << ",\"rollers\":[";
    bool first=true;
    const auto units=[&](const auto& items) {
        for (const auto& unit:items) {
            if (!first) out << ',';
            out << unit.node;
            first=false;
        }
    };
    units(events.permanent);
    if (site) units(site->rollers);
    out << "],\"signs\":" << (site ? site->signs.size() : 0)
        << ",\"workers\":" << (site ? site->workers.size() : 0)
        << ",\"welds\":" << (site ? site->welds.size() : 0)
        << ",\"barriers\":" << (site ? site->walls.size() : 0);
    if (site) {
        out << ",\"id\":\"" << site->id << "\",\"key\":\"" << site->key << "\",\"focus_mm\":";
        work_point(out,site->focus);
        if (site->fall) {
            const auto& active=site->fall->frames[1];
            out << ",\"slide\":{\"link\":" << site->fall->link
                << ",\"signs\":" << active.signs.size() << ",\"rock\":" << active.rock.size()
                << ",\"road\":" << active.road.size() << '}';
        }
    }
    out << '}';
}

void patrol_fields(std::ostream& out,const sim::TrafficStream& stream,const std::vector<sim::RoadCar>& cars) {
    const auto& c=stream.patrols();
    const auto& law=stream.law();
    out << "\"law\":{\"accidents\":" << law.accidents() << ",\"red_lights\":" << law.reds()
        << ",\"red_entry\":" << (law.red_entry() ? 1 : 0)
        << ",\"pending_micro\":" << law.pending().amount() << ",\"reasons\":" << law.pending().reasons
        << ",\"payments\":" << law.payments() << ",\"spent_micro\":" << law.spent()
        << ",\"last_message\":" << law.receipt().message() << ",\"last_micro\":" << law.receipt().amount()
        << ",\"last_reasons\":" << law.receipt().reasons << "},";
    out << "\"patrols\":{\"deployed\":" << c.deployed << ",\"retired\":" << c.retired
        << ",\"approaches\":" << c.approaches << ",\"renewed\":" << c.renewed
        << ",\"alerts\":" << c.alerts << ",\"detected\":" << c.detected << ",\"warning\":" << c.warning
        << ",\"activations\":" << c.activations << ",\"releases\":" << c.releases
        << ",\"active_ticks\":" << c.active_ticks << ",\"braking\":" << c.braking
        << ",\"calls\":" << c.calls << ",\"repeats\":" << c.repeats << ",\"ignored\":" << c.ignored
        << ",\"complied\":" << c.complied << ",\"crossed_red\":" << c.crossed_red
        << ",\"yielded\":" << c.yielded << ",\"units\":[";
    bool comma=false;
    for (const auto& car:cars) if (car.patrol && car.live()) {
        out << (comma ? ",[" : "[") << car.revision << ',' << car.variant << ',' << car.route->goal
            << ',' << car.route->link << ',' << std::llround(car.route->along*1000.)
            << ',' << (car.route->forward ? 1 : -1) << ',' << std::llround(car.station*1000.)
            << ',' << std::llround(car.speed*1000.) << ',' << (car.local ? 1 : 0)
            << ',' << (car.priority() ? 1 : 0) << ',' << (car.patrol->response.brake ? 1 : 0)
            << ',' << std::llround(car.cab.x*1000.) << ',' << std::llround(car.cab.y*1000.)
            << ',' << std::llround(car.cab.z*1000.) << ']';
        comma=true;
    }
    out << "]}";
}

void incident_fields(std::ostream& out,const sim::IncidentCounts& c) {
    const auto& hit=c.last;
    out << "\"incidents\":{\"pairs\":" << c.pairs << ",\"episodes\":" << c.episodes << ",\"barriers\":" << c.barriers
        << ",\"stops\":" << c.stops << ",\"backouts\":" << c.backouts
        << ",\"interrupted\":" << c.interrupted << ",\"resumed\":" << c.resumed
        << ",\"submerged\":" << c.submerged << ",\"withdrawn\":" << c.withdrawn
        << ",\"last\":";
    if (!c.pairs) out << "null";
    else out << '[' << hit.tick << ',' << hit.first << ',' << hit.second << ','
             << std::llround(hit.impulse*1000.) << ',' << std::llround(hit.first_dv*1000.)
             << ',' << std::llround(hit.second_dv*1000.) << ',' << std::llround(hit.x*1000.)
             << ',' << std::llround(hit.y*1000.) << ']';
    out << '}';
}

void race_fields(std::ostream& out, const Delivery& run, bool contacts) {
    if (!run.race()) return;
    const auto& race=*run.race();
    out << ",\"race\":{\"place\":" << run.place() << ",\"field\":" << race.field()
        << ",\"world_tick\":" << race.tick() << ",\"wall_segments\":" << race.fence_count()
        << ",\"collisions\":" << race.collisions() << ",\"first_delivery\":";
    if (const auto& win=race.first_delivery()) {
        out << "{\"driver\":" << win->driver << ",\"tick\":" << win->tick
            << ",\"licence_until\":" << win->licence_until
            << ",\"active\":" << race.winner_licences().count();
        if (race.previous_wins()) out << ",\"previous\":" << race.previous_wins()
            << ",\"player_streak\":" << (win->driver ? 0u : win->streak) << ",\"grants\":" << win->grants;
        out << '}';
    } else out << "null";
    if (race.access().changes() || run.entry_permit()) {
        out << ",\"entry\":{\"marker\":" << race.access().current() << ",\"permitted\":" << int(run.entry_permit())
            << ",\"warnings\":" << race.access().warnings() << ",\"admitted\":" << race.access().admitted()
            << ",\"violations\":" << race.access().violations() << ",\"cleared\":" << race.access().cleared() << "}";
        if (!race.stream()) delivery_io::pursuit(out,race);
    }
    if (const auto& stream=race.stream()) {
        const auto& c=stream->counts();
        out << ",\"traffic\":{\"created\":" << c.created << ",\"removed\":" << c.removed
            << ",\"oncoming\":" << c.oncoming << ",\"peak\":" << c.peak
            << ",\"following\":" << c.following << ",\"braking\":" << c.braking
            << ",\"stopped\":" << c.stopped << ",\"contacts\":" << c.contacts
            << ",\"contact_ticks\":" << c.contact_ticks << ",\"yielding\":" << c.yielding
            << ",\"classes\":[" << c.classes[0] << ',' << c.classes[1] << ',' << c.classes[2]
            << "],\"profile\":\"traffic-way-v3\",\"departures\":" << c.departures
            << ",\"joins\":" << c.joins << ",\"links\":" << c.turns
            << ",\"renewed\":" << c.renewed << ",\"max_rooms\":" << c.longest
            << ",\"pass_started\":" << c.pass_started << ",\"pass_completed\":" << c.pass_completed
            << ",\"pass_cancelled\":" << c.pass_cancelled << ",\"pass_blocked\":" << c.pass_blocked
            << ",\"pass_rejected\":[";
        for (std::size_t i=0;i<c.rejected.size();++i) out << (i ? "," : "") << c.rejected[i];
        out << "],\"passes\":[";
        bool first_pass=true;
        for (const auto& car:race.flow()) if (car.live() && car.pass.active()) {
            const auto& p=car.pass;
            out << (first_pass ? "[" : ",[") << car.revision << ',' << p.leader << ','
                << static_cast<int>(p.phase) << ',' << p.signal() << ',' << std::llround(p.offset()*1000)
                << ',' << (p.aborting ? 1 : 0) << ']';
            first_pass=false;
        }
        out << ']';
        out << ',';
        incident_fields(out,stream->incidents());
        if (stream->network() && stream->network()->events) {
            out << ',';
            work_fields(out,*stream->network(),stream->roadworks());
            out << ",\"detours\":" << stream->detours();
        }
        if (stream->patrols().deployed) {
            out << ',';
            patrol_fields(out,*stream,race.flow());
        }
        delivery_io::pursuit(out,*stream);
        const auto& street=stream->street();
        if (stream->law().pending().speed || stream->law().receipt().speed ||
            street.demands || street.checks || street.accepted || street.refused || street.cheated || stream->wanted() ||
            std::any_of(race.flow().begin(),race.flow().end(),[](const auto& car){return car.gang;})) {
            const auto& law=stream->law();
            const auto details=[&out](const sim::Citation& c) {
                out << "{\"illicit\":" << c.illicit << ",\"stolen\":" << c.stolen
                    << ",\"speed\":" << c.speed << ",\"bribery\":" << c.bribery << '}';
            };
            out << ",\"street\":{\"checks\":" << street.checks << ",\"wanted\":" << stream->wanted()
                << ",\"accepted\":" << street.accepted << ",\"refused\":" << street.refused
                << ",\"cheated\":" << street.cheated << ",\"escort_until\":" << street.escorted_until
                << ",\"truce_until\":" << street.truce_until << ",\"held\":" << street.held
                << ",\"held_until\":" << street.held_until << ",\"demands\":" << street.demands
                << ",\"threat\":" << static_cast<unsigned>(street.threat) << ",\"demand_micro\":" << street.demand
                << ",\"escapes\":" << street.escaped << ",\"robberies\":" << street.robberies
                << ",\"taken_micro\":" << street.taken << ",\"confiscated\":" << (street.confiscated ? 1 : 0)
                << ",\"pending_micro\":";
            details(law.pending());
            out << ",\"receipt_micro\":";
            details(law.receipt());
            out << '}';
        }
        const auto& jam=stream->congestion();
        out << ",\"congestion\":{\"samples\":" << jam.samples << ",\"neighbours\":" << jam.neighbours
            << ",\"episodes\":" << jam.episodes << ",\"suppressed\":" << jam.suppressed
            << ",\"horns\":" << jam.horns << ",\"detours\":" << jam.detours
            << ",\"returns\":" << jam.returns << ",\"cancelled\":" << jam.cancelled << ",\"drivers\":[";
        bool first_wait=true;
        for (const auto& car:race.flow()) if (car.live() && (car.queue.waited || car.queue.active())) {
            out << (first_wait ? "[" : ",[") << car.revision << ',' << car.queue.waited
                << ',' << car.queue.signal(car.station) << ',' << std::llround(car.offset()*1000.) << ']';
            first_wait=false;
        }
        out << "]}";
        if (const auto* grid=stream->lights()) {
            const auto time=sim::signal_clock(race.tick(),grid->offset);
            out << ",\"signals\":{\"rooms\":" << grid->rooms.size() << ",\"offset\":" << grid->offset
                << ",\"phase\":" << time.phase << ",\"frames\":[" << time.frames[0] << ',' << time.frames[1] << ']';
            constexpr const char* names[]={"player","rivals","traffic"};
            for (unsigned i=0;i<stream->signals().size();++i) {
                const auto& obs=stream->signals()[i];
                out << ",\"" << names[i] << "\":{\"stops\":" << obs.stops << ",\"waiting_ticks\":" << obs.waiting_ticks
                    << ",\"restarts\":" << obs.restarts << ",\"crossed\":" << obs.crossed
                    << ",\"forbidden\":" << obs.forbidden << '}';
            }
            out << '}';
        }
        if (contacts && stream->network()) {
            out << ",\"targets\":[";
            bool first_node=true;
            for (const auto& goal:stream->network()->goals) {
                out << (first_node ? "" : ",") << goal.node;
                first_node=false;
            }
            out << ']';
        }
        if (stream->parking_clock()) {
            out << ",\"parking\":";
            parking_fields(out,*stream,race.flow());
        }
        out << ",\"active\":[";
        bool comma=false;
        for (const auto& car:race.flow()) if (!car.departure && !car.patrol && car.live()) {
            out << (comma ? ",[" : "[") << car.revision << ',' << car.variant << ',' << car.slot
                << ',' << std::llround(car.station*1000) << ',' << std::llround(car.speed*1000)
                << ',' << (car.reverse ? -1 : 1);
            if (const auto& p=car.route)
                out << ',' << p->goal << ',' << p->link << ',' << (p->forward ? 1 : -1)
                    << ',' << std::llround(p->along*1000) << ',' << (car.shared ? 1 : 0) << ',' << car.rooms
                    << ',' << std::llround(car.cab.x*1000) << ',' << std::llround(car.cab.y*1000)
                    << ',' << std::llround(car.cab.z*1000);
            out << ']';
            comma=true;
        }
        out << "]}";
    }
    out << ",\"rivals\":[";
    bool first=true;
    for (const auto& r:race.drivers()) {
        out << (first ? "" : ",") << "{\"slot\":" << r.vehicle.slot;
        if (r.variant) out << ",\"variant\":" << *r.variant;
        if (r.carrier) out << ",\"carrier\":" << r.carrier;
        out << ",\"start\":" << r.start
            << ",\"start_m\":" << r.initial_m << ",\"progress_m\":" << r.station_m()
            << ",\"speed_m_s\":" << r.drive.speed_m_s << ",\"finish\":" << r.finish
            << ",\"retired\":" << r.retired << ",\"integrity\":" << r.integrity
            << ",\"transaction_micro\":" << r.transaction_micro
            << ",\"local\":" << (r.running(race.tick()) && r.motion.local() ? "true" : "false")
            << ",\"local_ticks\":" << r.motion.ticks << ",\"activations\":" << r.motion.entries
            << ",\"driven_mm\":" << (r.motion.total_um+500)/1000
            << ",\"local_mm\":" << (r.motion.local_um+500)/1000
            << ",\"handoffs\":" << r.motion.exits << ",\"last_switch\":" << r.motion.last_change
            << ",\"yaw\":" << r.cab.yaw << ",\"wheel\":" << r.cab.wheel
            << ",\"yaw_rate\":" << r.cab.yaw_rate << ",\"gear\":" << r.drive.gear
            << ",\"aligning\":" << (r.running(race.tick()) && r.motion.mode==sim::RivalMotion::Mode::aligning ? "true" : "false");
        if (r.approach) {
            out << ",\"reentry\":";
            report_reentry(out,r.approach->entry);
            out << ",\"joined\":" << r.approach->joined << ",\"travel_m\":" << r.station_m()-r.initial_m;
        }
        if (r.conceded) out << ",\"conceded\":" << r.conceded;
        if (r.discarded) out << ",\"discarded_kg\":" << r.discarded->kg;
        out << ",\"xyz\":[" << r.cab.x << ',' << r.cab.y << ',' << r.cab.z << "]}";
        first=false;
    }
    out << ']';
    if (contacts) {
        out << ",\"switches\":[";
        first=true;
        for (const auto& event:race.switches()) {
            out << (first ? "" : ",") << "{\"tick\":" << event.tick << ",\"driver\":" << event.driver
                << ",\"local\":" << (event.local ? "true" : "false") << ",\"range_mm\":";
            if (event.range<0) out << "null";
            else out << std::llround(1000*event.range);
            out << '}';
            first=false;
        }
        out << "],\"contacts\":[";
        first=true;
        for (const auto& event:race.impacts()) {
            const auto& hit=event.contact;
            const auto kind=event.kind==sim::ContactKind::fence ? "fence" :
                            event.kind==sim::ContactKind::rival ? "rival" : "traffic";
            out << (first ? "" : ",") << "{\"tick\":" << event.tick << ",\"kind\":\"" << kind
                << "\",\"x\":" << hit.x << ",\"y\":" << hit.y << ",\"nx\":" << hit.nx
                << ",\"ny\":" << hit.ny << ",\"impulse_ns\":" << hit.impulse
                << ",\"delta_v\":" << event.delta_v << '}';
            first=false;
        }
        out << ']';
    }
    out << '}';
}

void summary(std::ostream& out, const Delivery& run, const char* status, const Offers& offers) {
    const auto& s=run.state();
    const auto& route=run.route();
    const auto& o=run.order();
    out << "{\"profile\":\"" << (run.race() ? "freight-v2" : !o.bill ? "courier-v1" : o.bill->product ? "freight-v1" : "waybill-v1") << "\"";
    if (o.bill) {
        race_fields(out,run,true);
        card_fields(out,*o.bill,route,run.shipment(),run.duration(),offers);
        manifest_fields(out,run);
        out << ",\"integrity_ppb\":" << std::llround(run.integrity()*1e9)
            << ",\"opening_cents\":" << run.opening_cents()
            << ",\"ahead\":" << (run.ahead()?1:0);
        out << ",\"opening_micro\":" << run.opening_micro()
            << ",\"transaction_micro\":" << run.transaction_micro()
            << ",\"balance_micro\":" << run.balance_micro();
        if (run.radio_spent_micro()) out << ",\"cb_spent_micro\":" << run.radio_spent_micro();
        const auto& g=*route.receiver;
        out << ",\"warehouse\":{\"key\":\"" << std::hex << g.map_key << std::dec
            << "\",\"store\":" << g.store << ",\"centre\":[" << g.centre[0] << ',' << g.centre[1]
            << ',' << g.centre[2] << "],\"axis\":[" << g.c << ',' << g.s << "],\"extent\":["
            << g.half_x << ',' << g.half_y << ',' << g.half_z << "]}";
        if (run.success()) {
            const auto gross=static_cast<std::int64_t>(run.gross());
            const auto damage=static_cast<std::int64_t>(run.charge());
            out << ",\"receipt\":{\"gross\":" << gross << ",\"loss\":" << damage
                << ",\"damage_pct\":" << (1000000000-std::llround(run.integrity()*1e9))/10000000
                << ",\"total\":" << gross-damage << "}";
        }
    }
    out << ",\"status\":\"" << status << "\",\"delivered\":"
        << (run.success() ? "true" : "false") << ",\"dataset\":\"" << std::hex << route.dataset
        << "\",\"edition\":\"" << route.edition << std::dec << "\",\"from\":\"" << o.from
        << "\",\"to\":\"" << o.to << "\",\"closed\":\"" << o.closed << "\",\"seed\":" << o.seed
        << ",\"kg\":" << o.kilograms << ",\"received_kg\":" << s.received << ",\"on_board_kg\":" << s.cargo
        << ",\"deadline_tick\":" << run.deadline() << ",\"tick\":" << s.tick
        << ",\"length_mm\":" << route.length() << ",\"progress_mm\":" << run.progress()
        << ",\"speed_m_s\":" << s.drive.speed_m_s << ",\"following_ticks\":" << s.following_ticks
        << ",\"quote_cents\":" << run.fee() << ",\"paid_cents\":"
        << run.paid_cents()
        << ",\"balance_cents\":" << s.balance << ",\"xyz\":[";
    const auto pos=run.position();
    out << pos[0] << ',' << pos[1] << ',' << pos[2] << "],\"traffic\":[";
    if (!run.race() || !run.race()->stream()) for (std::size_t i=0;i<run.cars().size();++i) {
        const auto& c=run.cars()[i];
        out << (i?",[":"[") << c.start_mm << ',' << c.exit_mm << ',' << c.mm_s << ']';
    }
    out << "],\"legs\":[";
    bool first=true;
    for (const auto& leg : route.legs) {
        if (!first) out << ',';
        first=false;
        out << '[';
        quote(out,leg.room);
        out << ',' << leg.end_mm << ',' << (leg.joint?1:0) << ']';
    }
    out << "],\"events\":[";
    first=true;
    for (const auto& e : run.events()) {
        if (!first) out << ',';
        first=false;
        out << '[' << e.tick << ",\"" << e.name << "\"]";
    }
    out << ']';
}

void sample(std::ostream& out,const Delivery& run) {
    const auto& s=run.state();
    out << '[' << s.tick << ',' << run.progress() << ',' << static_cast<int>(s.drive.speed_m_s*3600+.5);
    if (!run.race() || !run.race()->stream()) for (auto mm : run.traffic()) out << ',' << mm;
    out << ']';
}

void guidance(std::ostream& out,const std::optional<model::Guidance>& result) {
    if (!result) { out << "null"; return; }
    const auto& g=*result;
    out << "{\"cost_mm\":" << g.cost_mm << ",\"remaining_mm\":" << g.remaining_mm
        << ",\"offset_mm\":" << g.offset_mm << ",\"direct\":" << (g.direct ? "true" : "false")
        << ",\"exit\":[" << g.exit[0] << ',' << g.exit[1] << ',' << g.exit[2]
        << "],\"next\":[" << g.next[0] << ',' << g.next[1] << ',' << g.next[2] << "]}";
}

void report_reentry(std::ostream& out,const model::Reentry& entry) {
    const auto& road=entry.road;
    const auto& start=road.marks.front().xyz;
    out << "{\"guide\":";
    guidance(out,entry.guide);
    out << ",\"road\":[" << start[0] << ',' << start[1] << ',' << start[2]
        << "],\"drive_mm\":" << road.length() << "}";
}

int traffic_scan() {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_traffic_sample");
        return s;
    };
    const auto n=number(token());
    if (!n || n>4096) throw std::invalid_argument("invalid_sample_count");
    const auto pose=[&] {
        model::TruckPose p;
        for (auto* value:{&p.x,&p.y,&p.z,&p.yaw}) {
            *value=number<double>(token());
            if (!(std::abs(*value)<=1e6)) throw std::invalid_argument("invalid_traffic_pose");
        }
        if (std::abs(p.yaw)>6.284) throw std::invalid_argument("invalid_heading");
        return p;
    };
    std::ostringstream result;
    result << "{\"profile\":\"traffic-v1\",\"samples\":[";
    for (unsigned i=0;i<n;++i) {
        const auto eye=pose();
        const auto view=sim::traffic_sight(eye,pose());
        result << (i ? ",[" : "[") << std::llround(view.forward*1000) << ',' << std::llround(view.lateral*1000)
               << ',' << (view.facing ? 1 : 0) << ',' << (view.lead ? 1 : 0) << ']';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_traffic_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int congestion_scan() {
    const auto value=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_congestion_sample");
        return number<std::int32_t>(s);
    };
    const auto groups=value();
    if (groups<1 || groups>4096) throw std::invalid_argument("invalid_congestion_count");
    sim::Congestion jam;
    std::ostringstream result;
    result << "{\"period\":" << jam.period << ",\"groups\":[";
    for (int i=0;i<groups;++i) {
        const auto n=value();
        if (n<0 || n>64) throw std::invalid_argument("invalid_congestion_group");
        std::vector<sim::RoadUser> users(static_cast<std::size_t>(n));
        for (auto& user:users) {
            user.cab={value()*.001,value()*.001,value()*.001,0.};
            user.speed=value()*.001;
            const auto local=value();
            if ((local!=0 && local!=1) || std::abs(user.speed)>150.) throw std::invalid_argument("invalid_congestion_body");
            user.local=local!=0;
        }
        jam.sample(users.data(),users.size(),{});
        result << (i ? ",[" : "[") << jam.neighbours << ',' << (jam.active() ? 1 : 0) << ']';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_congestion_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

struct TrafficTrial {
    model::Itinerary road;
    sim::TrafficPath path;
    sim::Fences walls;
    sim::TrafficStream stream;
    std::vector<sim::RoadCar> cars;

    TrafficTrial(const fs::path& data,const fs::path& vehicles,unsigned link,unsigned goal,unsigned density,
                 std::optional<sim::PatrolStart> patrol=std::nullopt,unsigned signal_offset=0,
                 std::optional<unsigned> event=std::nullopt)
        : cars(density) {
        const auto source=checked(adapters::open_directory(data));
        const auto catalog=checked(assets::load_catalog(*source));
        const auto text=adapters::read_file(vehicles,formats::variants_limit);
        const auto fleet=checked(assets::load_variants(vehicles.u8string(),{text.data(),text.size()},catalog));
        auto network=checked(assets::traffic_network(catalog,{},false,event.has_value()));
        if (link>=network.links.size()) throw std::invalid_argument("invalid_jam_link");
        // Scans with no player use a reference itinerary for the stream's
        // sampling grid. The vehicles still start on their own WAY links.
        if (event && network.links[link].length()<100.) {
            link=0;
            while (link<network.links.size() && network.links[link].length()<100.) ++link;
        }
        if (link>=network.links.size() || network.links[link].length()<(patrol || event ? 100. : 180.))
            throw std::invalid_argument("short_jam_approach");
        const auto& segment=network.links[link];
        road.dataset=catalog.dataset_id;
        for (const auto& m:segment.marks)
            road.marks.push_back({m.xyz,static_cast<std::uint32_t>(std::llround(m.metres*1000.)),segment.width});
        road.receiver=model::ReceivingArea{road.marks.back().xyz};
        road.legs.push_back({segment.room,road.length(),false,link,true});
        if (!event) {
            if (!path.start(network,link,60.,goal) || !path.position(0.).forward)
                throw std::invalid_argument("invalid_jam_goal");
            path.prepare_lane(network,0.);
        }
        std::vector<std::string> rooms;
        for (const auto& span:network.links) rooms.push_back(span.room);
        network.signals.offset=signal_offset;
        if (!walls.build(checked(assets::route_fences(*source,catalog,road,nullptr,rooms,
                                                       patrol ? &network.signals : nullptr,&network.water,
                                                       event ? &network.events.emplace() : nullptr))))
            throw std::invalid_argument("invalid_jam_walls");
        if (event) network.events->active=*event;
        if (!stream.prepare(road,walls,catalog.vehicles,fleet,42,density) || !stream.connect(road,std::move(network)))
            throw std::invalid_argument("invalid_jam_road");
        if (patrol && !stream.deploy(cars,walls,catalog.vehicles,fleet,{*patrol}))
            throw std::invalid_argument("invalid_patrol_grid");
    }
};

int jam_scan(const fs::path& data,const fs::path& vehicles) {
    const auto read=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_jam_sample");
        return number(s);
    };
    const auto link=read(),goal=read(),variant=read(),left=read(),right=read(),end=read();
    std::cin>>std::ws;
    if (!std::cin.eof() || !end || end>180*model::hz || left>end || right>end)
        throw std::invalid_argument("invalid_jam_time");
    TrafficTrial test(data,vehicles,link,goal,3);
    auto& road=test.road;
    auto& walls=test.walls;
    auto& cars=test.cars;
    auto& stream=test.stream;
    const auto block=test.path.cab(65.);
    auto second=block;
    second.x-=sim::TrafficPath::lane_change*std::sin(block.yaw);
    second.y+=sim::TrafficPath::lane_change*std::cos(block.yaw);
    for (const double at:{60.,38.,16.})
        if (!stream.place(cars,variant,link,at,goal,10.,walls))
            throw std::invalid_argument("invalid_jam_car");
    for (const auto& car:cars)
        if (!car.route->forward) throw std::invalid_argument("inconsistent_jam_direction");
    sim::TrafficStream::Moves moves{};
    std::ostringstream result;
    result << "{\"profile\":\"queue-v1\",\"walls\":" << walls.size() << ",\"goal\":"
           << cars.front().route->goal << ",\"samples\":[";
    unsigned impacts=0;
    for (unsigned tick=0;tick<=end;++tick) {
        if (tick) {
            sim::RoadUser users[2]{};
            unsigned n=0;
            if (tick<=right) users[n++]={block,0.,125.};
            if (tick<=left) users[n++]={second,0.};
            const std::optional<double> here=n ? std::optional<double>{125.} : std::nullopt;
            stream.update(road,cars,tick,here,users,n,moves,&walls);
            for (auto& m:moves) if (m.mass) {
                for (unsigned j=0;j<n;++j) {
                    const auto& p=users[j].cab;
                    sim::Motion fixed{p,p,30000.,0.,model::Body::truck};
                    if (sim::collide(m,fixed)) ++impacts;
                }
            }
            stream.commit(cars,moves,walls);
        }
        if (tick%12 && tick!=end) continue;
        const auto& jam=stream.congestion();
        result << (tick ? ",[" : "[") << tick << ',' << jam.samples << ',' << jam.neighbours
               << ',' << jam.episodes << ',' << jam.horns << ',' << jam.detours << ',' << jam.returns
               << ',' << impacts+stream.counts().contact_ticks;
        for (const auto& car:cars) {
            result << ",[" << car.revision << ',' << (car.live() ? 1 : 0) << ',' << std::llround(car.station*1000.)
                   << ',' << std::llround(car.speed*1000.) << ',' << car.queue.waited
                   << ',' << car.queue.signal(car.station) << ',' << std::llround(car.offset()*1000.)
                   << ',' << std::llround(car.cab.x*1000.) << ',' << std::llround(car.cab.y*1000.) << ']';
        }
        result << ']';
    }
    std::cout << result.str() << "]}\n";
    return 0;
}

static std::string work_token() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_work_sample");
    return s;
}

int works_map(const fs::path& data) {
    const auto seed=number(work_token()),initial=number(work_token()),n=number(work_token());
    if (n>1024 || initial>256) throw std::invalid_argument("invalid_work_count");
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    auto map=checked(assets::traffic_network(catalog,{},false,true));
    std::vector<std::string> rooms;
    for (const auto& link:map.links) rooms.push_back(link.room);
    auto& events=map.events.emplace();
    const auto fences=checked(assets::route_fences(*source,catalog,{},nullptr,rooms,nullptr,&map.water,&events));
    events.active=initial;
    sim::RoadWorks schedule;
    if (!schedule.prepare(map,seed^0x416d6249u)) throw std::invalid_argument("invalid_work_site");
    std::ostringstream result;
    result << "{\"profile\":\"works-map-v1\",\"walls\":" << fences.size() << ",\"permanent\":";
    const auto rollers=[&](const auto& machines) {
        result << '[';
        for (std::size_t k=0;k<machines.size();++k) {
            const auto& machine=machines[k];
            result << (k ? ",[" : "[") << machine.node << ',';
            work_point(result,machine.position);
            result << ',' << std::llround(machine.yaw*1e6) << ']';
        }
        result << ']';
    };
    const auto points=[&](const auto& group) {
        result << '[';
        for (std::size_t k=0;k<group.size();++k) {
            if (k) result << ',';
            work_point(result,group[k]);
        }
        result << ']';
    };
    rollers(events.permanent);
    result << ",\"sites\":[";
    bool comma=false;
    for (const auto& site:events.sites) {
        if (comma) result << ',';
        comma=true;
        result << "{\"id\":\"" << site.id << "\",\"key\":\"" << site.key << "\",\"extra\":\"" << site.other_key
               << "\",\"centre\":";
        work_point(result,site.centre);
        result << ",\"focus\":";
        work_point(result,site.focus);
        result << ",\"rollers\":";
        rollers(site.rollers);
        result << ",\"signs\":";
        points(site.signs);
        result << ",\"workers\":";
        points(site.workers);
        result << ",\"welds\":";
        points(site.welds);
        result << ",\"lanes\":[";
        bool first=true;
        for (const auto& pair:site.lanes) {
            const auto& lane=pair.second;
            result << (first ? "[" : ",[") << pair.first.first << ',' << (pair.first.second ? 1 : -1)
                   << ',' << lane.closed << ',' << lane.taper << ']';
            first=false;
        }
        result << ']';
        result << ",\"barriers\":" << site.walls.size() << '}';
    }
    result << "],\"samples\":[";
    std::uint32_t prev=0;
    for (unsigned i=0;i<n;++i) {
        const auto tick=number(work_token());
        if (i && tick<=prev) throw std::invalid_argument("invalid_work_clock");
        prev=tick;
        model::Location p{};
        for (auto& x:p) {
            x=number<double>(work_token());
            if (!(std::abs(x)<1.e6)) throw std::invalid_argument("invalid_work_position");
        }
        schedule.update(map,tick,&p);
        result << (i ? ",{" : "{") << "\"tick\":" << tick << ',';
        work_fields(result,map,schedule);
        result << '}';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_work_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int works_scan(const fs::path& data,const fs::path& vehicles) {
    const auto read=[] { return number(work_token()); };
    const auto site=read(),end=read(),clear=read(),n=read();
    if (!end || end>90*model::hz || clear>end || !n || n>4) throw std::invalid_argument("invalid_work_setup");
    struct Entry { unsigned variant,link,along,goal,speed; };
    std::vector<Entry> grid;
    for (unsigned i=0;i<n;++i) grid.push_back({read(),read(),read(),read(),read()});
    std::cin>>std::ws;
    const auto activate=std::cin.eof() ? 0u : read();
    if (activate>end || (activate && (!site || (clear && activate>=clear))))
        throw std::invalid_argument("invalid_work_window");
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_work_tail");
    TrafficTrial test(data,vehicles,grid.front().link,grid.front().goal,n,std::nullopt,0,activate ? 0u : site);
    auto& stream=test.stream;
    auto& cars=test.cars;
    for (const auto& e:grid) {
        if (!stream.place(cars,e.variant,e.link,e.along*.001,e.goal,e.speed*.001,test.walls))
            throw std::invalid_argument("invalid_work_entry");
    }
    const auto& map=*stream.network();
    sim::TrafficStream::Moves moves{};
    std::ostringstream result;
    result << "{\"profile\":\"works-scan-v1\",\"walls\":" << test.walls.size() << ",\"samples\":[";
    for (unsigned tick=0;tick<=end;++tick) {
        if (tick) {
            if (tick==activate && !stream.select_worksite(site)) throw std::invalid_argument("invalid_activation");
            if (tick==clear && !stream.select_worksite(0)) throw std::invalid_argument("invalid_removal");
            // No scripted hero or invisible obstacle. Other traffic and
            // the active map are the only influences on these drivers.
            stream.update(test.road,cars,tick,std::nullopt,nullptr,0,moves,&test.walls);
            stream.commit(cars,moves,test.walls);
        }
        if (tick%12 && tick!=end && tick!=clear) continue;
        result << (tick ? ",[" : "[") << tick << ',' << map.events->active;
        for (const auto& car:cars) {
            result << ",[" << car.revision << ',' << car.route->link << ',' << (car.route->forward ? 1 : -1)
                   << ',' << std::llround(car.station*1000.) << ',' << std::llround(car.speed*1000.) << ','
                   << std::llround(car.cab.x*1000.) << ',' << std::llround(car.cab.y*1000.) << ','
                   << std::llround(car.cab.z*1000.) << ',' << (car.live() ? 1 : 0) << ']';
        }
        result << ']';
    }
    result << "],\"contacts\":" << stream.counts().contacts << ",\"contact_ticks\":" << stream.counts().contact_ticks << ',';
    result << "\"detours\":" << stream.detours() << ',';
    work_fields(result,map,stream.roadworks());
    std::cout << result.str() << "}\n";
    return 0;
}

static unsigned patrol_value() {
    std::string s;
    if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_patrol_sample");
    return number(s);
}

int patrol_rules() {
    const auto n=patrol_value();
    if (!n || n>4096) throw std::invalid_argument("invalid_patrol_count");
    std::ostringstream result;
    result << "{\"profile\":\"patrol-rules-v1\",\"samples\":[";
    for (unsigned i=0;i<n;++i) {
        const auto stage=patrol_value(),health=patrol_value(),distance=patrol_value(),ahead=patrol_value();
        const auto speed=patrol_value(),other=patrol_value(),post=patrol_value(),pace=patrol_value();
        if (stage>99 || health>1000 || distance>10000000 || ahead>1 || speed>150000 || other>150000 ||
            (post && (post<=5 || post>360)) || pace>100000)
            throw std::invalid_argument("invalid_patrol_state");
        const sim::Patrol patrol{post,health*.001,{}};
        const auto p=sim::PatrolResponse::decide(stage,patrol.condition,distance*.001,ahead,
                                                   speed*.001,other*.001);
        result << (i ? ",[" : "[") << (p.priority ? 1 : 0) << ',' << (p.brake ? 1 : 0)
               << ',' << (p.stopped ? 1 : 0) << ',' << (p.disabled ? 1 : 0)
               << ',' << (patrol.detects(distance*.001,other*.001) ? 1 : 0)
               << ',' << std::llround(sim::Patrol::pace(pace*.001)*1000.) << ']';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_patrol_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int patrol_scan(const fs::path& data,const fs::path& vehicles) {
    const auto link=patrol_value(),goal=patrol_value(),speed=patrol_value(),gap=patrol_value();
    const auto side=patrol_value(),player=patrol_value(),start=patrol_value(),clear=patrol_value();
    const auto end=patrol_value(),post=patrol_value(),health=patrol_value(),follower=patrol_value();
    const auto offset=patrol_value();
    std::cin>>std::ws;
    if (!std::cin.eof() || !end || end>90*model::hz || start>end || clear>end || (clear && clear<=start) ||
        offset>=sim::SignalClock::period || gap>500 || side>30 || speed>28000 || player>50000 || health>1000 ||
        (post && (speed || post<=5 || post>360))) throw std::invalid_argument("invalid_patrol_setup");
    const sim::PatrolStart unit{link,goal,60.,speed*.001,post,health*.001};
    TrafficTrial test(data,vehicles,link,goal,follower ? 1u : 0u,unit,offset);
    auto& stream=test.stream;
    auto& cars=test.cars;
    if (follower && !stream.place(cars,follower,link,30.,goal,12.,test.walls))
        throw std::invalid_argument("invalid_follower");
    const auto& car=cars.back();
    if (!car.route->forward || (follower && !cars.front().route->forward) ||
        gap+player*.001*end/model::hz>=test.path.length())
        throw std::invalid_argument("invalid_patrol_path");
    sim::TrafficStream::Moves moves{};
    std::ostringstream result;
    result << "{\"profile\":\"patrol-v1\",\"walls\":" << test.walls.size()
           << ",\"variant\":" << car.variant << ",\"mass_g\":" << std::llround(car.mass*1000.)
           << ",\"goal\":" << car.route->goal << ",\"samples\":[";
    unsigned impacts=0;
    for (unsigned tick=0;tick<=end;++tick) {
        if (tick) {
            if (tick==start) stream.report_violation();
            if (tick==clear) stream.clear_violation();
            const auto travel=player*.001/model::hz;
            const auto at=gap+travel*(tick-1);
            test.path.prepare_lane(*stream.network(),at);
            const auto reference=[&](double s) {
                auto p=test.path.cab(s);
                p.x-=side*std::sin(p.yaw);
                p.y+=side*std::cos(p.yaw);
                return p;
            };
            const sim::RoadUser user{reference(at),player*.001};
            stream.update(test.road,cars,tick,at+60.,&user,1,moves,&test.walls);
            for (auto& m:moves) if (m.mass) {
                sim::Motion fixed{user.cab,reference(at+travel),6500.,user.speed,model::Body::truck};
                if (sim::collide(m,fixed)) ++impacts;
            }
            stream.commit(cars,moves,test.walls);
        }
        if (tick%12 && tick!=start && tick!=clear && tick!=end) continue;
        result << (tick ? ",[" : "[") << tick << ',' << (car.local ? 1 : 0) << ',' << (car.priority() ? 1 : 0)
               << ',' << (car.patrol->response.brake ? 1 : 0) << ',' << stream.patrols().warning
               << ',' << std::llround(car.station*1000.) << ',' << std::llround(car.speed*1000.)
               << ',' << (follower ? std::llround(cars.front().station*1000.) : -1)
               << ',' << (follower ? std::llround(cars.front().speed*1000.) : -1) << ']';
    }
    const auto& crossings=stream.signals()[static_cast<unsigned>(sim::SignalUser::traffic)];
    result << "],\"lights\":" << stream.network()->signals.rooms.size() << ",\"stops\":" << crossings.stops
           << ",\"crossed\":" << crossings.crossed << ",\"forbidden\":" << crossings.forbidden
           << ",\"contacts\":" << stream.counts().contacts << ",\"player_hits\":" << impacts << ',';
    patrol_fields(result,stream,cars);
    std::cout << result.str() << "}\n";
    return 0;
}

int incident_scan(const fs::path& data,const fs::path& vehicles) {
    const auto read=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_incident_sample");
        return number(s);
    };
    const auto link=read(),goal=read(),leader=read(),follower=read(),front_speed=read(),rear_speed=read();
    const auto blocked=read(),away=read(),leave=read(),back=read(),end=read();
    std::cin>>std::ws;
    if (!std::cin.eof() || !end || end>90*model::hz || blocked>end || back>end || leave>back ||
        (away && (!leave || leave==back)) || (!away && back) || away>2000 ||
        front_speed>28000 || rear_speed>28000)
        throw std::invalid_argument("invalid_incident_setup");
    TrafficTrial test(data,vehicles,link,goal,2);
    auto& cars=test.cars;
    auto& stream=test.stream;
    if (!stream.place(cars,leader,link,80.,goal,front_speed*.001,test.walls) ||
        !stream.place(cars,follower,link,53.,goal,rear_speed*.001,test.walls) ||
        !cars[0].route->forward || !cars[1].route->forward)
        throw std::invalid_argument("invalid_incident_cars");
    sim::TrafficStream::Moves moves{};
    std::ostringstream result;
    result << "{\"profile\":\"incident-v1\",\"walls\":" << test.walls.size() << ",\"goal\":"
           << cars.front().route->goal << ",\"masses_g\":[" << std::llround(cars[0].mass*1000.)
           << ',' << std::llround(cars[1].mass*1000.) << "],\"samples\":[";
    const auto obstacle=test.path.cab(52.);
    auto watch=test.path.cab(0.);
    watch.x-=std::cos(watch.yaw)*24.;
    watch.y-=std::sin(watch.yaw)*24.;
    unsigned observer_hits=0,obstacle_hits=0;
    for (unsigned tick=0;tick<=end;++tick) {
        const auto distance=tick>=leave && tick<back ? static_cast<double>(away) : 0.;
        if (tick) {
            auto here=watch;
            here.x-=distance*std::cos(here.yaw);
            here.y-=distance*std::sin(here.yaw);
            const sim::RoadUser users[2]={{here,0.},{obstacle,0.,112.}};
            const unsigned n=tick<=blocked ? 2 : 1;
            stream.update(test.road,cars,tick,36.-distance,users,n,moves,&test.walls);
            for (auto& m:moves) if (m.mass) {
                for (unsigned j=0;j<n;++j) {
                    const auto& p=users[j].cab;
                    sim::Motion stop{p,p,30000.,0.,model::Body::truck};
                    if (sim::collide(m,stop)) ++(j ? obstacle_hits : observer_hits);
                }
            }
            stream.commit(cars,moves,test.walls);
        }
        const auto& c=stream.incidents();
        if (tick%12 && tick!=end && tick!=c.last.tick && tick!=leave && tick!=back && tick!=blocked) continue;
        result << (tick ? ",[" : "[") << tick << ',' << c.pairs << ',' << c.barriers << ','
               << stream.counts().removed << ',' << c.submerged << ',' << std::llround(distance);
        for (const auto& car:cars)
            result << ",[" << car.revision << ',' << (car.live() ? 1 : 0) << ',' << (car.local ? 1 : 0)
                   << ',' << std::llround(car.station*1000.) << ',' << std::llround(car.speed*1000.)
                   << ',' << static_cast<int>(car.recovery.phase) << ',' << car.recovery.partner
                   << ',' << std::llround(car.cab.x*1000.) << ',' << std::llround(car.cab.y*1000.) << ']';
        result << ']';
    }
    result << "],\"observer_hits\":" << observer_hits << ",\"obstacle_hits\":" << obstacle_hits
           << ",\"contact_ticks\":" << stream.counts().contact_ticks << ',';
    incident_fields(result,stream.incidents());
    std::cout << result.str() << "}\n";
    return 0;
}

int water_scan(const fs::path& data) {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_water_sample");
        return s;
    };
    const auto n=number(token());
    if (!n || n>65536) throw std::invalid_argument("invalid_sample_count");
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    std::vector<std::string> rooms;
    for (const auto& map:catalog.maps)
        for (const auto& room:map.way.rooms) rooms.push_back(room.name);
    model::RoadWater water;
    checked(assets::route_fences(*source,catalog,{},nullptr,rooms,nullptr,&water));
    std::size_t zones=0;
    for (const auto& entry:water.rooms) zones+=entry.second.size();
    std::ostringstream result;
    result << "{\"profile\":\"water-v1\",\"rooms\":" << water.rooms.size()
           << ",\"zones\":" << zones << ",\"samples\":[";
    for (unsigned i=0;i<n;++i) {
        const auto room=token();
        model::TruckPose p{};
        for (auto v:{&p.x,&p.y,&p.z}) {
            *v=number<double>(token());
            if (!(std::abs(*v)<=1e6)) throw std::invalid_argument("invalid_water_pose");
        }
        const auto frame=number(token()),lower=number(token());
        if (frame>1 || lower>1) throw std::invalid_argument("invalid_water_mode");
        water.lower=lower!=0;
        water.frames.clear();
        const auto at=water.rooms.find(room);
        if (at!=water.rooms.end())
            for (const auto& zone:at->second) if (!zone.selector.empty()) water.frames[zone.selector]=frame;
        result << (i ? "," : "") << (water.submerged(room,p) ? 1 : 0);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_water_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int parking_scan(const fs::path& data,const fs::path& vehicles) {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_parking_sample");
        return s;
    };
    const auto start=number<std::uint64_t>(token());
    const auto count=number(token()),n=number(token());
    if (!count || count>sim::TrafficStream::stand_limit || !n || n>512)
        throw std::invalid_argument("invalid_parking_count");
    std::vector<sim::Placement> rows;
    for (unsigned i=0;i<count;++i) {
        rows.push_back({number(token()),number(token()),number<std::uint64_t>(token())});
        if (!rows.back().hire_until) throw std::invalid_argument("invalid_hire_until");
    }
    std::vector<std::uint64_t> times;
    for (unsigned i=0;i<n;++i) {
        const auto t=number<std::uint64_t>(token());
        if (t<start || t-start>model::hz*model::max_seconds || (i && t<=times.back()))
            throw std::invalid_argument("invalid_parking_time");
        times.push_back(t);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_parking_tail");
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    const auto text=adapters::read_file(vehicles,formats::variants_limit);
    const auto fleet=checked(assets::load_variants(vehicles.u8string(),{text.data(),text.size()},catalog));
    const auto market=sim::Market::place(assets::parking_sites(catalog),fleet,0,rows,start);
    if (!market) throw std::invalid_argument("invalid_parking_placement");
    model::Itinerary road;
    road.dataset=catalog.dataset_id;
    sim::TrafficStream stream;
    std::vector<sim::RoadCar> cars;
    if (!stream.connect(road,checked(assets::traffic_network(catalog,{},true))) ||
        !stream.park(cars,*market,start,catalog.vehicles,fleet))
        throw std::invalid_argument("invalid_parking");
    const auto& network=*stream.network()->parking;
    std::ostringstream result;
    result << "{\"profile\":\"parking-v1\",\"stands\":" << network.stands.size()
           << ",\"stores\":" << network.stores.size() << ",\"samples\":[";
    sim::TrafficStream::Moves moves{};
    sim::Fences empty;
    std::uint32_t tick=0;
    for (const auto t:times) {
        while (tick<t-start) {
            stream.update(road,cars,++tick,{},nullptr,0,moves);
            stream.commit(cars,moves,empty);
        }
        if (t!=times.front()) result << ',';
        parking_fields(result,stream,cars);
    }
    std::cout << result.str() << "]}\n";
    return 0;
}

int signal_scan(const fs::path& data) {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_signal_sample");
        return s;
    };
    const auto n=number(token());
    if (!n || n>65536) throw std::invalid_argument("invalid_sample_count");
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    std::vector<std::string> rooms;
    for (const auto& map:catalog.maps)
        for (const auto& room:map.way.rooms) rooms.push_back(room.name);
    model::TrafficSignals lights;
    checked(assets::route_fences(*source,catalog,{},nullptr,rooms,&lights));
    std::ostringstream result;
    result << "{\"profile\":\"signal-v1\",\"rooms\":" << lights.rooms.size() << ",\"samples\":[";
    for (unsigned i=0;i<n;++i) {
        const auto room=token();
        model::TruckPose p{};
        for (auto v:{&p.x,&p.y,&p.z,&p.yaw}) {
            *v=number<double>(token());
            if (!(std::abs(*v)<=1e6)) throw std::invalid_argument("invalid_signal_pose");
        }
        const auto clock=sim::signal_clock(number<std::uint64_t>(token()));
        const auto* arm=sim::approach(lights,room,p);
        result << (i ? ",[" : "[") << clock.phase << ',' << clock.frames[0] << ',' << clock.frames[1];
        if (arm)
            result << ',' << arm->code << ',' << std::llround(-arm->line.side(p)*1000.) << ','
                   << std::llround(-arm->distance.side(p)*1000.) << ','
                   << (clock.allows(arm->code) ? 1 : 0);
        result << ']';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_signal_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int traffic_route_scan(const fs::path& data,const std::string& closed,bool lanes) {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_path_sample");
        return s;
    };
    const auto n=number(token());
    if (!n || n>1024) throw std::invalid_argument("invalid_sample_count");
    const auto point=[&] {
        model::Location p{};
        for (auto& x:p) {
            x=number<double>(token());
            if (!(std::abs(x)<=1e6)) throw std::invalid_argument("invalid_route_position");
        }
        return p;
    };
    const auto source=checked(adapters::open_directory(data));
    const auto map=checked(assets::traffic_network(checked(assets::load_catalog(*source)),closed));
    std::ostringstream result;
    result << "{\"profile\":\"" << (lanes ? "traffic-lane-v1" : "traffic-path-v1")
           << "\",\"links\":" << map.links.size() << ",\"targets\":[";
    for (std::size_t i=0;i<map.goals.size();++i) result << (i ? "," : "") << map.goals[i].node;
    result << "],\"samples\":[";
    for (unsigned i=0;i<n;++i) {
        if (i) result << ',';
        const auto id=number(token());
        const auto target=std::find_if(map.goals.begin(),map.goals.end(),[&](const auto& g){return g.node==id;});
        if (target==map.goals.end()) throw std::invalid_argument("invalid_target");
        sim::TrafficPath path;
        const auto offset=path.start_near(map,point(),static_cast<std::uint32_t>(target-map.goals.begin()));
        if (lanes) {
            if (!offset) {
                result << "null";
                continue;
            }
            path.prepare_lane(map,0.);
            const auto cab=path.cab(0.);
            const auto origin=path.position(0.);
            const auto& road=map.links[origin.link];
            result << '[' << origin.link << ',' << (origin.forward ? 1 : -1)
                   << ',' << std::llround(road.width*1000) << ',' << road.flags
                   << ',' << std::llround(cab.x*1000) << ',' << std::llround(cab.y*1000)
                   << ',' << std::llround(cab.z*1000) << ',' << std::llround(cab.yaw*1e6) << ']';
            continue;
        }
        // Read the check point strictly after the path has been fixed.
        const auto later=path.project(map,point());
        if (!offset || !later) {
            result << "null";
            continue;
        }
        const auto origin=path.position(0.);
        result << '[' << std::llround(*offset*1000) << ',' << std::llround(path.length()*1000)
               << ',' << origin.link << ',' << (origin.forward ? 1 : -1)
               << ',' << std::llround(later->station*1000) << ',' << std::llround(later->miss*1000)
               << ',' << path.links() << ']';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_path_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int activity_scan() {
    const auto read=[] {
        std::string token;
        if (!(std::cin>>std::setw(16)>>token) || token.size()>15)
            throw std::invalid_argument("invalid_activity");
        return number(token);
    };
    const auto count=read();
    if (!count || count>4096) throw std::invalid_argument("invalid_sample_count");
    std::array<sim::RivalMotion,12> observers{};
    std::ostringstream result;
    result << "{\"profile\":\"activity-v1\",\"samples\":[";
    for (unsigned i=0;i<count;++i) {
        const auto id=read(),distance=read();
        if (!id || id>observers.size()) throw std::invalid_argument("invalid_driver");
        auto& motion=observers[id-1];
        motion.observe(distance*.001,i+1);
        result << (i ? "," : "") << (motion.local() ? 1 : 0);
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_activity_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

int route_scan(const std::string& to,const fs::path& data,const std::string& closed,
               const std::string& mode) {
    const bool ranks=mode=="--rank-scan", rejoin=mode=="--rejoin-scan";
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_route_sample");
        return s;
    };
    const auto n=number(token());
    if (!n || n>1024) throw std::invalid_argument("invalid_sample_count");
    const auto source=checked(adapters::open_directory(data));
    const auto field=checked(assets::road_field(checked(assets::load_catalog(*source)),to,closed));
    std::ostringstream result;
    result << std::setprecision(12) << "{\"profile\":\"" << (ranks ? "road-rank-v1" : rejoin ? "rejoin-v1" : "navigation-v1")
           << "\",\"samples\":[";
    const auto read_position=[&] {
        model::Location position{};
        for (auto& x:position) {
            x=number<double>(token());
            if (!(std::abs(x)<=1e6)) throw std::invalid_argument("invalid_route_position");
        }
        return position;
    };
    unsigned previous=0;
    for (std::uint32_t i=0;i<n;++i) {
        if (i) result << ',';
        if (rejoin) {
            const auto p=read_position();
            const auto yaw=number<double>(token());
            if (!(std::abs(yaw)<=4.)) throw std::invalid_argument("invalid_heading");
            const auto entry=sim::retrace(field,{p[0],p[1],p[2],yaw});
            if (entry) report_reentry(result,*entry);
            else result << "null";
            continue;
        }
        if (!ranks) {
            guidance(result,sim::navigate(field,read_position()));
            continue;
        }
        const auto done=number(token()),active=number(token());
        if (done>12 || active>12-done) throw std::invalid_argument("invalid_rank_count");
        const auto player=sim::navigate(field,read_position());
        std::optional<sim::RoadRank> rank;
        if (player) rank.emplace(player->remaining_mm);
        for (std::uint32_t j=0;j<active;++j) {
            const auto rival=sim::navigate(field,read_position());
            if (!rival) rank.reset();
            else if (rank) rank->opponent(rival->remaining_mm);
        }
        if (!rank) {
            previous=0;
            result << "null";
        } else {
            previous=rank->place(done,previous);
            result << '[' << 1+done+active << ',' << previous << ']';
        }
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_route_tail");
    std::cout << result.str() << "]}\n";
    return 0;
}

void road_fields(std::ostream& out,const Delivery& run) {
    if (run.weather()) sky_io::write(out,run.weather()->frame());
    if (const auto& w=run.wheels()) {
        const auto& f=w->frame();
        out << ",\"wheels\":{\"faces\":" << w->faces() << ",\"wet\":" << (w->wet() ? "true" : "false")
            << ",\"count\":" << w->rig().count << ",\"supports\":" << w->rig().supports
            << ",\"touch\":" << f.support << ",\"fallback\":" << f.missing << ",\"lock\":" << f.locked
            << ",\"spin\":" << f.spinning << ",\"abs\":" << f.abs << ",\"traction\":" << f.traction
            << ",\"lift_mm\":" << std::llround(w->motion().lift*1000)
            << ",\"pitch_mrad\":" << std::llround(w->motion().pitch*1000)
            << ",\"roll_mrad\":" << std::llround(w->motion().roll*1000)
            << ",\"lateral_mm_s2\":" << std::llround(f.lateral*1000) << ",\"contacts\":[";
        for (unsigned j=0;j<f.count;++j) {
            const auto& v=f.wheel[j];
            out << (j ? ",[" : "[") << v.kind << ',' << std::llround(v.load)
                << ',' << std::llround(v.limit) << ',' << std::llround(v.force)
                << ',' << std::llround(v.compression*1000) << ',' << std::llround(v.radians_s*1000)
                << ',' << std::llround(v.angle*1000) << ',' << std::llround(v.steer*1000) << ']';
        }
        out << "]}";
    }
    if (run.navigating()) {
        out << ",\"navigation\":";
        guidance(out,run.guidance());
    }
    if (const auto& checks=run.speed_checks()) {
        out << ",\"radar_zones\":" << checks->cameras().size()
            << ",\"fines_micro\":" << checks->spent() << ",\"tickets\":[";
        bool first=true;
        for (const auto& t:checks->tickets()) {
            if (!first) out << ',';
            out << "{\"tick\":" << t.tick << ",\"camera\":" << t.id << ",\"progress_mm\":" << t.progress_mm
                << ",\"speed_milli_kmh\":" << t.speed_milli_kmh << ",\"limit_kmh\":" << t.limit_kmh
                << ",\"cost_micro\":" << t.cost_micro << '}';
            first=false;
        }
        out << ']';
    }
    const auto& u=run.vehicle_use();
    if (!u) return;
    if (const auto& stations=run.stations()) station_feedback(out,*stations,run.shop_result(),*u,run.balance_micro());
    out << ",\"fuel_ppm\":" << std::llround(u->fuel()*1e6)
        << ",\"capacity_ul\":" << std::llround(u->capacity()*1e6)
        << ",\"consumed_ul\":" << std::llround(u->used_l()*1e6)
        << ",\"odometer_mm\":" << u->condition().odometer_mm
        << ",\"trip_mm\":" << std::llround(u->trip_m()*1000)
        << ",\"heat_ppm\":" << std::llround(u->heat()*1e6)
        << ",\"equipment\":" << u->equipment().flags()
        << ",\"tyres_ppm\":" << std::llround(u->tyres()*1e6)
        << ",\"brakes_ppm\":" << std::llround(u->brakes()*1e6)
        << ",\"service_spent_micro\":" << run.service_spent_micro()
        << ",\"road_calls\":[";
    bool first=true;
    for (const auto& c:run.calls()) {
        if (!first) out << ',';
        first=false;
        out << "{\"tick\":" << c.tick << ",\"before_ppm\":" << std::llround(c.initial*1e6)
            << ",\"after_ppm\":" << std::llround(c.final*1e6)
            << ",\"price_micro\":" << c.quote_micro << ",\"paid_micro\":" << c.paid_micro
            << ",\"placed\":" << (c.placed ? "true" : "false");
        if (c.helper) out << ",\"helper\":" << c.helper;
        out << '}';
    }
    out << ']';
}

int rpm_scan(std::uint32_t slot,const fs::path& data) {
    const auto source=checked(adapters::open_directory(data));
    const auto catalog=checked(assets::load_catalog(*source));
    if (slot>=catalog.vehicles.size()) throw std::invalid_argument("unsupported_vehicle");
    const auto& vehicle=catalog.vehicles[slot];
    const auto zero=sim::initial_drive(vehicle,{},0);
    if (!zero) throw std::invalid_argument("unsupported_vehicle");
    auto automatic=*zero, flat=*zero;
    const model::DriverInput drive{model::Selector::drive,1000,0};
    // Keep each selector's history across observations. Neither model sees
    // a reference gear or engine speed. Discard its predicted acceleration.
    std::string token;
    while (std::cin>>std::setw(65)>>token) {
        const auto speed=number(token);
        if (token.size()>64 || speed>100000) throw std::invalid_argument("invalid_speed");
        const auto metres=speed*.001;
        automatic.speed_m_s=flat.speed_m_s=metres;
        if (!sim::step_loaded(vehicle,{},drive,{},automatic) || !sim::step_drive(vehicle,{},drive,flat))
            throw std::runtime_error("invalid_drivetrain");
        const auto read=[&](model::DriveState& state) {
            state.speed_m_s=metres;
            state.rpm=sim::tachometer(vehicle,state,drive);
            return presentation::instruments(state);
        };
        const auto a=read(automatic), b=read(flat);
        std::cout << a.gear << ' ' << a.rpm100 << ' ' << b.gear << ' ' << b.rpm100 << '\n';
    }
    return std::cin.eof() && std::cout ? 0 : 1;
}

int wear_scan() {
    // Measured intervals are independent. Never feed an expected end condition
    // or an original save file to the simulation.
    std::string a,b;
    while (std::cin>>std::setw(65)>>a) {
        if (a.size()>64 || !(std::cin>>std::setw(65)>>b) || b.size()>64)
            throw std::invalid_argument("invalid_wear_interval");
        const auto end=sim::VehicleUse::tyres_after(number<double>(a),number<double>(b));
        if (!end) throw std::invalid_argument("invalid_wear_interval");
        std::cout << std::llround(*end*1e6) << '\n';
    }
    return 0;
}

session::PlayerCommand next_command(Delivery& run,bool batch,RadioFeed& feed,const HudFeed* hud,bool recording) {
    for (;;) {
        if (!batch) {
            const auto& s=run.state();
            const auto& p=s.cab;
            std::cout << std::setprecision(12) << "{\"tick\":" << s.tick << ",\"xyz\":["
                      << p.x << ',' << p.y << ',' << p.z << "],\"yaw\":" << p.yaw
                      << ",\"wheel\":" << p.wheel << ",\"yaw_rate\":" << p.yaw_rate
                      << ",\"speed_m_s\":" << s.drive.speed_m_s << ",\"gear\":" << s.drive.gear
                      << ",\"offset_m\":" << s.road.offset << ",\"progress_mm\":" << run.progress()
                      << ",\"on_board_kg\":" << s.cargo;
            if (run.order().bill->product) {
                std::cout << ",\"integrity\":" << run.integrity() << ",\"quote_cents\":" << run.fee()
                          << ",\"remaining_ticks\":" << run.deadline()-s.tick
                          << ",\"ahead\":" << (run.ahead()?1:0);
            }
            manifest_fields(std::cout,run);
            race_fields(std::cout,run,false);
            feed.feedback(std::cout,run);
            road_fields(std::cout,run);
            if (hud) hud->feedback(std::cout,run);
            std::cout << "}\n" << std::flush;
        }
        char line[66]{};
        if (!std::cin.getline(line,sizeof line)) throw std::invalid_argument("missing_or_long_command");
        auto length=static_cast<std::size_t>(std::cin.gcount());
        if (!std::cin.eof()) --length; // newline delimiter, retain any embedded NUL
        const std::string_view input{line,length};
        if (recording && (input.substr(0,5)=="Horn " || input.substr(0,3)=="911"))
            throw std::invalid_argument("journal_driving_keys_only");
        if (input.substr(0,5)=="SHOP ") {
            auto line_key=input.substr(5);
            if (!line_key.empty() && line_key.back()=='\r') line_key.remove_suffix(1);
            const auto key=session::shop_key(line_key);
            if (!key || !run.stations() || key->action==sim::ShopAction::wait)
                throw std::invalid_argument("invalid_shop_command");
            run.shop(*key);
            continue;
        }
        if (input.substr(0,5)=="Horn ") {
            const bool on=input=="Horn On" || input=="Horn On\r";
            if ((!on && input!="Horn Off" && input!="Horn Off\r") || !run.horn(on))
                throw std::invalid_argument("invalid_horn");
            continue;
        }
        if (input=="911" || input=="911\r") {
            if (!run.rescue()) throw std::invalid_argument("invalid_rescue");
            continue;
        }
        if (feed.live() && input.substr(0,3)=="CB ") {
            feed.command(run,input.substr(3));
            continue;
        }
        const auto command=session::parse_player(input);
        if (!command || (command->action==model::DepotAction::hitch && !run.train()) ||
            (run.waiting_for_tractor() && command->action!=model::DepotAction::hitch &&
             command->action!=model::DepotAction::parking && command->action!=model::DepotAction::reverse &&
             command->action!=model::DepotAction::none) ||
            (run.state().phase==model::Phase::offered && !run.roadside() ?
            command->action!=model::DepotAction::load :
            command->action==model::DepotAction::load && !run.manifest()))
            throw std::invalid_argument("invalid_player_command");
        return *command;
    }
}

int execute(const std::vector<std::string>& args) {
    if (args.size()>1 && args[1]=="--depot-scan") return depot_scan(args);
    if (args.size()>=4 && args[1]=="--station-scan" && args[2]=="--data")
        return station_scan(args);
    if (args.size()>=5 && (args[1]=="--ring-scan" || args[1]=="--ring") && args[3]=="--data")
        return circuit_command(args);
    if (args.size()==5 && args[1]=="--rpm-scan" && args[3]=="--data")
        return rpm_scan(number(args[2]),fs::u8path(args[4]));
    if ((args.size()==5 || (args.size()==7 && args[5]=="--close")) &&
        (args[1]=="--route-scan" || args[1]=="--rank-scan" || args[1]=="--rejoin-scan") && args[3]=="--data")
        return route_scan(args[2],fs::u8path(args[4]),args.size()==7 ? args[6] : "",args[1]);
    if (args.size()==2 && args[1]=="--activity-scan") return activity_scan();
    if ((args.size()==4 || (args.size()==6 && args[4]=="--close")) &&
        (args[1]=="--traffic-route-scan" || args[1]=="--traffic-lane-scan") && args[2]=="--data")
        return traffic_route_scan(fs::u8path(args[3]),args.size()==6 ? args[5] : "",args[1]=="--traffic-lane-scan");
    if ((args.size()==4 || (args.size()==6 && args[4]=="--messages")) && args[1]=="--map-scan" && args[2]=="--data")
        return map_scan(args);
    if ((args.size()==4 || args.size()==6) && args[1]=="--cut-scan" && args[2]=="--data")
        return cut_scan(args);
    if ((args.size()==4 || args.size()==6) && args[1]=="--rock-scan" && args[2]=="--data")
        return rock_scan(args);
    if (args.size()==4 && args[1]=="--works-map" && args[2]=="--data") return works_map(fs::u8path(args[3]));
    if (args.size()==6 && args[1]=="--works-scan" && args[2]=="--data" && args[4]=="--vehicles")
        return works_scan(fs::u8path(args[3]),fs::u8path(args[5]));
    if (args.size()==2 && args[1]=="--patrol-rules") return patrol_rules();
    if (args.size()==6 && args[1]=="--patrol-scan" && args[2]=="--data" && args[4]=="--vehicles")
        return patrol_scan(fs::u8path(args[3]),fs::u8path(args[5]));
    if (args.size()==6 && args[1]=="--incident-scan" && args[2]=="--data" && args[4]=="--vehicles")
        return incident_scan(fs::u8path(args[3]),fs::u8path(args[5]));
    if (args.size()==4 && args[1]=="--water-scan" && args[2]=="--data")
        return water_scan(fs::u8path(args[3]));
    if (args.size()==2 && args[1]=="--congestion-scan") return congestion_scan();
    if (args.size()==6 && args[1]=="--jam-scan" && args[2]=="--data" && args[4]=="--vehicles")
        return jam_scan(fs::u8path(args[3]),fs::u8path(args[5]));
    if (args.size()==6 && args[1]=="--parking-scan" && args[2]=="--data" && args[4]=="--vehicles")
        return parking_scan(fs::u8path(args[3]),fs::u8path(args[5]));
    if (args.size()==4 && args[1]=="--signal-scan" && args[2]=="--data") return signal_scan(fs::u8path(args[3]));
    if (args.size()==2 && args[1]=="--traffic-scan") return traffic_scan();
    if (args.size()==2 && args[1]=="--wear-scan") return wear_scan();
    if (args.size()==2 && args[1]=="--radio-scan") return radio_scan();
    if (args.size()>1 && args[1]=="--profiles") return profiles_command(args);
    if (args.size()>1 && args[1]=="--garage") return garage_command(args);
    auto opts=parse(args);
    if (opts.help) {
        std::cout << "reht2_delivery --data ROOT [--from 0800 --to 1101] [--kg 500] [--seed 42]\n"
                     "  [--deadline SECONDS] [--close room_be09] [--event hold@TICK|cancel@TICK]\n"
                     "  [--plan | --save FILE --at TICK] [--report NEW.html]\n"
                     "  [--waybill AUTO_MECCANO 21 QUANTITY_MICRO INTEGRITY_PPB OPENING_MICRO RIVAL_ARRIVED]\n"
                     "  [--offer PRODUCT SLOT --goods MERCHANDISE.txt [--opening-micro AMOUNT]]\n"
                     "  --depot SUPPLY SLOT --goods FILE [--from GATE] [--world-tick T] [--ticket ID] [--progress-ppm N] [--player --face-gate CODE]\n"
                     "  --depot-scan --data ROOT --goods FILE --supply FILE [--seed N] [--progress-ppm N]\n"
                     "  [--race | --solo] Simulate traffic and barriers. Fuel deliveries stay solo.\n"
                     "  [--vehicles EVEHICLES] Use eligible driver variants for automatic freight competition.\n"
                     "  [--cb KEY@TICK ... | --cb-live] Radio keys: toggle next previous call back order scan yield dump help confirm.\n"
                     "  --cb-live accepts CB KEY lines during --player without --trajectory.\n"
                     "  [--traffic --vehicles EVEHICLES [--density 0..14]] Bidirectional road traffic in --race or --solo.\n"
                     "  [--lead-speed MM_S] Set the first control car to 1000..40000 mm/s without changing the seed.\n"
                     "  --ring-scan 1|2 --data ROOT  Inspect the circuit and feed directed gate and surface probes.\n"
                     "  --ring 1|2 --data ROOT [--vehicle SLOT] [--rivals N] [--grid N] [--pilot] [--ticks N]\n"
                     "         [--save FILE|--resume FILE]  Race three laps with driving keys or a pilot.\n"
                     "         [--seed N] [--invite CAMERA_M COST_M DELAY_TICKS] [--tables DIR]\n"
                     "         [--entry AX AY AZ BX BY BZ]  Sample passage into the circuit with --invite.\n"
                     "         [--fuel-ppb N | --company-load FILE [--company-save FILE]]\n"
                     "  --cut-scan --data ROOT [--save FILE|--resume FILE] Batch hidden road observations and route queries.\n"
                     "  [--map-load FILE] [--map-save FILE] Restore and record map exploration in RHTM v1.\n"
                     "  --map-scan --data ROOT [--messages Ms.txt] Read a count followed by tick and panel action.\n"
                     "  [--panel tab@TICK|p@TICK|mute@TICK|sound@TICK] [--messages Ms.txt] Enable map and pager in a race.\n"
                     "  --rock-scan --data ROOT [--save FILE|--resume FILE] Read seed count then tick action site direction lateral_mm speed_mm_s resistance_per_mille.\n"
                     "  [--road-save FILE|--road-load FILE] Persist just the --roadworks event clock and selection.\n"
                     "  [--roadworks] Enable timed road closures with --traffic.\n"
                     "  --works-map --data ROOT Read seed site count then tick x y z (metres).\n"
                     "  --works-scan --data ROOT --vehicles FILE Read site end clear count then variant link mm goal speed, optional activation tick.\n"
                     "  [--patrols] Enable independent road patrols with --traffic. Respond to radar and signal offences.\n"
                     << sky_io::help <<
                     "  [--wanted-car VARIANT] Flag the player's matching catalog variant for patrol checks.\n"
                     "  [--gang] Add an extortionist to --traffic. --cb accepts waive, escort, target, detain, truce and attack.\n"
                     "  [--parking] Model departures from hiring stands with --traffic. Load a garage for persistence.\n"
                     "  --patrol-rules Read count and (warning health distance ahead speed player post pace).\n"
                     "  --patrol-scan --data ROOT --vehicles FILE Read link goal speed gap side player start clear end post health follower signal-offset.\n"
                     "  --incident-scan --data ROOT --vehicles FILE Read link goal-index leader follower front-mm/s rear-mm/s block-until away-m leave back end.\n"
                     "  --water-scan --data ROOT Read count and (room x y z flood-frame lower) per sample.\n"
                     "  --congestion-scan Read group count, then size and (x_mm y_mm z_mm speed_mm_s local) per body.\n"
                     "  --jam-scan --data ROOT --vehicles FILE Read link goal-index variant left-until right-until end-tick.\n"
                     "  --parking-scan --data ROOT --vehicles FILE Read start count samples, then (node variant expiry), then ticks.\n"
                     "  [--signals [--signal-offset 0..3599]] Use B3D traffic lights with --traffic. Offset in 120 Hz ticks.\n"
                     "  --signal-scan --data ROOT Read count, then room x y z yaw tick.\n"
                     "  --traffic-lane-scan --data ROOT [--close ROOM] Read count, then goal x y z in metres.\n"
                     "  --traffic-route-scan --data ROOT [--close ROOM] Read count, then goal x y z check_x check_y check_z.\n"
                     "  --traffic-scan Read count, then pairs of x y z yaw (metres and radians).\n"
                     "  [--navigation] Rank by current road cost in --race or --solo. Report the next link.\n"
                     "  --route-scan STORE --data ROOT [--close ROOM] Read a count and XYZ triples on stdin.\n"
                     "  --rejoin-scan STORE --data ROOT [--close ROOM] Read a count and XYZ heading (radians) per vehicle.\n"
                     "  --activity-scan Read count, then pairs of driver number (1..12) and distance in mm.\n"
                     "  --rank-scan STORE --data ROOT [--close ROOM] Count, then finishers, active rivals, player and rival XYZ per frame.\n"
                     "  [--grip FILE] Use RHTG calibration, TECH and B3D wheel contacts. [--wet] Wet surface rows.\n"
                     "  [--equipment MASK] Service panel bits 0..18. --player accepts Horn On|Off.\n"
                     "  [--cargo-risk PPM ROLL PICK] Warehouse progress and two explicit draws.\n"
                     "  [--water] Check cab against room levels. [--fire-at TICK ...] Ignite while driving.\n"
                     "  [--radars] Read directional speed cameras from B3D in --race or --solo.\n"
                     "  --station-scan --data ROOT [--tables DIR] [--stock FILE]  Short service and fuel samples.\n"
                     "  [--stations arcade|manual] [--stock FILE] [--shop-table FILE] Enables pumps and workshops.\n"
                     "  --player: SHOP Open|Level N|Full|Option N|Repair N|All|AllRepairs|Pay|Cancel.\n"
                     "  [--fuel | --fuel-ppm 0..1000000] [--extra-tank] [--rescue-at TICK ... | --auto-rescue]\n"
                     "  Fuel and wear for --race or --solo. --player accepts 911. --auto-rescue requires --pilot.\n"
                     "  [--hud | --mph] Live dashboard and receipt. --trajectory includes a 5 Hz panel history.\n"
                     "  --report NEW.html with --race or --solo creates an offline map and dashboard replay.\n"
                     "  --depot ... [--trailer SLOT | --pickup-trailer SLOT [--trailer-gap-mm N]] T couples or releases.\n"
                     "  --depot --player [--save FILE --at TICK] [--resume FILE] Drive input journal, repeat the same options.\n"
                     "  [--world-tick N] Elapsed 120 Hz ticks at load for automatic race dispatch or --parking.\n"
                     "  [--vehicles EVEHICLES.txt [--hire VARIANT FEE_MICRO|auto [--work] | --worker ID]]\n"
                     "  [--company-load FILE] [--company-save FILE] Save after payment. Fuel and wear persist\n"
                     "  once enabled. A loaded vehicle cannot override fuel level or install an extra tank.\n"
                     "  [--entrant SLOT TICK X Y Z ...] Optional race grid from initial observations.\n"
                     "  [--entrant-pose SLOT TICK X Y Z YAW] Find a rival's own road by heading in radians.\n"
                     "  [--competitor SLOT ...] [--rival-at TICK] [--hit STRENGTH@TICK ...]\n"
                     "  --offer defaults to 0302 -> 0900. --plan uses TECH and WAY without the receiving building.\n"
                     "  freight-v1 derives the load. World events apply after the indicated driving tick.\n"
                     "  [--pilot | --player] [--trajectory] Keyboard pilot or external driver.\n"
                     "  --player: send Num+ then TICKS Release|Up|Ctrl+Up|Down Centre|Left|Right or Num-.\n"
                     "  B toggles the parking brake. X toggles reverse at rest. Up applies throttle, Down brakes.\n"
                     "  JSON feedback before each line. --trajectory batches input, saves commands and 10 Hz samples in JSON.\n"
                     "  [--contract-mm DISTANCE] Optional measured order distance for tariff isolation.\n"
                     "  RIVAL_ARRIVED is 0 or 1. Use --event cancel@TICK for Num- in transit.\n"
                     "  waybill-v1 derives mass and deadline. Automatic Num+, no save/report.\n"
                     "reht2_delivery --profiles BOOK --data ROOT --goods MERCHANDISE.txt --vehicles EVEHICLES.txt\n"
                     "  [--register NAME | --driver NAME | --delete-driver NAME --confirm]\n"
                     "  [--settings EMBLEM PORTRAIT MASTER MUSIC ENGINE SKID]\n"
                     "  [--company-load RHTC | --quick-load | --load-slot NAME] [--company-save RHTC]\n"
                     "  [--save-slot NAME [--overwrite] | --quick-save] [--exit-to menu|desktop save|discard|cancel]\n"
                     "reht2_delivery --garage VD.txt --data ROOT --goods MERCHANDISE.txt --vehicles EVEHICLES.txt\n"
                     "  (--owned VARIANT --opening-micro AMOUNT | --company-load FILE) [--company-save FILE]\n"
                     "  [--trade VARIANT | --reserve VARIANT FEE_MICRO | --collect | --browse KEYS]\n"
                     "  [--populate SEED] [--near X Y Z [--buy-here | --hire-here FEE_MICRO|auto]]\n"
                     "  [--firm] [--dismiss DRIVER_ID] [--economy SEED] [--wait-ticks N]   Standings, competing firms and debt.\n"
                     "  [--wait-ticks N [--observe X Y Z] [--supply RHTO [--dispatch DRIVER TOWN]]]\n"
                     "  [--send EMPLOYEE TOWN] [--collect-load CODE] [--exchange EMPLOYEE]\n"
                     "  [--drive TICKS D|R|N GAS BRAKE C|L|R] Per-mille pedal inputs, 120 ticks per second.\n"
                     "  --near X Y Z --call-dealer [--browse KEYS | --reserve VARIANT FEE_MICRO]\n"
                     "  --near X Y Z (--call-dealer | --call-mafia) [--order-car VARIANT]\n"
                     "  --near X Y Z --buy-here [--accept-loss] [--shop-table RESTABLE.txt]\n"
                     "  reht2_delivery --rpm-scan SLOT --data ROOT reads speeds in mm/s, outputs gear and RPM/100 for loaded and flat.\n"
                     "  reht2_delivery --wear-scan reads tyre fraction and distance in metres per interval.\n"
                     "  reht2_delivery --radio-scan reads numeric radio observations from stdin.\n"
                     "  --market-trace SEED replaces the owner options and reads a parking trace from stdin.\n"
                     "  Browse from first model. N/P next/previous, +/- cycle paints.\n"
                     "reht2_delivery --data ROOT --resume FILE [--save FILE --at TICK] [--report NEW.html]\n"
                     "ROOT is your installation with vehicle.tech, ENV/*.way and merchandise.sch.\n"
                     "Automatic courier-v1 simulation on the road graph. A paid delivery returns 0.\n";
        return 0;
    }
    const auto begin=Clock::now();
    std::ostringstream context;
    Offers offers;
    auto started=start(opts,context,offers);
    if (!started) {
        const auto& r=offers.preview;
        std::cout << std::setprecision(15) << "{\"profile\":\"freight-v1\",\"status\":\"planned\""
                  << ",\"dataset\":\"" << std::hex << r.dataset << "\",\"edition\":\"" << r.edition
                  << std::dec << "\",\"from\":\"" << r.from << "\",\"to\":\"" << r.to
                  << "\",\"kg\":" << std::llround(offers.card.lot.kg);
        card_fields(std::cout,*opts.order.bill,r,offers.card.lot,offers.card.seconds,offers);
        std::cout << "}\n";
        return 0;
    }
    auto& run=*started;
    if (offers.company && offers.company->condition()) {
        const auto& saved=*offers.company->condition();
        if (opts.equipment || opts.fuel_ppm || (opts.extra_tank && !saved.equipment.extra_tank))
            throw std::invalid_argument("condition_override");
        if (!run.resume_fuel(saved)) throw std::invalid_argument("condition_vehicle");
    } else if (opts.fuel && !run.enable_fuel(opts.fuel_ppm.value_or(1000000)/1e6,
            opts.equipment.value_or(sim::Equipment{opts.extra_tank}))) {
        throw std::invalid_argument("unsupported_fuel");
    }
    if (offers.stations && !run.enable_stations(std::move(*offers.stations),*opts.stations))
        throw std::invalid_argument("unsupported_stations");
    if (!opts.plan_only && offers.company && !offers.company->haulers().empty()) {
        std::optional<sim::FreightDesk> board;
        if (offers.carrier_board && offers.graph && run.manifest())
            board.emplace(freight_desk(std::move(*offers.carrier_board),run.manifest()->map(),
                                       *offers.graph,offers.inputs.edition,run.route().closed));
        auto road=session::RoadFleet::begin(*offers.company,run,offers.personnel,offers.specs,offers.goods,
                                             board ? &*board : nullptr,offers.rigs);
        if (!road) throw std::invalid_argument("invalid_live_fleet");
        offers.road.emplace(std::move(*road));
    }
    std::size_t rescue=0,fire=0;
    RadioFeed radio(opts.radio,offers.company ? &*offers.company : nullptr,
                    opts.world_tick.value_or(0),opts.live_radio);
    std::optional<HudFeed> hud;
    const bool map=opts.order.bill && !opts.report.empty();
    if (opts.hud) hud.emplace(offers.company ? &*offers.company : nullptr,opts.mph,opts.trajectory || map,map);
    std::size_t hit=0;
    const auto ready=Clock::now();
    if (opts.at && opts.at<=run.state().tick) throw std::invalid_argument("invalid_checkpoint_tick");
    std::ostringstream samples, standings;
    if (!map && !opts.report.empty()) sample(samples,run);
    std::size_t sky_cursor=0;
    session::WaybillPlayer pilot;
    session::PlayerCommand player{};
    player.ticks=0;
    std::vector<session::PlayerCommand> commands;
    std::array<unsigned,4> keys{};
    std::array<unsigned,3> turns{};
    double peak_offset=0;
    unsigned peak_mm=0, maximum_jump=0;
    samples << std::setprecision(12);
    std::optional<session::FreightJournal> journal,restore_journal;
    if (run.manifest() && opts.at) {
        journal=session::FreightJournal::begin(run);
        if (!journal) throw std::invalid_argument("cannot_record_manifest");
    }
    std::size_t replay_index=0;
    if (run.manifest() && !opts.resume.empty()) {
        auto bytes=adapters::read_file(opts.resume,session::FreightJournal::limit);
        restore_journal=session::FreightJournal::read({bytes.data(),bytes.size()});
        if (!restore_journal || !restore_journal->starts(run) || (opts.at && opts.at<=restore_journal->ticks()))
            throw std::invalid_argument("invalid_freight_save");
    }
    std::size_t settled=0;
    while (!opts.plan_only && !run.finished() && (!opts.at || run.state().tick<opts.at)) {
        std::optional<session::DriveKey> key;
        auto turn=model::Turn::centre;
        auto action=run.state().phase==model::Phase::offered ? model::DepotAction::load : model::DepotAction::none;
        const auto last=run.progress();
        if (opts.pilot) {
            key=pilot.decide(run);
            turn=pilot.turn(run);
            if (opts.order.instruction==model::Instruction::cancel && opts.order.at==run.state().tick+1) {
                action=model::DepotAction::drop;
                key=session::DriveKey::release;
                turn=model::Turn::centre;
            }
        } else if (opts.player) {
            if (!player.ticks) {
                if (restore_journal) player=restore_journal->commands().at(replay_index++);
                else player=next_command(run,opts.trajectory,radio,hud ? &*hud : nullptr,journal.has_value());
            }
            --player.ticks;
            key=player.pedal;
            turn=player.turn;
            action=player.action;
        }
        if (key) {
            ++keys[static_cast<std::size_t>(*key)];
            ++turns[static_cast<std::size_t>(turn)];
            if (opts.trajectory) {
                if (!commands.empty() && action==model::DepotAction::none &&
                    commands.back().action==action && commands.back().pedal==*key &&
                    commands.back().turn==turn) ++commands.back().ticks;
                else commands.push_back({1,action,*key,turn});
            }
        }
        if (journal && action!=model::DepotAction::drop && !journal->append(action,*key,turn))
            throw std::invalid_argument("invalid_freight_input");
        if (run.weather()) opts.weather.at(run.state().tick+1,sky_cursor,
            [&](sim::SkyCommand c){return run.sky_command(c);});
        if (hud) hud->sample(run);
        if (offers.travel && offers.road && run.state().tick%(2*model::hz)==0)
            offers.travel->update_fleet(offers.road->current(),offers.personnel);
        if (offers.travel) offers.travel->sample(run,opts.panel,offers.company ? &*offers.company : nullptr);
        if (offers.road) {
            if (!offers.road->step(run,action,key,turn)) throw std::runtime_error("invalid_fleet_tick");
        } else run.step(action,key,turn);
        if (run.state().tick==opts.rival_tick && opts.rival_tick) run.rival_arrived();
        while (hit<opts.hits.size() && opts.hits[hit].first==run.state().tick)
            run.impact(opts.hits[hit++].second);
        if (offers.graph && run.manifest() && !run.finished() && run.manifest()->receipts().size()!=settled) {
            settled=run.manifest()->receipts().size();
            const auto target=sim::depot_code(100*run.manifest()->cargo().front().post.target);
            if (target!=run.driver_route().to) {
                auto field=checked(assets::road_field(*offers.graph,target,run.order().closed));
                if (run.next_destination(std::move(field))) pilot=session::WaybillPlayer{};
            }
        }
        if (fire<opts.fires.size() && opts.fires[fire]==run.state().tick) {
            if (!run.ignite()) throw std::invalid_argument("invalid_fire");
            ++fire;
        }
        if (rescue<opts.rescues.size() && opts.rescues[rescue]==run.state().tick) {
            if (!run.rescue()) throw std::invalid_argument("invalid_rescue");
            ++rescue;
        } else if (opts.auto_rescue && !run.finished() && run.vehicle_use()->empty() &&
                   (run.calls().empty() || run.calls().back().paid_micro)) {
            if (!run.rescue()) throw std::invalid_argument("invalid_rescue");
        }
        if (opts.live_radio || !opts.radio.empty()) radio.step(run);
        if (restore_journal && run.state().tick==restore_journal->ticks()) {
            if (player.ticks || !restore_journal->matches(run)) throw std::invalid_argument("freight_replay_mismatch");
            restore_journal.reset();
        }
        // A roadside stop invalidates the filtered speed and steering
        // target, regardless of which command triggered the service.
        if (opts.pilot && !run.calls().empty() && run.calls().back().tick==run.state().tick)
            pilot=session::WaybillPlayer{};
        if (key) {
            const auto& s=run.state();
            if (std::abs(s.road.offset)>peak_offset) {
                peak_offset=std::abs(s.road.offset);
                peak_mm=run.progress();
            }
            maximum_jump=std::max(maximum_jump,std::max(last,run.progress())-std::min(last,run.progress()));
            if (opts.trajectory && (s.tick==1 || s.tick%12==0 || run.finished())) {
                const auto& p=s.cab;
                samples << (s.tick==1 ? "[" : ",[") << s.tick << ',' << run.progress()
                        << ',' << p.x << ',' << p.y << ',' << p.z << ',' << p.yaw << ',' << p.wheel
                        << ',' << s.drive.speed_m_s << ',' << s.road.offset << ']';
            }
        }
        if (run.race() && opts.trajectory && (run.state().tick==1 || run.state().tick%600==0 || run.finished())) {
            standings << (run.state().tick==1 ? "[" : ",[") << run.state().tick << ',' << run.place()
                      << ',' << run.progress() << ',' << std::llround(run.integrity()*1e9);
            for (const auto& r:run.race()->drivers())
                standings << ',' << (!r.start || run.state().tick<r.start ? -1ll : std::llround(r.station_m()*1000));
            standings << ']';
        }
        if (!map && !opts.report.empty() && (run.state().tick%model::hz==0 || run.finished() || run.state().tick==opts.at)) {
            samples << ',';
            sample(samples,run);
        }
    }
    if (restore_journal) throw std::invalid_argument("freight_replay_incomplete");
    if (fire!=opts.fires.size()) throw std::invalid_argument("fire_after_end");
    if (rescue!=opts.rescues.size()) throw std::invalid_argument("rescue_after_end");
    if (run.weather()) opts.weather.finish(opts.data,run.route().edition,*run.weather(),sky_cursor);
    if (hud) hud->finish(run);
    if (offers.travel && offers.road)
        offers.travel->update_fleet(offers.road->current(),offers.personnel);
    if (offers.travel) offers.travel->sample(run,opts.panel,offers.company ? &*offers.company : nullptr);
    // Continue the player from the receipt, before running the independent
    // simulation of late arrivals without a player in their way.
    std::ostringstream personnel;
    if (opts.hire || !opts.company_in.empty() || !opts.company_out.empty()) employment(personnel,run,offers,opts);
    std::vector<std::uint8_t> road_file;
    if (!opts.road_save.empty() && run.success()) {
        const auto& stream=*run.race()->stream();
        const auto& roads=*stream.network();
        road_file=session::save_road(roads,stream.roadworks(),run.route().edition,roads.events->clock+stream.elapsed());
        if (road_file.empty()) throw std::runtime_error("invalid_road_clock");
    }
    // A company carries live routes forward. A standalone report still
    // follows the rest of the field to its final result.
    const bool live=offers.company && offers.company->competition() && run.race() && !run.race()->handoff().empty();
    if (!live && run.race() && run.success() && !run.finish_race()) throw std::runtime_error("race_incomplete");
    if (!opts.panel.save.empty()) offers.travel->save_map(run.route().edition,opts.data,opts.panel.save);
    if (!road_file.empty()) adapters::publish(opts.data,opts.road_save,{road_file.data(),road_file.size()});
    if (!opts.company_out.empty() && run.success()) {
        const auto file=offers.company->save(offers.inputs);
        if (file.empty()) throw std::runtime_error("company_save_too_large");
        adapters::publish(opts.data,opts.company_out,{file.data(),file.size()},session::valid_company_file,
                          session::company_limit);
    }
    const auto end=Clock::now();
    if (opts.at) {
        if (run.finished()) throw std::invalid_argument("checkpoint_after_end");
        if (journal) {
            const auto payload=journal->save(run);
            adapters::publish(opts.data,opts.save,{payload.data(),payload.size()},
                              session::valid_freight_save,session::FreightJournal::limit);
        } else {
            const auto payload=session::checkpoint(run);
            adapters::publish(opts.data,opts.save,{payload.data(),payload.size()},valid_save);
        }
    }
    const auto status=opts.plan_only?"planned":opts.at?"saved":run.success()?"paid":"failed";
    std::ostringstream result;
    result << std::setprecision(15);
    summary(result,run,status,offers);
    result << personnel.str();
    if (offers.road) contact_fields(result,offers.road->current().contacts());
    radio.report(result);
    road_fields(result,run);
    if (hud) hud->report(result,opts.trajectory);
    if (offers.travel) offers.travel->report(result);
    if (opts.trajectory && run.race()) result << ",\"standings\":[" << standings.str() << ']';
    if (opts.pilot || opts.player) {
        result << ",\"key_ticks\":{\"release\":" << keys[0] << ",\"up\":" << keys[1]
               << ",\"kickdown\":" << keys[2] << ",\"down\":" << keys[3] << '}';
        result << ",\"steering\":{\"profile\":\"steering-v1\",\"centre\":" << turns[0]
               << ",\"left\":" << turns[1] << ",\"right\":" << turns[2]
               << ",\"peak_offset_mm\":" << std::llround(peak_offset*1000)
               << ",\"peak_at_mm\":" << peak_mm << ",\"maximum_jump_mm\":" << maximum_jump
               << ",\"odometer_mm\":" << std::llround(run.state().drive.position_m*1000)
               << ",\"yaw_urad\":" << std::llround(run.state().cab.yaw*1e6) << '}';
        if (opts.trajectory) {
            result << ",\"trajectory\":[" << samples.str() << "],\"commands\":[";
            bool first=true;
            for (const auto& c:commands) {
                if (!first) result << ',';
                first=false;
                quote(result,session::player_line(c));
            }
            result << ']';
        }
    }
    if (!opts.report.empty()) {
        std::ostringstream html;
        if (map) {
            html << race_report_begin << "{\"tick\":" << run.state().tick << ",\"status\":\"" << status
                 << "\",\"hz\":" << model::hz << ",\"cargo\":";
            quote(html,run.order().bill->cargo);
            html << ",\"from\":";
            quote(html,run.route().from);
            html << ",\"to\":";
            quote(html,run.route().to);
            html << ",\"events\":[";
            bool first=true;
            for (const auto& event:run.events()) {
                if (!first) html << ',';
                first=false;
                html << '[' << event.tick << ',';
                quote(html,event.name);
                html << ']';
            }
            html << "],\"place\":" << run.place() << ",\"transaction_micro\":" << run.transaction_micro();
            radio.report(html);
            road_fields(html,run);
            hud->report(html);
            if (offers.travel) offers.travel->report(html);
            html << ",\"points\":[";
        } else html << report_begin << result.str() << ",\"samples\":[" << samples.str() << "],\"points\":[";
        for (const auto& p : run.route().marks)
            html << (p.mm?",[":"[") << std::setprecision(12) << p.xyz[0] << ',' << p.xyz[1] << ',' << p.mm << ']';
        html << "],\"roads\":[" << context.str() << "]}" << (map ? race_report_end : report_end);
        const auto content=html.str();
        adapters::publish(opts.data,opts.report,{reinterpret_cast<const std::uint8_t*>(content.data()),content.size()});
    }
    using Micros=std::chrono::microseconds;
    std::cout << result.str() << ",\"setup_us\":" << std::chrono::duration_cast<Micros>(ready-begin).count()
              << ",\"run_us\":" << std::chrono::duration_cast<Micros>(end-ready).count()
              << ",\"peak_rss_bytes\":" << view::peak_rss() << "}\n";
    return (opts.plan_only || opts.at || run.success()) ? 0 : 3;
}
} // namespace

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    std::vector<std::string> args;
    for (int i=0;i<argc;++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    return execute(args);
} catch (const reht2::base::Diagnostic& e) {
    std::cerr << e.path << ':' << e.offset << ": " << e.field << ' ' << e.reason << '\n';
    return 1;
} catch (const std::invalid_argument& e) {
    std::cerr << e.what() << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
