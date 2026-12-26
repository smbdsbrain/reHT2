#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/sim/commerce.hpp>
#include <reht2/sim/economy.hpp>
#include <reht2/session/cab.hpp>
#include <reht2/sim/encounter.hpp>
#include <reht2/sim/collision.hpp>

namespace reht2::session {
class CircuitGame;
class RoadFleet;
struct FleetStep;
struct CompanyInputs {
    std::uint64_t dataset=0,edition=0,vehicles=0,goods=0;
};
inline constexpr std::size_t company_limit=4*1024*1024;
bool valid_company_file(base::ByteView bytes);

struct HirePlan {
    unsigned node=0,variant=0;
    sim::Money advance=0,cost=0;
    std::uint64_t total=0,after=0,until=0;
    bool wins() const noexcept { return total && after*100>=total*51; }
};

struct WorkerPosition {
    std::uint32_t tick;
    model::Location position;
};
struct WorkReport {
    std::uint64_t distance_mm=0, renewals=0;
    sim::Money wages=0, transaction=0, returned=0;
    std::uint32_t ticks=0;
    bool left=false, delivered=false;
    sim::Money expenses=0;
};

// Continuation from one paid race. The player's receipt is immutable.
// All subsequent cash and licence changes live in the personnel ledger.
class Employment {
public:
    static constexpr sim::DriverId player=1;
    static std::optional<Employment> start(const model::Variant& vehicle,sim::Money cash);
    const auto& garage() const noexcept { return garage_; }
    const auto& condition() const noexcept { return condition_; }
    sim::Title title() const noexcept { return title_; }
    bool register_car(Delivery& trip) const;
    const auto& collection() const noexcept { return collection_; }
    sim::Valuation valuation(const model::ShopTable* table=nullptr) const noexcept;
    sim::DealStatus order_vehicle(const sim::SalesDesk&,std::uint32_t variant,const model::DealerCatalog&,
                                  const sim::Market::Fleet&,bool confirm=true);
    sim::DealStatus deal(const model::DealerCatalog& catalog,const std::vector<model::Variant>& fleet,
                         sim::DealRequest request,const model::ShopTable* table=nullptr);
    bool populate(const model::ParkingSites& sites,const sim::Market::Fleet& fleet,std::uint32_t seed,
                  sim::Population counts={});
    const auto& market() const noexcept { return market_; }
    const sim::Stand* approach(const model::Location& position);
    sim::DealStatus buy_here(const model::Location& position,const model::DealerCatalog& catalog,
                             const sim::Market::Fleet& fleet,const model::ShopTable* table=nullptr,
                             bool drop_load=false);
    // The personnel contract and the employee's first destination must
    // succeed together. An unassigned truck cannot consume a licence.
    sim::HireStatus recruit(const model::Location&,const sim::Market::Fleet&,const model::DepotMap&,
                            unsigned seed,const sim::FreightDesk* desk=nullptr,
                            const model::RoadWindow* area=nullptr,const sim::Motion* parked=nullptr);
    std::optional<HirePlan> next_hire(const sim::Market::Fleet&) const;
    sim::HireStatus hire_here(const model::Location& position,const sim::Market::Fleet& fleet,
                              sim::Money fee,bool indexed=false);
    static std::optional<Employment> after(const Delivery& delivery,std::uint64_t elapsed_ticks=0);
    bool receive(const Delivery& delivery,const sim::Market::Fleet* fleet=nullptr,
                 const sim::FreightDesk* desk=nullptr);
    bool receive(const CircuitGame& game,const sim::Market::Fleet* fleet=nullptr,
                 sim::FreightDesk* desk=nullptr);
    unsigned consecutive_wins() const noexcept { return wins_; }
    unsigned circuit_wins() const noexcept { return consecutive_wins(); }
    std::vector<std::uint8_t> save(CompanyInputs inputs) const;
    static base::Result<Employment> load(base::ByteView bytes,CompanyInputs inputs,
                                         const std::vector<model::Variant>& variants,
                                         const model::ParkingSites& sites={});
    sim::Release dismiss(sim::DriverId driver,bool confirm=true);
    const auto& debt() const noexcept { return debt_; }
    const auto& competition() const noexcept { return competition_; }
    bool open_competition(const sim::Market::Fleet&,std::uint32_t seed);
    sim::Carriers carriers(const sim::Market::Fleet&,sim::DriverId working=0) const;
    const auto& contacts() const noexcept { return contacts_; }
    const auto& haulers() const noexcept { return haulers_; }
    // Populate new worlds explicitly. Earlier saves retain their assigned jobs.
    bool launch(const sim::Market::Fleet&,std::uint32_t seed,bool buyers=false);
    // One controlled shopping decision at the player's stand.
    bool buyers(const model::Location&,const sim::Market::Fleet&,const RoadFleet* road=nullptr);
    bool populated() const noexcept { return population_.has_value(); }
    bool rolling() const noexcept { return population_ && population_->rolling; }
    std::uint32_t population_seed(std::uint32_t otherwise) const noexcept {
        return population_ ? population_->seed : otherwise;
    }
    // The catalog link is a possible combination. Only an assigned rear
    // follows the truck when the player exchanges cabs with a driver.
    const model::Variant* trailer(std::uint32_t variant) const noexcept;
    const model::Variant* coupled(sim::DriverId,std::uint32_t variant) const noexcept;
    const model::Variant* player_trailer() const noexcept {
        return garage_ ? coupled(player,garage_->owned.id) : nullptr;
    }
    double articulation() const noexcept { return population_ ? population_->angle : 0.; }
    const auto& control() const noexcept { return control_; }
    std::vector<FleetMarker> markers(const sim::Market::Fleet&) const;
    bool exchange(sim::DriverId employee,const sim::Market::Fleet&);
    bool send(sim::DriverId employee,unsigned town,const sim::Market::Fleet&,std::uint32_t seed);
    bool collect(unsigned code,sim::FreightDesk&);
    bool drive(CabInput,unsigned ticks,const sim::Market::Fleet&,
               const std::vector<model::VehicleSpec>&,const std::vector<model::Product>&,
               const std::vector<model::WheelRig>* rigs=nullptr);
    auto supply() const noexcept { return supply_; }
    bool dispatch(sim::DriverId,unsigned town,const sim::Market::Fleet&,std::uint32_t seed);
    bool wait(std::uint64_t ticks,const sim::Market::Fleet&,sim::FreightDesk* desk=nullptr,
              const model::Location* observer=nullptr);
    bool post(sim::Money amount);
    std::optional<sim::Standings> table(const sim::Market::Fleet&) const;
    // The championship event is raised only on the first winning update.
    sim::DriverId update_standings(const sim::Market::Fleet&);
    sim::DriverId champion() const noexcept { return champion_; }
    const auto& roster() const noexcept { return roster_; }
    auto now() const noexcept { return now_; }
    bool invite(sim::DriverId driver,sim::Candidate terms,sim::Money cash=0);
    sim::HireStatus hire(sim::DriverId driver,bool confirm=true);
    std::optional<WorkReport> work(sim::DriverId driver,Delivery& job,
                                   std::vector<WorkerPosition>* track=nullptr,
                                   const sim::Market::Fleet* fleet=nullptr,
                                   std::optional<std::uint32_t> player_slot={});
private:
    friend class RoadFleet;
    friend class Shift;
    friend struct FleetStep;
    Employment()=default;
    std::optional<sim::Garage> garage_;
    sim::Title title_;
    std::optional<sim::Collection> collection_;
    std::map<sim::DriverId,sim::Title> employee_titles_;
    sim::DealStatus purchase(const model::Variant&,sim::Title,const model::ShopTable*,
                             const model::Location* bay,bool drop_load);
    bool valid_sales() const;
    std::optional<sim::Condition> condition_;
    std::optional<sim::Market> market_;
    sim::Companies roster_;
    std::uint64_t now_=0;
    unsigned wins_=0;
    sim::DriverId champion_=0;
    sim::Debt debt_;
    std::optional<sim::Competition> competition_;
    sim::Haulage haulers_;
    struct PopulationState {
        std::uint32_t seed;
        std::map<std::uint32_t,model::Variant> trailers;
        // Normally the player starts solo and every AI tractor has a rear.
        // Bit (carrier - 1) reverses that default for that particular cab.
        std::uint64_t exceptions=0;
        double angle=0;
        bool rolling=false;
    };
    std::optional<PopulationState> population_;
    bool valid_combinations() const;
    bool bind_population(const sim::Market::Fleet&,std::uint32_t seed);
    void enlist(const sim::Carrier&,std::uint64_t now,unsigned town);
    sim::Contacts contacts_;
    std::optional<Control> control_;
    bool driving() const noexcept { return control_ && control_->order; }
    void park(model::TruckPose);
    bool expire_order(std::uint64_t);
    std::uint64_t supply_=0;
    std::vector<sim::DriverId> protected_cabs() const;
    void departure(const sim::Carrier&,std::uint64_t at,bool dismissed=false);
    bool advance_jobs(std::uint64_t from,std::uint64_t until,sim::Carriers&,
                      sim::Standings&,const sim::Market::Fleet&,sim::FreightDesk* desk=nullptr,const model::Location* observer=nullptr,
                      FleetStep* frame=nullptr);
    bool busy(std::uint32_t variant) const noexcept;
    bool check_balance();
    bool record_race(const Delivery&,const sim::Market::Fleet&,std::uint64_t start,sim::FreightDesk*);
    struct RaceBill {
        const model::Itinerary& route;
        std::uint64_t due;
        unsigned seed,cargo;
    };
    bool post_racer(RaceBill,const sim::Market::Fleet&,const sim::CareerLeg&,
                    const sim::Rival* pending,sim::Carriers&,const sim::Standings&);
    bool settle(const Delivery&,const sim::Market::Fleet*,sim::FreightDesk*,bool live=false);
};
} // namespace reht2::session
