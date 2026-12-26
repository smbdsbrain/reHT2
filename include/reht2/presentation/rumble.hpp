// Adapted from king_enhanced, Copyright (c) 2026 Alexey Voronov.
// SPDX-License-Identifier: MIT. See packaging/NOTICE.txt.
#pragma once

#include <optional>

namespace reht2::presentation {

struct Motors {
    float low,high;
    unsigned hold_ms;
};

// Transient inputs for one sample. An impact can span several samples.
struct Vibration {
    float slip=0,roughness=0,off_road=0;
};
class GamepadRumble {
public:
    void impact(double now_ms,float force,double seconds) noexcept;
    std::optional<Motors> update(double now_ms,Vibration sample,float gain) noexcept;
private:
    float impact_=0,sent_low_=0,sent_high_=0;
    double end_ms_=0,sent_ms_=0;
};
} // namespace reht2::presentation
