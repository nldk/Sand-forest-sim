// rainforest_rocks.cpp -- implementation.
//
// Pass order matters and is not arbitrary:
//   threshold -> morph -> roughen -> morph -> carve shafts -> morph -> anchor cull
// Roughening before the carve keeps it from re-closing thin overhangs, and the
// anchor cull runs last so nothing the carve detached is left floating.

#include "rainforest_rocks.hpp"

#include "FastNoiseLite.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rfr {
namespace {

inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float SmoothStep(float e0, float e1, float x) {
    float t = Clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

}  // namespace

struct RockField::Impl {
    explicit Impl(const Params& params) : p(params) { ConfigureNoise(); }

    // ---------------------------------------------------------------- setup
    void ConfigureNoise() {
        const float w = static_cast<float>(p.width);

        mass.SetSeed(p.seed);
        mass.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        mass.SetFractalType(FastNoiseLite::FractalType_FBm);
        mass.SetFractalOctaves(4);
        mass.SetFractalGain(0.42f);
        mass.SetFrequency(p.mass_scale / w);

        warp.SetSeed(p.seed + 303);
        warp.SetDomainWarpType(FastNoiseLite::DomainWarpType_OpenSimplex2);
        warp.SetDomainWarpAmp(0.13f * w);
        warp.SetFrequency(2.0f / w);

        grain.SetSeed(p.seed + 101);
        grain.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2S);
        grain.SetFractalType(FastNoiseLite::FractalType_FBm);
        grain.SetFractalOctaves(3);
        grain.SetFractalGain(0.45f);
        grain.SetFrequency(22.0f / w);

        crack.SetSeed(p.seed + 202);
        crack.SetNoiseType(FastNoiseLite::NoiseType_Cellular);
        crack.SetCellularDistanceFunction(FastNoiseLite::CellularDistanceFunction_Euclidean);
        crack.SetCellularReturnType(FastNoiseLite::CellularReturnType_Distance2Sub);
        crack.SetFrequency(14.0f / w);

        moss.SetSeed(p.seed + 404);
        moss.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
        moss.SetFractalType(FastNoiseLite::FractalType_FBm);
        moss.SetFractalOctaves(2);
        moss.SetFrequency(9.0f / w);
    }

    void Generate() {
        const int w = p.width, h = p.height;
        const std::size_t n = static_cast<std::size_t>(w) * h;

        field.assign(n, 0.0f);
        solid.assign(n, 0);
        shafts = 0;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float f = Field(x + 0.5f, y + 0.5f) - p.threshold;
                field[y * w + x] = f;
                solid[y * w + x] = f > 0.0f;
            }
        }

        MorphClean();
        RoughenEdges();
        MorphClean();
        CarveSkyShafts();
        MorphClean();
        KeepAnchoredComponents();

        DistanceInside();
        BuildTopDepth();
        BuildHeight();
    }

    // ---------------------------------------------------------------- field
    // Solid near the sides and floor, empty toward the sky.
    float BorderBias(float x, float y) const {
        const float w = static_cast<float>(p.width), h = static_cast<float>(p.height);
        const float margin = 0.20f * w;

        float dx = std::min(x, w - 1.0f - x);
        float side = p.side_pull * std::pow(1.0f - Clamp(dx / margin, 0.0f, 1.0f), 2.0f);

        float dy = h - 1.0f - y;
        float floor = p.floor_pull * std::pow(1.0f - Clamp(dy / (0.35f * h), 0.0f, 1.0f), 2.0f);

        float sky = -p.sky_open * (1.0f - SmoothStep(0.10f, 0.70f, y / h));

        return std::max(side, floor) + sky;
    }

    float Field(float x, float y) const {
        float wx = x, wy = y;
        warp.DomainWarp(wx, wy);
        return mass.GetNoise(wx, wy) + BorderBias(x, y);
    }

    // --------------------------------------------------------------- shapes
    // Drop 1px whiskers and pinholes so silhouettes read at low resolution.
    void MorphClean() {
        const int w = p.width, h = p.height;
        std::vector<std::uint8_t> tmp;
        for (int pass = 0; pass < 2; ++pass) {
            tmp = solid;
            for (int y = 1; y < h - 1; ++y) {
                for (int x = 1; x < w - 1; ++x) {
                    int i = y * w + x;
                    int nb = tmp[i - 1] + tmp[i + 1] + tmp[i - w] + tmp[i + w];
                    if (tmp[i] && nb <= 1) solid[i] = 0;
                    if (!tmp[i] && nb >= 4) solid[i] = 1;
                }
            }
        }
    }

    // Nibble silhouette pixels so straight walls -- especially shaft walls --
    // never read as cut.
    void RoughenEdges() {
        const int w = p.width, h = p.height;
        std::vector<std::uint8_t> src = solid;
        for (int y = 1; y < h - 1; ++y) {
            for (int x = 1; x < w - 1; ++x) {
                int i = y * w + x;
                if (!src[i]) continue;
                bool edge = !src[i - 1] || !src[i + 1] || !src[i - w] || !src[i + w];
                if (edge && grain.GetNoise(x * 3.0f, y * 3.0f) > 0.45f) solid[i] = 0;
            }
        }
    }

    // Keep components anchored to left / right / bottom -- deliberately NOT
    // the top, so the sky stays open -- and large enough to matter.
    void KeepAnchoredComponents() {
        const int w = p.width, h = p.height;
        std::vector<std::uint8_t> seen(solid.size(), 0);
        std::vector<int> stack, cell;

        for (int start = 0; start < w * h; ++start) {
            if (!solid[start] || seen[start]) continue;

            cell.clear();
            stack.clear();
            stack.push_back(start);
            seen[start] = 1;
            bool anchored = false;

            while (!stack.empty()) {
                int i = stack.back();
                stack.pop_back();
                cell.push_back(i);

                int x = i % w, y = i / w;
                if (x == 0 || x == w - 1 || y == h - 1) anchored = true;

                constexpr int dx[4] = { -1, 1, 0, 0 };
                constexpr int dy[4] = { 0, 0, -1, 1 };
                for (int k = 0; k < 4; ++k) {
                    int nx = x + dx[k], ny = y + dy[k];
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    int j = ny * w + nx;
                    if (solid[j] && !seen[j]) { seen[j] = 1; stack.push_back(j); }
                }
            }

            if (!anchored || static_cast<int>(cell.size()) < p.min_area) {
                for (int i : cell) solid[i] = 0;
            }
        }
    }

    // ---------------------------------------------------------- rain access
    // Topmost solid run in a column; true when there is air beneath it, i.e.
    // the run is a roof rather than the surface of the ground.
    bool TopRun(int x, int& y0, int& y1) const {
        const int w = p.width, h = p.height;
        int y = 0;
        while (y < h && !solid[y * w + x]) ++y;
        if (y >= h) return false;
        y0 = y;
        while (y < h && solid[y * w + x]) ++y;
        y1 = y - 1;
        return y < h;
    }

    void EraseTopRun(int x) {
        const int w = p.width;
        int y0 = 0, y1 = 0;
        if (!TopRun(x, y0, y1)) return;
        for (int y = y0; y <= y1; ++y) solid[y * w + x] = 0;
    }

    // Hole through the roof around column c. Width jitters per column and the
    // rim gets chipped, so the break reads as a collapse rather than a cut.
    void CarveShaft(int c) {
        const int w = p.width;
        const float r = 0.5f * static_cast<float>(p.shaft_width);
        for (int x = c - p.shaft_width - 3; x <= c + p.shaft_width + 3; ++x) {
            if (x < 0 || x >= w) continue;
            int y0 = 0, y1 = 0;
            if (!TopRun(x, y0, y1)) continue;

            float n = moss.GetNoise(x * 4.0f, c * 4.0f + 512.0f) * 0.5f + 0.5f;
            float rx = r * (0.7f + 1.3f * n);
            float d = std::fabs(static_cast<float>(x - c));

            if (d <= rx) {
                for (int y = y0; y <= y1; ++y) solid[y * w + x] = 0;
            } else if (d <= rx + 2.5f) {
                int chip = static_cast<int>((1.0f - (d - rx) / 2.5f) * (1.0f + 3.0f * n));
                for (int k = 0; k < chip && y0 + k <= y1; ++k) solid[(y0 + k) * w + x] = 0;
                for (int k = 0; k < chip && y1 - k > y0; ++k) solid[(y1 - k) * w + x] = 0;
            }
        }
    }

    // Rain must reach the floor: no roof may span more than max_roof_span
    // columns. max_roof_span == 0 strips every roof (strict heightfield).
    void CarveSkyShafts() {
        const int w = p.width;
        std::vector<std::uint8_t> roofed(w, 0);
        std::vector<int> thickness(w, 0);

        for (int guard = 0; guard < 64; ++guard) {
            for (int x = 0; x < w; ++x) {
                int y0 = 0, y1 = 0;
                roofed[x] = TopRun(x, y0, y1);
                thickness[x] = roofed[x] ? (y1 - y0 + 1) : 0;
            }

            bool carved = false;
            for (int a = 0; a < w;) {
                if (!roofed[a]) { ++a; continue; }
                int b = a;
                while (b + 1 < w && roofed[b + 1]) ++b;

                if (p.max_roof_span == 0) {
                    for (int x = a; x <= b; ++x) EraseTopRun(x);
                    carved = true;
                } else if (b - a + 1 > p.max_roof_span) {
                    int c = a;
                    for (int x = a; x <= b; ++x)
                        if (thickness[x] < thickness[c]) c = x;
                    CarveShaft(c);
                    ++shafts;
                    carved = true;
                }
                a = b + 1;
            }
            if (!carved) break;
        }
    }

    // --------------------------------------------------------------- volume
    // 3-4 chamfer distance transform: how deep each pixel sits in its mass.
    // This is what gives arbitrary silhouettes real volume when shaded.
    void DistanceInside() {
        const int w = p.width, h = p.height;
        constexpr float kBig = 1e9f;
        dist.assign(solid.size(), 0.0f);
        for (std::size_t i = 0; i < solid.size(); ++i) dist[i] = solid[i] ? kBig : 0.0f;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int i = y * w + x;
                if (!solid[i]) continue;
                float d = dist[i];
                if (x > 0) d = std::min(d, dist[i - 1] + 3.0f);
                if (y > 0) d = std::min(d, dist[i - w] + 3.0f);
                if (x > 0 && y > 0) d = std::min(d, dist[i - w - 1] + 4.0f);
                if (x < w - 1 && y > 0) d = std::min(d, dist[i - w + 1] + 4.0f);
                if (x == 0 || x == w - 1 || y == h - 1) d = std::min(d, 3.0f);
                dist[i] = d;
            }
        }
        for (int y = h - 1; y >= 0; --y) {
            for (int x = w - 1; x >= 0; --x) {
                int i = y * w + x;
                if (!solid[i]) continue;
                float d = dist[i];
                if (x < w - 1) d = std::min(d, dist[i + 1] + 3.0f);
                if (y < h - 1) d = std::min(d, dist[i + w] + 3.0f);
                if (x < w - 1 && y < h - 1) d = std::min(d, dist[i + w + 1] + 4.0f);
                if (x > 0 && y < h - 1) d = std::min(d, dist[i + w - 1] + 4.0f);
                dist[i] = d;
            }
        }
        for (float& d : dist) d /= 3.0f;
    }

    // px below the nearest open sky, scanning straight down each column.
    // Drives moss, and is a ready-made wetness term for the sim.
    void BuildTopDepth() {
        const int w = p.width, h = p.height;
        top_depth.assign(solid.size(), 0.0f);
        for (int x = 0; x < w; ++x) {
            float d = 0.0f;
            for (int y = 0; y < h; ++y) {
                int i = y * w + x;
                if (!solid[i]) { d = 0.0f; continue; }
                top_depth[i] = d;
                d += 1.0f;
            }
        }
    }

    void BuildHeight() {
        const int w = p.width, h = p.height;
        height.assign(solid.size(), 0.0f);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int i = y * w + x;
                if (!solid[i]) continue;
                float fx = x + 0.5f, fy = y + 0.5f;
                float dome = std::sqrt(Clamp(dist[i] / 10.0f, 0.0f, 1.0f));
                float g = grain.GetNoise(fx, fy) * 0.5f + 0.5f;
                float cell = crack.GetNoise(fx, fy) * 0.5f + 0.5f;   // ~0 on cell borders
                float crk = 1.0f - Clamp(cell * 2.2f, 0.0f, 1.0f);
                height[i] = dome * (0.72f + 0.28f * g) - 0.26f * crk * dome;
            }
        }
    }

    // -------------------------------------------------------------- shading
    // Templated on how to get row y, so the contiguous and row-pointer forms
    // share one copy of the shading loop.
    template <typename RowFn>
    void BlitImpl(RowFn row_at, bool fill_sky) const {
        const int w = p.width, h = p.height;
        const Palette& pal = p.palette;

        // Pack the palette once per blit, not once per pixel.
        std::uint32_t rock_px[4], moss_px[4];
        for (int i = 0; i < 4; ++i) {
            rock_px[i] = Pack(pal.rock[i], p.format);
            moss_px[i] = Pack(pal.moss[i], p.format);
        }
        const std::uint32_t outline_px = Pack(pal.outline, p.format);
        const std::uint32_t sky_px = Pack(pal.sky, p.format);

        float lx = -0.50f, ly = -0.68f, lz = 0.54f;   // canopy light, upper-left
        float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
        lx /= ll; ly /= ll; lz /= ll;

        for (int y = 0; y < h; ++y) {
            std::uint32_t* row = row_at(y);
            for (int x = 0; x < w; ++x) {
                int i = y * w + x;
                if (!solid[i]) {
                    if (fill_sky) row[x] = sky_px;
                    continue;
                }

                // outline first: cheap test, skips the lighting maths entirely
                bool edge = (x > 0 && !solid[i - 1]) || (x < w - 1 && !solid[i + 1]) ||
                            (y > 0 && !solid[i - w]) || (y < h - 1 && !solid[i + w]);
                if (edge) { row[x] = outline_px; continue; }

                int xm = x > 0 ? i - 1 : i, xp = x < w - 1 ? i + 1 : i;
                int ym = y > 0 ? i - w : i, yp = y < h - 1 ? i + w : i;
                float nx = -(height[xp] - height[xm]) * p.relief;
                float ny = -(height[yp] - height[ym]) * p.relief;
                float nz = 1.0f;
                float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                nx /= nl; ny /= nl; nz /= nl;

                float diff = Clamp(nx * lx + ny * ly + nz * lz, 0.0f, 1.0f);
                float ao = Clamp(dist[i] / 4.0f, 0.0f, 1.0f);
                float lum = (0.08f + 0.92f * diff) * (0.30f + 0.70f * ao);
                int shade = static_cast<int>(Clamp(lum, 0.0f, 0.999f) * 4.0f);   // 0..3

                // Moss caps upward-facing surfaces; thickness from patch noise.
                float patch = moss.GetNoise(x + 0.5f, y + 0.5f) * 0.5f + 0.5f;
                float thickness = (patch + p.moss_bias - 0.42f) * 14.0f;
                bool mossy = top_depth[i] < thickness;
                if (mossy) shade = std::min(shade + 1, 3);   // moss catches the light

                row[x] = mossy ? moss_px[shade] : rock_px[shade];
            }
        }
    }

    Params p;
    int shafts = 0;
    mutable FastNoiseLite mass, warp, grain, crack, moss;
    std::vector<float> field, dist, height, top_depth;
    std::vector<std::uint8_t> solid;
};

// ------------------------------------------------------------------ facade

RockField::RockField(const Params& params) : impl_(std::make_unique<Impl>(params)) {}
RockField::~RockField() = default;
RockField::RockField(RockField&&) noexcept = default;
RockField& RockField::operator=(RockField&&) noexcept = default;

void RockField::Generate() { impl_->Generate(); }

void RockField::Generate(int seed) {
    impl_->p.seed = seed;
    impl_->ConfigureNoise();
    impl_->Generate();
}

const Params& RockField::GetParams() const { return impl_->p; }

void RockField::SetParams(const Params& params) {
    impl_->p = params;
    impl_->ConfigureNoise();
}

int RockField::Width() const { return impl_->p.width; }
int RockField::Height() const { return impl_->p.height; }

Grid2D<std::uint8_t> RockField::Solid() const {
    return { impl_->solid.data(), impl_->p.width, impl_->p.height };
}
Grid2D<float> RockField::Depth() const {
    return { impl_->dist.data(), impl_->p.width, impl_->p.height };
}
Grid2D<float> RockField::HeightField() const {
    return { impl_->height.data(), impl_->p.width, impl_->p.height };
}
Grid2D<float> RockField::TopDepth() const {
    return { impl_->top_depth.data(), impl_->p.width, impl_->p.height };
}

bool RockField::ColumnOpenToSky(int x) const {
    if (x < 0 || x >= impl_->p.width) return true;
    int y0 = 0, y1 = 0;
    return !impl_->TopRun(x, y0, y1);
}

float RockField::FloorReachable() const {
    const int w = impl_->p.width;
    int open = 0;
    for (int x = 0; x < w; ++x)
        if (ColumnOpenToSky(x)) ++open;
    return static_cast<float>(open) / static_cast<float>(w);
}

int RockField::ShaftsCarved() const { return impl_->shafts; }

void RockField::Blit(std::uint32_t* dst, int stride_px) const {
    impl_->BlitImpl([dst, stride_px](int y) { return dst + static_cast<std::size_t>(y) * stride_px; },
                    false);
}
void RockField::BlitWithSky(std::uint32_t* dst, int stride_px) const {
    impl_->BlitImpl([dst, stride_px](int y) { return dst + static_cast<std::size_t>(y) * stride_px; },
                    true);
}
void RockField::Blit(std::uint32_t* const* rows) const {
    impl_->BlitImpl([rows](int y) { return rows[y]; }, false);
}
void RockField::BlitWithSky(std::uint32_t* const* rows) const {
    impl_->BlitImpl([rows](int y) { return rows[y]; }, true);
}

}  // namespace rfr
