#pragma once

#include <reht2/assets/fingerprint.hpp>
#include <reht2/base/result.hpp>
#include <reht2/sim/company.hpp>
#include <reht2/sim/encounter.hpp>
#include <cmath>
#include <charconv>
#include <ostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace delivery_io {
namespace base=reht2::base;
namespace assets=reht2::assets;
template<class T=std::uint32_t> T number(const std::string& str) {
    T n=0;
    const auto end = str.data()+str.size();
    const auto result = std::from_chars(str.data(),end,n);
    if (result.ec!=std::errc{} || result.ptr!=end) throw std::invalid_argument("invalid_number");
    return n;
}

template<class T> T checked(base::Result<T> result) {
    if (auto* error=std::get_if<base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

inline void string_value(std::ostream& out,const std::string& value) {
    constexpr char digits[]="0123456789abcdef";
    out << '"';
    for (char byte:value) {
        const auto c=static_cast<unsigned char>(byte);
        if (c<32 || c=='"' || c=='\\' || c=='<' || c=='>' || c=='&')
            out << "\\u00" << digits[c>>4] << digits[c&15];
        else out << static_cast<char>(c);
    }
    out << '"';
}

inline std::uint64_t table_key(const std::vector<std::uint8_t>& data) {
    assets::Fingerprint key;
    for (auto v:data) key.byte(v);
    return key.value();
}

inline const char* hire_status(reht2::sim::HireStatus status) {
    using S=reht2::sim::HireStatus;
    switch (status) {
    case S::hired: return "hired";
    case S::declined: return "declined";
    case S::unknown: return "unknown";
    case S::self: return "self";
    case S::busy: return "busy";
    case S::ineligible: return "ineligible";
    case S::no_licence: return "no_licence";
    case S::funds: return "funds";
    case S::no_logo: return "no_logo";
    case S::overflow: return "overflow";
    }
    throw std::runtime_error("invalid_hire_status");
}

inline void contact_fields(std::ostream& out,const reht2::sim::Contacts& contacts) {
    if (!contacts.count) return;
    const auto& last=contacts.last;
    const auto& h=last.hit;
    out << ",\"encounters\":{\"count\":" << contacts.count << ",\"lost\":" << contacts.lost
        << ",\"active\":" << contacts.touching.size() << ",\"tick\":" << last.tick
        << ",\"drivers\":[" << last.a << ',' << last.b << "],\"dv_mm_s\":["
        << std::llround(last.first*1000) << ',' << std::llround(last.second*1000)
        << "],\"impulse_mNs\":" << std::llround(h.impulse*1000)
        << ",\"normal_ppm\":[" << std::llround(h.nx*1e6) << ',' << std::llround(h.ny*1e6)
        << "],\"point_mm\":[" << std::llround(h.x*1000) << ',' << std::llround(h.y*1000)
        << "],\"time_ppm\":" << std::llround(h.time*1e6) << '}';
}

int garage_command(const std::vector<std::string>& args);
int profiles_command(const std::vector<std::string>& args);
} // namespace delivery_io
