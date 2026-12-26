#pragma once
#include <reht2/sim/traffic.hpp>
#include <cmath>
#include <ostream>

namespace delivery_io {
template<class Road>
inline void pursuit(std::ostream& out,const Road& stream) {
    const auto& p=stream.pursuit();
    const auto& a=p.air;
    if (!a.sorties && !p.fired && !p.cut_ins) return;
    constexpr const char* names[]={"ground","climb","follow","hover","intercept","depart"};
    out << ",\"pursuit\":{\"air\":\"" << names[static_cast<unsigned>(a.phase)] << "\""
        << ",\"sorties\":" << a.sorties << ",\"calls\":" << a.warnings
        << ",\"warning\":" << stream.patrols().warning << ",\"stops\":" << stream.patrols().complied
        << ",\"intercepts\":" << a.intercepts << ",\"departures\":" << a.departures
        << ",\"hidden\":" << a.hidden << ",\"sight\":" << int(a.sight)
        << ",\"altitude_mm\":" << std::llround(a.cab.z*1000.)
        << ",\"shots\":" << p.fired << ",\"hits\":" << p.hits << ",\"blocked\":" << p.blocked
        << ",\"cuts\":" << p.cut_ins << "}";
}
} // namespace delivery_io
