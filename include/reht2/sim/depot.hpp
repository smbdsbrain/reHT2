#pragma once
#include <reht2/model/depot.hpp>
#include <reht2/sim/draws.hpp>
#include <reht2/sim/freight.hpp>

namespace reht2::model { struct Find; }
namespace reht2::sim {

// The two columns of the same loading bay turn over independently.
struct Posting {
    unsigned code=0,target=0;
    model::Body column=model::Body::none;
    model::Product goods;
    std::uint64_t issued=0,due=0,ticket=0;
    std::uint64_t left(std::uint64_t tick) const noexcept { return tick<due ? due-tick : 0; }
};
struct DepotCard {
    Posting post;
    Quote terms;
    unsigned display=0;
    std::uint64_t accepted=0;
    double integrity=1;
};
enum class DepotResult { loaded, missing, wrong_vehicle, wrong_gate, stale, busy, full, tanker, unreachable };
struct Pickup {
    DepotResult result;
    std::optional<DepotCard> card;
};

const model::DepotSite* depot_at(const model::DepotMap&,model::Location) noexcept;
std::string depot_code(unsigned value);
bool connect_depots(model::Itinerary&,const model::DepotMap&);
bool connect_receiver(model::Itinerary&,const model::DepotMap&);
std::optional<Quote> depot_quote(const model::DepotMap&,const model::VehicleSpec&,const Posting&);

std::optional<Quote> roadside_quote(model::VehicleSpec,const model::Product&,model::FreightDistances);

class DepotBoard {
public:
    using Tick=std::uint64_t;
    static constexpr Tick period=10*model::hz,quiet=20*model::hz;
    static std::optional<DepotBoard> create(std::vector<model::Product>,model::Supply,
                                             std::uint32_t seed,unsigned progress_ppm=0,
                                             std::uint64_t profile=0);
    // Time is relative to the first full board. No per-frame polling.
    bool advance(Tick);
    Tick now() const noexcept { return now_; }
    const auto& postings() const noexcept { return rows_; }
    const Posting* lookup(unsigned code,model::Body) const noexcept;
    std::vector<Posting> list(unsigned town,model::Body) const;
    std::optional<DepotCard> preview(const model::DepotMap&,const model::VehicleSpec&,
                                     unsigned code,bool scanner=false) const;
    Pickup take(const model::DepotMap&,const model::VehicleSpec&,unsigned code,
                Tick ticket,bool scanner=false);
    Pickup take_at(const model::DepotMap&,model::Location,const model::VehicleSpec&,
                   unsigned code,Tick ticket,bool scanner=false);
    const auto& cargo() const noexcept { return cargo_; }
    // Restore a previously accepted ordinary order after a change of cab.
    // The advertised offer at the gate may already have turned over.
    bool inherit(const model::DepotMap&,const model::VehicleSpec&,const DepotCard&);
    // A roadside lot occupies the driver's sheet but never removes a bay offer.
    bool collect(const model::Find&,model::Location,const model::VehicleSpec&,model::FreightDistances);
    // Release the single ticket after the physical receiver or a terminal failure.
    bool finish_one(Tick ticket) noexcept;
    unsigned unload_at(const model::DepotMap&,model::Location);
    unsigned progress() const noexcept { return progress_; }
    std::uint64_t profile() const noexcept { return profile_; }
    unsigned revisions() const noexcept { return revisions_; }
private:
    friend class Manifest;
    explicit DepotBoard(std::uint32_t seed):draws_(seed) {}
    using Row=std::optional<Posting>;
    void refresh(Tick);
    unsigned choose(unsigned town,const std::vector<unsigned>& options,bool destinations);
    WorldDraws draws_;
    std::vector<model::Product> goods_;
    std::array<std::vector<unsigned>,2*model::freight_towns> pools_{};
    std::vector<unsigned> fuel_,targets_,stations_;
    std::vector<Row> rows_=std::vector<Row>(model::posting_count);
    Tick now_=0,next_=0;
    std::optional<Tick> loaded_;
    std::uint64_t profile_=0;
    unsigned progress_=0,revisions_=0;
    std::vector<DepotCard> cargo_;
    unsigned vehicle_=0;
};
} // namespace reht2::sim
