#include "drive_frame.hpp"
#include <SDL3/SDL.h>
#include <array>
#include <memory>
#include <type_traits>

namespace trip {
namespace {
using namespace reht2;

void SDLCALL mix(void* context, SDL_AudioStream* stream, int missing, int) {
    auto& queue = *static_cast<presentation::StereoQueue*>(context);
    std::array<std::uint8_t, 4096> samples;
    while (missing > 0) {
        const auto count = std::min(missing, static_cast<int>(samples.size()));
        queue.receive(samples.data(), static_cast<std::size_t>(count));
        if (!SDL_PutAudioStreamData(stream, samples.data(), count)) break;
        missing -= count;
    }
}

void capture(const adapters::Gles2& device, int w, int h, const std::filesystem::path& file) {
    auto pixels = device.pixels(w,h);
    for (int i=0; i<h/2; ++i) {
        auto row = pixels.begin()+4*w*i;
        std::swap_ranges(row,row+4*w,pixels.begin()+4*w*(h-i-1));
    }
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_RGBA32,pixels.data(),4*w), SDL_DestroySurface);
    if (!surface || !SDL_SaveBMP(surface.get(),file.u8string().c_str())) throw std::runtime_error(SDL_GetError());
}

model::TripInput sample(session::KeyPedals& pedals, const Run& run) {
    const auto* key=SDL_GetKeyboardState(nullptr);
    return session::keyboard(pedals,{
        key[SDL_SCANCODE_A] || key[SDL_SCANCODE_LEFT], key[SDL_SCANCODE_D] || key[SDL_SCANCODE_RIGHT],
        key[SDL_SCANCODE_UP],key[SDL_SCANCODE_DOWN],key[SDL_SCANCODE_LCTRL] || key[SDL_SCANCODE_RCTRL],
        key[SDL_SCANCODE_W],key[SDL_SCANCODE_S],key[SDL_SCANCODE_SPACE],key[SDL_SCANCODE_H]},
        run.session.state().drive.speed_m_s);
}
} // namespace

// Native contracts use the existing GLES2 scene and simulation on the SDL3 device.
void window(Run& run) {
    const auto& opts=run.options;
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,16);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    const auto size=opts.settings.display.size(opts.lite);
    const auto title="reHT2 / "+opts.provider->ui.title+"    WASD / arrows    Enter    V    R    Esc";
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> win(
        SDL_CreateWindow(title.c_str(),int(size.width),int(size.height),
            SDL_WINDOW_OPENGL | (opts.test ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE)), SDL_DestroyWindow);
    if (!win) throw std::runtime_error(SDL_GetError());
    std::unique_ptr<std::remove_pointer_t<SDL_GLContext>,decltype(&SDL_GL_DestroyContext)> context(
        SDL_GL_CreateContext(win.get()),SDL_GL_DestroyContext);
    if (!context) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(opts.test ? 0 : 1);
    model::Scene scene;
    presentation::TruckRig rig{};
    run.scene(scene,rig);
    unsigned generation=1;
    adapters::Gles2 device(generation,scene);
    run.graphics=device.info().version;
    std::unique_ptr<SDL_AudioStream,decltype(&SDL_DestroyAudioStream)> audio(nullptr,SDL_DestroyAudioStream);
    if (run.audio=="mix" && (!opts.test || opts.mix)) {
        const SDL_AudioSpec format{SDL_AUDIO_S16,2,presentation::sample_rate};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO))
            audio.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&format,mix,&run.queue));
        run.device=audio && SDL_ResumeAudioStreamDevice(audio.get());
        run.audio=run.device ? SDL_GetCurrentAudioDriver() : "unavailable";
    }

    session::FrameClock clock({});
    const auto initial=session::KeyPedals::for_load(run.session.vehicle(),
        run.world->job->order().kilograms,session::Keyboard::freight);
    auto pedals=initial;
    auto last=SDL_GetTicksNS();
    const auto limit=run.duration();
    std::uint64_t elapsed=0;
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type==SDL_EVENT_QUIT) return;
            if (event.type!=SDL_EVENT_KEY_DOWN || event.key.repeat) continue;
            const auto code=event.key.scancode;
            if (code==SDL_SCANCODE_ESCAPE) return;
            if (code==SDL_SCANCODE_V) run.cabin=!run.cabin;
            if (opts.replay) continue;
            if (code==SDL_SCANCODE_R) { run.restart(); pedals=initial; }
            if (code==SDL_SCANCODE_RETURN) run.world->action=model::DepotAction::load;
        }
        const auto now=SDL_GetTicksNS();
        if (!opts.test && (SDL_GetWindowFlags(win.get()) & (SDL_WINDOW_MINIMIZED|SDL_WINDOW_INPUT_FOCUS))!=SDL_WINDOW_INPUT_FOCUS) {
            SDL_Delay(16);
            last=SDL_GetTicksNS();
            continue;
        }
        const auto steps=opts.test ? 24 : clock.advance(std::min<Uint64>(now-last,100000000),12).value();
        last=now;
        bool done=false;
        for (std::uint64_t i=0; i<steps; ++i) {
            run.step(opts.replay ? run.command() : sample(pedals,run));
            ++elapsed;
            done=run.world->finished || (opts.replay && elapsed>=limit);
            if (done || run.world->dirty) break;
        }
        if (run.world->dirty) {
            run.scene(scene,rig);
            device.replace(++generation,scene);
        }
        int w=0,h=0;
        if (!SDL_GetWindowSizeInPixels(win.get(),&w,&h) || w<=0 || h<=0) throw std::runtime_error(SDL_GetError());
        draw_trip(run,scene,rig,device,nullptr,w,h,opts.test ? 1 : clock.interpolation());
        if (!opts.test) SDL_GL_SwapWindow(win.get());
        if (done) {
            if (!opts.capture.empty()) capture(device,w,h,opts.capture);
            device.finish();
            return;
        }
    }
}
} // namespace trip
