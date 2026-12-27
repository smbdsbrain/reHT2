#pragma once

#include <algorithm>
#include <cmath>

namespace touch {

enum Control {
    Wheel, Gas, Brake, GearUp, GearDown, Handbrake, Horn, Engine, Lights, Wiper, Trailer,
    Pager, Map, Camera, Buy, Sell, Pause, Left, Right, More, Mirror, Info, Company, Radio,
    Save, Center, Count
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool Contains(float px, float py, float margin = 0) const {
        return w > 0 && h > 0 && px >= x - margin && px < x + w + margin &&
               py >= y - margin && py < y + h + margin;
    }
};

enum class Steering { Wheel, Arrows, Gyro };

// Резервируем место для обеих информационных панелей, даже когда они
// закрыты. Педали не должны сдвигаться под пальцем при подъезде к складу.
inline Rect FitToHud(Rect safe, float windowWidth) {
    const float inset = std::clamp((windowWidth - 1.42f * safe.h) / 2, 0.0f, .31f * safe.h);
    const float right = std::min(safe.x + safe.w, windowWidth - inset);
    const float left = std::max(safe.x, inset);
    if (right - left < 1.42f * safe.h) return safe;
    return {left, safe.y, right - left, safe.h};
}

struct Options {
    Steering steering = Steering::Wheel;
    int size = 100;
    bool pedalLeft = false, gears = true, horn = true, handbrake = true;
    bool auxiliary = false;
    bool more = false, offer = false, cargo = false, tractor = false, hitch = false, engineOff = false, single = true;
};

// Размеры относительно безопасной области окна. На квадратных экранах
// ограничиваем масштаб по ширине, чтобы педали не перекрывали руль.
struct Layout {
    Rect rect[Count] {};
    float unit = 1, travel = 1;

    void Build(const Rect& safe, const Options& o) {
        for (auto& r : rect) r = {};
        const float u = std::min(safe.h / 100, safe.w / 126);
        const float s = std::min({u * std::clamp(o.size, 80, 120) / 100, safe.w / 119});
        unit = s;
        travel = 18 * s;
        const float left = safe.x + 3 * u, right = safe.x + safe.w - 3 * u;
        const float top = safe.y + 1.5f * u, bottom = safe.y + safe.h - 3 * u;
        const float center = safe.x + safe.w / 2;
        auto button = [&](int id, float x, float y, float w, float h) {
            rect[id] = {x, y, w * s, h * s};
        };
        // Кнопки вождения остаются на месте при открытии подсказок.
        button(Gas, right - 16 * s, bottom - 33 * s, 16, 33);
        button(Brake, right - 37 * s, bottom - 24 * s, 18, 24);
        if (o.handbrake) button(Handbrake, right - 54 * s, bottom - 14 * s, 14, 14);
        if (o.horn) button(Horn, right - 54 * s, bottom - 30 * s, 14, 14);
        if (o.gears) {
            button(GearDown, right - 54 * s, bottom - 45 * s, 15, 12);
            button(GearUp, right - 37 * s, bottom - 45 * s, 15, 12);
        }
        if (o.steering == Steering::Arrows) {
            button(Left, left + 2 * s, bottom - 22 * s, 19, 20);
            button(Right, left + 24 * s, bottom - 22 * s, 19, 20);
        } else if (o.steering == Steering::Gyro) {
            button(Center, left + 4 * s, bottom - 27 * s, 24, 24);
        } else {
            button(Wheel, left + 4 * s, bottom - 37 * s, 36, 36);
        }
        if (o.auxiliary) {
            for (int id = Wheel; id <= Horn; ++id) rect[id] = {};
            rect[Left] = rect[Right] = rect[Center] = {};
        } else if (o.pedalLeft) {
            for (auto& r : rect) if (r.w) r.x = center * 2 - r.x - r.w;
            std::swap(rect[Left], rect[Right]);
            std::swap(rect[GearDown], rect[GearUp]);
        }
        button(Pause, left, top, 12, 12);
        button(Map, left + 14 * s, top, 12, 12);
        button(Camera, left + 28 * s, top, 12, 12);
        button(More, right - 12 * s, top, 12, 12);
        button(Lights, right - 26 * s, top, 12, 12);
        if (o.engineOff && !o.more) button(Engine, right - 40 * s, top, 12, 12);
        if (o.offer) button(Buy, center - 15 * s, top, 30, 12);
        else if (o.tractor && o.hitch && !o.more) button(Trailer, center - 15 * s, top, 30, 12);
        else if (o.auxiliary && o.cargo && !o.more) button(Sell, center - 15 * s, top, 30, 12);
        if (o.more) {
            constexpr int columns = 5;
            const float row = std::min(14 * s, (bottom - top - 59 * s) / 2);
            int i = 0;
            auto extra = [&](int id) {
                button(id, right - (columns - i % columns) * 20 * s + 2 * s,
                       top + 14 * s + row * (i / columns), 18, row / s - 2);
                ++i;
            };
            extra(Engine); extra(Wiper); extra(Mirror); extra(Pager); extra(Info);
            if (o.tractor) extra(Trailer);
            if (o.single) { extra(Company); extra(Radio); extra(Save); }
            if (o.cargo) extra(Sell);
        }
    }

    int Hit(float x, float y) const {
        for (int i = 0; i < Count; ++i) {
            if (rect[i].Contains(x, y, unit * 0.75f)) return i;
        }
        return -1;
    }
};

// Угол поворота вокруг нормали к экрану. Гироскоп реагирует сразу,
// направление силы тяжести постепенно убирает уход нуля при удержании.
// Отсчёт относительно нейтрали одинаков для обоих поворотов экрана.
struct MotionSteering {
    float angle = 0, zero = 0;
    bool calibrated = false;

    float Sample(float dt, float x, float y, float z, float rate, bool gyro, int limit) {
        if (!std::isfinite(rate) || !std::isfinite(dt) || dt < 0 || dt > 0.25f) {
            *this = {};
            return 0;
        }
        const float projected = x*x + y*y;
        const float magnitude = projected + z*z;
        const bool gravity = projected > 9 && magnitude > 64 && magnitude < 144;
        if (gyro) angle -= rate * dt;
        if (gravity) {
            const float direction = std::atan2(y, x);
            if (!calibrated) {
                zero = direction - angle;
                calibrated = true;
            }
            const float delta = std::remainder(direction - zero - angle, 6.2831853f);
            angle += delta * (gyro ? 1 - std::exp(-dt * 2.5f) : 1.0f);
        } else if (!gyro) {
            angle = 0;
        }
        angle = std::clamp(angle, -1.57f, 1.57f);
        return std::clamp(angle * 57.29578f / std::clamp(limit, 15, 60), -1.0f, 1.0f);
    }
};
} // namespace touch
