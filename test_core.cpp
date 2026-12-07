// Self-check for fx_core.cpp, no AE SDK needed. From an x64 MSVC prompt:
//   cl /nologo /std:c++17 /EHsc test_core.cpp fx_core.cpp && test_core.exe
#include "fx_core.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

// Same weights as the sort key (54, 183, 19) / 256.
static float lum(const RGBA& c) { return (54 * c.r + 183 * c.g + 19 * c.b) / 256.0f; }

int main() {
    const int W = 64, H = 48;
    std::vector<RGBA> src(W * H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float v = (float)((x * 37 + y * 11) % 64) / 63.0f;
            src[y * W + x] = { v, 1 - v, (float)((x + y) % 7) / 6.0f, 1 };
        }

    // Pixel sort, whole line, Right: every row keeps its pixels and every sorted run is ascending.
    {
        auto img = src;
        SortParams p; p.direction = 0; p.low = 0; p.high = 100; p.maxLength = 0; p.randomness = 0;
        pixelSort(img.data(), W, H, p);
        for (int y = 0; y < H; y++) {
            auto a = std::vector<RGBA>(src.begin() + y * W, src.begin() + (y + 1) * W);
            auto b = std::vector<RGBA>(img.begin() + y * W, img.begin() + (y + 1) * W);
            auto key = [](const RGBA& c) { return c.r * 1e6f + c.g * 1e3f + c.b; };
            auto ka = std::vector<float>(), kb = std::vector<float>();
            for (auto& c : a) ka.push_back(key(c));
            for (auto& c : b) kb.push_back(key(c));
            std::sort(ka.begin(), ka.end()); std::sort(kb.begin(), kb.end());
            assert(ka == kb);                                   // same pixels, reordered
            for (int x = 1; x < W; x++) assert(lum(b[x]) + 2.0f / 255 >= lum(b[x - 1]));  // ascending (key rounding)
        }
    }
    // Pixel sort, Up with a band nobody is in: image unchanged.
    {
        auto img = src;
        SortParams p; p.direction = 3; p.low = 100; p.high = 100;
        pixelSort(img.data(), W, H, p);
        for (int i = 0; i < W * H; i++) assert(img[i].r == src[i].r && img[i].g == src[i].g);
    }
    // Pixel sort: a highlight above High and darker specks inside it stay unsorted; long mid-tone
    // runs next to it still sort.
    {
        const int N = 120;
        std::vector<RGBA> line(N);
        for (int i = 0; i < N; i++) { float v = 0.3f + 0.3f * ((i * 37) % 17) / 17; line[i] = { v, v, v, 1 }; }
        for (int i = 40; i < 80; i++) line[i] = { 0.98f, 0.98f, 0.98f, 1 };
        line[50] = RGBA{ 0.7f, 0.7f, 0.7f, 1 }; line[51] = RGBA{ 0.6f, 0.6f, 0.6f, 1 };  // the old code swapped these
        auto img = line;
        SortParams p; p.direction = 0; p.maxLength = 0; p.randomness = 0;  // default band 25..90%
        pixelSort(img.data(), N, 1, p);
        for (int i = 40; i < 80; i++) assert(img[i].r == line[i].r);
        for (int i = 1; i < 40; i++) assert(img[i].r >= img[i - 1].r);
        for (int i = 81; i < N; i++) assert(img[i].r >= img[i - 1].r);
    }
    // VHS with every effect off and 100% saturation: identity (up to float error), alpha kept.
    {
        auto img = src;
        VhsParams p; p.colorShift = 0; p.colorBleed = 0; p.saturation = 100; p.noise = 0;
        p.scanlines = 0; p.tracking = 0; p.band = 0; p.wave = 0;
        vhs(img.data(), W, H, p);
        for (int i = 0; i < W * H; i++) {
            assert(std::fabs(img[i].r - src[i].r) < 1e-4f && std::fabs(img[i].g - src[i].g) < 1e-4f);
            assert(std::fabs(img[i].b - src[i].b) < 1e-4f && img[i].a == src[i].a);
        }
    }
    // VHS tape-look controls: each one changes the picture, never makes NaN or negatives, and head
    // switching only touches the bottom strip.
    {
        auto base = [] { VhsParams p; p.colorShift = 0; p.colorBleed = 0; p.saturation = 100; p.noise = 0;
                         p.scanlines = 0; p.tracking = 0; p.band = 0; p.wave = 0; p.time = 2; return p; };
        double VhsParams::* knobs[] = { &VhsParams::softness, &VhsParams::sharpen, &VhsParams::ghost, &VhsParams::fade,
                                        &VhsParams::warmth, &VhsParams::headSwitch, &VhsParams::trackLines, &VhsParams::snow, &VhsParams::wobble };
        for (auto k : knobs) {
            auto img = src;
            VhsParams p = base(); p.*k = 100;
            vhs(img.data(), W, H, p);
            bool changed = false;
            for (int i = 0; i < W * H; i++) {
                assert(img[i].r >= 0 && img[i].g >= 0 && img[i].b >= 0 && img[i].a == src[i].a);
                assert(img[i].r == img[i].r && img[i].g == img[i].g);  // not NaN
                changed |= std::fabs(img[i].r - src[i].r) > 1e-3f;
                if (k == &VhsParams::headSwitch && i / W < H - std::max(2.0, H * 0.035) - 1) assert(std::fabs(img[i].r - src[i].r) < 1e-4f);
            }
            assert(changed || k == &VhsParams::trackLines);  // lines are random per frame
        }
    }
    // VHS defaults: deterministic for the same time, different across frames, no negative values.
    {
        auto a = src, b = src, c = src;
        VhsParams p; p.time = 1.0;
        vhs(a.data(), W, H, p); vhs(b.data(), W, H, p);
        p.time = 1.5; vhs(c.data(), W, H, p);
        bool same = true, diff = false;
        for (int i = 0; i < W * H; i++) {
            same &= a[i].r == b[i].r && a[i].g == b[i].g;
            diff |= a[i].r != c[i].r;
            assert(a[i].r >= 0 && a[i].g >= 0 && a[i].b >= 0);
        }
        assert(same && diff);
    }
    // Glow, glow only, one white pixel in the middle: energy kept, symmetric, fades with distance.
    {
        const int G = 129, c = 64;
        std::vector<RGBA> img(G * G, RGBA{ 0, 0, 0, 0 });
        img[c * G + c] = { 1, 1, 1, 1 };
        GlowParams p; p.radius = 40; p.glowOnly = true;
        glow(img.data(), G, G, p);
        auto at = [&](int x, int y) { const RGBA& q = img[y * G + x]; return q.g * q.a; };
        std::fprintf(stderr, "glow L/R at 10px: %g %g, at 30px: %g %g\n", at(c - 10, c), at(c + 10, c), at(c - 30, c), at(c + 30, c));
        // 2x2 pyramid blocks put one pixel a half pixel off-centre: allow a small left/right skew.
        assert(std::fabs(at(c + 10, c) - at(c - 10, c)) < 0.15 * at(c + 10, c));
        assert(std::fabs(at(c, c + 10) - at(c + 10, c)) < 1e-5);  // x and y treated the same
        for (int d = 1; d < 50; d++) assert(at(c + d, c) <= at(c + d - 1, c) + 1e-6);
        assert(at(c + 30, c) > 0);  // the tail reaches out
    }
    // Glow on a 270x30 white bar (text-like) in an AE-like buffer (bar + 1.25 x Radius pad on every side):
    // a real halo, not just a thin rim, that fades out before the buffer edge (no box cut-off).
    for (double fall : { 0.0, 50.0, 100.0 }) {
        const int R = 300, P = R * 5 / 4, BW = 270, BH = 30, BWW = BW + 2 * P, BHH = BH + 2 * P;
        std::vector<RGBA> img((size_t)BWW * BHH, RGBA{ 0, 0, 0, 0 });
        for (int y = P; y < P + BH; y++) for (int x = P; x < P + BW; x++) img[(size_t)y * BWW + x] = { 1, 1, 1, 1 };
        GlowParams p; p.radius = R; p.falloff = fall; p.glowOnly = true;
        glow(img.data(), BWW, BHH, p);
        auto at = [&](int d) { const RGBA& q = img[(size_t)(P + BH + d) * BWW + P + BW / 2]; return q.g * q.a; };
        assert(at(15) > 0.01);           // a halo, not just a rim
        assert(at(P - 1) < 0.5f / 255);  // invisible at the edge, even in 8 bpc
        for (int x = 0; x < BWW; x++) {  // whole border row, not just one column
            const RGBA& q = img[(size_t)(BHH - 1) * BWW + x];
            assert(q.g * q.a < 0.5f / 255);
        }
    }
    // Glow on a transparent layer: an anti-aliased (half-alpha) edge between the white shape and
    // its halo is not darker than both neighbours (that showed as dark lines around text).
    {
        const int G = 96;
        std::vector<RGBA> img(G * G, RGBA{ 0, 0, 0, 0 });
        for (int y = 24; y < 72; y++) {
            for (int x = 24; x < 48; x++) img[y * G + x] = { 1, 1, 1, 1 };
            img[y * G + 48] = { 1, 1, 1, 0.5f };
        }
        GlowParams p; p.radius = 40; p.intensity = 3;
        glow(img.data(), G, G, p);
        auto d = [&](int x) { const RGBA& q = img[48 * G + x]; return q.g * q.a; };  // over black
        assert(d(48) >= std::min(d(47), d(49)) - 1.0f / 255);
    }
    // Glow defaults reproduce the reference halo measured from a screenshot (text ~580x150,
    // radius 1000, 8-bit values at 10..200 px below the text), within +-15.
    {
        const int C = 540, P = 500, W2 = C + 2 * P, BW = 290, BH = 75;
        const int bx = P + (C - BW) / 2, by = P + (C - BH) / 2;
        std::vector<RGBA> img((size_t)W2 * W2, RGBA{ 0, 0, 0, 1 });  // opaque black comp
        for (int y = by; y < by + BH; y++) for (int x = bx; x < bx + BW; x++) img[(size_t)y * W2 + x] = { 1, 1, 1, 1 };
        GlowParams p; p.radius = 1000; p.scale = 0.5;  // half-res render of the full-res setup
        glow(img.data(), W2, W2, p);
        const int dist[] = { 5, 10, 20, 40, 60, 100 };
        const double ref[] = { 207, 184, 153, 114, 87, 51 };
        for (int k = 0; k < 6; k++) {
            double v = img[(size_t)(by + BH + dist[k]) * W2 + bx + BW / 2].g * 255;
            std::fprintf(stderr, "ref d%d: %.0f vs %.0f\n", dist[k] * 2, v, ref[k]);
            assert(std::fabs(v - ref[k]) < 15);
        }
    }
    // Glow: a transparent layer stays transparent; a fully above-threshold-free image is unchanged.
    {
        std::vector<RGBA> img(32 * 32, RGBA{ 1, 1, 1, 0 });
        GlowParams p;
        glow(img.data(), 32, 32, p);
        for (auto& px : img) assert(px.a == 0);
        auto dark = src;
        GlowParams q; q.threshold = 100; q.softness = 0;
        glow(dark.data(), W, H, q);
        for (int i = 0; i < W * H; i++) assert(std::fabs(dark[i].r - src[i].r) < 1e-5f && dark[i].a == src[i].a);
    }
    // Grade: defaults change nothing.
    {
        auto img = src;
        grade(img.data(), W, H, GradeParams{});
        for (int i = 0; i < W * H; i++)
            assert(std::fabs(img[i].r - src[i].r) < 1e-5f && std::fabs(img[i].g - src[i].g) < 1e-5f &&
                   std::fabs(img[i].b - src[i].b) < 1e-5f && img[i].a == src[i].a);
    }
    // Grade: +1 stop doubles, saturation 0 is grey, warm temperature raises red over blue.
    {
        auto a = src, b = src, c = std::vector<RGBA>(4, RGBA{ 0.5f, 0.5f, 0.5f, 1 });
        GradeParams p; p.exposure = 1; grade(a.data(), W, H, p);
        for (int i = 0; i < W * H; i++) assert(std::fabs(a[i].r - 2 * src[i].r) < 1e-4f);
        GradeParams q; q.saturation = 0; grade(b.data(), W, H, q);
        for (auto& px : b) assert(std::fabs(px.r - px.g) < 1e-5f && std::fabs(px.g - px.b) < 1e-5f);
        GradeParams t; t.temperature = 50; grade(c.data(), 2, 2, t);
        assert(c[0].r > 0.5f && c[0].b < 0.5f);
    }
    // Grade: vignette darkens corners, not the centre; grain is the same each render, varies per frame.
    {
        std::vector<RGBA> v(101 * 101, RGBA{ 0.5f, 0.5f, 0.5f, 1 });
        GradeParams p; p.vignette = 80;
        grade(v.data(), 101, 101, p);
        assert(std::fabs(v[50 * 101 + 50].r - 0.5f) < 1e-4f && v[0].r < 0.2f);
        std::vector<RGBA> g1(64 * 64, RGBA{ 0.5f, 0.5f, 0.5f, 1 }), g2 = g1, g3 = g1;
        GradeParams gp; gp.grain = 50;
        grade(g1.data(), 64, 64, gp); grade(g2.data(), 64, 64, gp);
        gp.time = 1.0; grade(g3.data(), 64, 64, gp);
        bool same = true, diff = false, varies = false;
        for (int i = 0; i < 64 * 64; i++) {
            same &= g1[i].r == g2[i].r; diff |= g1[i].r != g3[i].r; varies |= std::fabs(g1[i].r - 0.5f) > 0.01f;
        }
        assert(same && diff && varies);
    }
    // Chromatic aberration, directional 0 deg: red moves right, blue left, green stays; nothing lost.
    {
        const int S = 41, c = 20;
        std::vector<RGBA> img(S * S, RGBA{ 0, 0, 0, 0 });
        img[c * S + c] = { 1, 1, 1, 1 };
        AberrationParams p; p.mode = 1; p.amount = 4; p.angle = 0;
        aberration(img.data(), S, S, p);
        auto pm = [&](int x, int ch) { const RGBA& q = img[c * S + x]; return (ch == 0 ? q.r : ch == 1 ? q.g : q.b) * q.a; };
        assert(pm(c + 4, 0) > 0.99f && pm(c, 1) > 0.99f && pm(c - 4, 2) > 0.99f);
        assert(pm(c, 0) < 0.01f && pm(c + 4, 2) < 0.01f);
        double sum[3] = { 0, 0, 0 };
        for (int i = 0; i < S * S; i++) { sum[0] += img[i].r * img[i].a; sum[1] += img[i].g * img[i].a; sum[2] += img[i].b * img[i].a; }
        assert(std::fabs(sum[0] - 1) < 1e-4 && std::fabs(sum[1] - 1) < 1e-4 && std::fabs(sum[2] - 1) < 1e-4);
    }
    // Radial: red enlarged (a right-edge pixel's red lands further right), centre untouched;
    // amount 0 is a no-op; spectral keeps each channel's total.
    {
        const int S = 101;
        std::vector<RGBA> img(S * S, RGBA{ 0, 0, 0, 0 });
        img[50 * S + 50] = { 1, 1, 1, 1 };  // centre pixel
        img[50 * S + 80] = { 1, 1, 1, 1 };  // pixel right of centre
        AberrationParams p; p.amount = 10;
        aberration(img.data(), S, S, p);
        auto pm = [&](int x, int ch) { const RGBA& q = img[50 * S + x]; return (ch == 0 ? q.r : ch == 1 ? q.g : q.b) * q.a; };
        assert(pm(50, 0) > 0.99f && pm(50, 2) > 0.99f);              // centre: all channels in place
        int redX = 0, blueX = 0;
        for (int x = 60; x < S; x++) { if (pm(x, 0) > pm(redX, 0)) redX = x; if (pm(x, 2) > pm(blueX, 2)) blueX = x; }
        assert(redX > 80 && blueX < 80);
        auto same = src;
        AberrationParams z; z.amount = 0;
        aberration(same.data(), W, H, z);
        for (int i = 0; i < W * H; i++) assert(same[i].r == src[i].r && same[i].a == src[i].a);
        std::vector<RGBA> sp(S * S, RGBA{ 0, 0, 0, 0 });
        for (int y = 40; y < 60; y++) for (int x = 40; x < 60; x++) sp[y * S + x] = { 1, 0.5f, 0.25f, 1 };
        AberrationParams q; q.mode = 1; q.amount = 6; q.angle = 30; q.spectral = true;
        aberration(sp.data(), S, S, q);
        double s0 = 0, s2 = 0;
        for (auto& px : sp) { s0 += px.r * px.a; s2 += px.b * px.a; }
        assert(std::fabs(s0 - 400) < 1 && std::fabs(s2 - 100) < 0.5);
    }
    // Aberration on a full-frame opaque layer (buffer = layer + pad): no coloured border inside
    // the layer, because samples past the layer edge reuse the edge pixels (regression: yellow frame).
    for (int mode : { 0, 1 }) {
        const int L = 60, Pd = 10, S = L + 2 * Pd;
        std::vector<RGBA> img(S * S, RGBA{ 0, 0, 0, 0 });
        for (int y = Pd; y < Pd + L; y++) for (int x = Pd; x < Pd + L; x++) img[y * S + x] = { 0.9f, 0.85f, 0.8f, 1 };
        AberrationParams p; p.mode = mode; p.amount = 10; p.angle = 30;
        p.lx0 = Pd; p.ly0 = Pd; p.lx1 = Pd + L; p.ly1 = Pd + L;
        aberration(img.data(), S, S, p);
        for (int y = Pd; y < Pd + L; y++)
            for (int x = Pd; x < Pd + L; x++) {
                const RGBA& q = img[y * S + x];
                assert(std::fabs(q.r - 0.9f) < 1e-4f && std::fabs(q.g - 0.85f) < 1e-4f && std::fabs(q.b - 0.8f) < 1e-4f && q.a > 0.9999f);
            }
    }
    std::puts("fx_core OK");
    return 0;
}
