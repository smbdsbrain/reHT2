#pragma once

#include <reht2/session/employment.hpp>

namespace reht2::session {

// One tick of concurrent motion. The road and the vehicle catalogue
// belong to the caller. No store or device is consulted by the solver.
struct FleetStep {
    const std::vector<model::VehicleSpec>& specs;
    const std::vector<model::Product>& goods;
    sim::Motion& human;
    sim::Contact peak{};
    struct Origin {
        sim::DriverId id;
        model::TruckPose before;
        std::uint64_t travel,total_um,local_um;
    };
    std::vector<Origin> origins;
    sim::Race* race=nullptr;
    const model::Itinerary* route=nullptr;
    sim::RoadContacts* road=nullptr;
    std::uint32_t race_tick=0,player_mm=0;
    bool keep_running=false;
    std::vector<sim::RoadUser> neighbours{};
    std::array<bool,sim::regular_drivers+2> street_loss{};
    RoadFleet* company=nullptr;
    std::array<bool,sim::regular_drivers+2> won{};
    const std::vector<model::WheelRig>* rigs=nullptr;
    std::map<sim::DriverId,sim::Train>* trailers=nullptr;
    bool prepare(const Employment&,const sim::Carriers&,std::uint64_t now);
    double limit(const sim::Haul&) const;
    bool resolve(Employment&,const sim::Carriers&,std::uint64_t tick);
    void remember(sim::DriverId,const sim::Haul&);
    static bool correct(sim::Haul&,const sim::Motion&);
    static void strike(sim::VehicleUse&,const sim::Motion&,const sim::Contact&);
};

// A field belongs to a particular carried ticket, not to the employee
// who happens to drive the truck. Only the active cab owns a traffic stream.
struct CompanyRace {
    sim::Race field;
    model::Itinerary route;
    std::uint64_t ticket,due;
    unsigned cargo,seed,slot,radio_seed,help_seed;
    bool ahead;
};
using CompanyRaces=std::map<sim::DriverId,CompanyRace>;

// A candidate change of control. The caller first streams the target room
// and verifies wheel contact. A rejected candidate leaves both drivers intact.
struct Handover {
    Employment owner;
    sim::DepotBoard board;
    Cab seat;
    unsigned town=0;
    std::optional<sim::DepotCard> load;
    std::uint64_t due=0;
    CompanyRaces away{};
    std::optional<CompanyRace> returning{};
    std::map<sim::DriverId,sim::Train> trailers{};
    std::optional<sim::Train> incoming{};
    std::uint64_t travel=0;
    bool from_file=false;
    std::uint64_t ignition=0;
};

// A delivery and its company share a physical clock. The live accounts
// remain private until the same successful receipt is committed.
// Keep the bound Delivery and any desk's map and planner alive in place.
class RoadFleet {
public:
    static std::optional<RoadFleet> begin(const Employment&,Delivery&,const sim::Market::Fleet&,
        const std::vector<model::VehicleSpec>&,const std::vector<model::Product>&,
        const sim::FreightDesk* desk=nullptr,const std::vector<model::WheelRig>& rigs={});
    // The local race clock restarts at a loading gate. Traffic, company
    // and offer clocks continue. A zero ticket is an unladen drive.
    // A standalone bill taken from a colleague can move between the
    // garage and the physical road. A live race needs the full journal.
    static std::optional<Handover> reopen(const Employment&,const sim::FreightDesk&,
                                          const std::vector<model::Product>&);
    std::optional<Employment> working_copy(const Delivery&) const;
    std::optional<Handover> exchange(const Delivery&,sim::DriverId employee,const model::RoadWindow&) const;
    bool join(Delivery&,Trip&,const Delivery* prior,std::uint64_t ticket,const Handover* change=nullptr,
              const RoadFleet* continuing=nullptr,const model::Find* pickup=nullptr);
    const auto& races() const noexcept { return away_; }
    const auto& trailers() const noexcept { return trailers_; }
    bool reserve(sim::Carriers&) const;
    bool drive(Delivery&,Trip&,model::TripInput,model::DepotAction,double wet);
    const auto& desk() const noexcept { return desk_; }
    auto ticket() const noexcept { return ticket_; }
    bool individual() const noexcept { return individual_; }
    std::optional<Employment> checkpoint(const Delivery&,bool remember_cab=false) const;
    const auto& current() const noexcept { return current_; }
    const auto& road_contacts() const noexcept { return contacts_; }
    bool commit(Employment&,const Delivery&);
    bool step(Delivery&,model::DepotAction action=model::DepotAction::none,
              std::optional<DriveKey> command=std::nullopt,model::Turn turn=model::Turn::centre);
private:
    friend class Delivery;
    friend class Employment;
    bool give_order(const Delivery&,Employment&,const sim::DepotCard&,bool same_driver) const;
    static bool take_order(Handover&,const sim::FreightDesk&,const std::vector<model::Product>&);
    bool individual_=false;
    std::uint64_t travel_=0;
    CompanyRaces away_;
    std::map<sim::DriverId,sim::Train> trailers_;
    void move_trailers();
    static bool occupy(sim::Carriers&,const sim::Race&);
    bool advance_fields(FleetStep&,std::uint64_t);
    bool settle_fields();
    bool withdrawals(const Delivery&,Employment&,sim::Carriers&) const;
    bool before_step(Delivery&);
    bool results(const sim::Race&,Employment::RaceBill,bool closing);
    explicit RoadFleet(const Employment&,const Delivery&);
    bool move(Delivery&,sim::Motion&,std::uint32_t player_mm=0);
    bool settle_tick();
    bool accounts(Delivery&);
    bool joined_=false;
    std::uint64_t ticket_=0;
    Employment current_;
    const Delivery* run_;
    std::vector<std::uint8_t> opening_;
    std::uint64_t start_=0;
    sim::Carriers pool_;
    sim::Standings ranks_;
    sim::Market::Fleet fleet_;
    std::vector<model::VehicleSpec> specs_;
    std::vector<model::WheelRig> rigs_;
    std::vector<model::Product> goods_;
    std::optional<sim::FreightDesk> desk_;
    sim::Contact peak_{};
    sim::RoadContacts contacts_{};
    bool failed_=false,committed_=false;
};
} // namespace reht2::session
