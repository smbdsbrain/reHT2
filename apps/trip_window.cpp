#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "projector.hpp"
#include "road_hud.hpp"
#include "touch_panel.hpp"
#include "window.hpp"

#include <reht2/assets/passage.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/session/drive.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace trip {
namespace {
using namespace reht2;

void SDLCALL callback(void* context, Uint8* output, int bytes) {
    if (bytes > 0) static_cast<presentation::StereoQueue*>(context)->receive(output,static_cast<std::size_t>(bytes));
}

class Sound {
public:
    explicit Sound(Run& run) {
        if (run.audio != "mix" || (run.options.test && !run.options.mix)) return;
        SDL_AudioSpec desired{};
        desired.freq = presentation::sample_rate;
        desired.format = AUDIO_S16SYS;
        desired.channels = 2;
        desired.samples = 512;
        desired.callback = callback;
        desired.userdata = &run.queue;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
            device_ = SDL_OpenAudioDevice(nullptr,0,&desired,nullptr,0);
        if (!device_) { run.audio = "unavailable"; return; }
        run.audio = SDL_GetCurrentAudioDriver();
        run.device = true;
    }
    // Only the accelerated device test needs pacing. Live input and physics
    // never wait on a sound callback, even if a device stops consuming.
    void pace_test(const Run& run) const {
        if (!device_) return;
        if (run.queue.pending() >= 1200) pause(false);
        const auto start = SDL_GetTicks();
        while (run.queue.pending() > 3200 && SDL_GetTicks()-start < 100)
            SDL_Delay(1);
    }
    void pause(bool paused) const { if (device_) SDL_PauseAudioDevice(device_,paused ? 1 : 0); }
    ~Sound() { if (device_) SDL_CloseAudioDevice(device_); }
private:
    SDL_AudioDeviceID device_ = 0;
};

using Physical=session::Key;
static_assert(unsigned(SDL_SCANCODE_A)==session::code(Physical::a) &&
              unsigned(SDL_SCANCODE_KP_PLUS)==session::code(Physical::plus));
SDL_Keycode logical(Physical key,SDL_Keycode fallback) {
    using K=Physical;
    if (key==K::none) return SDLK_UNKNOWN;
    if (key>=K::a && key<=K::z) return SDLK_a+int(key)-int(K::a);
    if (key==K::enter) return SDLK_RETURN;
    if (key==K::tab) return SDLK_TAB;
    if (key==K::space) return SDLK_SPACE;
    if (key==K::back) return SDLK_BACKSPACE;
    if (key==K::del) return SDLK_DELETE;
    if (key>=K::f1 && key<=K::pad_enter) return SDL_SCANCODE_TO_KEYCODE(int(key));
    return fallback;
}
session::Keys sample_keys(const session::Bindings& map,const Uint8* physical) {
    session::Keys keys;
    for (unsigned i=1;i<=session::code(Physical::pad_enter);++i)
        if (physical[i]) keys.set(map.translate(static_cast<Physical>(i)));
    if (physical[SDL_SCANCODE_LCTRL] || physical[SDL_SCANCODE_RCTRL]) keys.set(Physical::ctrl);
    return keys;
}

class Controls {
public:
    Controls(Run& run,session::TouchControls& touch) : mapping_(run.options.mapping),touch_(touch) {
        reload(run);
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER)==0) {
            SDL_InitSubSystem(SDL_INIT_HAPTIC);
            connect();
        }
    }
    ~Controls() { disconnect(); }
    void event(const SDL_Event& e) {
        if ((e.type==SDL_CONTROLLERDEVICEADDED || e.type==SDL_JOYDEVICEADDED) && !stick()) connect();
        if (e.type==SDL_JOYDEVICEREMOVED && stick() && SDL_JoystickInstanceID(stick())==e.jdevice.which) {
            disconnect();
            input_.controller(false);
            connect();
        }
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                                          e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)) {
            focused = e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
            input_.focus(focused);
            if (!focused) { arrows_=initial_; touch_.reset(); stop(); }
        }
    }

    void reload(Run& run) {
        if (vehicle_!=run.session.vehicle().slot) {
            if (vehicle_!=~0u) run.shifter.reset(run.session.state().drive);
            vehicle_=run.session.vehicle().slot;
        }
        if (run.world && run.world->job) initial_=session::KeyPedals::for_load(
            run.session.vehicle(),run.world->job->order().kilograms,session::Keyboard::freight);
        reset();
    }
    void stop() {
        motors_={};
        if (motor_) SDL_HapticStopAll(motor_);
#if SDL_VERSION_ATLEAST(2,0,9)
        if (pad_ && !motor_) SDL_GameControllerRumble(pad_,0,0,0);
#endif
    }
    void feedback(const Run& run) {
#if SDL_VERSION_ATLEAST(2,0,9)
        if (pad_ && !motor_ && focused) {
            const auto now=double(SDL_GetPerformanceCounter())*1000./double(SDL_GetPerformanceFrequency());
            const auto gain=float(run.console.level(presentation::Channel::feedback))*.01f;
            if (run.pulses!=last_ && run.pulse.ticks && gain>0)
                motors_.impact(now,float(run.pulse.force)*.001f/gain,double(run.pulse.ticks)/model::hz);
            last_=run.pulses;
            if (auto v=motors_.update(now,run.vibration,gain))
                SDL_GameControllerRumble(pad_,Uint16(v->low*65535),Uint16(v->high*65535),v->hold_ms);
            return;
        }
#endif
        if (!focused || run.pulses==last_) return;
        last_=run.pulses;
        if (!run.pulse.ticks || !run.pulse.force) return;
        const auto ms=Uint32((1000*run.pulse.ticks+119)/120);
        const auto force=run.pulse.force;
        if (rumble_) {
            SDL_HapticRumblePlay(motor_,float(std::abs(force))*.001f,ms);
        } else if (motor_) {
            SDL_HapticEffect push{};
            push.type=SDL_HAPTIC_CONSTANT;
            push.constant.direction.type=SDL_HAPTIC_CARTESIAN;
            push.constant.direction.dir[0]=1;
            push.constant.length=ms;
            push.constant.level=static_cast<Sint16>(force*32);
            if (effect_==-1) effect_=SDL_HapticNewEffect(motor_,&push);
            else if (SDL_HapticUpdateEffect(motor_,effect_,&push)<0) return;
            if (effect_>=0) SDL_HapticRunEffect(motor_,effect_,1);
        }
    }
    void reset() { stop(); touch_.reset(); arrows_=initial_; input_.focus(false); input_.focus(focused); }

    model::TripInput sample(Run& run) {
        const auto speed=run.session.state().drive.speed_m_s;
        const auto* key=SDL_GetKeyboardState(nullptr);
        const auto& opts=run.options;
        if (opts.bound_keys()) {
            const auto mapped=sample_keys(opts.settings.bindings,key);
            run.player.look(mapped[Physical::del],mapped[Physical::page_down]);
            input_.keyboard(run.shifter.pedals(arrows_,mapped,speed));
        } else {
            run.player.look(key[SDL_SCANCODE_DELETE]!=0,key[SDL_SCANCODE_PAGEDOWN]!=0);
            const bool forward=!run.sky && key[SDL_SCANCODE_W];
            const bool reverse=key[SDL_SCANCODE_S];
            const bool left=key[SDL_SCANCODE_A] || key[SDL_SCANCODE_LEFT];
            const bool right=key[SDL_SCANCODE_D] || key[SDL_SCANCODE_RIGHT];
            const bool ctrl=key[SDL_SCANCODE_LCTRL] || key[SDL_SCANCODE_RCTRL];
            input_.keyboard(session::keyboard(arrows_,{left,right,key[SDL_SCANCODE_UP]!=0,key[SDL_SCANCODE_DOWN]!=0,
                            ctrl,forward,reverse,key[SDL_SCANCODE_SPACE]!=0,key[SDL_SCANCODE_H]!=0},speed));
        }
        if (pad_ && SDL_GameControllerGetAttached(pad_)) {
            session::Pad pad;
            pad.steering=SDL_GameControllerGetAxis(pad_,SDL_CONTROLLER_AXIS_LEFTX);
            pad.gas=SDL_GameControllerGetAxis(pad_,SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
            pad.brake=SDL_GameControllerGetAxis(pad_,SDL_CONTROLLER_AXIS_TRIGGERLEFT);
            pad.combined=SDL_GameControllerGetAxis(pad_,SDL_CONTROLLER_AXIS_RIGHTY);
            pad.reverse=SDL_GameControllerGetButton(pad_,SDL_CONTROLLER_BUTTON_B)!=0;
            pad.horn=SDL_GameControllerGetButton(pad_,SDL_CONTROLLER_BUTTON_A)!=0;
            input_.controller(true,mapping_.gamepad(pad,speed));
        } else if (wheel_ && SDL_JoystickGetAttached(wheel_)) {
            session::Pad pad;
            pad.steering=SDL_JoystickGetAxis(wheel_,0);
            const auto axes=SDL_JoystickNumAxes(wheel_);
            if (axes>1) pad.combined=SDL_JoystickGetAxis(wheel_,1);
            // Common split-pedal wheels report +32767 at rest.
            if (axes>2) {
                pad.gas=(32767-pad.combined)/2;
                pad.brake=(32767-SDL_JoystickGetAxis(wheel_,2))/2;
            }
            pad.horn=SDL_JoystickGetButton(wheel_,0)!=0;
            pad.reverse=SDL_JoystickGetButton(wheel_,1)!=0;
            input_.controller(true,mapping_.read(pad,speed));
        } else input_.controller(false);
        const auto input=opts.touch ? touch_.apply(input_.sample(),speed) : input_.sample();
        return opts.bound_keys() ? run.shifter.couple(input,opts.settings.manual) : input;
    }

    bool focused = true;
private:
    SDL_Joystick* stick() const { return pad_ ? SDL_GameControllerGetJoystick(pad_) : wheel_; }
    void disconnect() {
        stop();
        if (motor_) SDL_HapticClose(motor_);
        if (pad_) SDL_GameControllerClose(pad_);
        if (wheel_) SDL_JoystickClose(wheel_);
        motor_=nullptr; pad_=nullptr; wheel_=nullptr; effect_=-1; rumble_=false;
    }
    void connect() {
        for (int i=0;i<SDL_NumJoysticks() && !stick();++i)
            if (SDL_IsGameController(i)) pad_=SDL_GameControllerOpen(i);
        for (int i=0;i<SDL_NumJoysticks() && !stick();++i) {
#if SDL_VERSION_ATLEAST(2,0,6)
            if (SDL_JoystickGetDeviceType(i)==SDL_JOYSTICK_TYPE_WHEEL) wheel_=SDL_JoystickOpen(i);
#else
            // SDL 2.0.5 has no device type. Only accept an unmapped haptic
            // joystick as a wheel when it has a steering and a pedal axis.
            if (SDL_IsGameController(i)) continue;
            auto* joy=SDL_JoystickOpen(i);
            if (joy && SDL_JoystickIsHaptic(joy)==1 && SDL_JoystickNumAxes(joy)>=2) wheel_=joy;
            else if (joy) SDL_JoystickClose(joy);
#endif
        }
#if SDL_VERSION_ATLEAST(2,0,18)
        if (pad_ && SDL_GameControllerHasRumble(pad_)) return;
#endif
        if (stick() && SDL_JoystickIsHaptic(stick())==1) {
            motor_=SDL_HapticOpenFromJoystick(stick());
            if (motor_ && !(SDL_HapticQuery(motor_)&SDL_HAPTIC_CONSTANT)) {
                if (SDL_HapticRumbleSupported(motor_)==1 && SDL_HapticRumbleInit(motor_)==0) rumble_=true;
                else { SDL_HapticClose(motor_); motor_=nullptr; }
            }
        }
    }
    presentation::GamepadRumble motors_;
    bool rumble_=false;
    SDL_Haptic* motor_=nullptr;
    SDL_Joystick* wheel_=nullptr;
    int effect_=-1;
    unsigned last_=0;
    unsigned vehicle_=~0u;
    SDL_GameController* pad_ = nullptr;
    session::TripControls input_;
    session::Mapping mapping_;
    session::TouchControls& touch_;
    session::KeyPedals initial_,arrows_;
};

} // namespace

void menu_window(session::Menu& menu,const Options& opts) {
    auto menu_size=[&] {
        auto prefs=menu.result().display;
        prefs.mode=menu.live_mode();
        return prefs.mode ? prefs.size(false) : model::ScreenMode{960,540,32};
    };
    auto size=menu_size();
    view::Window win(int(size.width),int(size.height),!opts.test);
    SDL_SetWindowTitle(win.native(),"reHT2");
    bool uploaded=false,dirty=true;
    struct TextScope { ~TextScope() { SDL_StopTextInput(); } } text_input;
    SDL_StopTextInput();
    auto last=SDL_GetTicks();
    do {
        int w=0,h=0;
        SDL_GL_GetDrawableSize(win.native(),&w,&h);
        const auto requested=menu_size();
        if (requested.width!=size.width || requested.height!=size.height) {
            SDL_SetWindowSize(win.native(),int(requested.width),int(requested.height));
            SDL_GetWindowSize(win.native(),&w,&h);
            size=requested;
            if (menu.preview() && (w!=int(requested.width) || h!=int(requested.height))) menu.unavailable();
            SDL_GL_GetDrawableSize(win.native(),&w,&h);
            dirty=true;
        }
        if (dirty && w>0 && h>0) {
            model::Scene scene;
            const auto f=presentation::menu_frame(scene,menu.screen(),float(w)/float(h),opts.font ? &*opts.font : nullptr);
            if (!uploaded) win.upload(scene);
            else win.replace(scene);
            uploaded=true;
            auto& d=win.device();
            if (!d.draw(d.handle(),f.frame,w,h,f.transforms)) throw std::runtime_error("invalid menu frame");
            if (opts.test) {
                if (!opts.capture.empty()) {
                    auto pixels=d.pixels(w,h);
                    view::save(pixels,w,h,opts.capture);
                }
                d.finish();
                return;
            }
            SDL_GL_SwapWindow(win.native());
            dirty=false;
        }
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e,menu.splash() ? 25 : 120)) {
            dirty=true;
            if (e.type==SDL_QUIT) { menu.close(); return; }
            if (e.type==SDL_WINDOWEVENT && (e.window.event==SDL_WINDOWEVENT_LEAVE ||
                e.window.event==SDL_WINDOWEVENT_FOCUS_LOST)) {
                menu.leave_pointer();
                if (menu.preview() && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST) menu.unavailable();
            }
            if (e.type==SDL_TEXTINPUT) menu.text(e.text.text);
            if (e.type==SDL_KEYDOWN)
                menu.key(static_cast<session::Key>(e.key.keysym.scancode),e.key.repeat!=0);
            if (e.type==SDL_MOUSEWHEEL) menu.wheel(e.wheel.y);
            if (e.type==SDL_MOUSEMOTION || (e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT)) {
                SDL_GetWindowSize(win.native(),&w,&h);
                const bool click=e.type==SDL_MOUSEBUTTONDOWN;
                menu.pointer(click ? e.button.x : e.motion.x,click ? e.button.y : e.motion.y,
                             w,h,click,click ? e.button.clicks : 1);
            }
        }
        const auto now=SDL_GetTicks();
        if (menu.editing()!=bool(SDL_IsTextInputActive())) {
            if (menu.editing()) SDL_StartTextInput(); else SDL_StopTextInput();
        }
        dirty=menu.elapse(now-last) || dirty;
        last=now;
    } while (menu.launch()==session::Launch::waiting);
}

namespace {
class FilmOutput {
    SDL_AudioDeviceID id_=0;
public:
    explicit FilmOutput(bool enabled) {
        if (!enabled || SDL_InitSubSystem(SDL_INIT_AUDIO)!=0) return;
        SDL_AudioSpec fmt{};
        fmt.freq=presentation::sample_rate;
        fmt.format=AUDIO_S16SYS;
        fmt.channels=2; fmt.samples=512;
        id_=SDL_OpenAudioDevice(nullptr,0,&fmt,nullptr,0);
        if (id_) SDL_PauseAudioDevice(id_,0);
    }
    void send(Screening& p) {
        if (id_ && SDL_GetQueuedAudioSize(id_)<19200)
            for (const auto& block:p.samples) SDL_QueueAudio(id_,block.data(),Uint32(sizeof block));
        p.samples.clear();
    }
    void clear() { if (id_) SDL_ClearQueuedAudio(id_); }
    ~FilmOutput() { if (id_) SDL_CloseAudioDevice(id_); }
};
std::optional<session::Transport> movie_button(SDL_Keycode k) {
    using T=session::Transport;
    switch (k) {
    case SDLK_LEFT: return T::slower;
    case SDLK_RIGHT: return T::faster;
    case SDLK_RETURN: case SDLK_UP: return T::play;
    case SDLK_DOWN: return T::reverse;
    case SDLK_SPACE: case SDLK_PAUSE: return T::pause;
    case SDLK_COMMA: case SDLK_PAGEUP: return T::previous;
    case SDLK_PERIOD: case SDLK_PAGEDOWN: return T::next;
    case SDLK_HOME: return T::home;
    case SDLK_ESCAPE: return T::exit;
    default: return {};
    }
}
} // namespace

void film_window(Screening& p) {
    using Clock=std::chrono::steady_clock;
    const auto& o=p.options;
    int w=o.lite ? 640 : 1280,h=o.lite ? 360 : 720;
    view::Window win(w,h,!o.test);
    SDL_SetWindowTitle(win.native(),("reHT2 / "+o.playing).c_str());
    win.upload(p.scene);
    unsigned loaded=p.loads;
    FilmOutput output(p.audible && !o.test);
    auto draw=[&]{
        SDL_GL_GetDrawableSize(win.native(),&w,&h);
        if (w<=0 || h<=0) return;
        if (loaded!=p.loads) { win.replace(p.scene); loaded=p.loads; }
        auto f=p.draw(float(w)/float(h));
        auto& d=win.device();
        if (!d.draw(d.handle(),f.frame,w,h,f.transforms)) throw std::runtime_error("invalid film frame");
        if (!o.test) SDL_GL_SwapWindow(win.native());
        else if (!o.capture.empty()) {
            auto pixels=d.pixels(w,h);
            view::save(pixels,w,h,o.capture);
        }
    };
    draw();
    if (o.test) { win.device().finish(); return; }
    auto last=Clock::now();
    bool focused=true;
    while (!p.head.closed()) {
        auto position=p.head.position();
        const auto speed=p.head.speed();
        bool redraw=false;
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event,p.head.running() ? 6 : 100)) do {
            std::optional<session::Transport> key;
            if (event.type==SDL_QUIT) return;
            if (event.type==SDL_WINDOWEVENT) {
                redraw=true;
                if (event.window.event==SDL_WINDOWEVENT_FOCUS_LOST || event.window.event==SDL_WINDOWEVENT_FOCUS_GAINED) {
                    focused=event.window.event==SDL_WINDOWEVENT_FOCUS_GAINED;
                    p.head.focus(focused); last=Clock::now(); output.clear();
                }
            }
            if (!focused) continue;
            if (event.type==SDL_KEYDOWN) {
                const auto k=event.key.keysym.sym;
                key=movie_button(k);
                if (k==SDLK_v && !event.key.repeat) { p.camera=!p.camera.value_or(p.frame.cabin); redraw=true; }
                if (k==SDLK_TAB && !event.key.repeat) { p.hidden=!p.hidden; redraw=true; }
            }
            if (!p.hidden && event.type==SDL_MOUSEBUTTONDOWN && event.button.button==SDL_BUTTON_LEFT) {
                int width=0,height=0;
                SDL_GetWindowSize(win.native(),&width,&height);
                key=session::Projector::button(event.button.x,event.button.y,width,height);
                const auto scale=std::min(width/960.,height/540.);
                if (scale>0.) {
                    const auto x=(event.button.x-width*.5)/scale+480;
                    const auto y=(event.button.y-height*.5)/scale+270;
                    if (x>=220 && x<=512 && y>=457 && y<=482) {
                        p.head.seek(unsigned(std::round((x-220)/292*p.head.last())));
                        output.clear();
                    }
                }
            }
            if (key) { p.head.command(*key); output.clear(); last=Clock::now(); }
        } while (SDL_PollEvent(&event));
        if (p.head.closed()) break;
        const auto now=Clock::now();
        const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(now-last).count();
        last=now;
        const bool continuous=p.head.speed()==10 && p.head.position()==position;
        p.head.elapse(static_cast<unsigned>(std::clamp<long long>(elapsed,0,100000)));
        if (position!=p.head.position()) {
            p.show(continuous);
            output.send(p);
            redraw=true;
        }
        if (redraw || speed!=p.head.speed()) draw();
        if (o.demo && p.head.position()==p.head.last() && !p.head.running()) break;
    }
}

void window(Run& run) {
    const auto& opts = run.options;
    model::Scene scene;
    presentation::TruckRig rig{};
    run.scene(scene,rig);
    const auto size=opts.settings.display.size(opts.lite);
    int w=int(size.width),h=int(size.height);
    view::Window win(w,h,!opts.test);
    win.upload(scene);
    run.graphics = win.device().info().version;
    Sound output(run);
    auto dashboard=win.device().info().max_texture>=1600 ? road_hud(run) : nullptr;
    auto& bonnet=run.cabin;
    session::TouchControls touch;
    TouchPanel buttons;
    const auto touch_visible=[&] {
        return opts.touch && (!opts.replay || opts.test) && !run.player.suspended() && !run.console.open() &&
            !(run.world && (run.world->page ||
              (run.world->job && session::RoadDesk::ordering(*run.world->job))));
    };
    touch.layout(unsigned(600.*w/h));
    auto draw = [&](double alpha, bool capture) {
        SDL_GL_GetDrawableSize(win.native(),&w,&h);
        if (w <= 0 || h <= 0) return;
        if (run.world && run.world->dirty) {
            run.scene(scene,rig);
            win.replace(scene);
        }
        auto frame = presentation::follow(scene,rig,run.session.previous(),run.session.state(),
                                           alpha,static_cast<float>(w)/static_cast<float>(h),bonnet,
                                           run.sky ? &run.sky->frame() : nullptr,run.view());
        frame.record_instances=run.expanded();
        if (run.world && run.world->job) run.world->display(frame,scene,static_cast<float>(w)/static_cast<float>(h));
        else if (run.world && run.world->page==1)
            presentation::show_page(frame,run.world->page_mesh,float(w)/float(h));
        if (run.world) run.world->sheet.update(frame,static_cast<float>(w)/static_cast<float>(h),
                                               run.session.previous(),run.session.state(),alpha,bool(run.world->job));
        if (run.movie && !run.movie->ready()) presentation::show_rec(frame,run.indicator,float(w)/float(h));
        auto& device = win.device();
        const bool panel=bool(dashboard);
        if (panel) update_hud(*dashboard,run,rig,frame,unsigned(w),unsigned(h));
        const auto views=run.decorate(frame,scene,rig,w,h,bonnet);
        if (!device.drive(frame,views,w,h))
            throw std::runtime_error("invalid trip frame");
        if (panel) device.overlay(*dashboard);
        if (touch_visible()) {
            touch.layout(unsigned(600.*w/h));
            buttons.update(touch);
            device.controls(buttons.layers,touch.width());
        }
        ++run.frames;
        run.batches = std::max(run.batches,frame.frame.commands.size());
        if (capture) {
            auto pixels = device.pixels(w,h);
            view::save(pixels,w,h,opts.capture);
        }
        if (!opts.test) SDL_GL_SwapWindow(win.native());
    };
    auto sound_page=[&](bool capture) {
        SDL_GL_GetDrawableSize(win.native(),&w,&h);
        if (w<=0 || h<=0) return;
        model::Scene panel;
        const auto frame=presentation::menu_frame(panel,run.console.screen(),float(w)/float(h));
        win.replace(panel);
        auto& d=win.device();
        if (!d.draw(d.handle(),frame.frame,w,h,frame.transforms)) throw std::runtime_error("invalid sound frame");
        ++run.frames;
        if (capture) {
            auto pixels=d.pixels(w,h);
            view::save(pixels,w,h,opts.capture);
        }
        if (!opts.test) SDL_GL_SwapWindow(win.native());
    };
    if (opts.test && run.console.open()) {
        sound_page(!opts.capture.empty());
        win.device().finish();
        return;
    }
    if (opts.test) {
        const bool page=run.world && run.world->page;
        if (page) {
            draw(1,!opts.capture.empty());
            run.world->show_page(0);
        }
        const auto ticks = run.duration();
        for (unsigned i=0; i<ticks; ++i) {
            output.pace_test(run);
            run.step(run.command());
            const bool done=run.world && run.world->finished;
            // A section is a short test of its last state. Keep the existing
            // sampling point for all earlier recordings.
            const bool capture = !page && !opts.capture.empty() && (opts.freight.section() ?
                (i+1==ticks || done) : i+1==std::min(ticks/2+ticks/10,1056u));
            if (i%24 == 0 || capture || i+1 == ticks || done) {
                SDL_PumpEvents();
                draw(1,capture);
                if (done) break;
            }
        }
        win.device().finish();
        return;
    }

    using Clock = std::chrono::steady_clock;
    Controls controls(run,touch);
    using Key=session::CabKey;
    auto& player=run.player;
    session::FrameClock clock({});
    bool redraw_console=run.console.open();
    const auto champion=[&] {
        return run.world && run.world->career && run.world->accounts().champion()!=0;
    };
    bool announced=champion();
    auto last = Clock::now();
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) return;
            controls.event(e);
            if (opts.touch && e.type==SDL_FINGERUP) touch.release(e.tfinger.fingerId);
            if (touch_visible() && controls.focused && !opts.replay) {
                if (e.type==SDL_FINGERMOTION)
                    touch.move(e.tfinger.fingerId,e.tfinger.x,e.tfinger.y);
                if (e.type==SDL_FINGERDOWN && touch.press(e.tfinger.fingerId,e.tfinger.x,e.tfinger.y)) {
                    // Enter follows the same depot and recovery logic as the keyboard.
                    e={};
                    e.type=SDL_KEYDOWN;
                    e.key.keysym.sym=SDLK_RETURN;
                    e.key.keysym.scancode=SDL_SCANCODE_RETURN;
                }
            }
            if (e.type==SDL_WINDOWEVENT && (e.window.event==SDL_WINDOWEVENT_FOCUS_LOST ||
                                             e.window.event==SDL_WINDOWEVENT_FOCUS_GAINED)) {
                player.focus(controls.focused);
                output.pause(player.suspended() || run.console.open() || (run.world && (run.world->page ||
                    (run.world->job && session::RoadDesk::ordering(*run.world->job)))));
                last=Clock::now();
            }
            if (run.console.open()) {
                if (e.type==SDL_WINDOWEVENT) redraw_console=true;
                if (controls.focused && (e.type==SDL_MOUSEMOTION ||
                    (e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT && e.button.clicks==1))) {
                    int width=0,height=0;
                    SDL_GetWindowSize(win.native(),&width,&height);
                    const bool click=e.type==SDL_MOUSEBUTTONDOWN;
                    redraw_console|=run.console.pointer(click ? e.button.x : e.motion.x,click ? e.button.y : e.motion.y,
                                                        width,height,click);
                }
                if (controls.focused && e.type==SDL_KEYDOWN) {
                    const auto k=e.key.keysym.sym;
                    if ((k==SDLK_ESCAPE || k==SDLK_RETURN) && !e.key.repeat) {
                        run.console.command(k==SDLK_RETURN ? "apply" : "cancel");
                        win.replace(scene);
                        controls.reset(); output.pause(player.suspended());
                        last=Clock::now();
                    } else if (k==SDLK_UP || k==SDLK_DOWN || k==SDLK_LEFT || k==SDLK_RIGHT) {
                        run.console.command(k==SDLK_UP ? "up" : k==SDLK_DOWN ? "down" : k==SDLK_LEFT ? "left" : "right");
                        redraw_console=true;
                    }
                }
                continue;
            }
            if (controls.focused && e.type==SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.mod&KMOD_CTRL) &&
                !player.confirming() && !(run.world && (run.world->page ||
                    (run.world->job && session::RoadDesk::ordering(*run.world->job))))) {
                const auto k=e.key.keysym.sym;
                if (k>=SDLK_F6 && k<=SDLK_F9) {
                    run.console.command(k==SDLK_F6 ? "open" : k==SDLK_F7 ? "prev" : k==SDLK_F8 ? "toggle" : "next");
                    if (run.console.open()) {
                        controls.reset(); output.pause(true);
                        redraw_console=true;
                    }
                    continue;
                }
            }
            if (e.type==SDL_MOUSEMOTION && (e.motion.state&SDL_BUTTON_RMASK) && !bonnet)
                player.orbit(-e.motion.xrel*.008,e.motion.yrel*.035,0);
            if (e.type==SDL_MOUSEWHEEL && !bonnet) player.orbit(0,0,-.12*e.wheel.y);
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                const auto mapped=opts.settings.bindings.translate(static_cast<Physical>(e.key.keysym.scancode));
                const auto k=opts.bound_keys() ? logical(mapped,e.key.keysym.sym) : e.key.keysym.sym;
                if (run.world && !run.world->job && !run.world->controls.empty() && !player.suspended() &&
                    (k==SDLK_F1 || run.world->page)) {
                    if (k==SDLK_F1 || k==SDLK_ESCAPE || k==SDLK_RETURN) {
                        auto& road=*run.world;
                        road.page=road.page ? 0u : 1u;
                        road.enter(road.history.back());
                        controls.reset(); output.pause(road.page!=0); last=Clock::now();
                    }
                    continue;
                }
                if (!controls.focused) continue;
                if (player.confirming()) {
                    if (k==SDLK_ESCAPE) player.press(Key::cancel);
                    if (k==SDLK_RETURN && player.press(Key::confirm)) {
                        run.restart();
                        controls.reload(run);
                        clock=session::FrameClock({});
                    }
                    output.pause(player.suspended());
                    last=Clock::now();
                    continue;
                }
                if (run.world && run.world->job && !player.suspended()) {
                    auto& journey=*run.world;
                    if (journey.career && (k==SDLK_i || k==SDLK_y || k==SDLK_j)) {
                        journey.show_page(k==SDLK_i ? 5 : k==SDLK_y ? 6 : 7);
                        controls.reset(); output.pause(journey.page!=0 || session::RoadDesk::ordering(*journey.job)); last=Clock::now();
                        continue;
                    }
                    if (k>=SDLK_F1 && k<=SDLK_F4) {
                        const auto staff=journey.career && k==SDLK_F4 && !(e.key.keysym.mod & KMOD_SHIFT);
                        journey.show_page(staff ? 7u : static_cast<unsigned>(k-SDLK_F1+1));
                        controls.reset(); output.pause(journey.page!=0 || session::RoadDesk::ordering(*journey.job)); last=Clock::now();
                        continue;
                    }
                    if (journey.page) {
                        if (journey.career && !opts.replay) {
                            if (journey.page==5 && (k==SDLK_RETURN || k==SDLK_KP_PLUS)) {
                                run.business({0,"load"});
                                controls.reload(run);
                                if (k==SDLK_KP_PLUS) {
                                    journey.show_page(0); output.pause(false); last=Clock::now();
                                    continue;
                                }
                            }
                            if (journey.page==7 && (k==SDLK_UP || k==SDLK_DOWN || k==SDLK_RETURN ||
                                                   k==SDLK_KP_ENTER || k==SDLK_x || k==SDLK_DELETE)) {
                                const int direction=k==SDLK_UP ? -1 : k==SDLK_DOWN ? 1 : 0;
                                auto& group=*journey.career;
                                if (const auto employee=group.member(journey.fleet,direction); employee && !direction) {
                                    run.business({0,k==SDLK_DELETE ? "dismiss" : "exchange",*employee});
                                    group.member(journey.fleet);
                                    controls.reload(run);
                                    if (!group.log.empty() && group.log.back().result=="switched") {
                                        journey.show_page(0);
                                        output.pause(false);
                                        last=Clock::now();
                                        continue;
                                    }
                                }
                                journey.enter(journey.history.back());
                                continue;
                            }
                            if (journey.page==6) {
                                if (k==SDLK_LEFT || k==SDLK_RIGHT || k==SDLK_m) {
                                    journey.change_listing(k==SDLK_m,k==SDLK_LEFT ? -1 : 1);
                                    journey.enter(journey.history.back());
                                    continue;
                                }
                                const auto& c=*journey.career;
                                if (k==SDLK_b || k==SDLK_h || (k==SDLK_o && c.selected)) {
                                    if (k==SDLK_o) run.business({0,c.mafia ? "mafia" : "order",*c.selected});
                                    else run.business({0,k==SDLK_b ? "buy" : "hire"});
                                    controls.reload(run);
                                    journey.change_listing(false,0);
                                    journey.enter(journey.history.back());
                                    continue;
                                }
                            }
                        }
                        if (k==SDLK_ESCAPE || k==SDLK_RETURN) {
                            journey.show_page(0);
                            controls.reset(); output.pause(session::RoadDesk::ordering(*journey.job)); last=Clock::now();
                        }
                        continue;
                    }
                }
                if (run.world && run.world->job && !opts.replay && !player.suspended()) {
                    auto& journey=*run.world;
                    using K=session::RoadButton;
                    auto cmd=journey.desk.shortcut(*journey.job,mapped);
                    if (journey.career && journey.job->empty_run() &&
                        (k==SDLK_RETURN || k==SDLK_KP_PLUS) && !session::RoadDesk::ordering(*journey.job) &&
                        (sim::depot_at(journey.career->depots,journey.job->position()) ||
                         journey.career->yard->near(journey.job->position(),false,sim::Roadside::cargo_range))) {
                        run.business({0,"load"});
                        controls.reload(run);
                        last=Clock::now();
                        continue;
                    }
                    if (!journey.career && (k==SDLK_RETURN || k==SDLK_KP_PLUS) && journey.job->success() && !journey.finished) {
                        run.onward();
                        controls.reload(run);
                        journey.action=model::DepotAction::load;
                        last=Clock::now();
                        continue;
                    }
                    const bool shop=journey.job->stations() && journey.job->stations()->visit().open();
                    if (k==SDLK_KP_PLUS && journey.job->state().phase==model::Phase::offered) {
                        journey.action=model::DepotAction::load;
                        continue;
                    }
                    if (k==SDLK_KP_PLUS && journey.job->stations() && journey.job->stations()->visit().phase()==sim::ShopPhase::nearby)
                        cmd=journey.desk.button(*journey.job,K::select);
                    else if (k==SDLK_KP_PLUS || k==SDLK_RIGHTBRACKET) cmd=journey.desk.button(*journey.job,K::plus);
                    if (k==SDLK_KP_MINUS || k==SDLK_LEFTBRACKET) cmd=journey.desk.button(*journey.job,K::minus);
                    if (k==SDLK_KP_ENTER || (shop && k==SDLK_RETURN)) cmd=journey.desk.button(*journey.job,K::select);
                    if (shop && (k==SDLK_ESCAPE || k==SDLK_BACKSPACE)) cmd=journey.desk.button(*journey.job,K::back);
                    if (k==SDLK_KP_MINUS && !cmd && !shop) journey.action=model::DepotAction::drop;
                    if (cmd) {
                        journey.press(run.session,*cmd);
                        if (shop || session::RoadDesk::ordering(*journey.job)) {
                            controls.reset();
                            output.pause(session::RoadDesk::ordering(*journey.job));
                            last=Clock::now();
                        }
                        continue;
                    }
                }
                if (k==SDLK_ESCAPE) { run.leave_menu=true; return; }
                if (k==SDLK_p || k==SDLK_PAUSE || k==SDLK_r) {
                    player.press(k==SDLK_r ? Key::restart : Key::pause);
                    controls.reset();
                    output.pause(player.suspended());
                    last=Clock::now();
                    continue;
                }
                if (player.suspended()) continue;
                if ((opts.bound_keys() || k==SDLK_t) && !opts.replay && run.cab_key(mapped,(e.key.keysym.mod & KMOD_CTRL)!=0)) {
                    if (k==SDLK_t) controls.reload(run);
                    continue;
                }
                if (k==SDLK_b) player.press(Key::parking);
                if (k==SDLK_HOME || k==SDLK_END) {
                    player.press(Key::centre);
                    if (k==SDLK_END) { bonnet=false; player.orbit(3.141592653589793,0,0); }
                }
                if (run.sky && k==SDLK_w) run.device_key(sim::SkyAction::wiper);
                if (run.sky && k==SDLK_l)
                    run.device_key(e.key.keysym.mod & KMOD_CTRL ? sim::SkyAction::high : sim::SkyAction::low);
                if (run.world && run.world->job && !opts.replay) {
                    if (k==SDLK_RETURN) run.world->action=model::DepotAction::load;
                    if (k==SDLK_BACKSPACE) run.world->action=model::DepotAction::drop;
                }
                if (run.world && k==SDLK_TAB) {
                    run.world->map.tab();
                    run.world->enter(run.world->history.back());
                }
                if (k==SDLK_v) bonnet = !bonnet;
                if (k==SDLK_c) { win.upload(scene); last = Clock::now(); }
            }
        }
        if (!controls.focused || (SDL_GetWindowFlags(win.native()) & SDL_WINDOW_MINIMIZED)) {
            SDL_Delay(20);
            last = Clock::now();
            continue;
        }
        if (run.console.open()) {
            if (redraw_console) { sound_page(false); redraw_console=false; }
            SDL_Delay(16);
            last=Clock::now();
            continue;
        }
        if (!opts.replay && !announced && champion()) {
            announced=true;
            if (run.world->page!=2) run.world->show_page(2);
            controls.reset();
            output.pause(true);
            last=Clock::now();
        }
        if (player.suspended() || (run.world && (run.world->page ||
            (run.world->job && session::RoadDesk::ordering(*run.world->job))))) {
            draw(1,false);
            SDL_Delay(16);
            last=Clock::now();
            continue;
        }
        const auto now = Clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now-last).count();
        last = now;
        const auto ticks = clock.advance(static_cast<std::uint64_t>(elapsed),12).value();
        for (std::uint64_t i=0; i<ticks; ++i) {
            const auto loading = run.session.missing();
            const auto tick = run.session.state().drive.tick+(run.world ? run.world->past_ticks : 0);
            const auto was_loaded=run.world && run.world->career && !run.world->job->empty_run();
            run.step(opts.replay ? run.command() :
                     controls.sample(run));
            controls.feedback(run);
            if (was_loaded && run.world->job->empty_run()) controls.reload(run);
            if (tick == 5) output.pause(false);
            if (loading || (run.world && run.world->dirty)) last = Clock::now();
            if (opts.replay && (tick+1==run.duration()+run.restored || (run.world && run.world->finished))) { draw(1,false); return; }
        }
        const auto& s = run.session.state();
        if (!run.frames || (s.events & model::crossed) || s.drive.tick%120 == 1) {
            const auto& caption=opts.provider->ui.title;
            const auto title = std::string("reHT2   /   ") + (caption.empty() ? "" : caption+"   /   ") +
                (run.world ? run.world->history.back() : s.region ? "BF00" : "BE09") +
                (opts.replay ? "     Replay    " : opts.bound_keys() ? "     F1 / Controls    " : "     Arrows / WASD    Ctrl+Up kickdown    H horn    ") +
                "V camera    Ctrl+F6 audio    R reset    Esc exit";
            SDL_SetWindowTitle(win.native(),title.c_str());
        }
        draw(clock.interpolation(),false);
    }
}

} // namespace trip
