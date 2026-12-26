#pragma once

#include "view.hpp"
#include <reht2/adapters/gles2.hpp>

struct SDL_Window;

namespace view {

void save(std::vector<std::uint8_t>& rgba, int w, int h, const std::filesystem::path& path);

class Window {
public:
    Window(int width, int height, bool visible);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void upload(const reht2::model::Scene& scene);
    void replace(const reht2::model::Scene& scene);
    SDL_Window* native() const { return window_; }
    reht2::adapters::Gles2& device() const { return *device_; }
    Metrics metrics() const;

private:
    void release();
    SDL_Window* window_ = nullptr;
    void* context_ = nullptr;
    std::unique_ptr<reht2::adapters::Gles2> device_;
    unsigned generation_ = 0,contexts_=0;
    bool visible_;
};

} // namespace view
