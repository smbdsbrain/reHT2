#include "contract.hpp"
#include "game/world/ContractWorld.h"
#include "third_party/nlohmann/json.hpp"
#include <reht2/adapters/gles2.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/presentation/soundscape.hpp>
#include <charconv>
#include <cmath>
#include <iostream>
#include <SDL3/SDL.h>
#include <array>
#include <memory>
#include <type_traits>

namespace reht2::game {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr unsigned limit = 1000000;

struct Options {
    unsigned ticks = limit;
    bool test = false, pilot = false;
    fs::path save, load, capture;
    Options(const std::vector<std::string>& args, bool headless) {
        for (auto it = args.begin(); it != args.end(); ++it) {
            auto next = [&]() -> const std::string& {
                if (++it == args.end()) throw std::invalid_argument("missing value");
                return *it;
            };
            if (*it == "--pilot") pilot = true;
            else if (*it == "--run-save") save = fs::u8path(next());
            else if (*it == "--run-load") load = fs::u8path(next());
            else if (*it == "--capture") { capture = fs::u8path(next()); test = true; }
            else if (*it == "--check-graphics") test = true;
            else if (*it == "--ticks") {
                const auto& n = next();
                auto r = std::from_chars(n.data(), n.data()+n.size(), ticks);
                if (r.ec != std::errc{} || r.ptr != n.data()+n.size() || ticks < 1 || ticks > limit)
                    throw std::invalid_argument("bad tick count");
            } else throw std::invalid_argument("unknown contract option " + *it);
        }
        if (headless && test) throw std::invalid_argument("headless capture");
        pilot = pilot || test || headless;
    }
};

struct Run {
    const Options& opts;
    assets::DriveProvider& provider;
    const assets::Catalog catalog;
    const model::VehicleSpec& truck;
    const assets::Contract& contract;
    ContractWorld world;
    std::string tape, graphics = "none";
    unsigned frames = 0, remaining;
    Run(const Options& options, assets::DriveProvider& source)
        : opts(options), provider(source), catalog(source.catalog()), truck(catalog.vehicles.at(0)),
          contract(*source.contract()), world(contract, truck), remaining(opts.ticks) {}

    bool done() const { return world.finished() || !remaining; }
    void step(bool move) {
        if (tape.size() == limit) throw std::runtime_error("contract recording too long");
        world.step(move);
        tape.push_back(move ? '1' : '0');
    }
};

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


void window(Run& run) {
    const auto& opts=run.opts;
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct Quit { ~Quit() { SDL_Quit(); } } quit;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,16);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    const auto title="reHT2 / "+run.provider.ui.title+"    W / Up    Space    V    Esc";
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> win(
        SDL_CreateWindow(title.c_str(),800,600,
            SDL_WINDOW_OPENGL | (opts.test ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE)), SDL_DestroyWindow);
    if (!win) throw std::runtime_error(SDL_GetError());
    std::unique_ptr<std::remove_pointer_t<SDL_GLContext>,decltype(&SDL_GL_DestroyContext)> context(
        SDL_GL_CreateContext(win.get()),SDL_GL_DestroyContext);
    if (!context) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetSwapInterval(opts.test ? 0 : 1);

    auto stream = run.provider.stream(run.catalog);
    auto loaded = stream->load(run.contract.road.legs.at(0).room,{});
    if (auto* problem = std::get_if<base::Diagnostic>(&loaded)) throw *problem;
    auto& scene = std::get<assets::WorldFrame>(loaded).view;
    const auto& ui = run.provider.ui;
    const auto speed = ui.mph.value_or(false) ? presentation::SpeedUnit::mph : presentation::SpeedUnit::kmh;
    auto rig = presentation::append_truck(scene, run.truck.wheel_radius_m, true,
                                          {speed,ui.english.value_or(true),false},
                                          {&run.contract.road,ui.font ? &*ui.font : nullptr});
    auto look = run.provider.vehicle(run.truck, 0, {});
    presentation::install_vehicle(scene, rig, std::move(look.exterior), std::move(look.cabin));
    adapters::Gles2 device(1,scene);
    run.graphics = device.info().version;
    auto bank = run.provider.sounds();
    presentation::Console console;
    presentation::Soundscape sounds;
    presentation::StereoQueue queue;
    if (run.provider.music) console.append(*run.provider.music);
    std::unique_ptr<SDL_AudioStream,decltype(&SDL_DestroyAudioStream)> audio(nullptr,SDL_DestroyAudioStream);
    if (!opts.test && std::holds_alternative<model::RoadBank>(bank) && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec format{SDL_AUDIO_S16,2,presentation::sample_rate};
        audio.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&format,mix,&queue));
        if (audio) SDL_ResumeAudioStreamDevice(audio.get());
    }
    auto& state = run.world.pose;
    auto previous = state;
    bool cabin = run.provider.ui.bonnet.value_or(false);
    Uint64 last = SDL_GetTicks(), pending = 0;
    while (!run.done()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) return;
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                if (event.key.scancode == SDL_SCANCODE_ESCAPE) return;
                if (event.key.scancode == SDL_SCANCODE_V) cabin = !cabin;
            }
        }
        const auto now = SDL_GetTicks();
        pending += opts.test ? 33 * 6 : std::min<Uint64>(now-last, 100);
        last = now;
        const auto* key = SDL_GetKeyboardState(nullptr);
        const bool move = opts.pilot || ((key[SDL_SCANCODE_UP] || key[SDL_SCANCODE_W])
            && !key[SDL_SCANCODE_SPACE] && !key[SDL_SCANCODE_DOWN]);
        while (pending >= 33 && !run.done()) {
            pending -= 33;
            previous = state;
            run.step(move);
            --run.remaining;
            if (audio) {
                presentation::SoundFrame frame;
                frame.cabin = cabin;
                for (auto n = previous.drive.tick*396/100; n < state.drive.tick*396/100; ++n) {
                    frame.clock = n;
                    const auto block = sounds.mix(std::get<model::RoadBank>(bank),frame,run.truck,
                                                  previous,state,{}, {},console);
                    (void)queue.send(block);
                }
            }
        }
        int w=0,h=0;
        if (!SDL_GetWindowSizeInPixels(win.get(),&w,&h) || w<=0 || h<=0) {
            SDL_Delay(16);
            continue;
        }
        auto frame = presentation::follow(scene,rig,previous,state,run.done() ? 1. : pending/33.,
                                           float(w)/float(h),cabin);
        if (!device.drive(frame,{},w,h)) throw std::runtime_error("invalid contract frame");
        ++run.frames;
        if (run.done() && !opts.capture.empty()) capture(device,w,h,opts.capture);
        if (!opts.test) SDL_GL_SwapWindow(win.get());
    }
    device.finish();
}

bool is_recording(base::ByteView view) {
    auto doc = Json::parse(view.data, view.data+view.size,nullptr,false);
    return doc.is_object() && doc.value("schema","") == "reht2.contract/1";
}
} // namespace

int run_contract(const adapters::Mounted& pack, assets::DriveProvider& provider,
                 const std::vector<std::string>& args, bool headless) {
    const Options opts(args,headless);
    Run run(opts,provider);
    const Json identity = {{"id",pack.resources.manifest.key()}, {"overlays",pack.resources.overlays},
                           {"fingerprint",std::to_string(pack.resources.fingerprint)}};
    // Replay the input log rather than serialising any pointer-sized Enhanced state.
    if (!opts.load.empty()) {
        auto bytes = adapters::read_file(opts.load,limit+8192);
        auto data = Json::parse(bytes);
        if (data.at("schema")!="reht2.contract/1" || data.at("resources")!=identity)
            throw std::invalid_argument("incompatible resource set or recording");
        for (char c : data.at("commands").get<std::string>()) {
            if (run.done() || (c!='0' && c!='1')) throw std::invalid_argument("invalid recording");
            run.step(c=='1');
        }
    }
    if (headless) {
        while (!run.done()) { run.step(true); --run.remaining; }
    } else window(run);
    if (!opts.save.empty()) {
        auto text = Json{{"schema","reht2.contract/1"},{"resources",identity},{"commands",run.tape}}.dump();
        adapters::publish(pack.root,opts.save,{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()},
                          is_recording,limit+8192);
    }
    const auto& world = run.world;
    Json job = {{"phase",world.paid ? "paid" : world.expired ? "expired" : "transit"},
                {"received",world.paid ? world.payload : 0},
                {"credit_micro",std::llround(world.credit*1e6)},
                {"balance_micro",std::llround(world.balance()*1e6)}};
    std::cout << Json{{"engine","enhanced"},{"ticks",world.pose.drive.tick},{"graphics",run.graphics},
                      {"frames",run.frames},{"resources",identity},{"job",job},
                      {"distance_m",world.pose.drive.position_m}} << '\n';
    return 0;
}
} // namespace reht2::game
