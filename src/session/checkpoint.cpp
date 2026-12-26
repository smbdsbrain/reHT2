#include <reht2/session/checkpoint.hpp>
#include <reht2/session/detail/record.hpp>

#include <cmath>
#include <cstring>
#include <utility>

namespace reht2::session {
namespace {
using detail::Writer;
using detail::checksum;
base::Diagnostic invalid(const char* reason) { return {"checkpoint",0,"save",reason}; }
constexpr std::uint32_t version = 1;
}

Checkpoint checkpoint(const Delivery& run) {
    Writer w;
    const auto& ord = run.order();
    if (ord.bill) return {}; // RHTD v1 has no representation for an external offer.
    const auto& s = run.state();
    w.bytes = {'R','H','T','D'};
    w.u32(version);
    w.u32(0);
    w.u64(run.route().dataset);
    w.u64(run.route().edition);
    w.string(ord.from);
    w.string(ord.to);
    w.string(ord.closed);
    w.u32(ord.seed);
    w.u32(ord.kilograms);
    w.u32(ord.seconds);
    w.u32(static_cast<std::uint32_t>(ord.instruction));
    w.u32(ord.at);
    w.u32(s.tick);
    w.u32(static_cast<std::uint32_t>(s.phase));
    w.u32(s.since);
    w.u32(s.cargo);
    w.u32(s.received);
    w.u32(static_cast<std::uint32_t>(s.balance)); // courier-v1 only
    w.u32(s.following_ticks);
    w.u32(s.hold_until);
    w.u64(s.drive.tick);
    w.u32(s.drive.gear);
    w.u32(s.drive.events);
    w.u64(static_cast<std::uint64_t>(std::llround(s.drive.position_m*1e6)));
    w.u64(static_cast<std::uint64_t>(std::llround(s.drive.speed_m_s*1e6)));
    w.u64(static_cast<std::uint64_t>(std::llround(s.drive.rpm*1e6)));
    w.u32(static_cast<std::uint32_t>(run.fee()));
    w.u32(run.route().length());
    for (auto mm : run.traffic()) w.u32(mm);
    const auto size = w.bytes.size()+4;
    for (unsigned i=0;i<4;++i) w.bytes[8+i]=static_cast<std::uint8_t>(size>>(8*i));
    w.u32(checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

base::Result<Resume> read_checkpoint(base::ByteView bytes) {
    if (!bytes.data || bytes.size<16 || bytes.size>checkpoint_limit) return invalid("save_size");
    base::Reader r(bytes);
    if (std::memcmp(r.bytes(4)->data,"RHTD",4)) return invalid("save_magic");
    if (r.u32_le()!=version) return invalid("save_version");
    if (r.u32_le()!=bytes.size) return invalid("save_size");
    base::Reader trailer({bytes.data+bytes.size-4,4});
    if (trailer.u32_le()!=checksum({bytes.data,bytes.size-4})) return invalid("save_checksum");
    Resume out{};
    auto text = [&](std::string& field) {
        const auto n = r.u32_le();
        if (!n || *n>64) return false;
        const auto v = r.bytes(*n);
        if (!v) return false;
        field.assign(reinterpret_cast<const char*>(v->data),v->size);
        return true;
    };
    if (r.remaining()<16) return invalid("save_truncated");
    out.dataset = *r.u64_le();
    out.edition = *r.u64_le();
    auto& o = out.order;
    // 6 input/time words, 22 snapshot words, one checksum.
    if (!text(o.from) || !text(o.to) || !text(o.closed) || r.remaining()!=29*4)
        return invalid("save_layout");
    o.seed = *r.u32_le();
    o.kilograms = *r.u32_le();
    o.seconds = *r.u32_le();
    const auto event = *r.u32_le();
    if (event>2) return invalid("unsupported_event");
    o.instruction = static_cast<model::Instruction>(event);
    o.at = *r.u32_le();
    out.tick = *r.u32_le();
    if (!out.tick || out.tick>model::hz*model::max_seconds) return invalid("save_tick");
    return out;
}

base::Result<Delivery> restore(const Checkpoint& file, model::Itinerary course, model::VehicleSpec van) {
    auto parsed = read_checkpoint({file.data(),file.size()});
    if (auto* error=std::get_if<base::Diagnostic>(&parsed)) return *error;
    const auto& req = std::get<Resume>(parsed);
    if (req.dataset!=course.dataset || req.edition!=course.edition) return invalid("save_dataset");
    auto loaded = Delivery::create(req.order,std::move(course),std::move(van));
    if (auto* error=std::get_if<base::Diagnostic>(&loaded)) return *error;
    auto& run = std::get<Delivery>(loaded);
    while (!run.finished() && run.state().tick<req.tick) run.step();
    if (run.finished() || checkpoint(run)!=file) return invalid("save_state_mismatch");
    return loaded;
}
} // namespace reht2::session
