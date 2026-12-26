#include "atomic.hpp"
#include "check.hpp"
#include <reht2/session/drive.hpp>
#include <reht2/sim/drive.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using sim::step_loaded;

constexpr DriverInput full{Selector::drive,1000,0};
constexpr DriverInput coast{Selector::drive,0,0};
constexpr DriverInput brake{Selector::drive,0,1000};

VehicleSpec reference() {
    auto v=synthetic_vehicle();
    v.slot=21;
    v.mass_kg=6813;
    v.wheel_radius_m=.533f;
    v.max_torque_nm=950;
    v.engine_brake_raw=3.5625f;
    v.peak_rev_s=26.666668f;
    v.roll_speed_factor_raw=.3f;
    v.air_drag_raw=.3f;
    v.hub_span_m=2.425f;
    v.final_drive=5.29f;
    v.brake_power_raw=36000;
    v.ratios={-4,0,7.44f,4.1f,2.29f,1.47f,1,.71428573f};
    v.num_gear_raw=7;
    return v;
}

DriveState at(const VehicleSpec& v,double kmh,std::uint32_t gear=1,
              DriverInput input=full,sim::RoadLoad road={}) {
    DriveState d{};
    d.speed_m_s=kmh/3.6;
    d.gear=gear;
    CHECK(step_loaded(v,{},input,road,d));
    CHECK(d.tick==1 && d.rpm==sim::tachometer(v,d,input));
    return d;
}

void trial(std::string_view name) {
    auto v=reference();
    if (name=="thresholds") {
        CHECK(at(v,15,2).gear==2 && at(v,16,2).gear==3);
        CHECK(at(v,28,3).gear==3 && at(v,29,3).gear==4);
        CHECK(at(v,50,4).gear==4 && at(v,51,4).gear==5);
        CHECK(at(v,77,5).gear==5 && at(v,78,5).gear==6);
    } else if (name=="hysteresis") {
        for (auto g:{4u,5u}) {
            const auto keep=at(v,48,g);
            CHECK(keep.gear==g && !(keep.events&shifted));
        }
        CHECK(at(v,45,5).gear==4 && at(v,46,5).gear==5);
        CHECK(at(v,69,6).gear==5 && at(v,70,6).gear==6);
    } else if (name=="skip") {
        CHECK(at(v,60,2).gear==5 && at(v,22,6).gear==3);
        CHECK(at(v,0,6).gear==2 && at(v,0,6).events&shifted);
    } else if (name=="tachometer") {
        CHECK(std::abs(at(v,60).rpm-2322.)<4);
        CHECK(at(v,80,5).rpm<at(v,76,5).rpm);
        CHECK(at(v,48,4).rpm>at(v,48,5).rpm);
    } else if (name=="peak") {
        const auto accel=[&](double k) { return at(v,k,5).speed_m_s-k/3.6; };
        CHECK(accel(54)>accel(66) && accel(66)>accel(76));
    } else if (name=="slope") {
        const auto flat=at(v,54),up=at(v,54,1,full,{.08}),down=at(v,54,1,full,{-.08});
        CHECK(up.speed_m_s<flat.speed_m_s && flat.speed_m_s<down.speed_m_s);
        const auto factor=10*(1.+.033*15*v.roll_speed_factor_raw);
        CHECK(std::abs((down.speed_m_s-up.speed_m_s)*60-factor*.08/std::hypot(1.,.08))<1e-10);
        CHECK(at(v,54,1,brake,{-.08}).speed_m_s<15);
    } else if (name=="braking") {
        auto d=at(v,54);
        for (unsigned i=0;i<500;++i) {
            const auto prior=d.speed_m_s;
            CHECK(step_loaded(v,{},brake,{},d) && d.speed_m_s>=0 && d.speed_m_s<=prior);
        }
        CHECK(!d.speed_m_s && d.position_m>0 && d.position_m<25);
    } else if (name=="reverse") {
        const DriverInput reverse{Selector::reverse,1000,0};
        CHECK(at(v,10,3,reverse).gear==1 && at(v,-10,0).gear==1);
        CHECK(at(v,0,1,reverse).speed_m_s<0);
        const auto up=at(v,-10,0,reverse,{.08}),down=at(v,-10,0,reverse,{-.08});
        CHECK(up.speed_m_s<down.speed_m_s && down.position_m<0);
    } else if (name=="drag") {
        const auto speed=at(v,54,1,{}).speed_m_s;
        CHECK(speed<15);
        v.hub_span_m/=2;
        CHECK(at(v,54,1,{}).speed_m_s>speed);
        const auto narrow=at(v,54,1,{}).speed_m_s;
        v.roll_speed_factor_raw=0;
        CHECK(at(v,54,1,{}).speed_m_s>narrow);
    } else if (name=="engine") {
        const auto speed=at(v,54,1,coast).speed_m_s;
        CHECK(speed<at(v,54,1,{}).speed_m_s);
        v.engine_brake_raw=0;
        CHECK(at(v,54,1,coast).speed_m_s>speed);
    } else if (name=="load") {
        const auto speed=at(v,54).speed_m_s;
        CHECK(speed>15 && speed<at(v,54,1,full,{0,true}).speed_m_s);
        v.mass_kg+=4000;
        CHECK(at(v,54).speed_m_s<speed);
    } else if (name=="clock") {
        auto a=at(v,54),b=a,c=a;
        for (unsigned i=0;i<240;++i) {
            CHECK(step_loaded(v,{1,240},full,{},a));
            if (!(i%2)) CHECK(step_loaded(v,{},full,{},b));
            if (!(i%4)) CHECK(step_loaded(v,{1,60},full,{},c));
        }
        CHECK(std::abs(a.speed_m_s-c.speed_m_s)<.01 && std::abs(a.position_m-b.position_m)<.01);
    } else if (name=="invalid") {
        auto d=at(v,54);
        const auto prev=d;
        const auto nan=std::numeric_limits<double>::quiet_NaN();
        CHECK(!step_loaded(v,{},full,{nan},d) && !step_loaded(v,{},full,{11},d));
        CHECK(!step_loaded(v,{2,120},full,{},d) && !step_loaded(v,{},{Selector::drive,1001,0},{},d));
        for (auto field:{&VehicleSpec::engine_brake_raw,&VehicleSpec::roll_speed_factor_raw,
                         &VehicleSpec::hub_span_m}) {
            auto broken=v;
            broken.*field=std::numeric_limits<float>::quiet_NaN();
            CHECK(!step_loaded(broken,{},full,{},d));
        }
        CHECK(d.tick==prev.tick && d.speed_m_s==prev.speed_m_s && d.position_m==prev.position_m);
        d.gear=8;
        CHECK(!step_loaded(v,{},full,{},d));
    } else if (name=="pedals") {
        auto p=KeyPedals::for_load(v,0,Keyboard::freight);
        for (int i=0;i<23;++i) (void)p.step(DriveKey::up,10);
        CHECK(p.step(DriveKey::kickdown,10).throttle==500);
        for (int i=24;i<71;++i) (void)p.step(DriveKey::kickdown,10);
        CHECK(p.step(DriveKey::up,10).throttle==425);
        CHECK(!p.step(DriveKey::release,10).throttle);
        CHECK(p.step(DriveKey::kickdown,10).throttle==40);
        CHECK(!p.step(DriveKey::down,10).throttle);
        CHECK(p.step(DriveKey::up,10).throttle==12);
    } else CHECK(false);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        trial(name);
        return true;
    });
}
