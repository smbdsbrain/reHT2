#include <reht2/sim/law.hpp>

#include <cmath>
#include <limits>

namespace reht2::sim {

unsigned fault_bit(Fault reason) noexcept {
    constexpr unsigned bit[]={0,1,16,2,4,8,32};
    const auto index=static_cast<unsigned>(reason);
    return index<7 ? bit[index] : 0;
}

Fault fault(const AccidentCourse& a) noexcept {
    if (!(std::abs(a.speed)<=200 && std::abs(a.alignment)<=1 && std::isfinite(a.lateral))) return Fault::none;
    if (std::abs(a.speed)<=1.)
        return !a.yard && a.alignment<=.8 ? Fault::parking : Fault::none;
    if (!a.yard && a.alignment<=0 && a.speed>1.5) return Fault::wrong_side;
    if (a.speed<0 && a.alignment>.8) return Fault::reverse;
    if (a.alignment<=.8) return Fault::changing_lane;
    if (!a.yard && a.solid && a.lateral>.3) return Fault::full_line;
    return a.closing ? Fault::negligence : Fault::none;
}

double severity(double relative_speed,double mass) noexcept {
    if (!(relative_speed>3. && relative_speed<=400 && mass>0 && mass<=1.e7)) return 0.;
    return std::sqrt((relative_speed-3.)*mass*.000025);
}

unsigned Citation::message() const noexcept {
    const auto count=(illicit>0)+(crashes>0)+(speed>0)+(lights>0)+(bribery>0)+(stolen>0);
    if (count>1) return 15;
    if (illicit) return 9;
    if (crashes) return 14;
    if (speed) return 10;
    if (lights) return 12;
    if (bribery) return 11;
    return stolen ? 13u : 0u;
}

Fault Citation::reason() const noexcept {
    if (message()!=14) return Fault::none;
    for (const auto f:{Fault::negligence,Fault::changing_lane,Fault::full_line,Fault::parking,
                       Fault::reverse,Fault::wrong_side})
        if (reasons & fault_bit(f)) return f;
    return Fault::none;
}

bool TrafficLaw::in_range(const model::TruckPose& a,const model::TruckPose& b) noexcept {
    const auto dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
    return dx*dx+dy*dy+dz*dz<=200.*200.;
}

bool TrafficLaw::room(std::int64_t amount) const noexcept {
    return amount<=std::numeric_limits<std::int64_t>::max()-spent_-pending_.amount();
}

bool TrafficLaw::cross(unsigned arm,bool allowed,bool witnessed) noexcept {
    if (arm>41 || arm%10>1) return false;
    if (arm<40) {
        red_=!allowed;
        return false;
    }
    const bool report=red_ && witnessed;
    red_=false;
    constexpr auto amount=830000000LL;
    if (!report || !room(amount)) return false;
    ++reds_;
    pending_.lights+=amount;
    return true;
}

bool TrafficLaw::crash(std::uint32_t tick,Fault why,double damage,bool police,bool witnessed) noexcept {
    if (!tick || tick<last_ || !fault_bit(why) || !(damage>=0 && damage<=1000) ||
        (!police && !witnessed)) return false;
    expire(tick);
    const auto amount=std::llround((1000.+5000.*damage)*(police ? 2.e6 : 1.e6));
    if (!room(amount)) return false;
    pending_.crashes+=amount;
    pending_.reasons|=fault_bit(why);
    last_=tick;
    ++accidents_;
    return true;
}

bool TrafficLaw::inspect(std::int64_t cargo,std::uint32_t price,unsigned cargo_roll,unsigned car_roll) noexcept {
    if (cargo<0 || cargo>1000000000000000LL || cargo_roll>=1000000 || car_roll>=1000000) return false;
    const auto goods=!pending_.illicit && cargo_roll>=200000 ? cargo : 0;
    const auto car=!pending_.stolen && car_roll<500000 ? price*800000LL : 0;
    if ((!goods && !car) || !room(goods+car)) return false;
    pending_.illicit+=goods;
    pending_.stolen+=car;
    return true;
}

bool TrafficLaw::speeding(double speed,unsigned threshold) noexcept {
    if (threshold<=5 || threshold>360 || !(speed>threshold/3.6 && speed<=200.)) return false;
    const auto level=speed>(threshold+35)/3.6 ? 3 : speed>(threshold+15)/3.6 ? 2 : 1;
    const auto amount=level*250000000LL;
    if (!room(amount)) return false;
    pending_.speed+=amount;
    return true;
}

bool TrafficLaw::refusal(unsigned flags) noexcept {
    if (!flags || (flags&~7u)) return false;
    const auto units=(flags&1 ? 200 : 0)+(flags&2 ? 500 : 0)+(flags&4 ? 300 : 0);
    const auto amount=units*1000000LL;
    if (!room(amount)) return false;
    pending_.bribery+=amount;
    return true;
}

bool TrafficLaw::expire(std::uint32_t tick) noexcept {
    if (!pending_.crashes || tick<=last_ || tick-last_<=180*model::hz) return false;
    pending_.crashes=0;
    pending_.reasons=0;
    return true;
}

bool TrafficLaw::collect() noexcept {
    if (!pending_.amount()) return false;
    receipt_=pending_;
    spent_+=pending_.amount();
    pending_={};
    ++payments_;
    return true;
}

} // namespace reht2::sim
