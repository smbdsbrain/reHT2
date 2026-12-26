#include <reht2/session/weather_save.hpp>
#include <reht2/session/detail/record.hpp>

namespace reht2::session {
namespace {
constexpr unsigned magic=0x57544852; // RHTW
struct Record {
    std::uint64_t data,edition;
    sim::WeatherState state;
};
std::optional<Record> parse(base::ByteView bytes) {
    if (!bytes.data || bytes.size!=weather_file_size) return {};
    base::Reader r(bytes);
    if (*r.u32_le()!=magic || *r.u32_le()!=1) return {};
    Record snapshot{*r.u64_le(),*r.u64_le(),{}};
    auto& s=snapshot.state;
    s.tick=*r.u64_le();
    s.solar=*r.u64_le();
    s.options={*r.u32_le(),*r.u32_le(),*r.u32_le(),*r.u32_le(),*r.u32_le()};
    s.day=*r.u32_le();
    s.previous=*r.u32_le();
    s.transition=*r.u32_le();
    s.water=*r.u32_le();
    s.glass=*r.u32_le();
    s.stroke=*r.u32_le();
    s.flash=*r.u32_le();
    s.delay=*r.u32_le();
    const auto flags=*r.u32_le();
    s.wiping=(flags&1)!=0;
    s.thunder=(flags&2)!=0;
    s.swipe=(flags&4)!=0;
    s.lights=static_cast<model::Beam>(*r.u32_le());
    if (flags>7 || !s.valid() || *r.u32_le()!=detail::checksum({bytes.data,bytes.size-4})) return {};
    return snapshot;
}
}
bool valid_weather_file(base::ByteView bytes) { return parse(bytes).has_value(); }

std::vector<std::uint8_t> save_weather(const sim::Weather& sky,std::uint64_t edition) {
    const auto& s=sky.state();
    if (!s.valid()) return {};
    detail::Writer w;
    w.u32(magic);
    w.u32(1);
    w.u64(sky.key());
    w.u64(edition);
    w.u64(s.tick);
    w.u64(s.solar);
    w.u32(s.options.start_seconds);
    w.u32(s.options.days);
    w.u32(s.options.fair);
    w.u32(s.options.period_ms);
    w.u32(s.options.zone);
    w.u32(s.day);
    w.u32(s.previous);
    w.u32(s.transition);
    w.u32(s.water);
    w.u32(s.glass);
    w.u32(s.stroke);
    w.u32(s.flash);
    w.u32(s.delay);
    w.u32(unsigned(s.wiping)+2u*unsigned(s.thunder)+4u*unsigned(s.swipe));
    w.u32(static_cast<unsigned>(s.lights));
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

std::optional<sim::Weather> read_weather(const model::Climate& data,std::uint64_t edition,base::ByteView bytes) {
    const auto file=parse(bytes);
    if (!file || file->edition!=edition || file->data!=data.key) return {};
    return sim::Weather::resume(data,file->state);
}
} // namespace reht2::session
