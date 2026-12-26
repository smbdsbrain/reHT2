#pragma once
#include <reht2/model/roadside.hpp>
#include <reht2/model/depot.hpp>
#include <reht2/model/variant.hpp>
#include <reht2/sim/draws.hpp>
#include <reht2/sim/navigation.hpp>
#include <array>

namespace reht2::sim {
// Distinct from the car market. IDs remain stable until an object leaves.
class Roadside {
public:
    using Tick=std::uint64_t;
    static constexpr unsigned cargo_range=20,view=200,avoid=720;
    static constexpr unsigned parking_seconds=900,parking_metres=2000;
    static constexpr Tick period=10*model::hz;
    static std::optional<Roadside> create(std::vector<model::StandPoint>,
        const std::vector<model::Variant>&,const std::vector<model::Product>&,unsigned seed,Tick now);
    const auto& objects() const noexcept { return objects_; }
    const auto& sites() const noexcept { return sites_; }
    unsigned revisions() const noexcept { return revisions_; }
    unsigned removed() const noexcept { return removed_; }
    Tick now() const noexcept { return now_; }
    const model::Find* near(model::Location,bool trailer,double range) const noexcept;
    const model::Find* find(unsigned serial) const noexcept;
    bool take(unsigned serial,model::Location);
    bool release(model::Find,model::TruckPose);
    bool advance(Tick,model::Location);
    static bool fits(model::PadKind,model::FindKind) noexcept;
    static const char* visual(unsigned spot) noexcept;
    static const char* name(model::FindKind) noexcept;
    static std::uint64_t ticket(const model::Find& f) noexcept {
        return (std::uint64_t{1}<<63)|f.serial;
    }
private:
    explicit Roadside(unsigned seed):draws_(seed) {}
    void fill(const model::Location*);
    std::vector<model::StandPoint> sites_;
    std::vector<model::Find> objects_;
    std::vector<unsigned> tank_,box_,goods_;
    std::optional<unsigned> fuel_;
    WorldDraws draws_;
    unsigned next_trailer_=101000,next_hidden_=241000,next_crate_=231000;
    std::array<unsigned,14> cars_{};
    unsigned revisions_=0,removed_=0;
    Tick now_=0,next_=0;
};

// Begin at a physical RNOD, attach only the receiving event at the far end.
// Do not charge a fictitious journey from a nearby warehouse to the RNOD.
std::optional<model::Itinerary> from_roadside(const model::Find&,const model::RoadField&,
    const model::DepotMap&,std::uint64_t edition,const model::RoadField* minor=nullptr);
} // namespace reht2::sim
