#include <reht2/session/detail/haulage_save.hpp>
#include <reht2/session/employment.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace reht2::session::detail {
using namespace sim;
namespace {
constexpr unsigned fixed=236,origin=1000000000;
void number(Writer& w,double n) {
    static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559);
    std::uint64_t raw;
    std::memcpy(&raw,&n,sizeof(raw));
    w.u64(raw);
}
}
bool write_job(Writer& w,const Haul& j,std::uint64_t now) {
    if (!j.valid(now) || w.bytes.size()+fixed+12*j.road.marks.size()>company_limit) return false;
    w.u32(j.code); w.u32(j.target); w.u32(j.cargo);
    w.u32(static_cast<unsigned>(j.road.marks.size()));
    w.u64(j.ticket); w.u64(j.due); w.u64(j.progress); w.u64(j.travel);
    const auto& c=j.cab;
    const auto& a=*j.road.receiver;
    for (double n:{j.rate,j.value,j.integrity,j.quantity,j.speed,c.x,c.y,c.z,c.yaw,c.wheel,c.yaw_rate,
                   a.centre[0],a.centre[1],a.centre[2],a.c,a.s,a.half_x,a.half_y,a.half_z}) number(w,n);
    const auto& m=j.motion;
    w.u32(static_cast<unsigned>(m.mode)); w.u32(m.entries); w.u32(m.exits);
    w.u32(m.ticks); w.u32(m.last_change);
    w.u64(m.total_um); w.u64(m.local_um);
    for (const auto& p:j.road.marks)
        for (auto v:p.xyz) w.u32(static_cast<unsigned>(std::llround(v*1000.)+origin));
    return true;
}

bool read_job(base::Reader& r,Haul& j,std::uint64_t now) {
    if (r.remaining()<fixed) return false;
    j.code=*r.u32_le(); j.target=*r.u32_le(); j.cargo=*r.u32_le();
    const auto n=*r.u32_le();
    if (n<2 || n>Haul::max_marks || r.remaining()<fixed-16+12*n) return false;
    j.ticket=*r.u64_le(); j.due=*r.u64_le(); j.progress=*r.u64_le(); j.travel=*r.u64_le();
    j.rate=*r.f64_le(); j.value=*r.f64_le(); j.integrity=*r.f64_le();
    j.quantity=*r.f64_le(); j.speed=*r.f64_le();
    j.cab={*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le()};
    auto& a=j.road.receiver.emplace();
    a.centre={*r.f64_le(),*r.f64_le(),*r.f64_le()};
    a.c=*r.f64_le(); a.s=*r.f64_le();
    a.half_x=*r.f64_le(); a.half_y=*r.f64_le(); a.half_z=*r.f64_le();
    auto& m=j.motion;
    const auto mode=*r.u32_le();
    if (mode>2) return false;
    m.mode=static_cast<RivalMotion::Mode>(mode);
    m.entries=*r.u32_le(); m.exits=*r.u32_le(); m.ticks=*r.u32_le(); m.last_change=*r.u32_le();
    m.total_um=*r.u64_le(); m.local_um=*r.u64_le();
    if (m.total_um>1000000000000ull || m.ticks>1000000000 || m.entries>m.ticks) return false;
    j.road.marks.reserve(n);
    for (unsigned i=0;i<n;++i) {
        model::Location p{};
        for (auto& v:p) {
            const auto encoded=*r.u32_le();
            if (encoded>origin*2) return false;
            v=(static_cast<double>(encoded)-origin)*.001;
        }
        if (!j.append_mark(p) || j.road.marks.size()!=i+1) return false;
    }
    return j.rebuild() && j.road.marks.size()==n && j.valid(now);
}

bool write_haulage(Writer& w,const Haulage& jobs,std::uint64_t supply,std::uint64_t now) {
    if (jobs.size()>regular_drivers) return false;
    w.u64(supply);
    w.u32(static_cast<unsigned>(jobs.size()));
    for (const auto& pair:jobs) {
        const auto& h=pair.second;
        w.u32(pair.first); w.u32(h.town); w.u64(h.ready);
        w.u32(h.seed); w.u32(h.delivered); w.u32(h.expired);
        // 3 is an unassigned cab parked away from a reachable loading bay.
        w.u32(h.transfer ? 2u : h.run ? 1u : h.ready ? 0u : 3u);
        if (h.transfer) {
            const auto& t=*h.transfer;
            if (h.run || !supply || !t.valid(h.town,now) || h.ready<t.finish() ||
                (h.ready!=t.finish() && h.ready>now+DepotBoard::period)) return false;
            w.u32(t.code); w.u64(t.start);
            for (double v:t.from) number(w,v);
            for (double v:t.to) number(w,v);
        }
        if (h.run && !write_job(w,*h.run,now)) return false;
    }
    return true;
}

bool read_haulage(base::Reader r,Haulage& jobs,std::uint64_t& supply,std::uint64_t now,const Carriers& pool,bool has_cabs) {
    if (r.remaining()<12) return false;
    supply=*r.u64_le();
    const auto count=*r.u32_le();
    if ((!has_cabs && !count && !supply) || count>regular_drivers) return false;
    DriverId last=1;
    for (unsigned i=0;i<count;++i) {
        if (r.remaining()<32) return false;
        const auto id=*r.u32_le();
        const auto c=std::find_if(pool.begin(),pool.end(),[&](const auto& x){return x.id==id;});
        if (id<=last || c==pool.end()) return false;
        last=id;
        auto& h=jobs[id];
        h.town=*r.u32_le(); h.ready=*r.u64_le();
        h.seed=*r.u32_le(); h.delivered=*r.u32_le(); h.expired=*r.u32_le();
        const auto active=*r.u32_le();
        if (active>3 || h.town>=model::first_buyer || h.delivered>now || h.expired>now) return false;
        if (active==3) {
            if (!has_cabs || !supply || h.ready) return false;
            continue;
        }
        if (active==2) {
            if (!has_cabs || !supply || !c->account || c->occupied || r.remaining()<60) return false;
            auto& t=h.transfer.emplace();
            t.code=*r.u32_le(); t.start=*r.u64_le();
            for (auto& v:t.from) v=*r.f64_le();
            for (auto& v:t.to) v=*r.f64_le();
            if (!t.valid(h.town,now) || h.ready<t.finish() ||
                (h.ready!=t.finish() && h.ready>now+DepotBoard::period)) return false;
            continue;
        }
        if (h.ready>now+DepotBoard::period) return false;
        if (!active) {
            if (!h.ready) return false;
        } else if (h.ready || c->occupied || !read_job(r,h.run.emplace(),now) ||
                   h.run->code/100!=h.town || (h.run->ticket && !supply)) return false;
    }
    return !r.remaining();
}
} // namespace reht2::session::detail
