#include "input/TouchLayout.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using namespace touch;

static void check(bool result, const char* message) {
    if (!result) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static void checkLayout(Rect area, const Options& o) {
    Layout layout;
    layout.Build(area, o);
    const auto& r = layout.rect;
    check(bool(r[Center].w) == (o.steering == Steering::Gyro), "gyro calibration");
    check(bool(r[Wheel].w) == (o.steering == Steering::Wheel), "wheel");
    check(bool(r[Left].w) == (o.steering == Steering::Arrows), "arrows");
    if (r[Left].w) check(r[Left].x < r[Right].x, "swapped arrows");
    check((r[Gas].x < r[Brake].x) == o.pedalLeft, "pedal side");
    check(r[GearDown].x < r[GearUp].x, "swapped gears");
    check(bool(r[Buy].w) == o.offer, "context");
    check(bool(r[Trailer].w) == (o.tractor && (o.more || (o.hitch && !o.offer))), "trailer");
    check(bool(r[Sell].w) == (o.more && o.cargo), "drop");
    check(bool(r[Save].w) == (o.more && o.single), "save");
    check(bool(r[Engine].w) == (o.more || o.engineOff), "engine");
    for (int i = 0; i < Count; ++i) {
        const auto& a = r[i];
        if (!a.w) continue;
        check(a.x >= area.x && a.y >= area.y && a.x + a.w <= area.x + area.w + .01f &&
              a.y + a.h <= area.y + area.h + .01f && a.h > 0, "button outside safe area");
        check(layout.Hit(a.x + a.w/2, a.y + a.h/2) == i, "wrong target");
        for (int j = 0; j < i; ++j) {
            const auto& b = r[j];
            if (!b.w) continue;
            const float gap = layout.unit * 1.49f;
            check(a.x + a.w + gap <= b.x || b.x + b.w + gap <= a.x ||
                  a.y + a.h + gap <= b.y || b.y + b.h + gap <= a.y, "overlapping buttons");
        }
    }
}

static void checkOptions() {
    const auto pixel = FitToHud({172, 63, 2172, 934}, 2424);
    check(pixel.x >= 280 && pixel.x + pixel.w <= 2144, "side panel clearance");
    for (const Rect area : {pixel, FitToHud({0, 60, 1920, 990}, 1920),
                            Rect{0, 50, 1440, 1360}, Rect{22, 107, 660, 990}}) {
        for (auto steer : {Steering::Wheel, Steering::Arrows, Steering::Gyro}) {
            for (int size : {80, 100, 120}) {
                for (int flags = 0; flags < 64; ++flags) {
                    Options o;
                    o.size = size;
                    o.steering = steer;
                    o.pedalLeft = flags & 1;
                    o.more = flags & 2;
                    o.engineOff = flags & 4;
                    o.single = flags & 8;
                    o.offer = flags & 16;
                    o.cargo = flags & 32;
                    o.tractor = true;
                    o.hitch = o.cargo;
                    checkLayout(area, o);
                }
            }
        }
    }
    Layout layout;
    Options o;
    layout.Build(pixel, o);
    const Rect horn = layout.rect[Horn], gas = layout.rect[Gas];
    o.gears = o.horn = o.handbrake = false;
    o.more = o.offer = true;
    layout.Build(pixel, o);
    check(!layout.rect[GearUp].w && !layout.rect[GearDown].w && !layout.rect[Handbrake].w &&
          !layout.rect[Horn].w && !layout.rect[Trailer].w, "hidden controls");
    check(layout.Hit(horn.x + horn.w/2, horn.y + horn.h/2) == -1, "hidden hit target");
    check(layout.rect[Gas].x == gas.x && layout.rect[Gas].y == gas.y, "pedals moved");
    check(layout.Hit(0, 0) == -1, "empty rectangle hit");
}

static void checkMotion() {
    MotionSteering steer;
    check(steer.Sample(0, 0, 0, 9.81f, 0, true, 35) == 0, "flat");
    const auto right = steer.Sample(.1f, 0, 0, 9.81f, -3, true, 35);
    check(right > .48f && right < .50f, "gyro right");
    check(steer.Sample(.1f, 0, 0, 9.81f, 3, true, 35) == 0, "return to centre");
    check(steer.Sample(.2f, 0, 0, 9.81f, 7, true, 15) == -1, "gyro left limit");
    check(steer.Sample(2, 0, 0, 9.81f, 0, true, 35) == 0, "suspended");
    for (int sign : {1, -1}) {
        steer = {};
        check(steer.Sample(0, sign * 9.8f, 0, 0, 0, true, 35) == 0, "calibration");
        for (int i = 0; i < 180; ++i)
            steer.Sample(.016f, sign * 8.49f, sign * 4.9f, 0, 0, true, 35);
        check(std::abs(steer.angle - .5236f) < .002f, "gravity correction");
        const auto left = steer.Sample(.016f, sign * 8.49f, -sign * 4.9f, 0, 0, false, 60);
        check(std::abs(left + .5f) < .002f, "accelerometer and rotation wrap");
    }
    check(steer.Sample(.02f, 0, 0, 0, std::numeric_limits<float>::quiet_NaN(), true, 35) == 0,
          "invalid sample");
}

int main() {
    checkOptions();
    checkMotion();
}
