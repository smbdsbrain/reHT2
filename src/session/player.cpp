#include <reht2/session/player.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
int Axis::read(int x) const noexcept {
    const auto mid=static_cast<std::int64_t>(centre);
    if (dead<0 || mid-dead<=low || mid+dead>=high) return 0;
    const auto delta=std::clamp(x,low,high)-mid;
    if (std::abs(delta)<=dead) return 0;
    const auto extent=(delta>0 ? high-mid : mid-low)-dead;
    const auto fraction=(std::abs(delta)-dead)*1000/extent;
    return static_cast<int>((delta>0)!=inverted ? fraction : -fraction);
}
model::TripInput Mapping::read(Pad p,double speed) const noexcept {
    const auto axis=combined.read(p.combined);
    const int power=std::max(0,single ? axis : gas.read(p.gas));
    int pressure=std::max(0,single ? -axis : brake.read(p.brake));
    if ((p.reverse && speed>0) || (!p.reverse && power && speed<0)) pressure=1000;
    const bool back=p.reverse || (!power && speed<0);
    return {{back ? model::Selector::reverse : model::Selector::drive,
             pressure ? 0u : unsigned(power),unsigned(pressure)},-wheel.read(p.steering)*9/10,p.horn};
}
model::TripInput keyboard(KeyPedals& filter,ArrowState k,double speed) noexcept {
    const auto turn=static_cast<int>(std::clamp(800./(1.+.25*std::abs(speed)),100.,800.));
    const auto arrow=k.down ? DriveKey::down : k.up ? (k.ctrl ? DriveKey::kickdown : DriveKey::up) : DriveKey::release;
    auto pedals=filter.step(arrow,speed);
    if (k.brake || (arrow==DriveKey::release && (k.gas || k.reverse))) {
        const auto stop=k.brake || (k.gas && speed<0) || (k.reverse && speed>0) || (k.gas && k.reverse);
        pedals.selector=k.reverse || (!k.gas && speed<0) ? model::Selector::reverse : model::Selector::drive;
        pedals.brake=stop ? 1000u : 0u;
        pedals.throttle=stop ? 0u : 1000u;
    }
    return {pedals,(int(k.left)-int(k.right))*turn,k.horn};
}

bool Player::press(CabKey k,bool repeat) noexcept {
    if (!focused_ || repeat) return false;
    if (restart_) {
        if (k==CabKey::cancel) restart_=false;
        else if (k==CabKey::confirm) { reset(); return true; }
        return false;
    }
    if (k==CabKey::pause) paused_=!paused_;
    if (k==CabKey::restart) restart_=true;
    if (k==CabKey::parking && !paused_) park_=!park_;
    if (k==CabKey::centre) view_={};
    return false;
}
void Player::reset() noexcept {
    paused_=restart_=park_=false;
    view_={};
}
void Player::focus(bool active) noexcept {
    focused_=active;
    if (!active) view_.glance=0;
}
void Player::look(bool left,bool right) noexcept {
    if (suspended()) return;
    constexpr double limit=1.35;
    const auto goal=(int(left)-int(right))*limit;
    view_.glance+=std::clamp(goal-view_.glance,-.04,.04);
}
void Player::orbit(double radians,double height,double zoom) noexcept {
    if (suspended() || !std::isfinite(radians) || !std::isfinite(height) || !std::isfinite(zoom)) return;
    view_.orbit=std::remainder(view_.orbit+radians,6.283185307179586);
    view_.height=std::clamp(view_.height+height,-1.7,12.);
    view_.zoom=std::clamp(view_.zoom+zoom,.55,2.4);
}
model::TripInput Player::apply(model::TripInput command) const noexcept {
    if (suspended()) return {};
    if (park_) hold_parking_brake(command.pedals);
    return command;
}
} // namespace reht2::session
