#include <reht2/session/road_save.hpp>
#include <reht2/session/detail/record.hpp>

#include <cmath>
#include <cstring>

namespace reht2::session {
namespace {
// The TECH/WAY dataset alone doesn't identify the collision geometry.
std::uint32_t layout(const model::TrafficNetwork& map) {
    detail::Writer w;
    const auto point=[&](const model::Location& p) {
        for (auto v:p) w.u64(static_cast<std::uint64_t>(std::llround(v*1000.)));
    };
    w.string(map.closed);
    for (const auto& s:map.events->sites) {
        w.string(s.id);
        w.string(s.key);
        point(s.focus);
        if (s.fall) for (const auto& f:s.fall->frames) {
            for (const auto* mesh:{&f.road,&f.rock}) {
                w.u32(static_cast<std::uint32_t>(mesh->size()));
                for (const auto& tri:*mesh) for (const auto& p:tri) point(p);
            }
            for (const auto& p:f.signs) point(p);
        }
        for (const auto& line:s.walls) {
            point(line.a);
            point(line.b);
        }
    }
    return detail::checksum({w.bytes.data(),w.bytes.size()});
}
} // namespace

std::vector<std::uint8_t> save_road(const model::TrafficNetwork& map,const sim::RoadWorks& schedule,
                                    std::uint64_t edition,std::uint64_t clock) {
    const auto s=schedule.phase(clock);
    if (!map.events || map.events->active!=s.active || clock<map.events->clock || clock>=s.next) return {};
    detail::Writer w;
    w.bytes={'R','H','T','W'};
    w.u32(1);
    w.u64(map.dataset);
    w.u64(edition);
    w.u32(layout(map));
    w.u64(s.clock);
    w.u64(s.next);
    for (const auto n:{s.active,s.cursor,s.cycles,s.changes,s.deferred,s.tries,s.draws}) w.u32(n);
    for (auto n:s.random) w.u32(n);
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

std::optional<model::RoadPhase> read_road(const model::TrafficNetwork& map,std::uint64_t edition,base::ByteView bytes) {
    if (!map.events || bytes.size!=road_save_size || !bytes.data) return {};
    base::Reader r(bytes);
    if (std::memcmp(r.bytes(4)->data,"RHTW",4) || r.u32_le()!=1u ||
        r.u64_le()!=map.dataset || r.u64_le()!=edition || r.u32_le()!=layout(map)) return {};
    sim::RoadPhase s;
    s.clock=*r.u64_le();
    s.next=*r.u64_le();
    for (auto* n:{&s.active,&s.cursor,&s.cycles,&s.changes,&s.deferred,&s.tries,&s.draws}) *n=*r.u32_le();
    for (auto& n:s.random) n=*r.u32_le();
    if (r.remaining()!=4 || r.u32_le()!=detail::checksum({bytes.data,bytes.size-4})) return {};
    return s;
}

bool load_road(model::TrafficNetwork& map,sim::RoadWorks& schedule,std::uint64_t edition,base::ByteView bytes) {
    auto s=read_road(map,edition,bytes);
    return s && schedule.restore(map,*s);
}

} // namespace reht2::session
