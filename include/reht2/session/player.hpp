#pragma once
#include <reht2/model/sight.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/drive.hpp>

namespace reht2::session {
// Hardware adapters only report raw samples and edges. Calibration, modal
// input and the pedal response are shared by the device and replay paths.
struct Axis {
    int low=-32768,centre=0,high=32767,dead=5000;
    bool inverted=false;
    int read(int sample) const noexcept; // [-1000,1000]
};
struct Pad {
    int steering=0,gas=0,brake=0,combined=0;
    bool reverse=false,horn=false;
};
struct Mapping {
    Axis wheel;
    Axis gas{-1,0,32767,0},brake{-1,0,32767,0},combined{-32768,0,32767,1000};
    bool single=false;
    model::TripInput read(Pad,double speed) const noexcept;
    model::TripInput gamepad(Pad,double speed) const noexcept;
};
struct ArrowState {
    bool left=false,right=false,up=false,down=false,ctrl=false;
    bool gas=false,reverse=false,brake=false,horn=false;
};
model::TripInput keyboard(KeyPedals&,ArrowState,double speed) noexcept;

enum class CabKey { pause,restart,confirm,cancel,parking,centre };
class Player {
public:
    bool press(CabKey,bool repeat=false) noexcept; // true commits a requested restart
    void focus(bool) noexcept;
    void reset() noexcept;
    bool suspended() const noexcept { return !focused_ || paused_ || restart_; }
    bool paused() const noexcept { return paused_; }
    bool confirming() const noexcept { return restart_; }
    bool parked() const noexcept { return park_; }
    const model::Sight& view() const noexcept { return view_; }
    void look(bool left,bool right) noexcept;
    void orbit(double radians,double height,double zoom) noexcept;
    model::TripInput apply(model::TripInput) const noexcept;
private:
    model::Sight view_{};
    bool focused_=true,paused_=false,restart_=false,park_=false;
};
} // namespace reht2::session
