#include <reht2/session/film.hpp>
#include <reht2/session/detail/record.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace reht2::session {
namespace {
using namespace model;
using Bytes=std::vector<std::uint8_t>;
constexpr unsigned magic=0x56544852u; // RHTV
constexpr unsigned header=28,block=Film::fps,frame_limit=16384;
struct Invalid {};
void check(bool valid) { if (!valid) throw Invalid{}; }

// One field list drives both directions. No native padding, pointers or
// implementation-specific enum widths are written to the file.
struct Codec {
    base::Reader* input=nullptr;
    detail::Writer output{};
    unsigned word(unsigned n) {
        if (input) return input->u32_le().value();
        output.u32(n); return n;
    }
    void u(unsigned& n,unsigned high=0xffffffffu) {
        n=word(n);
        check(n<=high);
    }
    template<class T> void enumeration(T& e,unsigned high) {
        auto n=unsigned(e);
        u(n,high);
        e=static_cast<T>(n);
    }
    void bit(bool& b) {
        if (input) { auto n=input->u8().value(); check(n<=1); b=n!=0; }
        else output.bytes.push_back(b ? 1 : 0);
    }
    void money(std::int64_t& v) {
        constexpr std::int64_t cap=9000000000000000ll;
        if (input) {
            const auto code=input->u64_le().value();
            check(code<=2*std::uint64_t(cap));
            v=static_cast<std::int64_t>(code/2);
            if (code&1) v=-v;
        } else {
            check(v>=-cap && v<=cap);
            output.u64(2*std::uint64_t(v<0 ? -v : v)+unsigned(v<0));
        }
    }
    void f(double& x,double low=-100000,double high=100000) {
        if (input) x=input->f32_le().value();
        check(std::isfinite(x) && x>=low && x<=high);
        if (!input) {
            const float narrow=static_cast<float>(x);
            std::uint32_t n=0;
            static_assert(sizeof(n)==sizeof(narrow) && std::numeric_limits<float>::is_iec559);
            std::memcpy(&n,&narrow,sizeof n); output.u32(n);
        }
    }
    void label(std::string& s,unsigned max) {
        if (input) {
            const auto n=word(0);
            check(n<=max);
            const auto data=input->bytes(n).value();
            s.assign(reinterpret_cast<const char*>(data.data),n);
        } else {
            check(s.size()<=max);
            output.string(s);
        }
        check(std::all_of(s.begin(),s.end(),[](char c) {
            return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
        }));
    }
    void weather(WeatherFrame& sky) {
        auto& c=sky.color;
        for (auto rgb:{&c.fog,&c.sun,&c.sky,&c.cloud,&c.ambient,&c.environment,&c.moon})
            for (auto& v:*rgb) f(v,-1000,1000);
        f(sky.fog.near_m); f(sky.fog.far_m); f(sky.fog.plane);
        if (input) sky.tick=input->u64_le().value();
        else output.u64(sky.tick);
        u(sky.day); u(sky.second,86400); u(sky.zone,8);
        f(sky.elevation); f(sky.overcast); f(sky.rain); f(sky.wet); f(sky.reflection);
        f(sky.wind); f(sky.cloud_scroll); f(sky.glass); f(sky.wiper);
        bit(sky.shelter); bit(sky.flash); bit(sky.thunder); bit(sky.swipe); bit(sky.wiping);
        bit(sky.night); bit(sky.traffic_lights); enumeration(sky.lights,2);
    }
    void sound(FilmSound& s) {
        bit(s.shot); bit(s.bullet); bit(s.pager); bit(s.photo); bit(s.detector);
        bit(s.fill); bit(s.repair); bit(s.shelter);
        f(s.impact,0,10000); f(s.side,-10,10); f(s.bearing); f(s.water,0,1);
        u(s.gas,1000); u(s.brake,1000); enumeration(s.horn.sound,3);
        f(s.horn.radius); f(s.horn.volume); enumeration(s.reply,index(Cue::count)); enumeration(s.fire,4);
        const auto n=word(static_cast<unsigned>(s.nearby.size()));
        check(n<=6); s.nearby.resize(n);
        for (auto& v:s.nearby) {
            u(v.id); enumeration(v.cue,index(Cue::count)-1);
            f(v.gain,0,10); f(v.pan,-1,1); f(v.pitch,0,12);
        }
    }
    void fields(FilmFrame& data) {
        auto& s=data.state;
        u(data.tick,hz*max_seconds); u(data.slot,79); u(data.event,255);
        u(data.damage,4); u(data.quality,3); u(data.level,2); label(data.room,63);
        bit(s.free_drive);
        check(s.free_drive==!data.room.empty() && (!s.free_drive || data.room.compare(0,5,"room_")==0));
        u(s.region); u(s.events,255); u(s.contacts,4); u(s.surface);
        f(s.x); f(s.y); f(s.z); f(s.yaw); f(s.pitch); f(s.roll);
        f(s.steering); f(s.tip.angle); f(s.tip.limit); f(s.vz);
        bit(s.braking); bit(s.horn);
        for (auto& v:s.dents) u(v,4);
        for (auto& w:s.wheels) { f(w.height); f(w.compression); bit(w.contact); }
        auto& d=s.drive;
        if (input) d.tick=input->u64_le().value();
        else output.u64(d.tick);
        u(d.gear,14); u(d.events,7); f(d.position_m,-1e9,1e9);
        f(d.speed_m_s,-500,500); f(d.rpm,0,100000); bit(d.ignition_off);
        bit(data.cabin); bit(data.parked); bit(data.climate);
        if (data.climate) weather(data.sky);
        f(data.sight.glance); f(data.sight.orbit); f(data.sight.height,-100,100);
        f(data.sight.zoom,.01,100);
        money(data.balance);
        auto& p=data.panel;
        bit(data.job); bit(p.visible);
        if (data.job) {
            money(p.cash); money(p.amount); u(p.value); u(p.title,36); u(p.hint,64);
            u(p.role,32); u(p.reply,32);
        }
        bit(data.order);
        check(data.job || !(p.visible || data.order));
        if (data.order) {
            label(data.from,8); label(data.to,8); u(data.kg,1000000);
            auto& b=data.bill;
            enumeration(b.phase,6); u(b.place,1024); u(b.total,1024); u(b.tick); u(b.deadline);
            check(b.total && b.deadline);
            money(b.amount); f(b.fuel,0,1.001); f(b.integrity,0,1.001); f(b.progress,-1,10);
        }
        const auto count=word(static_cast<unsigned>(data.cast.size()));
        check(count<=256); data.cast.resize(count);
        for (auto& a:data.cast) {
            enumeration(a.kind,2); u(a.lamps,7);
            u(a.slot,a.kind==FilmActor::Kind::object ? 57u : a.kind==FilmActor::Kind::vehicle ? 79u : 0u);
            f(a.cab.x); f(a.cab.y); f(a.cab.z); f(a.cab.yaw);
            f(a.cab.wheel); f(a.cab.yaw_rate); f(a.travel,-1e9,1e9);
        }
        sound(data.sound);
        if (input) check(input->remaining()==0);
    }
};

FilmFrame decode(const Bytes& data) {
    base::Reader r({data.data(),data.size()});
    FilmFrame frame;
    Codec c{&r}; c.fields(frame);
    return frame;
}

// Every second begins with a self-contained frame. The high bit of a run
// copies 1..128 bytes from the same offset of the previous image.
Bytes pack(const Bytes& src,const Bytes& previous) {
    Bytes out;
    auto same=[&](std::size_t i){return i<previous.size() && previous[i]==src[i];};
    std::size_t i=0;
    while (i<src.size()) {
        const auto start=i;
        const bool repeat=same(i++);
        while (i<src.size() && i-start<128 && same(i)==repeat) ++i;
        out.push_back(static_cast<std::uint8_t>((repeat ? 128u:0u)+(i-start-1)));
        if (!repeat) out.insert(out.end(),src.data()+start,src.data()+i);
    }
    return out;
}
void unpack(base::Reader& in,Bytes& previous,unsigned number) {
    const auto len=in.u32_le().value();
    check(len>0 && len<=frame_limit*2);
    auto src=in.subreader(len).value();
    if (!(number%block)) previous.clear();
    std::size_t i=0;
    const auto old=previous.size();
    while (src.remaining()) {
        const auto run=src.u8().value();
        const auto n=(run&127u)+1;
        check(i+n<=frame_limit);
        if (run&128u) check(i+n<=old);
        else {
            const auto data=src.bytes(n).value();
            if (previous.size()<i+n) previous.resize(i+n);
            std::copy_n(data.data,n,previous.data()+i);
        }
        i+=n;
    }
    previous.resize(i);
}
void write32(Bytes& data,unsigned value) {
    for (unsigned i=0;i<4;++i,value>>=8) data.push_back(static_cast<std::uint8_t>(value));
}
bool interval(unsigned index,unsigned tick) {
    if (!index) return tick==0;
    return tick>(index-1)*Film::step && tick<=index*Film::step;
}
} // namespace

Film::Film(std::uint64_t dataset,std::uint64_t edition,std::size_t budget)
    : budget_(std::min(budget,limit)) {
    detail::Writer w; w.u32(magic); w.u32(1); w.u64(dataset); w.u64(edition); w.u32(0);
    bytes_=std::move(w.bytes);
}
bool Film::append(const model::FilmFrame& frame) {
    const auto n=count();
    if (ready_ || n>=max_frames || !interval(n,frame.tick) || (n && ticks_!=(n-1)*step)) return false;
    try {
        auto copy=frame;
        Codec c; c.fields(copy);
        if (c.output.bytes.size()>frame_limit) return false;
        const Bytes empty;
        auto encoded=pack(c.output.bytes,n%block ? last_ : empty);
        if (bytes_.size()+encoded.size()+8>budget_) return false;
        index_.push_back(static_cast<unsigned>(bytes_.size()));
        write32(bytes_,static_cast<unsigned>(encoded.size()));
        bytes_.insert(bytes_.end(),encoded.begin(),encoded.end());
        last_=std::move(c.output.bytes);
        ticks_=frame.tick;
        return true;
    } catch (const Invalid&) { return false; }
}
bool Film::finish() {
    if (ready_ || !count()) return false;
    for (unsigned i=0;i<4;++i) bytes_[header-4+i]=static_cast<std::uint8_t>(count()>>(8*i));
    write32(bytes_,detail::checksum(bytes()));
    last_.clear(); ready_=true;
    return true;
}
std::optional<Film> Film::open(Bytes bytes,std::uint64_t dataset,std::uint64_t edition) {
    if (bytes.size()<header+4 || bytes.size()>limit) return {};
    try {
        base::Reader all({bytes.data(),bytes.size()});
        auto payload=all.bytes(bytes.size()-4).value();
        check(detail::checksum(payload)==all.u32_le().value());
        base::Reader in(payload);
        check(in.u32_le().value()==magic && in.u32_le().value()==1);
        check(in.u64_le().value()==dataset && in.u64_le().value()==edition);
        const auto count=in.u32_le().value();
        check(count && count<=max_frames);
        Film film(dataset,edition);
        Bytes raw;
        for (unsigned i=0;i<count;++i) {
            film.index_.push_back(static_cast<unsigned>(in.offset()));
            unpack(in,raw,i);
            const auto frame=decode(raw);
            check(interval(i,frame.tick) && (i+1==count || frame.tick==i*step));
            film.ticks_=frame.tick;
        }
        check(!in.remaining());
        film.ready_=true; film.bytes_=std::move(bytes);
        return film;
    } catch (const std::bad_optional_access&) { return {}; }
      catch (const Invalid&) { return {}; }
}
std::optional<FilmFrame> Film::at(unsigned n) const {
    if (n>=count()) return {};
    const auto first=n-n%block;
    const auto pos=index_[first];
    base::Reader in({bytes_.data()+pos,bytes_.size()-pos});
    Bytes raw;
    for (auto i=first;i<=n;++i) unpack(in,raw,i);
    return decode(raw);
}

std::optional<Transport> transport(std::string_view command) noexcept {
    constexpr std::string_view names[]={"faster","slower","play","reverse","pause","next","prev","home","exit"};
    for (unsigned i=0;i<9;++i) if (command==names[i]) return Transport(208+i);
    return {};
}
Projector::Projector(unsigned frames):last_(frames ? frames-1 : 0) {
    if (frames<2) rate_=0;
    closed_=!frames;
}
void Projector::command(Transport cmd) noexcept {
    if (closed_) return;
    fraction_=0;
    switch (cmd) {
    case Transport::play: rate_=10; break;
    case Transport::reverse: rate_=-10; break;
    case Transport::pause: rate_=0; break;
    case Transport::home: seek(0); break;
    case Transport::next: seek(frame_<last_ ? frame_+1 : last_); break;
    case Transport::previous: seek(frame_ ? frame_-1 : 0); break;
    case Transport::exit: closed_=true; rate_=0; break;
    case Transport::faster:
    case Transport::slower: {
        const int sign=cmd==Transport::faster ? 1 : -1;
        const int v=sign*rate_;
        if (v<=20) rate_+=sign*(v>=10 || v< -10 ? 3 : v>=3 || v< -3 ? 2 : 1);
        break;
    }
    }
}
void Projector::seek(unsigned pos) noexcept {
    if (closed_) return;
    frame_=std::min(pos,last_); rate_=0; fraction_=0;
}
void Projector::focus(bool active) noexcept { focused_=active; }
void Projector::elapse(unsigned micros) noexcept {
    if (!running()) return;
    constexpr auto unit=10000000u;
    fraction_+=std::uint64_t(micros)*Film::fps*unsigned(std::abs(rate_));
    const auto count=static_cast<unsigned>(fraction_/unit);
    fraction_%=unit;
    if (rate_>0) {
        if (count>=last_-frame_) seek(last_);
        else frame_+=count;
    } else {
        if (count>=frame_) seek(0);
        else frame_-=count;
    }
}
std::optional<Transport> Projector::button(double x,double y,int width,int height) noexcept {
    if (width<=0 || height<=0) return {};
    const auto scale=std::min(width/960.,height/540.);
    x=(x-.5*width)/scale+480; y=(y-.5*height)/scale+270;
    if (!(x>=219 && x<741 && y>=486 && y<522)) return {};
    constexpr Transport keys[]={Transport::home,Transport::previous,Transport::slower,
        Transport::reverse,Transport::pause,Transport::play,Transport::faster,Transport::next,Transport::exit};
    return keys[std::min(8u,static_cast<unsigned>((x-219)/58))];
}

bool film_name(std::string_view name) noexcept {
    if (name.empty() || name.front()==' ' || name.back()==' ') return false;
    unsigned chars=0;
    for (std::size_t i=0;i<name.size();++i) {
        if (++chars>22) return false;
        auto c=static_cast<unsigned char>(name[i]);
        if ((c>='0' && c<='9') || (c>='a' && c<='z') || (c>='A' && c<='Z') ||
            c=='_' || c=='-' || c==' ') continue;
        if ((c!=0xd0 && c!=0xd1) || ++i==name.size()) return false;
        const auto part=static_cast<unsigned char>(name[i]);
        if (c==0xd0 ? !(part==0x81 || (part>=0x90 && part<=0xbf)) :
                      !(part==0x91 || (part>=0x80 && part<=0x8f))) return false;
    }
    return true;
}
} // namespace reht2::session
