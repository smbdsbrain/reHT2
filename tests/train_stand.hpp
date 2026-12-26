#pragma once
#include "service_stand.hpp"
#include <reht2/sim/hitch.hpp>

namespace train_stand {
using namespace reht2::model;
using namespace reht2::sim;
struct Rig {
    VehicleSpec a=service_stand::truck(),b=a;
    WheelRig front{},rear{};
    Rig() {
        a.slot=26; b.slot=39; a.body=b.body=Body::none;
        a.mass_kg=6000; b.mass_kg=2000;
        a.max_torque_nm=1900;
        a.final_drive=4.5f;
        a.capacity={12500,14}; b.capacity={18000,57.2};
        a.brake_power_raw=36000; b.brake_power_raw=24000;
        b.trailer_type_raw=1;
        front.slot=26; front.supports=front.count=4; front.empty_kg=6000;
        rear.slot=39; rear.supports=rear.count=2; rear.empty_kg=2000;
        for (auto* r:{&front,&rear}) for (unsigned i=0;i<r->count;++i) {
            auto& m=r->mounts[i];
            m.forward=(r==&rear || i>=2) ? -2 : 2;
            m.right=i%2 ? 1 : -1;
            m.radius=.5; m.up=-.5; m.travel=.25;
            m.driven=i>=2; m.braked=true;
        }
        rear.centre[1]=-2;
        front.saddle[1]=-2;
        rear.pin[1]=4;
    }
    auto make() const { return Train::make(a,b,front,rear); }
    Train ready() const {
        auto t=make();
        CHECK(t && t->park(t->aligned({})));
        return *t;
    }
    Train pair() const {
        auto t=ready();
        CHECK(t.connect(1,{})==HitchResult::connected);
        return t;
    }
};
} // namespace train_stand
