// Adapted from king_enhanced/src/input/TouchControls.cpp.
// Copyright (c) 2026 Alexey Voronov. MIT, see packaging/NOTICE.txt.
#pragma once
#include <reht2/session/player.hpp>
#include <array>
#include <optional>

namespace reht2::session {
// SDL supplies normalised coordinates. Layout uses the same 600-unit canvas
// as the instruments. Each contact owns at most one control.
class TouchControls {
public:
    enum Control : unsigned { steer, gas, brake, action, count };
    struct Rect {
        float x=0, y=0, w=0, h=0;
        bool contains(float px,float py) const noexcept;
    };
    void layout(unsigned width) noexcept;
    void reset() noexcept;
    bool press(std::int64_t id,float x,float y) noexcept; // true on the action edge
    void move(std::int64_t id,float x,float y) noexcept;
    void release(std::int64_t id) noexcept;
    model::TripInput apply(model::TripInput,double speed) const noexcept;
    unsigned width() const noexcept { return width_; }
    Rect button(Control c) const noexcept;
    bool held(Control c) const noexcept { return owners_[c].has_value(); }
    float level(Control c) const noexcept { return values_[c]; }
private:
    Control find(std::int64_t) const noexcept;
    std::array<Rect,count> rects_{};
    std::array<std::optional<std::int64_t>,count> owners_{};
    std::array<float,count> values_{};
    unsigned width_=0;
    float origin_x_=0, origin_y_=0;
};
} // namespace reht2::session
