#include "input/TouchLayout.h"
#include "input/MobileBindings.h"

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
    check(bool(r[Center].w) == (!o.auxiliary && o.steering == Steering::Gyro), "gyro calibration");
    check(bool(r[Wheel].w) == (!o.auxiliary && o.steering == Steering::Wheel), "wheel");
    check(bool(r[Left].w) == (!o.auxiliary && o.steering == Steering::Arrows), "arrows");
    if (r[Left].w) check(r[Left].x < r[Right].x, "swapped arrows");
    if (o.auxiliary) {
        for (int id = Wheel; id <= Horn; ++id) check(!r[id].w, "pad mode has driving controls");
    } else {
        check((r[Gas].x < r[Brake].x) == o.pedalLeft, "pedal side");
        check(r[GearDown].x < r[GearUp].x, "swapped gears");
    }
    check(bool(r[Buy].w) == o.offer, "context");
    check(bool(r[Trailer].w) == (o.tractor && (o.more || (o.hitch && !o.offer))), "trailer");
    check(bool(r[Sell].w) == (o.cargo && (o.more || (o.auxiliary && !o.offer && !(o.tractor && o.hitch)))), "drop");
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
                    o.auxiliary = true;
                    checkLayout(area, o);
                    o.hitch = false;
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

static void checkPad() {
    using namespace mobile;
    using namespace platform;
    PadInput pad;
    JoystickState raw {};
    JoystickState game {};
    auto frame = [&](PadMode mode, uint64 now, uint32 taps = 0) {
        game = raw;
        return pad.route(game, mode, now, taps);
    };
    frame(PadMode::Menu, 0);
    raw.mPadAxis[kPadAxisLeftX] = 110;
    check(frame(PadMode::Menu, 1).dx == 0, "menu drift");
    raw.mPadAxis[kPadAxisLeftX] = -800;
    raw.mPadButtons[kPadButtonDpadDown] = 128;
    const auto motion = frame(PadMode::Menu, 12);
    check(motion.dx < 0 && motion.dy == 0 && motion.arrow == Arrow::Down && !game.mPadAxis[kPadAxisLeftX] &&
          !game.mPadButtons[kPadButtonDpadDown], "menu leaked into driving");
    raw = {};
    check(frame(PadMode::Menu, 20, PadInput::bit(kPadButtonRightShoulder)).tab == 1, "short RB");
    raw.mPadButtons[kPadButtonWest] = 128;
    check(frame(PadMode::Menu, 30).click && !frame(PadMode::Menu, 40).click, "pointer click edge");
    raw.mPadButtons[kPadButtonSouth] = 128;
    check(frame(PadMode::Menu, 41).enter && !frame(PadMode::Menu, 44).enter, "A is Enter, once");
    raw.mPadAxis[kPadAxisRightTrigger] = 800;
    check(frame(PadMode::Drive, 50).release && !game.mPadButtons[kPadButtonSouth] &&
          !game.mPadAxis[kPadAxisRightTrigger], "resume with A/RT");
    frame(PadMode::Drive, 60);
    check(!game.mPadButtons[kPadButtonSouth] && !game.mPadAxis[kPadAxisRightTrigger], "A/RT still held");
    raw = {};
    frame(PadMode::Drive, 70);
    raw.mPadAxis[kPadAxisLeftX] = -730;
    raw.mPadAxis[kPadAxisRightX] = 400;
    raw.mPadAxis[kPadAxisLeftTrigger] = 230;
    raw.mPadAxis[kPadAxisRightTrigger] = 770;
    raw.mPadButtons[kPadButtonStart] = 128;
    check(!frame(PadMode::Drive, 80).back && !game.mPadButtons[kPadButtonStart], "wait for combination");
    raw.mPadButtons[kPadButtonStart] = 0;
    check(frame(PadMode::Drive, 85).back, "tap start pauses");
    raw.mPadButtons[kPadButtonSouth] = 128;
    check(!frame(PadMode::Drive, 90).back && game.mPadButtons[kPadButtonSouth] &&
          game.mPadAxis[kPadAxisLeftX] == -730 && game.mPadAxis[kPadAxisRightX] == 400 &&
          game.mPadAxis[kPadAxisLeftTrigger] == 230 && game.mPadAxis[kPadAxisRightTrigger] == 770, "analog controls");
    frame(PadMode::Off, 100);
    check(!game.mPadAxis[kPadAxisRightTrigger] && !game.mPadButtons[kPadButtonSouth], "focus lost");
    check(!frame(PadMode::Menu, 130).click && !frame(PadMode::Menu, 180).back, "stale buttons");
    raw = {};
    frame(PadMode::Drive, 200);
    frame(PadMode::Drive, 205, PadInput::bit(kPadButtonRightStick));
    check(game.mPadButtons[kPadButtonRightStick] != 0, "brief cargo action");
    raw.mPadButtons[kPadButtonLeftStick] = 128;
    frame(PadMode::Drive, 210);
    check(!game.mPadButtons[kPadButtonLeftStick], "instant cargo drop");
    raw = {};
    check(frame(PadMode::Drive, 280).mirror && !game.mPadButtons[kPadButtonLeftStick], "short LS mirror");
    raw.mPadButtons[kPadButtonLeftStick] = 128;
    frame(PadMode::Drive, 300);
    frame(PadMode::Drive, 1299);
    check(!game.mPadButtons[kPadButtonLeftStick], "premature drop");
    frame(PadMode::Drive, 1300);
    check(game.mPadButtons[kPadButtonLeftStick] != 0, "hold LS");
    frame(PadMode::Drive, 1550);
    check(!game.mPadButtons[kPadButtonLeftStick], "repeated drop");
    raw = {};
    check(!frame(PadMode::Drive, 1600).mirror, "mirror after drop");
    frame(PadMode::Bind, 1800);
    raw.mPadButtons[kPadButtonEast] = 128;
    check(!frame(PadMode::Bind, 1900).back && game.mPadButtons[kPadButtonEast], "bind B without leaving");
    raw = {};
    frame(PadMode::Menu, 2000);
    raw.mPadButtons[kPadButtonDpadUp] = 128;
    check(frame(PadMode::Menu, 2010).arrow == Arrow::Up &&
          frame(PadMode::Menu, 2399).arrow == Arrow::None &&
          frame(PadMode::Menu, 2400).arrow == Arrow::Up &&
          frame(PadMode::Menu, 2525).arrow == Arrow::Up, "D-pad key repeat");
    raw = {};
    raw.mPadButtons[kPadButtonDpadLeft] = 128;
    check(frame(PadMode::Menu, 2540).arrow == Arrow::Left, "reverse immediately");
    raw = {};
    check(frame(PadMode::Menu, 2550, PadInput::bit(kPadButtonDpadRight)).arrow == Arrow::Right, "brief right");
    frame(PadMode::Drive, 2600);
    raw.mPadButtons[kPadButtonDpadDown] = 128;
    check(frame(PadMode::Drive, 2610).arrow == Arrow::None &&
          game.mPadButtons[kPadButtonDpadDown], "in-game D-pad action");
    raw = {};
    for (int modifier : {kPadButtonBack, kPadButtonStart}) {
        frame(PadMode::Drive, 2700);
        raw.mPadButtons[modifier] = 128;
        raw.mPadButtons[kPadButtonSouth] = 128;
        frame(PadMode::Drive, 2800);
        const int slot = modifier == kPadButtonBack ? 0 : kKeysPerLayer;
        check(game.mButtons[slot] && !game.mPadButtons[kPadButtonSouth], "modifier chord");
        raw.mPadButtons[modifier] = 0;
        check(!frame(PadMode::Drive, 2810).back && game.mButtons[slot] && !game.mPadButtons[kPadButtonSouth] &&
              !game.mPadButtons[kPadButtonBack], "modifier released first");
        raw = {};
    }
    frame(PadMode::Drive, 2900);
    raw.mPadButtons[kPadButtonBack] = 128;
    frame(PadMode::Drive, 3000);
    check(frame(PadMode::Drive, 3400).legend == Layer::View, "View legend");
    raw.mPadButtons[kPadButtonRightStick] = 128;
    frame(PadMode::Drive, 3500);
    check(!game.mButtons[7] && !game.mPadButtons[kPadButtonRightStick], "no accidental quick load or buy");
    const auto held = frame(PadMode::Drive, 4000);
    check(held.holdingCode == PadCode(Layer::View, 7) && std::abs(held.progress - .5f) < .001f, "hold indicator");
    frame(PadMode::Drive, 4500);
    check(game.mButtons[7], "guarded quick load");
    raw = {};
    frame(PadMode::Drive, 4550);
    check(!game.mPadButtons[kPadButtonBack], "no map on chord release");
    raw.mPadButtons[kPadButtonBack] = raw.mPadButtons[kPadButtonLeftStick] = 128;
    frame(PadMode::Drive, 4600);
    raw.mPadButtons[kPadButtonBack] = 0;
    frame(PadMode::Drive, 4800);
    check(frame(PadMode::Drive, 5600).holdingCode < 0 && !game.mButtons[6] &&
          !game.mPadButtons[kPadButtonLeftStick], "released modifier still saved or dropped");
    raw = {};
    frame(PadMode::Drive, 5650);
    auto drop = [&](uint64 t) {
        game = {};
        game.mPadButtons[kPadButtonEast] = 128;
        pad.route(game, PadMode::Drive, t, 0, {input::PadButtonCode(kPadButtonEast)});
        return game.mPadButtons[kPadButtonEast];
    };
    check(!drop(6000) && !drop(6999) && drop(7000) && !drop(7100), "remapped drop still requires a hold");
}

static void checkBindings() {
    using namespace mobile;
    int codes[kActionCount];
    std::fill_n(codes, kActionCount, input::kCodeUnbound);
    codes[kActionTv] = input::PadButtonCode(platform::kPadButtonStart);
    CompleteBindings(codes);
    for (auto& b : kBindings) {
        check(codes[b.action] == b.code, "old profile upgrade");
        check(std::count(codes, codes + kActionCount, b.code) == 1, "duplicate command");
        platform::JoystickState sample {};
        PressCode(sample, b.code);
        check(b.code >= input::kCodePadFirst ? sample.mPadButtons[b.code - input::kCodePadFirst] :
            sample.mButtons[b.code - input::kCodeJoyButtonFirst], "unreachable code");
    }
    std::swap(codes[kActionBuy], codes[kActionRadio]);
    std::swap(codes[kActionSell], codes[kActionHandbrake]);
    CompleteBindings(codes);
    check(codes[kActionBuy] == PadCode(Layer::View, 1) && codes[kActionSell] == PadCode(Layer::Base, 0), "reset custom mapping");
    platform::JoystickState hybrid {};
    hybrid.mPadAxis[platform::kPadAxisRightTrigger] = 742;
    PressCode(hybrid, codes[kActionBuy]);
    PressCode(hybrid, codes[kActionSell]);
    check(hybrid.mPadAxis[platform::kPadAxisRightTrigger] == 742 && hybrid.mButtons[1] &&
          hybrid.mPadButtons[platform::kPadButtonSouth], "hybrid axes or actions lost");
}

// Каждое действие по очереди ставим на каждую из 32 кнопок и сочетаний.
// Повторяем путь SDL -> опрос -> таблица кодов, включая опасные действия.
static void checkAllAssignments() {
    using namespace mobile;
    using namespace platform;
    int codes[kActionCount];
    std::fill_n(codes, kActionCount, input::kCodeUnbound);
    CompleteBindings(codes);
    for (auto& action : kBindings) {
        for (auto& target : kBindings) {
            std::swap(codes[action.action], codes[target.action]);
            const GuardedKeys guard {codes[kActionSell], codes[kActionQuickSave], codes[kActionQuickLoad]};
            JoystickState raw {};
            bool mapped = false;
            for (auto layer : {Layer::Base, Layer::View, Layer::Menu}) {
                for (int i = 0; i < kKeysPerLayer; ++i) {
                    if (PadCode(layer, i) != target.code) continue;
                    mapped = true;
                    raw.mPadButtons[kKeys[i]] = JoystickState::kButtonDown;
                    if (layer == Layer::View) raw.mPadButtons[kPadButtonBack] = JoystickState::kButtonDown;
                    if (layer == Layer::Menu) raw.mPadButtons[kPadButtonStart] = JoystickState::kButtonDown;
                }
            }
            check(mapped, "no physical button for assignment");
            PadInput pad;
            JoystickState neutral {};
            pad.route(neutral, PadMode::Drive, 0);
            auto expect = [&](uint64 now, int expected) {
                auto result = raw;
                const auto cmd = pad.route(result, PadMode::Drive, now, 0, guard);
                check(!cmd.pause && !cmd.back && !cmd.photo && !cmd.highBeam && !cmd.mirror, "unrelated command");
                for (int i = 0; i < kPadButtonCount; ++i)
                    check(bool(result.mPadButtons[i]) == (expected == input::PadButtonCode(i)), "wrong button");
                for (int i = 0; i < kJoyButtonCount; ++i)
                    check(bool(result.mButtons[i]) == (expected == input::kCodeJoyButtonFirst + i), "wrong chord");
            };
            const bool hold = NeedsHold(action.action);
            expect(100, hold ? -1 : target.code);
            expect(1099, hold ? -1 : target.code);
            expect(1100, target.code);
            expect(1200, hold ? -1 : target.code);
            raw = {};
            expect(1300, -1);
            std::swap(codes[action.action], codes[target.action]);
        }
    }
}

void checkGamepadRumble();

int main() {
    checkGamepadRumble();
    checkAllAssignments();
    checkBindings();
    checkPad();
    checkOptions();
    checkMotion();
}
