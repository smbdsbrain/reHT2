#pragma once
#include <reht2/session/circuit.hpp>
#include <cmath>

namespace circle_stand {
using namespace reht2::model;

inline Circuit circle() {
    Circuit c;
    c.key=18;
    constexpr double turn=6.283185307179586,rad=72;
    c.lap.metres=turn*rad;
    auto point=[](double a) { return Location{rad*std::cos(a),rad*std::sin(a),0}; };
    for (unsigned i=0;i<=360;++i) {
        const auto angle=turn*i/360;
        c.lap.marks.push_back({point(angle),static_cast<unsigned>(std::llround(rad*angle*1000))});
    }
    for (unsigned j=0;j<c.grid.size();++j) {
        const auto a=(36.-4.*j)/rad;
        const auto p=point(a);
        c.grid[j]={{p[0],p[1],0,a+turn*.25},p,a*rad};
    }
    for (unsigned i=0;i<5;++i) {
        const auto a=(i+1)*turn/5.;
        c.gates[i]={"test",point(a),-std::sin(a),std::cos(a),0,a*rad,18,18};
    }
    for (unsigned i=0;i<3;++i) {
        const auto a=(i+.5)*turn/3;
        c.nodes[i]=point(a); c.node_m[i]=rad*a;
    }
    c.surface.push_back({{Location{-200,-200,0},Location{200,-200,0},Location{0,200,0}},1});
    return c;
}

} // namespace circle_stand
