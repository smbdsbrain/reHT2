#pragma once
#include <array>
#include <optional>

namespace reht2::model {

// Terrain collision is sampled every four raw grid intervals. Keep this
// lattice resident instead of performing a triangle search for each tyre.
struct Terrain {
    static constexpr unsigned side=192, stride=side+1;
    static constexpr double west=2050, south=-6000, span=3000, spacing=span/side;
    std::array<float,stride*stride> heights{};
    float at(unsigned i,unsigned j) const noexcept { return heights[i*stride+j]; }
    static bool crossed(unsigned i,unsigned j) noexcept { return ((i^j)&1u)!=0; }
    std::optional<double> height(double x,double y) const noexcept {
        if (!(x>=west && y>=south && x<=west+span && y<=south+span)) return {};
        const double u=(x-west)/spacing,v=(y-south)/spacing;
        const unsigned i=u>=side ? side-1 : static_cast<unsigned>(u);
        const unsigned j=v>=side ? side-1 : static_cast<unsigned>(v);
        const double a=at(i,j),b=at(i+1,j),c=at(i,j+1),d=at(i+1,j+1);
        const double p=u-i,q=v-j;
        const double corner=crossed(i,j) ? (p+q>1 ? p+q-1 : 0.) : (p<q ? p : q);
        return a+(b-a)*p+(c-a)*q+(d-b-c+a)*corner;
    }
};

} // namespace reht2::model
