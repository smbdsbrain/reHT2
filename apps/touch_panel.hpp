#pragma once
#include <reht2/session/touch.hpp>
#include <reht2/presentation/road_hud.hpp>
#include <algorithm>
#include <cmath>

namespace trip {
// Rerasterise a button only when its pressure or size changes. Moving the
// steering origin only changes the final quad translation.
struct TouchPanel {
    using Touch=reht2::session::TouchControls;
    std::array<reht2::presentation::HudLayer,Touch::count> layers{};
    std::array<int,Touch::count> state{};

    void update(const Touch& touch) {
        for (auto c:{Touch::steer,Touch::gas,Touch::brake,Touch::action}) {
            const auto r=touch.button(c);
            auto& layer=layers[c];
            layer.x=unsigned(r.x);
            layer.y=unsigned(r.y);
            const int w=int(r.w),h=int(r.h);
            layer.visible=w>0 && h>0;
            if (!layer.visible) continue;
            const auto level=touch.level(c);
            const int pos=int(std::lround(level*float(c==Touch::steer ? w/2-h/2 : h)));
            const int key=pos+(touch.held(c) ? 1024 : 0);
            auto& m=layer.image;
            if (layer.revision && state[c]==key && m.width==unsigned(w) && m.height==unsigned(h)) continue;
            state[c]=key;
            ++layer.revision;
            m.width=unsigned(w);
            m.height=unsigned(h);
            m.rgba.assign(4*m.width*m.height,0);
            for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
                const int dx=x-w/2,dy=y-h/2;
                const int radius=c==Touch::steer ? h/2 : 16;
                const int a=std::max(0,std::abs(dx)-w/2+radius);
                const int b=std::max(0,std::abs(dy)-h/2+radius);
                const int rr=a*a+b*b;
                if (rr>radius*radius) continue;
                bool line=rr>(radius-2)*(radius-2), fill=false;
                if (c==Touch::steer) {
                    const int dist=(dx-pos)*(dx-pos)+dy*dy;
                    line|=dist<15*15 || (std::abs(dy)<2 && std::abs(dx)<w/2-24);
                    fill=dist<22*22;
                } else if (c==Touch::action) {
                    // Bent return arrow, the same action as Enter at a depot.
                    line|=(std::abs(dx-18)<=3 && dy>=-17 && dy<=7) ||
                          (std::abs(dy-5)<=3 && dx>=-17 && dx<=18) ||
                          (dx<=-6 && std::abs(std::abs(dy-5)-(dx+20))<=3);
                    fill=touch.held(c);
                } else {
                    const int arrow=c==Touch::gas ? dy : -dy;
                    line|=(std::abs(dx)<21 && std::abs(arrow+10-std::abs(dx))<=4);
                    fill=y>=h-pos;
                }
                using Color=std::array<std::uint8_t,4>;
                const Color accent=c==Touch::gas ? Color{75,220,135,150} :
                                   c==Touch::brake ? Color{245,92,66,165} : Color{51,170,219,168};
                const auto color=line ? Color{241,249,255,215} : fill ? accent : Color{9,26,38,100};
                std::copy(color.begin(),color.end(),m.rgba.data()+4*(y*w+x));
            }
        }
    }
};
} // namespace trip
