#include <reht2/session/trip_tape.hpp>
#include <reht2/session/detail/record.hpp>

namespace reht2::session {
namespace {
constexpr std::uint32_t magic=0x55544852; // RHTU
std::uint32_t pack(const InputRun& r) {
    const auto p=r.input.pedals;
    return p.throttle | (p.brake<<10) | (static_cast<unsigned>(p.selector)<<20) |
        (unsigned(r.input.horn)<<22) | (unsigned(r.parked)<<23) |
        (p.manual<<27) | (unsigned(p.ignition_off)<<31);
}
bool valid(const model::TripInput& i) {
    return i.steer>=-1000 && i.steer<=1000 && i.pedals.valid();
}
bool switch_key(sim::SkyAction k) {
    using A=sim::SkyAction;
    return k==A::high || k==A::low || k==A::wiper || k==A::off;
}
}
bool TripTape::sample(model::TripInput input,bool park) {
    if (ticks_>=max_ticks || !valid(input)) return false;
    InputRun sample{1,input,park};
    if (!runs_.empty() && runs_.back().input.steer==input.steer && pack(runs_.back())==pack(sample))
        ++runs_.back().count;
    else runs_.push_back(sample);
    ++ticks_;
    return true;
}
bool TripTape::device(sim::SkyAction k) {
    if (!switch_key(k) || switches_.size()>=RoadDesk::limit) return false;
    switches_.emplace_back(ticks_,k);
    return true;
}
std::vector<std::uint8_t> TripTape::save(std::uint64_t start,std::uint64_t end,const RoadDesk& desk,unsigned visited,const HeldControls& held) const {
    if (!ticks_ || visited>32) return {};
    detail::Writer w;
    unsigned version=1;
    for (const auto& run:runs_) if (pack(run)>>27) version=2;
    if (held.active()) version=3;
    w.u32(magic); w.u32(version);
    w.u64(start); w.u64(end);
    w.u32(ticks_); w.u32(visited);
    w.u32(static_cast<unsigned>(runs_.size()));
    w.u32(static_cast<unsigned>(desk.log().size()));
    w.u32(static_cast<unsigned>(switches_.size()));
    for (const auto& r:runs_) {
        w.u32(r.count); w.u32(pack(r)); w.u32(static_cast<unsigned>(r.input.steer+1000));
    }
    for (const auto& r:desk.log()) {
        if (!r.tick || r.tick>ticks_) return {};
        w.u32(r.tick);
        if (auto key=std::get_if<sim::RadioKey>(&r.key)) {
            w.u32(1+static_cast<unsigned>(*key)); w.u32(0);
        } else if (auto shop=std::get_if<sim::ShopKey>(&r.key)) {
            w.u32(32+static_cast<unsigned>(shop->action)); w.u32(shop->value);
        } else { w.u32(0); w.u32(0); }
    }
    for (auto sw:switches_) { w.u32(sw.first); w.u32(static_cast<unsigned>(sw.second)); w.u32(0); }
    if (version==3) {
        const auto words=held.encode();
        if (!HeldControls::decode(words,ticks_)) return {};
        for (auto v:words) w.u32(v);
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

std::optional<TripTape> TripTape::read(base::ByteView data) {
    if (!data.data || data.size<48 || data.size>limit) return {};
    base::Reader r(data);
    if (r.u32_le()!=magic) return {};
    const auto version=*r.u32_le();
    if (version<1 || version>3) return {};
    TripTape tape;
    tape.start_=*r.u64_le(); tape.end_=*r.u64_le();
    const auto ticks=*r.u32_le();
    tape.visited_=*r.u32_le();
    const auto runs=*r.u32_le(),commands=*r.u32_le(),switches=*r.u32_le();
    if (!ticks || ticks>max_ticks || !runs || runs>ticks || tape.visited_>32 ||
        commands>RoadDesk::limit || switches>RoadDesk::limit ||
        data.size!=48+(version==3 ? 24 : 0)+12ull*(runs+commands+switches)) return {};
    for (unsigned i=0;i<runs;++i) {
        const auto count=*r.u32_le(),bits=*r.u32_le(),steer=*r.u32_le();
        if (!count || count>ticks-tape.ticks_ || (bits&0x07000000u) || (version==1 && bits>>27) || steer>2000) return {};
        model::TripInput in{{static_cast<model::Selector>((bits>>20)&3),bits&1023,(bits>>10)&1023,(bits>>27)&15,bool(bits>>31)},
                            static_cast<int>(steer)-1000,bool(bits&(1u<<22))};
        if (!valid(in)) return {};
        tape.runs_.push_back({count,in,bool(bits&(1u<<23))});
        tape.ticks_+=count;
    }
    if (tape.ticks_!=ticks) return {};
    if (version==2) {
        bool extended=false;
        for (const auto& run:tape.runs_) extended|=bool(pack(run)>>27);
        if (!extended) return {};
    }
    for (unsigned i=0;i<commands;++i) {
        const auto at=*r.u32_le(),type=*r.u32_le(),v=*r.u32_le();
        if (!at || at>ticks || (i && at<tape.commands_.back().first)) return {};
        RoadKey k;
        if (type>=32 && type<=32+static_cast<unsigned>(sim::ShopAction::cancel)) {
            k=sim::ShopKey{static_cast<sim::ShopAction>(type-32),v};
            const auto back=road_key(road_name(k));
            if (!back || std::get<sim::ShopKey>(*back).value!=v) return {};
        } else if (v || type>1+static_cast<unsigned>(sim::RadioKey::target)) return {};
        else if (type) k=static_cast<sim::RadioKey>(type-1);
        tape.commands_.emplace_back(at,k);
    }
    for (unsigned i=0;i<switches;++i) {
        const auto at=*r.u32_le();
        const auto k=static_cast<sim::SkyAction>(*r.u32_le());
        if (at>ticks || (i && at<tape.switches_.back().first) || !switch_key(k) || *r.u32_le()) return {};
        tape.switches_.emplace_back(at,k);
    }
    if (version==3) {
        HeldControls::Words words;
        for (auto& v:words) v=*r.u32_le();
        const auto keys=HeldControls::decode(words,ticks);
        if (!keys) return {};
        tape.controls_=*keys;
    }
    if (r.u32_le()!=detail::checksum({data.data,data.size-4})) return {};
    return tape;
}
bool valid_trip_tape(base::ByteView data) { return TripTape::read(data).has_value(); }
} // namespace reht2::session
