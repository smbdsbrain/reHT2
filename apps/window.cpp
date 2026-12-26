#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "window.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace view {
namespace {
using namespace reht2;
using Clock = std::chrono::steady_clock;

std::runtime_error sdl_error(const char* operation) {
    return std::runtime_error(std::string(operation) + " failed: " + SDL_GetError());
}

SDL_Window* create_window(int x, int y, int width, int height, bool visible) {
    return SDL_CreateWindow("reHT2  /  BF    WASD + QE    Drag / arrows    Shift fast    R home    C reload    Esc exit",
        x, y, width, height, SDL_WINDOW_OPENGL | (visible ? SDL_WINDOW_RESIZABLE : SDL_WINDOW_HIDDEN));
}

} // namespace

void save(std::vector<std::uint8_t>& rgba, int w, int h, const std::filesystem::path& path) {
    // GL gives rows from bottom to top. Flip in place before handing them to SDL.
    for (int y = 0; y < h / 2; ++y) {
        auto row = rgba.begin() + 4*w*y;
        std::swap_ranges(row, row + 4*w, rgba.begin() + 4*w*(h-1-y));
    }
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    constexpr Uint32 red = 0xff000000, green = 0x00ff0000, blue = 0x0000ff00;
#else
    constexpr Uint32 red = 0x000000ff, green = 0x0000ff00, blue = 0x00ff0000;
#endif
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        SDL_CreateRGBSurfaceFrom(rgba.data(), w, h, 32, w*4, red, green, blue, 0), SDL_FreeSurface);
    if (!surface || SDL_SaveBMP(surface.get(), path.u8string().c_str()) != 0) throw sdl_error("BMP");
}

namespace {
struct Flight {
    model::Camera home;
    model::Vec3 eye;
    float yaw = 0, pitch = 0;

    explicit Flight(model::Camera c) : home(c), eye(c.eye) {
        const float dx = c.target[0]-eye[0], dy = c.target[1]-eye[1];
        yaw = std::atan2(dy, dx);
        pitch = std::atan2(c.target[2]-eye[2], std::hypot(dx, dy));
    }

    model::Camera step(float seconds) {
        const auto* key = SDL_GetKeyboardState(nullptr);
        yaw += 1.6f * seconds * (key[SDL_SCANCODE_LEFT] - key[SDL_SCANCODE_RIGHT]);
        pitch += 1.6f * seconds * (key[SDL_SCANCODE_UP] - key[SDL_SCANCODE_DOWN]);
        pitch = std::clamp(pitch, -1.54f, 1.54f);
        const float speed = seconds * (key[SDL_SCANCODE_LSHIFT] || key[SDL_SCANCODE_RSHIFT] ? 80.f : 14.f);
        const float forward = speed * (key[SDL_SCANCODE_W] - key[SDL_SCANCODE_S]);
        const float side = speed * (key[SDL_SCANCODE_D] - key[SDL_SCANCODE_A]);
        const float x = std::cos(yaw), y = std::sin(yaw);
        eye[0] += forward * x + side * y;
        eye[1] += forward * y - side * x;
        eye[2] += speed * (key[SDL_SCANCODE_E] - key[SDL_SCANCODE_Q]);
        return {eye, {eye[0]+x*std::cos(pitch), eye[1]+y*std::cos(pitch),
                      eye[2]+std::sin(pitch)}, home.vertical_degrees};
    }
};

} // namespace

Window::Window(int width, int height, bool visible) : visible_(visible) {
    SDL_SetMainReady();
    SDL_SetHint("SDL_OPENGL_ES_DRIVER", "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) throw sdl_error("SDL_Init");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window_ = create_window(SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, visible);
    if (!window_) {
        auto error = sdl_error("SDL_CreateWindow");
        SDL_Quit();
        throw error;
    }
}

Window::~Window() {
    release();
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

void Window::release() {
    device_.reset();
    if (context_) SDL_GL_DeleteContext(context_);
    context_ = nullptr;
}

void Window::upload(const model::Scene& scene) {
    release();
    context_ = SDL_GL_CreateContext(window_);
    if (!context_ && generation_) {
        // Some EGL backends also invalidate the window surface with the context.
        int x, y, w, h;
        SDL_GetWindowPosition(window_, &x, &y);
        SDL_GetWindowSize(window_, &w, &h);
        SDL_DestroyWindow(window_);
        window_ = create_window(x, y, w, h, visible_);
        if (!window_) throw sdl_error("recreate surface");
        context_ = SDL_GL_CreateContext(window_);
    }
    if (!context_) throw sdl_error("SDL_GL_CreateContext");
    SDL_GL_SetSwapInterval(visible_ ? 1 : 0);
    device_ = std::make_unique<adapters::Gles2>(++generation_, scene);
    ++contexts_;
}

void Window::replace(const model::Scene& scene) {
    device().replace(++generation_,scene);
}

Metrics Window::metrics() const {
    const auto info = device().info();
    Metrics m;
    m.version = info.version;
    m.renderer = info.renderer;
    m.highp_bits = info.highp_bits;
    m.max_texture = info.max_texture;
    m.depth_bits = info.depth_bits;
    m.resets = contexts_ - 1;
    int w, h;
    SDL_GL_GetDrawableSize(window_, &w, &h);
    m.width = static_cast<unsigned>(w);
    m.height = static_cast<unsigned>(h);
    return m;
}

Metrics render(const model::Scene& scene, model::Camera camera, bool benchmark,
               const std::filesystem::path& capture,const model::WeatherFrame* weather) {
    const bool interactive = !benchmark && capture.empty();
    int w = benchmark ? 320 : 1280, h = benchmark ? 180 : 720;
    Window window(w, h, interactive);
    window.upload(scene);
    auto draw = [&](model::Camera current) {
        auto frame = presentation::project(scene, current, static_cast<float>(w) / static_cast<float>(h));
        auto& device = window.device();
        if (frame && weather) presentation::illuminate(*frame,*weather,false);
        if (!frame || !device.draw(device.handle(), *frame, w, h)) throw std::runtime_error("invalid frame");
    };

    if (interactive) {
        Flight flight(camera);
        auto previous = Clock::now();
        unsigned count = 0;
        for (;;) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                    auto m = window.metrics();
                    m.frames = count;
                    return m;
                }
                if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                    if (e.key.keysym.sym == SDLK_r) flight = Flight(camera);
                    if (e.key.keysym.sym == SDLK_c) window.upload(scene);
                }
                if (e.type == SDL_MOUSEMOTION && (e.motion.state & SDL_BUTTON_LMASK)) {
                    flight.yaw -= static_cast<float>(e.motion.xrel) * .004f;
                    flight.pitch -= static_cast<float>(e.motion.yrel) * .004f;
                }
            }
            SDL_GL_GetDrawableSize(window.native(), &w, &h);
            if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window.native()) & SDL_WINDOW_MINIMIZED)) {
                SDL_Delay(50);
                continue;
            }
            const auto now = Clock::now();
            draw(flight.step(std::min(.1f, std::chrono::duration<float>(now-previous).count())));
            previous = now;
            SDL_GL_SwapWindow(window.native());
            ++count;
        }
    }

    auto metrics = window.metrics();
    if (metrics.width != static_cast<unsigned>(w) || metrics.height != static_cast<unsigned>(h))
        throw std::runtime_error("drawable size differs from the requested test size");
    auto& device = window.device();
    if (benchmark) {
        std::vector<double> times;
        times.reserve(1000);
        for (int i = -30; i < 1000; ++i) {
            SDL_PumpEvents();
            const auto start = Clock::now();
            draw(camera);
            device.finish();
            const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now()-start).count();
            if (i >= 0) times.push_back(elapsed);
        }
        std::sort(times.begin(), times.end());
        metrics.frames = 1000;
        metrics.p50 = times[499];
        metrics.p95 = times[949];
        metrics.p99 = times[989];
    } else {
        draw(camera);
        metrics.frames = 1;
    }
    auto pixels = device.pixels(w,h);
    const auto sky = presentation::Frame{}.sky;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        for (std::size_t c = 0; c < 3; ++c) {
            if (std::abs(pixels[i+c] - 255.f*sky[c]) > 3) {
                ++metrics.changed_pixels;
                break;
            }
        }
    }
    if (!metrics.changed_pixels) throw std::runtime_error("empty frame");
    if (!capture.empty()) save(pixels, w, h, capture);
    return metrics;
}

} // namespace view
