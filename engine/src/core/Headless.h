#pragma once
#include "core/common.h"

// A bounded run of the normal game scheduler. No frame readback, window system or user input.
struct HeadlessRun {
    uint32 ticks {};
    uint32 completed {};
    uint32 players {};
    uint64 state {};
    bool finished {};
    bool active() const { return ticks != 0; }
};
inline HeadlessRun gHeadless;
