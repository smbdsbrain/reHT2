#include "sport.hpp"
#include <reht2/assets/roam.hpp>
#include <reht2/assets/terrain.hpp>
#include <reht2/assets/weather.hpp>
#include <reht2/presentation/sport.hpp>
#include <reht2/sim/weather.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sporting {
namespace {
using namespace presentation;

// A tint for the exterior panels only. Leave glass, tyres, decals and
// the driver's copy of shared source materials untouched.
void paint(VisualModel& visual,unsigned shade) {
    if (!shade || shade>7) return;
    constexpr unsigned colors[]={0,0x457acf,0xcc4934,0xfdbe4c,0x50ac72,0x8150bc,0xdedede,0x393e48};
    const auto rgb=colors[shade];
    for (auto& m:visual.scene.materials) {
        auto label=m.name;
        for (auto& ch:label) if (ch>='A' && ch<='Z') ch=char(ch+32);
        if (label.find("kabin")==label.npos && label.find("kabine")==label.npos &&
            label.find("kapot")==label.npos && label.find("carriage")==label.npos &&
            label.find("cabin")==label.npos && label.find("body")==label.npos) continue;
        for (std::size_t n=0;n+3<m.rgba.size();n+=4) {
            const unsigned light=(2u*m.rgba[n]+3u*m.rgba[n+1]+m.rgba[n+2])/6;
            if (light<20 || light>214) continue;
            for (unsigned j=0;j<3;++j) {
                const auto tone=(rgb>>(16-j*8))&255;
                m.rgba[n+j]=static_cast<std::uint8_t>(std::min(255u,(light*tone+24u*m.rgba[n+j])/142));
            }
        }
    }
}
struct Course {
    const Arena& arena;
    Scene scene;
    std::array<TruckRig,seats> rigs{};
    SportPanel hud;
    TruckRig ball{};
    unsigned me=seats;
    std::optional<sim::Weather> sky;
    Course(const Context& c,const SportFrame& f,unsigned id):arena(c.arena) {
        for (unsigned i=0;i<seats;++i) if (f.cars[i].id==id) me=i;
        if (me==seats || f.options.sport!=arena.sport) throw std::invalid_argument("missing competitor");
        const auto key=arena.sport==Sport::circuit ? "menv/dr" : arena.sport==Sport::trial ? "mtr/tr" : "mtb/tb";
        assets::Selection pick;
        pick.night=f.options.night;
        pick.keys["refer_StartKey"]=f.options.direction-1;
        pick.level=2;
        scene=checked(assets::load_visual(c.source,key,c.o.quality,pick)).scene;
        if (arena.land) {
            formats::Room room;
            for (const auto& lane:arena.routes) {
                formats::Segment s{};
                for (auto& m:lane.road.marks) s.points.push_back(m.xyz);
                room.segments.push_back(std::move(s));
            }
            assets::append_terrain(scene,*arena.land,room,{});
        }
        if (arena.sport==Sport::ball) {
            ball.radius=static_cast<float>(arena.radius);
            pick.root="AnmObj0251";
            auto model=checked(assets::load_visual(c.source,key,c.o.quality,pick));
            install_vehicle(scene,ball,std::move(model),{});
        }
        auto climate=checked(assets::load_climate(c.source));
        climate.settings.start_seconds=f.options.night ? 23*3600 : 11*3600;
        climate.settings.fair=f.options.wet ? 0u : 100u;
        sky=sim::Weather::create(climate);
        if (sky && f.options.night) sky->command({sim::SkyAction::low,0});
        if (sky && f.options.wet) sky->command({sim::SkyAction::wiper,1});
        hud=append_sport(scene,arena,f,me);
        auto load=[&](unsigned i){
            const auto& car=f.cars[i];
            const auto& spec=c.data.vehicles.at(car.player.slot);
            auto choice=assets::appearance({},2,0);
            auto look=checked(assets::load_vehicle(c.source,spec.key,spec.slot,c.o.quality,choice));
            paint(look.exterior,car.player.paint);
            if (i==me) rigs[i]=append_truck(scene,spec.wheel_radius_m,true);
            else rigs[i].radius=spec.wheel_radius_m;
            install_vehicle(scene,rigs[i],std::move(look.exterior),i==me ? std::move(look.cabin) : VisualModel{});
        };
        for (unsigned i=0;i<seats;++i) if (i!=me && f.cars[i].id) load(i);
        load(me);
    }
    TruckFrame show(const SportFrame& f,float aspect,bool cabin,bool table) {
        const auto& car=f.cars[me];
        TripState s{};
        s.x=car.pose.x; s.y=car.pose.y; s.z=car.pose.z+rigs[me].radius+ride;
        s.free_drive=true; s.contacts=4; s.yaw=car.pose.yaw; s.steering=car.pose.wheel;
        s.drive.gear=car.gear; s.drive.speed_m_s=car.speed; s.drive.rpm=car.rpm;
        s.drive.position_m=car.travel;
        for (auto& wheel:s.wheels) { wheel.height=car.pose.z; wheel.contact=true; }
        if (sky) while (sky->state().tick<f.elapsed) sky->step(car.speed);
        auto frame=follow(scene,rigs[me],s,s,1.,aspect,cabin,sky ? &sky->frame() : nullptr);
        for (unsigned i=0;i<seats;++i) if (i!=me && !rigs[i].outside.empty()) {
            const auto& e=f.cars[i];
            show_driver(frame,scene,rigs[i],e.pose,e.travel,e.id && !e.out && !e.finish,
                        (e.gear==0 ? 2u : 0u)|(f.options.night ? VisualModel::running : 0u));
        }
        if (arena.sport==Sport::ball) {
            TruckPose pos{f.ball.x,f.ball.y,arena.centre[2]-arena.radius,f.ball.spin};
            show_driver(frame,scene,ball,pos,0,true,0);
        }
        show_sport(frame,hud,arena,f,me,table,aspect);
        return frame;
    }
};
} // namespace
void render_check(const Context& c,const SportFrame& f,unsigned me) {
    Course world(c,f,me);
    if (!presentation::validate(world.scene,presentation::collect(world.scene,{},{1,0,0})))
        throw std::runtime_error("invalid sport geometry");
    for (bool cab:{false,true}) {
        auto frame=world.show(f,16.f/9,cab,true);
        if (!(frame.frame.fog_start<frame.frame.fog_end) || frame.frame.commands.empty() ||
            frame.transforms.size()!=world.scene.meshes.size()) throw std::runtime_error("invalid sport view");
        for (const auto& v:frame.frame.commands) for (float x:frame.transforms.at(v.mesh))
            if (!std::isfinite(x)) throw std::runtime_error("invalid sport pose");
    }
}
} // namespace sporting

#ifdef REHT2_GLES2
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "window.hpp"

namespace sporting {
namespace {
struct Screen final:Display {
    const Context& ctx;
    Course course;
    view::Window window;
    bool cabin=false,table=false;
    Screen(const Context& c,const SportFrame& f,unsigned id)
        :ctx(c),course(c,f,id),window(960,540,c.o.capture.empty()) {
        window.upload(course.scene);
        SDL_SetWindowTitle(window.native(),("reHT2 / "+c.o.player.name).c_str());
    }
    void poll() override {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) quit=true;
            if (e.type!=SDL_KEYDOWN || e.key.repeat) continue;
            const auto key=e.key.keysym.sym;
            if (key==SDLK_ESCAPE) quit=true;
            if (key==SDLK_RETURN) start=true;
            if (key==SDLK_v) cabin=!cabin;
            if (key==SDLK_TAB) table=!table;
            if (key==SDLK_n) again=true;
        }
        const auto* key=SDL_GetKeyboardState(nullptr);
        input={}; keys=0;
        if (!(SDL_GetWindowFlags(window.native())&SDL_WINDOW_INPUT_FOCUS)) return;
        if (key[SDL_SCANCODE_LEFT] || key[SDL_SCANCODE_A]) keys|=1;
        if (key[SDL_SCANCODE_RIGHT] || key[SDL_SCANCODE_D]) keys|=2;
        if (key[SDL_SCANCODE_UP]) keys|=4;
        if (key[SDL_SCANCODE_DOWN]) keys|=8;
        if (key[SDL_SCANCODE_LCTRL] || key[SDL_SCANCODE_RCTRL]) keys|=16;
        if (key[SDL_SCANCODE_W]) keys|=32;
        if (key[SDL_SCANCODE_S]) keys|=64;
        if (key[SDL_SCANCODE_SPACE]) keys|=128;
        input.recover=key[SDL_SCANCODE_R]!=0;
    }
    void draw(const SportFrame& f) override {
        int w=0,h=0;
        SDL_GL_GetDrawableSize(window.native(),&w,&h);
        if (w<=0 || h<=0) return;
        auto frame=course.show(f,float(w)/float(h),cabin,table);
        auto& d=window.device();
        if (!d.draw(d.handle(),frame.frame,w,h,frame.transforms)) throw std::runtime_error("sport frame");
        if (ctx.o.capture.empty()) SDL_GL_SwapWindow(window.native());
        else { auto pixels=d.pixels(w,h); view::save(pixels,w,h,ctx.o.capture); }
    }
};
}
std::unique_ptr<Display> screen(const Context& c,const SportFrame& f,unsigned id) {
    return std::make_unique<Screen>(c,f,id);
}
} // namespace sporting
#endif
