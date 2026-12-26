#pragma once

#include <reht2/presentation/hud.hpp>
#include <reht2/session/hud.hpp>
#include <sstream>

namespace delivery_io {
class HudFeed {
public:
    using Run=reht2::session::Delivery;
    HudFeed(const reht2::session::Employment* departure,bool mph,bool trace,bool map);
    void feedback(std::ostream&,const Run&) const;
    void sample(const Run&);
    void finish(const Run&);
    void report(std::ostream&,bool history=true) const;
private:
    const reht2::session::Employment* departure_;
    reht2::presentation::SpeedUnit unit_;
    bool trace_,map_,first_=true;
    reht2::model::Hud previous_{};
    std::ostringstream track_,last_;
    void write(std::ostream&,const reht2::model::Hud&,const Run&,bool map=false) const;
};
} // namespace delivery_io
