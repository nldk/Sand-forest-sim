// PixelWindow.hpp -- single-header SDL2 helper for blitting a CPU pixel buffer
// to a window, scaled to fit.
//
// Pixel format is 0xAARRGGBB (SDL_PIXELFORMAT_ARGB8888), one uint32_t per pixel.
//
//   PixelWindow win("demo", 1280, 720);
//   std::vector<uint32_t> buf(320 * 180);
//   while (win.pumpEvents()) {
//       // ... fill buf ...
//       win.draw(buf.data(), 320, 180);
//   }
//
// Build: g++ main.cpp $(pkg-config --cflags --libs sdl2)

#pragma once

#include <SDL2/SDL.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

class PixelWindow {
public:
    // How the buffer is mapped onto the window.
    enum class Fit {
        Stretch,       // fill the window, ignore aspect ratio
        Letterbox,     // preserve aspect ratio, black bars
        IntegerScale   // preserve aspect ratio at whole-number scale (crisp pixel art)
    };

    PixelWindow(const std::string& title,
                int windowWidth,
                int windowHeight,
                Fit fit = Fit::Letterbox,
                bool smooth = false)
        : fit_(fit), smooth_(smooth) {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
            throw std::runtime_error(std::string("SDL_InitSubSystem: ") + SDL_GetError());

        window_ = SDL_CreateWindow(title.c_str(),
                                   SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   windowWidth, windowHeight,
                                   SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE |
                                       SDL_WINDOW_ALLOW_HIGHDPI);
        if (!window_) {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
        }

        renderer_ = SDL_CreateRenderer(window_, -1,
                                       SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!renderer_)  // fall back to software if no accelerated driver is available
            renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
        if (!renderer_) {
            SDL_DestroyWindow(window_);
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            throw std::runtime_error(std::string("SDL_CreateRenderer: ") + SDL_GetError());
        }
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    }

    ~PixelWindow() {
        if (texture_)  SDL_DestroyTexture(texture_);
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_)   SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    PixelWindow(const PixelWindow&)            = delete;
    PixelWindow& operator=(const PixelWindow&) = delete;

    PixelWindow(PixelWindow&& o) noexcept { swap(o); }
    PixelWindow& operator=(PixelWindow&& o) noexcept {
        if (this != &o) { PixelWindow tmp(std::move(o)); swap(tmp); }
        return *this;
    }

    // ---- the main entry point -------------------------------------------------
    // Upload `pixels` (w x h, ARGB8888) and present it scaled to the window.
    // pitchBytes is the byte stride of one row; 0 means tightly packed (w * 4).
    void draw(const uint32_t* pixels, int w, int h, int pitchBytes = 0) {
        if (!pixels || w <= 0 || h <= 0)
            throw std::invalid_argument("PixelWindow::draw: empty buffer");

        ensureTexture(w, h);

        if (SDL_UpdateTexture(texture_, nullptr, pixels,
                              pitchBytes > 0 ? pitchBytes : w * 4) != 0)
            throw std::runtime_error(std::string("SDL_UpdateTexture: ") + SDL_GetError());

        SDL_RenderClear(renderer_);
        SDL_Rect dst = destRect(w, h);
        SDL_RenderCopy(renderer_, texture_, nullptr, &dst);
        SDL_RenderPresent(renderer_);
    }

    // Drain the event queue. Returns false once the window should close.
    // Pass a callable (const SDL_Event&) if you want to see the events yourself.
    bool pumpEvents() {
        return pumpEvents([](const SDL_Event&) {});
    }

    template <typename Handler>
    bool pumpEvents(Handler&& onEvent) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT)
                open_ = false;
            else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE &&
                     e.window.windowID == SDL_GetWindowID(window_))
                open_ = false;
            onEvent(e);
        }
        return open_;
    }

    // ---- odds and ends --------------------------------------------------------
    void close()          { open_ = false; }
    bool isOpen() const   { return open_; }

    void setFit(Fit f)    { fit_ = f; }
    void setSmooth(bool s) {
        smooth_ = s;
        if (texture_)
            SDL_SetTextureScaleMode(texture_, s ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    }
    void setTitle(const std::string& t) { SDL_SetWindowTitle(window_, t.c_str()); }

    // Drawable size in pixels (differs from the window size on HiDPI displays).
    void outputSize(int& w, int& h) const { SDL_GetRendererOutputSize(renderer_, &w, &h); }

    // Map a mouse position (window coords) back to buffer coords.
    // Returns false if the point is outside the drawn area.
    bool windowToBuffer(int wx, int wy, int bufW, int bufH, int& bx, int& by) const {
        int ww, wh;
        SDL_GetWindowSize(window_, &ww, &wh);
        int ow, oh;
        SDL_GetRendererOutputSize(renderer_, &ow, &oh);
        double sx = ww ? double(ow) / ww : 1.0, sy = wh ? double(oh) / wh : 1.0;
        SDL_Rect d = destRect(bufW, bufH);
        double px = wx * sx - d.x, py = wy * sy - d.y;
        if (px < 0 || py < 0 || px >= d.w || py >= d.h) return false;
        bx = int(px * bufW / d.w);
        by = int(py * bufH / d.h);
        return true;
    }

    SDL_Window*   sdlWindow()   const { return window_; }
    SDL_Renderer* sdlRenderer() const { return renderer_; }

private:
    void ensureTexture(int w, int h) {
        if (texture_ && texW_ == w && texH_ == h) return;
        if (texture_) SDL_DestroyTexture(texture_);
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888,
                                     SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!texture_)
            throw std::runtime_error(std::string("SDL_CreateTexture: ") + SDL_GetError());
        SDL_SetTextureScaleMode(texture_,
                                smooth_ ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
        texW_ = w;
        texH_ = h;
    }

    SDL_Rect destRect(int w, int h) const {
        int ow, oh;
        SDL_GetRendererOutputSize(renderer_, &ow, &oh);

        if (fit_ == Fit::Stretch) return SDL_Rect{0, 0, ow, oh};

        double scale = (fit_ == Fit::IntegerScale)
                           ? double(SDL_max(1, SDL_min(ow / w, oh / h)))
                           : SDL_min(double(ow) / w, double(oh) / h);

        int dw = int(w * scale), dh = int(h * scale);
        return SDL_Rect{(ow - dw) / 2, (oh - dh) / 2, dw, dh};
    }

    void swap(PixelWindow& o) noexcept {
        std::swap(window_, o.window_);
        std::swap(renderer_, o.renderer_);
        std::swap(texture_, o.texture_);
        std::swap(texW_, o.texW_);
        std::swap(texH_, o.texH_);
        std::swap(fit_, o.fit_);
        std::swap(smooth_, o.smooth_);
        std::swap(open_, o.open_);
    }

    SDL_Window*   window_   = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture*  texture_  = nullptr;
    int  texW_   = 0;
    int  texH_   = 0;
    Fit  fit_    = Fit::Letterbox;
    bool smooth_ = false;
    bool open_   = true;
};
