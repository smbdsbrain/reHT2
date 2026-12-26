#include "check.hpp"
#include <reht2/session/player.hpp>
#include <reht2/session/touch.hpp>
#include <reht2/presentation/rumble.hpp>
#include <cmath>

int main() {
    using namespace reht2;
    session::Mapping map;
    auto s=map.gamepad({2600,970,970},0);
    CHECK(!s.steer && !s.pedals.throttle && !s.pedals.brake);
    s=map.gamepad({32000,32000},0);
    CHECK(s.steer==-900 && s.pedals.throttle==1000);
    s=map.gamepad({-32000,32000,16384},0);
    CHECK(s.steer==900 && !s.pedals.throttle && s.pedals.brake==500);
    CHECK(map.gamepad({0,16000,0,0,true},1).pedals.brake==1000);
    map.wheel.inverted=true;
    map.wheel.dead=10000;
    CHECK(!map.gamepad({9500},0).steer && map.gamepad({32767},0).steer==900);
    map.single=true;
    CHECK(map.gamepad({0,0,0,-32768},0).pedals.brake==1000);
    presentation::GamepadRumble r;
    CHECK(!r.update(0,{.35f},1));
    auto v=r.update(1,{1},1).value();
    CHECK(v.hold_ms==250 && v.low==.5f && v.high==.15f);
    CHECK(!r.update(101,{1},1));
    CHECK(r.update(102,{1},1));
    CHECK(!r.update(103,{-1},1));
    CHECK(r.update(104,{},1)->hold_ms==0);
    r.impact(105,-.75f,.05);
    r.impact(115,.2f,.1);
    v=r.update(160,{},1).value();
    CHECK(v.low==.75f && std::abs(v.high-.45f)<.00001f);
    v=r.update(170,{1,1,.5f},1).value();
    CHECK(v.low==1 && v.high==1);
    CHECK(!r.update(215,{},1)->hold_ms);
    CHECK(r.update(216,{0,0,.5f},.5f)->high==.5f);
    CHECK(!r.update(217,{},0)->hold_ms);
    CHECK(!r.update(218,{},1));
    session::TouchControls t;
    t.layout(800);
    CHECK(t.button(t.steer).y+t.button(t.steer).h<=508);
    CHECK(!t.press(0,.2f,.78f) && t.held(t.steer));
    t.move(0,.35f,.78f);
    CHECK(t.apply({},0).steer==-900);
    CHECK(!t.press(-7,.9f,.6f) && t.held(t.gas));
    CHECK(t.apply({},0).pedals.throttle>900 && t.apply({},-2).pedals.brake==1000);
    t.move(-7,.9f,1);
    CHECK(t.level(t.gas)==.35f);
    t.move(-7,.80f,.69f);
    CHECK(!t.held(t.gas) && t.held(t.brake) && t.apply({},0).pedals.brake>900);
    CHECK(!t.press(9,.93f,.6f));
    t.move(9,.78f,.8f);
    CHECK(t.held(t.gas) && t.held(t.brake) && !t.apply({},0).pedals.throttle);
    t.release(-7);
    CHECK(t.apply({},0).pedals.throttle>350);
    CHECK(t.press(42,.9f,.45f) && !t.press(42,.9f,.45f));
    t.layout(1000);
    CHECK(!t.held(t.gas) && !t.held(t.steer) && !t.held(t.action));
    CHECK(!t.apply({},0).steer && !t.apply({},0).pedals.throttle);
}
