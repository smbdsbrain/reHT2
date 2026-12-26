#include <reht2/session/career_tape.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/employment.hpp>

namespace reht2::session {
namespace {
constexpr std::uint32_t magic=0x4b544852; // RHTK, little endian
constexpr unsigned header=56;
constexpr unsigned max_name=40;
using Action=model::DepotAction;
bool valid(Action action) {
    return action==Action::none || action==Action::load || action==Action::drop;
}
bool valid(const CareerMark& m) {
    return valid(m.pending) && m.visited<=32 && m.pickup<32 &&
        (!m.aim || (m.aim<=1004 && m.aim%100>=1 && m.aim%100<=4));
}
bool valid(std::string_view k,std::uint64_t v) {
    if (k.empty() || k.size()>max_name) return false;
    if (k=="ticket") return true;
    if (k=="aim") return v<=1004 && v%100>=1 && v%100<=4;
    if (k=="order" || k=="mafia" || k=="dismiss" || k=="exchange" || k=="approach") return v<=0xffffffffu;
    if (k=="device") {
        using A=sim::SkyAction;
        return v==unsigned(A::off) || v==unsigned(A::low) || v==unsigned(A::high) || v==unsigned(A::wiper);
    }
    if (v) return false;
    if (k=="collect" || k=="hitch" || k=="load" || k=="drop" || k=="hire" || k=="buyers" || k=="buy" || k=="depart" || k=="visited" || k=="inspect") return true;
    if (k.substr(0,5)!="road/") return false;
    auto key=road_key(k.substr(5));
    return key && road_name(*key)==k.substr(5);
}
unsigned pack(const CareerRun& r) {
    const auto p=r.input.pedals;
    return p.throttle | (p.brake<<10) | (unsigned(p.selector)<<20) |
           (unsigned(r.input.horn)<<22) | (unsigned(r.parked)<<23) |
           (unsigned(r.action)<<24) | (unsigned(r.pilot)<<26) |
           (p.manual<<27) | (unsigned(p.ignition_off)<<31);
}
bool valid(const CareerRun& r) {
    return r.input.pedals.valid() && r.input.steer>=-1000 && r.input.steer<=1000 && valid(r.action);
}
bool same(const CareerRun& a,const CareerRun& b) {
    return a.input.steer==b.input.steer && pack(a)==pack(b);
}
}
std::optional<CareerTape> CareerTape::begin(std::vector<std::uint8_t> bytes) {
    if (!valid_company_file({bytes.data(),bytes.size()})) return {};
    CareerTape t;
    t.company_=std::move(bytes);
    return t;
}
bool CareerTape::event(std::string name,std::uint64_t value) {
    if (commands_.size()>=max_events || !valid(name,value)) return false;
    commands_.push_back({ticks_,std::move(name),value});
    return true;
}
bool CareerTape::sample(model::TripInput input,Action action,bool parked,bool pilot) {
    const CareerRun r{1,input,action,parked,pilot};
    if (ticks_>=max_ticks || !valid(r)) return false;
    if (!runs_.empty() && same(runs_.back(),r)) ++runs_.back().count;
    else {
        if (runs_.size()>=max_runs) return false;
        runs_.push_back(r);
    }
    ++ticks_;
    return true;
}
std::vector<std::uint8_t> CareerTape::save(CareerMark m,const HeldControls& held) const {
    if (!valid(m) || company_.empty()) return {};
    detail::Writer w;
    unsigned version=1;
    for (const auto& run:runs_) if (pack(run)>>27) version=2;
    if (held.active()) version=3;
    w.u32(magic); w.u32(version);
    w.u64(m.start); w.u64(m.end);
    w.u32(ticks_); w.u32(m.visited); w.u32(m.pickup); w.u32(m.aim);
    w.u32(unsigned(m.pending) | (unsigned(m.initial_load)<<2) | (unsigned(m.parked)<<3));
    w.u32(static_cast<unsigned>(company_.size()));
    w.u32(static_cast<unsigned>(runs_.size()));
    w.u32(static_cast<unsigned>(commands_.size()));
    w.bytes.insert(w.bytes.end(),company_.begin(),company_.end());
    for (const auto& r:runs_) {
        w.u32(r.count); w.u32(pack(r)); w.u32(static_cast<unsigned>(r.input.steer+1000));
    }
    for (const auto& e:commands_) { w.u32(e.tick); w.u64(e.value); w.string(e.name); }
    if (version==3) {
        const auto words=held.encode();
        if (!HeldControls::decode(words,ticks_)) return {};
        for (auto v:words) w.u32(v);
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    if (w.bytes.size()>limit) return {};
    return std::move(w.bytes);
}
std::optional<CareerTape> CareerTape::read(base::ByteView data) {
    if (!data.data || data.size<header+4 || data.size>limit) return {};
    base::Reader outer(data);
    auto body=*outer.bytes(data.size-4);
    if (outer.u32_le()!=detail::checksum(body)) return {};
    base::Reader r(body);
    if (r.u32_le()!=magic) return {};
    const auto version=*r.u32_le();
    if (version<1 || version>3) return {};
    CareerTape t;
    auto& m=t.mark_;
    m.start=*r.u64_le(); m.end=*r.u64_le();
    const auto ticks=*r.u32_le();
    m.visited=*r.u32_le(); m.pickup=*r.u32_le(); m.aim=*r.u32_le();
    const auto flags=*r.u32_le();
    m.pending=static_cast<Action>(flags&3);
    m.initial_load=flags&4; m.parked=flags&8;
    const auto size=*r.u32_le(),runs=*r.u32_le(),events=*r.u32_le();
    if (flags>15 || !valid(m) || size>company_limit || ticks>max_ticks ||
        runs>max_runs || runs>ticks || events>max_events ||
        r.remaining()<size+12ull*runs+17ull*events) return {};
    const auto company=*r.bytes(size);
    if (!valid_company_file(company)) return {};
    t.company_.assign(company.data,company.data+size);
    for (unsigned i=0;i<runs;++i) {
        const auto count=*r.u32_le(),bits=*r.u32_le(),steer=*r.u32_le();
        if (!count || count>ticks-t.ticks_ || (version==1 && bits>>27) || steer>2000) return {};
        CareerRun x{count,{{static_cast<model::Selector>((bits>>20)&3),bits&1023,(bits>>10)&1023,(bits>>27)&15,bool(bits>>31)},
                    static_cast<int>(steer)-1000,bool(bits&(1u<<22))},
                    static_cast<Action>((bits>>24)&3),bool(bits&(1u<<23)),bool(bits&(1u<<26))};
        if (!valid(x) || (i && same(t.runs_.back(),x))) return {};
        t.runs_.push_back(x);
        t.ticks_+=count;
    }
    if (t.ticks_!=ticks) return {};
    if (version==2) {
        bool extended=false;
        for (const auto& run:t.runs_) extended|=bool(pack(run)>>27);
        if (!extended) return {};
    }
    for (unsigned i=0;i<events;++i) {
        if (r.remaining()<16) return {};
        const auto at=*r.u32_le();
        const auto arg=*r.u64_le();
        const auto n=*r.u32_le();
        if (!n || n>max_name || n>r.remaining() || at>ticks || (i && at<t.commands_.back().tick)) return {};
        std::string name(reinterpret_cast<const char*>(r.bytes(n)->data),n);
        if (!valid(name,arg)) return {};
        t.commands_.push_back({at,std::move(name),arg});
    }
    if (version==3) {
        if (r.remaining()!=24) return {};
        HeldControls::Words words;
        for (auto& v:words) v=*r.u32_le();
        const auto keys=HeldControls::decode(words,ticks);
        if (!keys) return {};
        t.controls_=*keys;
    }
    if (r.remaining()) return {};
    return t;
}
bool valid_career_tape(base::ByteView bytes) { return CareerTape::read(bytes).has_value(); }
} // namespace reht2::session
