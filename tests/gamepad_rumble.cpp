#include "input/InputPoll.h"
#include "io/GamepadRumble.h"
#include "platform/Platform.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
uint64 clockMs = 1000;
JoyDeviceCaps pad {};
int sends = 0;
float low = 0, high = 0;
uint32 duration = 0;

void check(bool ok, const char* message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

bool motors(float a, float b) {
    return std::fabs(low - a) < 0.0001f && std::fabs(high - b) < 0.0001f &&
           (duration != 0) == (a != 0 || b != 0);
}
} // namespace

// Подменяем только системные часы и выход на устройство. Смешивание,
// повторы и остановку моторов выполняет игровой код.
JoyDeviceCaps* gJoyDeviceCaps = &pad;
namespace platform {
ClockTrack CurrentClockTrack() { return ClockTrack::Logic; }
uint64 PerfCounter() { return clockMs; }
uint64 PerfFrequency() { return 1000; }
int32 JoystickRumble(float a, float b, uint32 ms) {
    ++sends;
    low = a;
    high = b;
    duration = ms;
    return kJoyResultOk;
}
} // namespace platform

void checkGamepadRumble() {
    pad.mKind = platform::JoyDeviceKind::Gamepad;
    pad.mHasRumble = 1;
    GamepadRumble rumble;
    for (int i = 0; i < 240; ++i) {
        clockMs += 17;
        rumble.SetSlip(i % 2 ? .01f : -.01f);
        rumble.SuspensionHit(0, 0, 8000);
        rumble.Update(1);
    }
    check(sends == 0, "steady rolling generated rumble");
    rumble.SuspensionHit(100, 100, 8000);
    rumble.SuspensionHit(8000, 0, 0);
    rumble.Update(1);
    check(sends == 0, "small impulses or invalid mass generated rumble");

    rumble.SuspensionHit(2000, -2000, 8000);
    rumble.Update(1);
    check(motors(.075f, .15f), "front suspension pulse");
    clockMs += 60;
    rumble.Update(1);
    check(motors(.075f, .15f), "pulse stopped after a single frame");
    clockMs += 20;
    rumble.Update(1);
    check(motors(0, 0) && sends == 2, "pulse did not stop");

    rumble.SuspensionHit(0, 1000, 2000);
    rumble.Update(1);
    check(motors(.075f, .15f), "suspension pulse depends on vehicle mass at equal delta v");
    rumble.SetPaused(true);
    check(motors(0, 0), "pause did not stop the motors");
    rumble.SuspensionHit(2000, 0, 2000);
    rumble.SetPaused(false);
    rumble.Update(1);
    check(motors(0, 0), "suspension pulse leaked through pause");

    rumble.SuspensionHit(16000, 0, 8000);
    rumble.Update(1);
    check(motors(.15f, .30f), "suspension pulse exceeded maximum strength");
    rumble.Update(0);
    check(motors(0, 0), "inactive truck kept rumbling");
    rumble.Update(1);
    check(motors(0, 0), "stale suspension pulse on reactivation");

    rumble.SetOffRoad(.25f);
    rumble.Update(1);
    check(motors(.30f, .50f), "gravel feedback");
    rumble.SetSlip(-1.f);
    rumble.Update(1);
    check(motors(.50f, .15f), "skid feedback");
    rumble.Update(1);
    check(motors(0, 0), "surface feedback leaked onto smooth road");
    rumble.Impact(-.5f, .2f);
    rumble.Update(1);
    check(motors(.50f, .30f), "collision feedback");
    clockMs += 250;
    rumble.Update(1);
    check(motors(0, 0), "collision feedback did not stop");
}
