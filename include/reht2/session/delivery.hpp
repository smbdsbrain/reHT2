#pragma once

#include <reht2/base/result.hpp>
#include <reht2/model/delivery.hpp>
#include <reht2/model/access.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/session/station.hpp>
#include <reht2/sim/radar.hpp>
#include <reht2/sim/navigation.hpp>
#include <reht2/sim/race.hpp>
#include <reht2/sim/manifest.hpp>
#include <reht2/sim/hitch.hpp>
#include <reht2/sim/radio.hpp>
#include <reht2/sim/wheels.hpp>
#include <reht2/sim/weather.hpp>

namespace reht2::sim { class Market; }

namespace reht2::model { struct TripInput; }
namespace reht2::session {
class Trip;

class Delivery;
class RoadFleet;

struct RoadCall {
    std::uint32_t tick;
    std::int64_t quote_micro, paid_micro;
    double initial, final;
    bool placed;
    std::uint32_t helper=0; // radio peer, zero for 911
};
struct RoadOffer {
    sim::Signal station;
    sim::Repair quote;
};
struct PlayerCommand {
    std::uint32_t ticks = 1;
    model::DepotAction action = model::DepotAction::none;
    DriveKey pedal = DriveKey::release;
    model::Turn turn = model::Turn::centre;
};
[[nodiscard]] std::optional<PlayerCommand> parse_player(std::string_view command) noexcept;
[[nodiscard]] std::string player_line(const PlayerCommand&);

class WaybillPlayer {
public:
    DriveKey decide(const Delivery& game) noexcept;
    model::Turn turn(const Delivery& game) noexcept;
private:
    double observed_speed_ = 0;
    DriveKey last_ = DriveKey::release;
    model::Turn steering_ = model::Turn::centre;
    std::uint32_t pedal_tick_ = 0, steering_tick_ = 0;
};

class Delivery {
public:
    enum class Start { warehouse,free_cab,roadside };
    static base::Result<Delivery> create(model::Order order, model::Itinerary road,
                                         model::VehicleSpec vehicle,Start=Start::warehouse);
    void step(model::DepotAction action = model::DepotAction::none,
              std::optional<DriveKey> command = std::nullopt,
              model::Turn turn = model::Turn::centre);
    // A world step owns both the 120 Hz contract clock and the physical cab.
    bool step_world(Trip&,const model::TripInput&,model::DepotAction=model::DepotAction::none,double wet=0.);
    bool empty_run() const noexcept { return empty_run_; }
    bool enable_world_wheels(model::WheelRig,model::Grip);
    const auto& loaded() const noexcept { return loaded_; }
    bool enable_race(std::vector<model::Fence> walls, std::vector<sim::Entrant> grid,
                     std::optional<sim::Dispatch> dispatch=std::nullopt,unsigned previous_wins=0);
    bool enable_weather(sim::Weather sky);
    bool sky_command(sim::SkyCommand command);
    const auto& weather() const noexcept { return weather_; }
    bool enable_train(sim::Train,bool roadside=false,double gap=0);
    bool tow_world(const sim::Train&);
    bool park_train();
    bool reattach();
    const auto& train() const noexcept { return train_; }
    bool entry_permit() const noexcept;
    bool enable_access(model::AccessMap);
    bool carrying() const noexcept { return !empty_run_ && (!train_ || train_->attached()); }
    bool roadside() const noexcept { return roadside_; }
    bool reversing() const noexcept { return reverse_; }
    bool parking_brake() const noexcept { return parked_; }
    bool waiting_for_tractor() const noexcept { return waiting_; }
    bool enable_manifest(sim::DepotBoard,model::DepotMap,std::optional<unsigned> face_gate={});
    bool next_destination(model::RoadField);
    const auto& manifest() const noexcept { return manifest_; }
    const model::Itinerary& driver_route() const noexcept { return onward_ ? *onward_ : route_; }
    double mass_kg() const noexcept {
        if (train_ && !train_->attached()) return train_->tractor().mass_kg;
        return manifest_ && state_.phase==model::Phase::offered ? manifest_->vehicle().mass_kg : loaded_.mass_kg;
    }
    bool set_lead_speed(std::uint32_t mm_s);
    bool enable_traffic(const std::vector<model::VehicleSpec>&,const std::vector<model::Variant>&,
                        unsigned density=12,std::optional<model::TrafficNetwork> map=std::nullopt);
    bool enable_patrols(const std::vector<model::VehicleSpec>&,const std::vector<model::Variant>&,
                        const std::vector<sim::PatrolStart>& grid={});
    bool enable_parking(const sim::Market&,std::uint64_t now,const std::vector<model::VehicleSpec>&,
                        const std::vector<model::Variant>&);
    bool finish_race();
    bool enable_wheels(model::WheelRig,model::Grip,std::vector<model::RoadFace>,bool wet=false);
    const auto& wheels() const noexcept { return wheels_; }
    bool enable_water(model::RoadWater);
    bool ignite();
    bool horn(bool pressed) noexcept;
    model::DevicePanel devices() const noexcept;
    bool enable_radars(std::vector<model::SpeedCamera>);
    const auto& speed_checks() const noexcept { return checks_; }
    bool enable_stations(model::Stations,sim::ShopMode);
    sim::ShopResult shop(sim::ShopKey);
    const auto& stations() const noexcept { return stations_; }
    auto shop_result() const noexcept { return shop_result_; }
    bool enable_fuel(double fraction=1,sim::Equipment options={});
    bool resume_fuel(const sim::Condition&);
    const auto& initial_condition() const noexcept { return initial_condition_; }
    bool rescue();
    const auto& vehicle_use() const noexcept { return usage_; }
    const auto& calls() const noexcept { return calls_; }
    std::int64_t service_spent_micro() const noexcept { return service_spent_; }
    const auto& race() const noexcept { return race_; }
    // The leg counter starts at the last change of cab. The competition
    // may already have run for part of its original delivery window.
    unsigned race_tick() const noexcept { return race_elapsed_+state_.tick; }
    sim::Reception press_radio(sim::RadioKey key,const sim::Market* market=nullptr,
                               std::uint64_t clock=0);
    const auto& radio() const noexcept { return radio_; }
    const auto& pending_offer() const noexcept { return pending_; }
    const auto& pending_help() const noexcept { return help_; }
    const auto& street_offer() const noexcept { return deal_; }
    auto radio_target() const noexcept { return mark_; }
    bool wanted_car(const model::Variant&);
    bool enable_gang(const std::vector<model::VehicleSpec>&,const std::vector<model::Variant>&,
                     std::optional<sim::PatrolStart> at=std::nullopt);
    std::int64_t stolen_micro() const noexcept {
        return race_ && race_->stream() ? race_->stream()->street().taken-prior_theft_ : 0;
    }
    std::int64_t radio_spent_micro() const noexcept { return spent_; }
    unsigned place() const noexcept;
    bool enable_navigation(model::RoadField field,bool require_navigator=false);
    bool navigating() const noexcept {
        return field_ && (!require_navigator_ || (usage_ && usage_->equipment().navigator()));
    }
    std::optional<model::Guidance> guidance() const noexcept;
    // External world events apply once at the current active driving tick.
    bool impact(double strength);
    bool rival_arrived();
    bool finished() const noexcept;
    bool success() const noexcept;
    const auto& order() const noexcept { return order_; }
    const auto& route() const noexcept { return route_; }
    const auto& state() const noexcept { return state_; }
    const auto& cars() const noexcept { return cars_; }
    const auto& events() const noexcept { return events_; }
    const auto& shipment() const noexcept { return lot_; }
    const auto& capacity() const noexcept { return loaded_.capacity; }
    double integrity() const noexcept { return integrity_; }
    bool ahead() const noexcept { return ahead_; }
    std::int64_t fee() const noexcept { return whole_cents(credit()); }
    std::int64_t opening_cents() const noexcept {
        return whole_cents(opening_micro());
    }
    std::int64_t opening_micro() const noexcept {
        return order_.bill ? static_cast<std::int64_t>(order_.bill->opening_micro) :
                             model::initial_cents*10000ll;
    }
    std::int64_t transaction_micro() const noexcept { return transaction_; }
    const auto& company_balance() const noexcept { return company_balance_; }
    std::int64_t police_spent_micro() const noexcept {
        return race_ && race_->stream() ? race_->stream()->law().spent()-prior_police_ : 0;
    }
    std::int64_t balance_micro() const noexcept {
        return opening_micro()-spent_-service_spent_-police_spent_micro()-stolen_micro()-(checks_ ? checks_->spent() : 0)+transaction_;
    }
    std::int64_t paid_cents() const noexcept {
        return whole_cents(transaction_);
    }
    double rate() const noexcept { return lot_.rate; }
    double duration() const noexcept { return duration_; }
    double charge() const noexcept;
    double gross() const noexcept;
    std::uint32_t deadline() const noexcept;
    std::uint32_t progress() const noexcept;
    model::Location position() const;
    std::array<std::uint32_t,3> traffic() const noexcept;

private:
    friend class RoadFleet;
    friend class Employment;
    Delivery() = default;
    std::optional<sim::Weather> weather_;
    bool shared_road_=false,empty_run_=false,joined_=false;
    std::int64_t prior_police_=0,prior_theft_=0;
    unsigned prior_robberies_=0;
    bool advance_world(Trip&,const model::TripInput&,model::DepotAction,double,RoadFleet*);
    std::optional<sim::Money> company_balance_;
    struct WorldStep;
    bool in_world_=false;
    void step_with(model::DepotAction,std::optional<DriveKey>,model::Turn,RoadFleet*,WorldStep* world=nullptr);
    void advance(model::DepotAction, std::optional<DriveKey>, model::Turn,RoadFleet*,WorldStep*);
    static std::int64_t whole_cents(std::int64_t amount) noexcept {
        return (amount+(amount<0 ? -5000 : 5000))/10000;
    }
    std::int64_t credit() const noexcept;
    bool damage(double strength);
    bool mark_arrival();
    void forfeit(double amount, const char* event);
    void change(model::Phase phase, const char* event);
    bool receiving() const noexcept;
    void sync_cargo();
    void toggle_hitch();
    void rear_hit(double strength);
    void move_trailer();
    void remove_cargo(const char*);
    void accept_more();
    void deliver_cargo(const model::TruckPose&);
    std::optional<sim::Manifest> manifest_;
    std::optional<sim::Train> train_;
    bool roadside_=false,waiting_=false,reverse_=false,parked_=false;
    std::optional<model::Itinerary> onward_;
    std::uint32_t race_mm_=0,race_elapsed_=0;
    bool paid_this_tick_=false;
    model::Order order_;
    model::Itinerary route_;
    KeyPedals pedals_{};
    WaybillPlayer automatic_{};
    std::optional<sim::Race> race_;
    sim::Radio radio_;
    sim::Radio::Peers peers_;
    sim::RivalReplies replies_;
    std::uint32_t radio_seed_=0, help_seed_=0;
    bool willing_=false;
    std::optional<RoadOffer> help_;
    bool service(const sim::Repair& quote,std::uint32_t helper);
    bool can_service() const noexcept;
    std::optional<sim::RivalOffer> pending_;
    std::vector<unsigned> withdrawals_; // grid numbers of confirmed dumps between road ticks
    std::optional<sim::StreetOffer> deal_;
    unsigned mark_=0;
    bool robbery_handled_=false;
    void check_load();
    void enforcement(std::int64_t prior);
    std::optional<sim::StreetOffer> terms(sim::RadioKey,const sim::Signal&) const;
    std::int64_t spent_=0, service_spent_=0;
    void reset_pedals();
    bool install(std::optional<sim::VehicleUse>);
    std::optional<sim::Condition> initial_condition_;
    std::optional<sim::SpeedChecks> checks_;
    std::optional<model::RoadField> field_;
    bool require_navigator_=false;
    unsigned road_place_=0;
    void refresh_place() noexcept;
    std::optional<sim::VehicleUse> usage_;
    model::AccessMap gates_;
    std::optional<model::RoadWater> water_;
    std::optional<sim::RunningGear> wheels_;
    bool horn_=false;
    std::optional<StationCounter> stations_;
    sim::ShopResult shop_result_=sim::ShopResult::unavailable;
    void update_station(std::optional<sim::ShopKey> key={});
    std::vector<RoadCall> calls_;
    void expire_offer() noexcept;
    bool entered_ = false;
    model::VehicleSpec loaded_{};
    std::array<model::TrafficCar,3> cars_{};
    std::uint32_t courier_fee_ = 0, deadline_ = 0;
    std::int64_t transaction_ = 0;
    model::Shipment lot_{};
    bool ahead_ = false;
    double duration_ = 0, integrity_ = 1;
    model::DeliveryState state_;
    std::vector<model::DeliveryEvent> events_;
};

} // namespace reht2::session
