#include <reht2/session/map_save.hpp>
#include <reht2/session/detail/record.hpp>

#include <cstring>
#include <utility>

namespace reht2::session {

std::vector<std::uint8_t> save_map(const sim::Shortcuts& map,std::uint64_t edition) {
    detail::Writer w;
    w.bytes={'R','H','T','M'};
    w.u32(1);
    w.u64(map.survey().dataset);
    w.u64(edition);
    const auto& state=map.memory();
    w.u32(static_cast<std::uint32_t>(state.opened.size()));
    w.u32(static_cast<std::uint32_t>(state.visits.size()));
    for (auto id:state.opened) w.u32(id);
    for (const auto& pair:state.visits) {
        w.u32(pair.first);
        w.u32(pair.second.branch);
        const auto& bounds=pair.second.bounds;
        for (auto* p:{&bounds.low,&bounds.high}) for (double value:*p) {
            std::uint64_t bits;
            static_assert(sizeof(bits)==sizeof(value));
            std::memcpy(&bits,&value,sizeof(bits));
            w.u64(bits);
        }
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

bool valid_map_file(base::ByteView bytes) {
    if (!bytes.data || bytes.size<36 || bytes.size>map_save_limit) return false;
    base::Reader r(bytes);
    if (std::memcmp(r.bytes(4)->data,"RHTM",4) || r.u32_le()!=1u) return false;
    (void)r.bytes(16);
    const auto n=*r.u32_le(),drivers=*r.u32_le();
    if (n>100000 || drivers>sim::Shortcuts::max_drivers || bytes.size!=36+4*n+56*drivers) return false;
    (void)r.bytes(r.remaining()-4);
    return r.u32_le()==detail::checksum({bytes.data,bytes.size-4});
}

bool load_map(sim::Shortcuts& map,std::uint64_t edition,base::ByteView bytes) {
    if (!valid_map_file(bytes)) return false;
    base::Reader r(bytes);
    (void)r.bytes(8);
    if (r.u64_le()!=map.survey().dataset || r.u64_le()!=edition) return false;
    const auto n=*r.u32_le(),drivers=*r.u32_le();
    sim::Shortcuts::Memory state;
    for (unsigned i=0;i<n;++i) state.opened.push_back(*r.u32_le());
    for (unsigned i=0;i<drivers;++i) {
        const auto driver=*r.u32_le();
        sim::Shortcuts::Visit v{*r.u32_le(),{}};
        for (auto* p:{&v.bounds.low,&v.bounds.high}) for (auto& x:*p) {
            const auto value=r.f64_le();
            if (!value) return false;
            x=*value;
        }
        if (!state.visits.emplace(driver,v).second) return false;
    }
    return map.restore(std::move(state));
}

} // namespace reht2::session
