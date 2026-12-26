#include <reht2/session/sport.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/player.hpp>
#include <cmath>
#include <cstring>
#include <utility>

namespace reht2::session {
namespace {
using namespace model;
constexpr unsigned magic=0x4e544852; // RHTN
struct Bad {};
void check(bool v) { if (!v) throw Bad{}; }
struct Output : detail::Writer {
    void n(unsigned v) { bytes.push_back(static_cast<std::uint8_t>(v)); }
    void real(double v) {
        const auto f=static_cast<float>(v);
        std::uint32_t x{};
        static_assert(sizeof(x)==sizeof(f));
        std::memcpy(&x,&f,sizeof(x));
        u32(x);
    }
    void user(const Contestant& p) { string(p.name); n(p.slot); n(p.paint); }
    void begin(bool reply,unsigned nonce,unsigned seq,std::uint64_t data,unsigned id) {
        u32(magic); n(sim::Contest::protocol); n(reply); u32(nonce); u32(seq); u64(data); u32(id);
    }
    Packet finish() {
        if (bytes.size()>packet_limit-4) return {};
        u32(detail::checksum({bytes.data(),bytes.size()}));
        return std::move(bytes);
    }
};
struct Input {
    base::Reader r;
    unsigned n(unsigned limit=255) {
        auto v=r.u8().value();
        check(v<=limit);
        return v;
    }
    unsigned word(unsigned limit=0xffffffffu) {
        auto v=r.u32_le().value();
        check(v<=limit);
        return v;
    }
    double real(double limit) {
        const auto f=r.f32_le().value();
        check(std::abs(f)<=limit);
        return f;
    }
    void user(Contestant& p) {
        auto name=r.bytes(word(30)).value();
        p.name.assign(reinterpret_cast<const char*>(name.data),name.size);
        check(sim::racer_name(p.name));
        p.slot=n(42); p.paint=n(7);
    }
    template<class T> void begin(T& c,bool reply) {
        check(word()==magic && n()==sim::Contest::protocol && n(1)==unsigned(reply));
        c.nonce=word(); c.sequence=word(); c.dataset=r.u64_le().value(); c.id=word();
        check(c.nonce && c.sequence);
    }
};
template<class T,class Decode>
std::optional<T> read(base::ByteView b,bool response,Decode decode) {
    if (!b.data || b.size<30 || b.size>packet_limit) return {};
    try {
        base::Reader raw(b);
        const auto data=raw.bytes(b.size-4).value();
        check(detail::checksum(data)==raw.u32_le().value());
        Input in{base::Reader(data)};
        T result;
        in.begin(result,response);
        decode(in,result);
        check(!in.r.remaining());
        return result;
    } catch (const Bad&) { return {}; }
      catch (const std::bad_optional_access&) { return {}; }
}
} // namespace

SportInput SportControls::sample(SportInput input,unsigned keys,double speed) noexcept {
    const auto held=[&](unsigned mask) { return (keys&mask)!=0; };
    const auto result=keyboard(pedals_,{held(1),held(2),held(4),held(8),held(16),held(32),held(64),held(128),false},speed);
    if (!keys) return input;
    return {result.pedals,result.steer>0 ? Turn::left : result.steer<0 ? Turn::right : Turn::centre,input.recover};
}

Packet encode(const ClientUpdate& c) {
    Output w;
    w.begin(false,c.nonce,c.sequence,c.dataset,c.id);
    w.n(unsigned(c.request)); w.u32(c.round);
    if (c.request==Request::join) w.user(c.player);
    if (c.request==Request::drive) {
        const auto& d=c.input.pedals;
        w.n(unsigned(d.selector)); w.u32(d.throttle); w.u32(d.brake);
        w.n(d.manual); w.n(d.ignition_off); w.n(unsigned(c.input.turn)); w.n(c.input.recover); w.n(c.keys);
    }
    return w.finish();
}
std::optional<ClientUpdate> command(base::ByteView b) {
    return read<ClientUpdate>(b,false,[](Input& r,ClientUpdate& c) {
        c.request=Request(r.n(3)); c.round=r.word();
        check(c.round && (c.id==0)==(c.request==Request::join));
        if (c.request==Request::join) r.user(c.player);
        if (c.request==Request::drive) {
            auto& d=c.input.pedals;
            d.selector=Selector(r.n(2)); d.throttle=r.word(1000); d.brake=r.word(1000);
            d.manual=r.n(14); d.ignition_off=r.n(1)!=0;
            c.input.turn=Turn(r.n(2)); c.input.recover=r.n(1)!=0; c.keys=r.n();
        }
    });
}
Packet encode(const ServerUpdate& s) {
    Output w;
    w.begin(true,s.nonce,s.sequence,s.dataset,s.id);
    w.n(unsigned(s.result)); w.n(s.final);
    if (s.result!=sim::Admission::ok) return w.finish();
    const auto& f=s.frame;
    const auto& o=f.options;
    w.n(unsigned(o.sport)); w.n(o.direction); w.n(o.difficulty); w.n(o.traffic); w.n(o.wet); w.n(o.night);
    w.n(unsigned(f.stage)); w.u32(f.round); w.u32(f.tick); w.u32(f.elapsed); w.u32(f.winner);
    const auto& b=f.ball;
    for (double v:{b.x,b.y,b.vx,b.vy,b.spin}) w.real(v);
    w.u32(b.owner); w.u32(b.wait); w.u32(b.goals); w.u32(b.award);
    for (const auto& c:f.cars) {
        w.u32(c.id);
        if (!c.id) continue;
        w.user(c.player);
        for (double v:{c.pose.x,c.pose.y,c.pose.z,c.pose.yaw,c.pose.wheel,c.pose.yaw_rate,c.speed,c.travel,c.rpm})
            w.real(v);
        w.n(c.gear); w.n(c.progress); w.u32(c.station); w.n(c.laps);
        w.u32(c.finish); w.u32(c.penalty); w.u32(c.score); w.u32(c.contacts); w.n(c.rank);
        w.n(unsigned(c.event)); w.u32(c.notice); w.n(c.ready); w.n(c.out);
    }
    return w.finish();
}
std::optional<ServerUpdate> snapshot(base::ByteView bytes) {
    return read<ServerUpdate>(bytes,true,[](Input& r,ServerUpdate& s) {
        s.result=sim::Admission(r.n(unsigned(sim::Admission::invalid)));
        s.final=r.n(1)!=0;
        if (s.result!=sim::Admission::ok) return;
        auto& f=s.frame;
        auto& o=f.options;
        o.sport=Sport(r.n(2)); o.direction=r.n(2); o.difficulty=r.n(2); o.traffic=r.n(100);
        o.wet=r.n(1)!=0; o.night=r.n(1)!=0;
        check(o.valid());
        f.stage=Stage(r.n(unsigned(Stage::closed)));
        f.round=r.word(); f.tick=r.word(hz*86400); f.elapsed=r.word(f.tick); f.winner=r.word();
        check(f.round && s.id);
        auto& b=f.ball;
        b.x=r.real(500); b.y=r.real(500); b.vx=r.real(100); b.vy=r.real(100); b.spin=r.real(7);
        b.owner=r.word(); b.wait=r.word(hz); b.goals=r.word(); b.award=r.word(1000);
        bool me=false,winner=!f.winner,owner=!b.owner;
        for (unsigned i=0;i<seats;++i) {
            auto& c=f.cars[i];
            c.id=r.word();
            if (!c.id) continue;
            r.user(c.player);
            for (unsigned j=0;j<i;++j) check(f.cars[j].id!=c.id && !sim::same_name(f.cars[j].player.name,c.player.name));
            if (c.id==s.id) me=true;
            if (c.id==f.winner) winner=true;
            if (c.id==b.owner) owner=true;
            c.pose={r.real(1e7),r.real(1e7),r.real(1e5),r.real(4),r.real(1),r.real(3)};
            c.speed=r.real(1000); c.travel=r.real(1e8); c.rpm=r.real(1e6);
            c.gear=r.n(14); c.progress=r.n(4); c.station=r.word(100000000); c.laps=r.n(3);
            c.finish=r.word(f.elapsed); c.penalty=r.word(); c.score=r.word(2000); c.contacts=r.word();
            c.rank=r.n(seats); c.event=SportEvent(r.n(unsigned(SportEvent::goal)));
            c.notice=r.word(hz); c.ready=r.n(1)!=0; c.out=r.n(1)!=0;
        }
        check(f.cars[0].id && me && winner && owner);
    });
}
bool Spectator::accept(ServerUpdate s) {
    if (final_ || s.result!=sim::Admission::ok || s.nonce!=nonce_ || s.dataset!=data_ ||
        !s.id || (id_ && id_!=s.id) || s.sequence<=sequence_ || s.frame.round<frame_.round) return false;
    if (id_ && s.frame.round==frame_.round &&
        (s.frame.tick<frame_.tick || s.frame.stage<frame_.stage)) return false;
    id_=s.id; sequence_=s.sequence; frame_=std::move(s.frame); final_=s.final;
    return true;
}
} // namespace reht2::session
