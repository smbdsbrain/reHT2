#pragma once
#include <reht2/model/chart.hpp>
#include <reht2/presentation/map.hpp>
#include <reht2/presentation/truck.hpp>

namespace reht2::presentation {
// The sheet stays fixed between scene changes. Its arrow follows the interpolated cab.
struct Sheet {
    MapFrame area{};
    std::size_t paper=0,arrow=0;
    unsigned places=0,roads=0;
    bool recenter(const model::TripState&) const noexcept;
    void update(TruckFrame&,float aspect,const model::TripState& before,
                const model::TripState& now,double alpha,bool compact=false) const;
};
Sheet append_chart(model::Scene&,const TravelMap&,const model::RoadChart&,
                   const model::Trail&,const model::TripState&);
} // namespace reht2::presentation
