// rainforest_rocks.hpp -- procedural, edge-anchored rock masses for a 2D
// rainforest sim. No sprites: the whole buffer is one noise field.
//
// The generator owns its mask/height data but never owns your pixel buffer --
// Blit() composites into whatever you already render into.
//
//   rfr::Params p;
//   p.width = 320; p.height = 180; p.seed = 1337;
//   rfr::RockField rocks(p);
//   rocks.Generate();
//   rocks.Blit(my_pixels, 320);   // uint32_t*, stride in pixels; sky untouched
//
// FastNoiseLite is an implementation detail and is not pulled in here.

#ifndef RAINFOREST_ROCKS_HPP
#define RAINFOREST_ROCKS_HPP

#include <cstddef>
#include <cstdint>
#include <memory>

namespace rfr {

// Palette entries are written as readable components; Blit() packs them into
// uint32_t once per call, in the layout Params::format asks for.
struct RGBA {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
};

// Naming is by memory layout of the uint32_t on a little-endian machine, i.e.
// ARGB8888 == 0xAARRGGBB == DRM_FORMAT_XRGB8888 / SDL_PIXELFORMAT_ARGB8888.
enum class PixelFormat { ARGB8888, ABGR8888, RGBA8888, BGRA8888 };

inline std::uint32_t Pack(RGBA c, PixelFormat f) {
    const std::uint32_t r = c.r, g = c.g, b = c.b, a = c.a;
    switch (f) {
        case PixelFormat::ARGB8888: return (a << 24) | (r << 16) | (g << 8) | b;
        case PixelFormat::ABGR8888: return (a << 24) | (b << 16) | (g << 8) | r;
        case PixelFormat::RGBA8888: return (r << 24) | (g << 16) | (b << 8) | a;
        case PixelFormat::BGRA8888: return (b << 24) | (g << 16) | (r << 8) | a;
    }
    return 0;
}

// Shade 0 is the silhouette outline; 1..4 run dark -> light.
struct Palette {
    RGBA outline{ 14, 16, 18, 255 };
    RGBA rock[4]{ { 46, 52, 54, 255 }, { 78, 84, 84, 255 },
                  { 112, 118, 116, 255 }, { 150, 156, 150, 255 } };
    RGBA moss[4]{ { 32, 54, 34, 255 }, { 52, 84, 46, 255 },
                  { 78, 116, 60, 255 }, { 116, 150, 84, 255 } };
    RGBA sky{ 46, 58, 52, 255 };
};

struct Params {
    int width = 320;
    int height = 180;
    int seed = 1337;

    // --- shape -------------------------------------------------------------
    float threshold = 0.10f;    // overall density; lower = more rock
    float mass_scale = 2.2f;    // features across the screen; lower = bigger rocks
    float side_pull = 0.40f;    // solid bias at the left/right borders
    float floor_pull = 0.75f;   // solid bias at the bottom border
    float sky_open = 0.55f;     // how strongly the upper screen is emptied
    int min_area = 220;         // px; smaller components are discarded

    // --- rain access -------------------------------------------------------
    int max_roof_span = 26;     // widest roof rain may not fall through; 0 = no overhangs
    int shaft_width = 3;        // px; nominal width of a shaft punched through a roof

    // --- looks -------------------------------------------------------------
    float relief = 5.0f;        // bump strength of the fake normals
    float moss_bias = 0.15f;    // higher = more moss on up-facing surfaces
    Palette palette{};
    PixelFormat format = PixelFormat::ARGB8888;
};

// Non-owning 2D view over generator data. Cheap to copy, inline access, and
// it does not go through the pimpl on every lookup -- safe to use in a
// per-pixel collision or query loop.
template <typename T>
struct Grid2D {
    const T* data = nullptr;
    int width = 0;
    int height = 0;

    bool InBounds(int x, int y) const {
        return x >= 0 && y >= 0 && x < width && y < height;
    }
    T At(int x, int y) const { return data[static_cast<std::size_t>(y) * width + x]; }
    T AtOr(int x, int y, T fallback) const { return InBounds(x, y) ? At(x, y) : fallback; }
    T operator()(int x, int y) const { return At(x, y); }
};

class RockField {
public:
    explicit RockField(const Params& params = Params{});
    ~RockField();

    RockField(RockField&&) noexcept;
    RockField& operator=(RockField&&) noexcept;
    RockField(const RockField&) = delete;
    RockField& operator=(const RockField&) = delete;

    // Rebuild everything. Cheap enough to call on level load, not per frame.
    void Generate();
    void Generate(int seed);   // reseed, then generate

    const Params& GetParams() const;
    void SetParams(const Params& params);   // invalidates; call Generate() after
    int Width() const;
    int Height() const;

    // --- data for the sim --------------------------------------------------
    Grid2D<std::uint8_t> Solid() const;    // 1 = rock. Collision, digging, queries.
    Grid2D<float> Depth() const;           // px into the mass (chamfer distance)
    Grid2D<float> HeightField() const;     // relief used for shading
    Grid2D<float> TopDepth() const;        // px below the nearest open sky above

    // --- rain -------------------------------------------------------------
    bool ColumnOpenToSky(int x) const;     // a drop at x lands on ground, not a roof
    float FloorReachable() const;          // fraction of such columns, 0..1
    int ShaftsCarved() const;              // diagnostic from the last Generate()

    // --- rendering --------------------------------------------------------
    // Writes into the caller's buffer; the generator never allocates one.
    // Blit leaves non-rock pixels alone so it composites over whatever you
    // already drew; BlitWithSky fills them with palette.sky.

    // Contiguous buffer. stride_px is in pixels, not bytes -- pass the width of
    // the *target*, which may be wider than the field.
    void Blit(std::uint32_t* dst, int stride_px) const;
    void BlitWithSky(std::uint32_t* dst, int stride_px) const;

    // Array of row pointers (uint32_t**), rows need not be contiguous.
    void Blit(std::uint32_t* const* rows) const;
    void BlitWithSky(std::uint32_t* const* rows) const;

    // True 2D array: uint32_t buf[H][W]. Stride is deduced, and the array is
    // checked against the field size at compile time.
    template <std::size_t H, std::size_t W>
    void Blit(std::uint32_t (&buf)[H][W]) const {
        Blit(&buf[0][0], static_cast<int>(W));
    }
    template <std::size_t H, std::size_t W>
    void BlitWithSky(std::uint32_t (&buf)[H][W]) const {
        BlitWithSky(&buf[0][0], static_cast<int>(W));
    }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace rfr

#endif  // RAINFOREST_ROCKS_HPP
