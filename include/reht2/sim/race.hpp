#pragma once

#include <reht2/model/navigation.hpp>
#include <reht2/model/variant.hpp>
#include <reht2/sim/collision.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/sim/licences.hpp>
#include <reht2/sim/rival_motion.hpp>
#include <reht2/sim/traffic.hpp>
#include <reht2/sim/standings.hpp>

namespace reht2::sim {

// The contract clock starts on loading. The dispatch clock runs across orders.
struct Dispatch {
    std::uint64_t elapsed_ticks=0;
    std::uint32_t seed=42;
    static constexpr std::uint32_t period=59*model::hz/2;
    static constexpr unsigned initial=3, capacity=5;
    static constexpr double visibility=400.;
};

std::vector<std::uint32_t> select_rivals(const std::vector<model::VehicleSpec>& fleet,
                                        std::uint32_t player, const model::Product& product,
                                        model::FreightDistances distance, std::uint32_t seed);

// Metres per second. Positive deficit means the truck trails the player.
double pursuit_speed(double power_w_kg,double pace_m_s,double deficit_m) noexcept;

// Both controllers aim for the same entry speed. The keyboard pilot has
// pedal lag, a lane follower can request a continuous speed directly.
enum class YardControl { keyboard, lane };
double yard_speed(double remaining_m,YardControl control) noexcept;

struct Entrant {
    model::VehicleSpec vehicle;
    std::uint32_t start=1;
    std::optional<model::Location> point{};
    std::optional<model::Reentry> reentry{};
    std::optional<std::uint32_t> variant{};
    DriverId carrier=0;
};

// A chassis can occur in several liveries. Bind each independent driver
// to a catalog identity before assigning grid numbers and starting times.
std::vector<Entrant> select_drivers(const std::vector<model::VehicleSpec>& fleet,
                                    const std::vector<model::Variant>& catalog,
                                    std::uint32_t player,std::optional<std::uint32_t> owned,
                                    const model::Product&,model::FreightDistances,std::uint32_t seed);

// A live world draws from registered drivers. Include the player's employees
// only after exhausting the independent and other firms' drivers.
std::vector<Entrant> select_carriers(const std::vector<model::VehicleSpec>& fleet,
                                     const Market::Fleet&,const Carriers&,const model::Product&,
                                     model::FreightDistances,std::uint32_t seed);

enum class RivalRequest { yield, dump };
struct RivalOffer {
    unsigned driver; // one-based starting grid, independent of TECH slot and radio id
    RivalRequest request;
    std::int64_t price_micro;
    bool premium;
};
std::int64_t rival_price(double rate,bool premium,RivalRequest request) noexcept;

// Independent stream so listening or calling cannot change traffic or dispatch.
struct RivalReplies {
    bool yield=false, dump=false;
    void draw(std::uint32_t& seed) noexcept;
};

// The speed integrator uses metres on the current road. Compare with
// the common station only by distance remaining, never by local metres.
struct Approach {
    model::Reentry entry;
    std::vector<double> limits,offsets;
    double bias=0, merge=0;
    std::uint32_t joined=0;
};

struct Rival {
    model::VehicleSpec vehicle;
    model::Shipment lot;
    model::DriveState drive{};
    model::TruckPose cab{};
    std::uint32_t start=0, finish=0, retired=0;
    double initial_m=0, integrity=1;
    std::uint32_t last_hit=0;
    std::int64_t transaction_micro=0;
    double power_w_kg=0,cruise=0,shift_m=0;
    std::uint32_t conceded=0;
    bool waiting_at_signal=false;
    // On withdrawal, retired and cab mark the last tick and position.
    std::optional<model::Shipment> discarded{};
    // One-based grid numbers. A truck can give way on the right or
    // follow a faster truck on the left, never both at once.
    unsigned yield_to=0,pass_leader=0;
    bool passing=false, group_pass=false;
    std::optional<Approach> approach{};
    RivalMotion motion{};
    std::optional<std::uint32_t> variant{};
    DriverId carrier=0;
    double career_metres=0;
    bool on_branch() const noexcept { return approach && !approach->joined; }
    double station_m() const noexcept {
        return drive.position_m+(on_branch() ? approach->bias : 0.);
    }
    const model::Itinerary& course(const model::Itinerary& main) const noexcept {
        return on_branch() ? approach->entry.road : main;
    }
    double target_speed(double bend_limit,double pace,double deficit) const noexcept;
    bool running(std::uint32_t tick) const noexcept {
        return start && tick>=start && !finish && !retired;
    }
};

struct FirstDelivery {
    // Driver zero is the player. Rivals use their one-based entry number.
    unsigned driver;
    std::uint32_t tick;
    std::uint64_t licence_until;
    unsigned streak=0,grants=0;
};

enum class ContactKind { fence, rival, traffic };
struct Impact {
    std::uint32_t tick;
    ContactKind kind;
    Contact contact;
    double delta_v;
};

struct RivalSwitch {
    std::uint32_t tick;
    unsigned driver;
    bool local;
    double range; // metres between player and road position, -1 if player left
};

struct RoadFrame;

class Race {
public:
    bool prepare(const model::Itinerary&, const model::Product&, const model::Shipment&,
                 std::vector<model::Fence> walls, std::vector<Entrant> grid,
                 const std::array<model::TrafficCar,3>& traffic, std::uint32_t deadline,
                 std::optional<Dispatch> dispatch=std::nullopt,unsigned previous_wins=0);
    // Keep the original free-road plan for the isolated race control.
    bool continue_from(const Race&);
    // The local street stream follows the human. A race left to an employee
    // keeps its entrants, dispatch schedule, purchases and original clock.
    Race detached() const;
    bool recover(const Race& field,unsigned remaining);
    unsigned road_tick(unsigned tick) const noexcept { return offset_+tick; }
    void enable_yard_braking() noexcept { yard_braking_=true; }
    // The player is optional when completing other deliveries after payment.
    bool step(const model::Itinerary&, std::uint32_t tick, Motion* player,
              std::uint32_t player_mm=0,bool continue_world=false,RoadFrame* freight=nullptr,
              const Motion* distant_leader=nullptr);
    // Called after resolving the player's arrival in the same tick.
    void settle(bool player_paid, std::uint32_t seed);
    unsigned previous_wins() const noexcept { return previous_wins_; }
    const auto& first_delivery() const noexcept { return first_; }
    const auto& winner_licences() const noexcept { return licences_; }
    const auto& drivers() const noexcept { return drivers_; }
    const auto& handoff() const noexcept { return handoff_; }
    const auto& impacts() const noexcept { return impacts_; }
    const auto& switches() const noexcept { return switches_; }
    const auto& flow() const noexcept { return flow_; }
    bool enable_traffic(const model::Itinerary&,const std::vector<model::VehicleSpec>&,
                        const std::vector<model::Variant>&,std::uint32_t seed,unsigned density,
                        std::optional<model::TrafficNetwork> map=std::nullopt);
    // Initial placement for a replay with independently observed road users.
    bool place_traffic(std::uint32_t variant,std::uint32_t link,double along,std::uint32_t goal,double speed) {
        return !tick_ && stream_ && stream_->place(flow_,variant,link,along,goal,speed,fences_);
    }
    bool enable_patrols(const std::vector<model::VehicleSpec>& specs,const std::vector<model::Variant>& variants,
                        const std::vector<PatrolStart>& grid={}) {
        return !tick_ && stream_ && stream_->deploy(flow_,fences_,specs,variants,grid);
    }
    bool enable_gang(const model::Itinerary& route,const std::vector<model::VehicleSpec>& specs,
                     const std::vector<model::Variant>& variants,std::optional<PatrolStart> at) {
        return !tick_ && stream_ && stream_->gang(flow_,fences_,specs,variants,route,at);
    }
    void wanted(std::uint32_t price) noexcept { if (stream_) stream_->wanted(price); }
    void consignment(std::int64_t illicit,double value) noexcept {
        if (stream_) stream_->consignment(illicit,value);
    }
    Reception intervene(const StreetOffer& deal,bool willing) {
        return stream_ ? stream_->intervene(deal,willing) : Reception::unavailable;
    }
    const auto& access() const noexcept { return access_; }
    const auto& pursuit() const noexcept { return stream_ ? stream_->pursuit() : guard_; }
    const auto& patrols() const noexcept { return stream_ ? stream_->patrols() : post_; }
    Access::Event boundary(unsigned marker,bool permit,bool disabled) noexcept {
        const auto now=road_tick(tick_+1);
        return stream_ ? stream_->boundary(access_,marker,permit,disabled,now) :
                         access_.visit(marker,permit,disabled,post_,now);
    }
    void shelter(bool covered) noexcept {
        if (stream_) stream_->shelter(covered);
        else guard_.shelter=covered;
    }
    void paint(bool on) noexcept { if (stream_) stream_->paint(on); }
    double signal() const noexcept { return stream_ ? stream_->signal() : 0.; }
    const Contact& damage_contact() const noexcept { return peak_; }
    void report_violation() noexcept { if (stream_) stream_->report_violation(); }
    bool enable_parking(const Market&,std::uint64_t now,const std::vector<model::VehicleSpec>&,
                        const std::vector<model::Variant>&);
    const auto& stream() const noexcept { return stream_; }
    std::optional<std::pair<model::TruckPose,model::RoadPosition>> recovery(const model::Itinerary&,std::uint32_t mm) const;
    const auto& fences() const noexcept { return fences_; }
    auto fence_count() const noexcept { return fences_.size(); }
    unsigned collisions() const noexcept { return collisions_; }
    std::optional<RivalOffer> quote(unsigned driver,RivalRequest request) const noexcept;
    bool accept(const RivalOffer& offer) noexcept;
    unsigned field() const noexcept;
    unsigned finishers(std::uint32_t before) const noexcept;
    unsigned place(std::uint32_t tick, std::uint32_t progress, bool paid) const noexcept;
    bool complete() const noexcept;
    double damage_speed() const noexcept { return damage_speed_; }
    std::uint32_t tick() const noexcept { return tick_; }

private:
    // One sustained push is one impact, even while the driver holds the throttle.
    struct Touch {
        std::uint32_t tick=0;
        double nx=0,ny=0;
    };
    bool share(const model::Itinerary&,std::uint32_t,RoadFrame&,Motion*,TrafficStream::Moves&,
               std::vector<TrafficStream::PairHit>&);
    bool record(ContactKind, const Contact&, double mass, Touch&);
    Touch wall_{};
    std::array<Touch,TrafficStream::slots> traffic_hits_{};
    std::vector<Touch> rival_hits_;
    std::uint32_t next_dispatch_=0;
    void admit(const model::Itinerary&, const model::TruckPose& player);
    Fences fences_;
    std::vector<Rival> drivers_;
    std::vector<Rival> handoff_;
    unsigned previous_wins_=0;
    std::optional<FirstDelivery> first_;
    Licences licences_;
    std::uint32_t settled_=0;
    bool player_paid_=false;
    std::vector<double> limits_, offsets_, passing_room_;
    bool clear_lane(double rear,double start,double need,const Motion*,std::uint32_t player_mm) const;
    void follow_pass(unsigned index,const Motion*,std::uint32_t player_mm);
    void request_pass(unsigned index,const Motion*,std::uint32_t player_mm);
    void plan_passes(const Motion*,std::uint32_t player_mm);
    model::TruckPose path(const model::Itinerary&, double metres, double shift=0) const;
    model::TruckPose lane_target(const model::Itinerary&,const Rival&,double metres) const;
    std::vector<RoadCar> flow_=std::vector<RoadCar>(3);
    Access access_{};
    // A restricted road has air cover even with background traffic off.
    PatrolLog post_{};
    Pursuit guard_{};
    std::optional<TrafficStream> stream_;
    std::vector<Impact> impacts_;
    std::vector<RivalSwitch> switches_;
    Contact peak_{};
    double damage_speed_=0,pace_=0,lead_rate_=0;
    bool yard_braking_=false;
    unsigned collisions_=0;
    std::uint32_t tick_=0,deadline_=0,offset_=0;
    bool player_waiting_=false;
};
} // namespace reht2::sim
