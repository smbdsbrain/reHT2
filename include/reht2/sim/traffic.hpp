#pragma once

#include <reht2/model/variant.hpp>
#include <reht2/sim/collision.hpp>
#include <reht2/sim/traffic_path.hpp>
#include <reht2/sim/signals.hpp>
#include <reht2/sim/market.hpp>
#include <reht2/sim/patrol.hpp>
#include <reht2/sim/intervention.hpp>
#include <reht2/sim/pursuit.hpp>
#include <reht2/sim/access.hpp>
#include <reht2/sim/roadworks.hpp>

namespace reht2::sim {

enum class PassPhase { cruise, signal_left, moving_left, alongside, signal_right, moving_right };

struct PassState {
    PassPhase phase=PassPhase::cruise;
    std::uint32_t leader=0, since=0, retry=0;
    double fraction=0., end=0., deadline=0.;
    bool aborting=false, merge_clear=false;
    bool active() const noexcept { return phase!=PassPhase::cruise; }
    int signal() const noexcept;
    double offset() const noexcept;
    model::TruckPose shifted(model::TruckPose) const noexcept;
};

struct Departure {
    enum class Phase { offer, preparing, blocked, driving, arrived, unreachable };
    static constexpr unsigned delay=20*model::hz;
    std::uint32_t node=0;
    std::uint64_t expires=0;
    Phase phase=Phase::offer;
    std::uint32_t released=0, blocked_ticks=0;
    bool near_player=false;
    bool ready(std::uint64_t now) const noexcept {
        return now>=expires && now-expires>=delay;
    }
};

struct QueueResponse {
    static constexpr unsigned alert_after=5*model::hz;
    unsigned waited=0;
    std::uint32_t starts=0;
    double from=0.,obstacle=0.;
    bool active() const noexcept { return starts!=0; }
    double offset(double at) const noexcept;
    int signal(double at) const noexcept;
    model::TruckPose shifted(model::TruckPose,double at) const noexcept;
};

struct Backout {
    // At 120 Hz, compare elapsed whole ticks before adding the next step.
    static constexpr unsigned delay=5*model::hz, duration=3*model::hz;
    static constexpr double slow=2., lower=4., upper=8.;
    enum class Pedal { neutral, throttle, brake };
    unsigned sampled=0,remaining=0;
    Pedal pedal=Pedal::neutral;
    bool step(double speed,bool permitted,bool rear_clear) noexcept;
};

struct RoadRecovery {
    enum class Phase { normal, braking, stopped, reversing, departing, shifting };
    Phase phase=Phase::normal;
    std::uint32_t partner=0, since=0;
    Backout reverse{};
    bool active() const noexcept { return phase!=Phase::normal; }
};

struct RoadImpact {
    std::uint32_t tick=0,first=0,second=0;
    double impulse=0,first_dv=0,second_dv=0,x=0,y=0;
};

struct IncidentCounts {
    std::uint32_t pairs=0,episodes=0,barriers=0,stops=0,backouts=0,interrupted=0,resumed=0;
    std::uint32_t submerged=0,withdrawn=0;
    RoadImpact last{};
};

// Metres on the delivery road increase from the loading gate to the receiver.
// A driver facing the opposite direction still advances with positive speed.
// A negative speed indicates backing up after an impact.
struct RoadCar {
    double station=0, speed=0, cruise=0, exit=0;
    model::TruckPose cab{};
    bool reverse=false;
    std::uint32_t variant=0, slot=0, revision=0, born=0;
    model::VehicleKind kind=model::VehicleKind::car;
    model::Body body=model::Body::car;
    double mass=1500, acceleration=1.5;
    // A scheduled car measures station on its own continuous trip. In this
    // case reverse records the relative heading at first sight only.
    std::optional<TrafficPosition> route{};
    bool shared=false;
    std::uint32_t rooms=0, last_near=0;
    std::optional<double> delivery_m{};
    PassState pass{};
    bool waiting=false;
    std::optional<Departure> departure{};
    bool local=false;
    QueueResponse queue{};
    RoadRecovery recovery{};
    std::optional<Patrol> patrol{};
    bool gang=false;
    double cut=0;
    bool priority() const noexcept { return patrol && patrol->response.priority; }
    bool physical() const noexcept { return live() && (!patrol || local); }
    double offset() const noexcept { return queue.active() ? queue.offset(station) : pass.offset()+cut; }
    model::TruckPose shifted(model::TruckPose p,double at) const noexcept {
        return queue.active() ? queue.shifted(p,at) : pass.shifted(p);
    }
    bool parked() const noexcept { return departure && !departure->released; }
    bool live() const noexcept { return !route && reverse ? station>exit : station<exit; }
};

struct RoadUser {
    model::TruckPose cab;
    double speed=0;
    std::optional<double> delivery_m{};
    bool local=true;
    RearSweep rear{};
};

struct Congestion {
    static constexpr unsigned period=92*model::hz/10;
    static constexpr double slow=5.,radius=20.;
    std::uint32_t samples=0,episodes=0,suppressed=0,horns=0,detours=0,returns=0,cancelled=0;
    unsigned neighbours=0;
    bool active() const noexcept { return neighbours>2; }
    void sample(const RoadUser*,std::size_t,const std::vector<RoadCar>&);
};

struct TrafficSight {
    double forward=0, lateral=0;
    bool facing=false, lead=false;
};
TrafficSight traffic_sight(const model::TruckPose& eye,const model::TruckPose& other) noexcept;
// Nearest point of the occupied pin-to-axle segment inside our lane.
std::optional<double> rear_gap(const model::TruckPose& eye,const RoadUser& other) noexcept;
double trailer_limit(const model::TruckPose& eye,double speed,const RoadUser& other) noexcept;
double following_limit(double ahead,double gap,double speed,double clearance=10.) noexcept;
double stopping_limit(double gap,double deceleration,double margin) noexcept;
double queue_limit(double ahead,double gap,double speed) noexcept;
bool traffic_candidate(const model::Variant&) noexcept;
model::TruckPose road_lane(const model::Itinerary&,double metres,double offset);

struct TrafficCounts {
    std::uint32_t created=0, removed=0, oncoming=0, peak=0;
    std::uint32_t following=0, braking=0, stopped=0, contacts=0, contact_ticks=0;
    std::array<std::uint32_t,3> classes{};
    std::uint32_t yielding=0;
    std::uint32_t departures=0, joins=0, turns=0, renewed=0, longest=0;
    std::uint32_t pass_started=0, pass_completed=0, pass_cancelled=0, pass_blocked=0;
    std::array<std::uint32_t,static_cast<std::size_t>(PassBlock::clear)> rejected{};
};

class TrafficStream {
public:
    static constexpr unsigned capacity=14, stand_limit=20, patrol_limit=15;
    static constexpr unsigned slots=capacity+stand_limit+patrol_limit;
    static_assert(slots<=64);
    using Moves=std::array<Motion,slots>;
    bool prepare(const model::Itinerary&,const Fences&,const std::vector<model::VehicleSpec>&,
                 const std::vector<model::Variant>&,std::uint32_t seed,unsigned density);
    bool connect(const model::Itinerary&,model::TrafficNetwork);
    // Retain every live road user, path, light clock and patrol between
    // contracts. Only lane offsets and correspondence with the WAY change.
    bool continue_from(const TrafficStream&,std::vector<RoadCar>&);
    // Start an observed vehicle on a specified road before the first tick.
    bool place(std::vector<RoadCar>&,std::uint32_t variant,std::uint32_t link,double along,
               std::uint32_t goal,double speed,const Fences&);
    // An empty grid requests a full patrol shift, seeded independently of civilian traffic.
    bool deploy(std::vector<RoadCar>&,const Fences&,const std::vector<model::VehicleSpec>&,
                const std::vector<model::Variant>&,const std::vector<PatrolStart>& grid={});
    const auto& pursuit() const noexcept { return pursuit_; }
    Access::Event boundary(Access& state,unsigned marker,bool permit,bool disabled,unsigned now) noexcept {
        const auto result=state.visit(marker,permit,disabled,patrols_,now);
        if (marker==2) independent_alert_=false;
        return result;
    }
    void shelter(bool covered) noexcept { pursuit_.shelter=covered; }
    const auto& patrols() const noexcept { return patrols_; }
    void paint(bool on) noexcept { stealth_=on; }
    double signal() const noexcept { return detector_fraction_; }
    const auto& law() const noexcept { return law_; }
    const auto& street() const noexcept { return street_; }
    void consignment(std::int64_t illicit,double value) noexcept;
    void wanted(std::uint32_t price) noexcept { wanted_=price; }
    auto wanted() const noexcept { return wanted_; }
    Reception intervene(const StreetOffer&,bool willing);
    bool gang(std::vector<RoadCar>&,const Fences&,const std::vector<model::VehicleSpec>&,
              const std::vector<model::Variant>&,const model::Itinerary&,std::optional<PatrolStart> at);
    void report_violation() noexcept {
        if (patrols_.deployed) { independent_alert_=true; patrols_.report(); }
    }
    void accident(const std::vector<RoadCar>&,const model::Itinerary&,std::uint32_t mm,
                  const Motion& human,const Motion& other,const Contact&,bool police);
    void clear_violation() noexcept { if (!patrols_.restricted()) patrols_.warning=0; independent_alert_=false; }
    const auto& incidents() const noexcept { return incidents_; }
    const auto& congestion() const noexcept { return jam_; }
    // Add occupied hiring stands without consuming through traffic slots.
    bool park(std::vector<RoadCar>&,const Market&,std::uint64_t now,
              const std::vector<model::VehicleSpec>&,const std::vector<model::Variant>&);
    const auto& parking_clock() const noexcept { return parking_clock_; }
    const auto& network() const noexcept { return map_; }
    // All drivers decide from the same previous state. No player after payment.
    void update(const model::Itinerary&,std::vector<RoadCar>&,std::uint32_t tick,
                std::optional<double> player_m,const RoadUser* users,std::size_t count,Moves&,const Fences* walls=nullptr);
    void freight_impact(RoadCar&,const Contact&) const;
    struct PairHit { std::size_t earlier,later; Contact hit; };
    void commit(std::vector<RoadCar>&,Moves&,const Fences&,const std::vector<PairHit>* pairs=nullptr);
    double right(double station) const noexcept;
    double right(const model::Itinerary&,double station) const;
    unsigned detours() const noexcept { return detours_; }
    std::uint32_t elapsed() const noexcept { return tick_; }
    const auto& roadworks() const noexcept { return works_; }
    const model::RoadSite* worksite() const noexcept {
        return map_ && map_->events ? map_->events->current() : nullptr;
    }
    double work_limit(const model::TruckPose& p) const noexcept {
        const auto* site=worksite();
        return site ? WorkLane::project(*site,p).limit(*site) : 1e9;
    }
    bool select_worksite(unsigned number) { return map_ && works_.select(*map_,number); }
    Contact resolve_walls(Motion&,const Fences&) const noexcept;
    // Distance to a crossing with a moving vehicle from another lane.
    std::optional<double> crossing(const model::Itinerary&,const RoadUser&,const RoadCar&,
                                   std::size_t index) const;
    const model::TrafficSignals* lights() const noexcept {
        return map_ && !map_->signals.rooms.empty() ? &map_->signals : nullptr;
    }
    const auto& signals() const noexcept { return signals_; }
    double signal_limit(const model::Itinerary&,const RoadUser&,std::uint32_t tick) const noexcept;
    void observe_signals(const model::Itinerary&,double metres,const Motion&,SignalUser,bool& waiting,
                         const std::vector<RoadCar>* observers=nullptr);
    const auto& counts() const noexcept { return counts_; }
private:
    struct Span {
        double offset=0, limit=28, opposite=28, reverse_end=0;
        unsigned weight=0;
        bool two_way=false;
    };
    unsigned draw(unsigned bound) noexcept;
    bool place_as(std::vector<RoadCar>&,const RoadCar&,std::uint32_t,double,std::uint32_t,double,const Fences&);
    bool spawn(const model::Itinerary&,std::vector<RoadCar>&,std::uint32_t tick,
               double player_m,const RoadUser* users,std::size_t count);
    model::TruckPose pose(const model::Itinerary&,double station,bool reverse) const;
    struct Site {
        std::uint32_t link;
        double along;
        model::Location point;
        unsigned weight;
    };
    void plan_queue(std::vector<RoadCar>&,std::uint32_t,const RoadUser*,std::size_t,const Fences*);
    RoadWorks works_{};
    unsigned selected_site_=0,detours_=0;
    bool work_clear(const model::TruckPose&,double) const noexcept;
    PatrolLog patrols_{};
    Pursuit pursuit_{};
    TrafficLaw law_{};
    Intervention street_{};
    std::int64_t illicit_=0;
    double load_value_=0.;
    std::uint32_t wanted_=0,decision_=0;
    bool new_load_=false,gang_started_=false;
    unsigned chance() noexcept;
    void watch(std::vector<RoadCar>&,const RoadUser*);
    bool independent_alert_=false;
    static bool seen(const std::vector<RoadCar>&,const model::TruckPose&) noexcept;
    bool stealth_=false;
    double detector_fraction_=0;
    std::uint32_t patrol_seed_=0;
    double patrol_pace_=0.;
    unsigned patrol_draw(unsigned bound) noexcept;
    bool respond(std::vector<RoadCar>&,const RoadUser*);
    void advance_patrol(RoadCar&,TrafficPath&,std::size_t);
    IncidentCounts incidents_{};
    // Last impulse between two live revisions. A contact can lapse for
    // a few physics steps as the side and rear sections slide past.
    std::array<std::array<std::uint32_t,slots>,slots> last_hit_{};
    void impact(RoadCar&,RoadCar&,const Contact&,bool begin);
    double recover(RoadCar&,double target,const std::vector<RoadCar>&,const RoadUser*,std::size_t,
                   const Fences*,const TrafficPath&);
    Congestion jam_{};
    void plan_passes(std::vector<RoadCar>&,std::uint32_t,const RoadUser*,std::size_t,const Fences*);
    void update_pass(RoadCar&,std::uint32_t);
    void remove(RoadCar&);
    void assign(RoadCar&,std::uint32_t tick);
    static std::optional<RoadCar> describe(const model::Variant&,const std::vector<model::VehicleSpec>&);
    bool can_leave(const RoadCar&,const TrafficPath&,const std::vector<RoadCar>&,
                   const RoadUser*,std::size_t,const Fences*) const;
    std::optional<std::uint64_t> parking_clock_;
    std::uint32_t tick_=0;
    bool populate(std::vector<RoadCar>&,std::uint32_t,const RoadUser*,std::size_t,const Fences*);
    void advance(RoadCar&,const TrafficPath&);
    std::optional<model::TrafficNetwork> map_;
    std::vector<Site> sites_;
    struct Common { double start=-1; bool forward=false; };
    std::vector<Common> common_;
    void match_road(RoadCar&) const noexcept;
    std::array<TrafficPath,slots> paths_{};
    std::array<bool,slots> final_{};
    std::vector<Span> spans_;
    std::array<std::vector<RoadCar>,3> fleet_{};
    std::uint32_t seed_=0;
    unsigned density_=0;
    bool started_=false;
    std::array<model::TruckPose,slots> requested_{};
    std::array<double,slots> proposed_{},yield_at_{};
    // Each slot records hit partners from the preceding tick. Its own
    // bit is reserved for a static barrier.
    std::array<std::uint64_t,slots> touching_{};
    std::array<std::uint32_t,slots> occupant_{};
    SignalClock clock_{};
    std::array<SignalCounts,3> signals_{};
    TrafficCounts counts_{};
};
} // namespace reht2::sim
