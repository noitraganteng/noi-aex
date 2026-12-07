// Pixel Sort and VHS image cores, ported from senipuy-studio/effects/senipuy/sort-vhs-hotspots.js.
// Plain C++, no After Effects headers, so test_core.cpp can build and check them without the SDK.
// Pixels are straight-alpha RGBA floats, 0..1 (32 bpc input may go above 1).
#pragma once
#include <algorithm>
#include <cstdint>
#include <exception>
#include <future>
#include <thread>
#include <vector>

// Runs f(begin, end) over [0, n) split across cores; `work` (~pixels touched) sets how many
// tasks are worth it, so tiny planes don't pay for dispatch. std::async on MSVC runs on the
// Windows thread pool, so calls don't start fresh threads. Exceptions (bad_alloc) come back to
// the caller: one escaping a thread would terminate the host app.
template <class F> void parallelFor(int n, size_t work, F f) {
    int T = (int)std::min<size_t>({ (size_t)std::max(n, 1), std::max<size_t>(work / 32768, 1),
                                    (size_t)std::max(1u, std::thread::hardware_concurrency()) });
    if (T <= 1) { f(0, n); return; }
    auto chunk = [&](int t) { f((int)((long long)n * t / T), (int)((long long)n * (t + 1) / T)); };
    std::vector<std::future<void>> jobs;
    std::exception_ptr err;
    int t = 1;
    try {
        for (; t < T; t++) jobs.push_back(std::async(std::launch::async, chunk, t));
    } catch (...) {  // could not start a task: do the remaining chunks here
        for (; t < T; t++) try { chunk(t); } catch (...) { if (!err) err = std::current_exception(); }
    }
    try { chunk(0); } catch (...) { if (!err) err = std::current_exception(); }
    for (auto& j : jobs) try { j.get(); } catch (...) { if (!err) err = std::current_exception(); }  // all done before f's captures die
    if (err) std::rethrow_exception(err);
}

struct RGBA { float r, g, b, a; };

struct SortParams {
    int direction = 2;        // 0 Right, 1 Left, 2 Down, 3 Up
    int sortBy = 0;           // 0 Brightness, 1 Hue, 2 Saturation
    double low = 25, high = 90;  // %
    double maxLength = 300;   // full-res px, 0 = whole line
    double randomness = 50;   // %
    bool invert = false;
    int seed = 0;
    double scaleX = 1, scaleY = 1;  // downsample factor
};

struct VhsParams {
    double colorShift = 4, colorBleed = 8;  // full-res px
    double saturation = 80, noise = 20, scanlines = 30, tracking = 25, band = 40;  // %
    double bandSpeed = 20;    // %, -100..100
    double wave = 2;          // full-res px
    // Tape look; 0 = off, so a VhsParams with only the fields above behaves as before.
    double softness = 0;      // full-res px, horizontal luma blur
    double sharpen = 0;       // %, edge-enhancement halo
    double ghost = 0;         // %, faint echo to the right
    double fade = 0;          // %, lifted blacks, dulled whites
    double warmth = 0;        // -100..100
    double headSwitch = 0;    // %, torn noisy strip at the bottom
    double trackLines = 0;    // %, chance of bright tracking lines per frame
    double snow = 0;          // %, streaky white specks
    double wobble = 0;        // %, wavy, doubled rows inside the rolling band
    int seed = 0;
    double time = 0;          // seconds
    double scaleX = 1, scaleY = 1;
};

struct GlowParams {
    double radius = 300;       // full-res px
    double intensity = 1;
    double threshold = 0, softness = 20;  // %, of luminance
    double falloff = 25;       // %, 0 = longest tail, 100 = tight
    float tint[3] = { 1, 1, 1 };
    double tintAmount = 0;     // %
    bool glowOnly = false;
    bool linear = true;        // glow in linear light (decode gamma 2.2, glow, encode)
    bool screen = true;        // Screen over the layer; false = Add
    double cutoff = 20;        // exponential tail: weight *= exp(-blur size * cutoff / radius)
    double scale = 1;          // downsample factor
};

struct GradeParams {
    double exposure = 0;                  // stops
    double temperature = 0, tint = 0;     // -100..100
    float liftColor[3] = { 0.5f, 0.5f, 0.5f }, gammaColor[3] = { 0.5f, 0.5f, 0.5f }, gainColor[3] = { 0.5f, 0.5f, 0.5f };  // 0.5 = neutral
    double lift = 0, gamma = 0, gain = 0; // master, -100..100
    double contrast = 100, pivot = 50;    // %
    double saturation = 100, vibrance = 0;  // %
    double vignette = 0, vigSize = 50, vigSoftness = 50;  // %, vignette < 0 brightens the edges
    double grain = 0, grainSize = 1.5;    // %, full-res px
    int seed = 0;
    double time = 0;                      // seconds, grain changes every frame at 30 fps
    double scale = 1;                     // downsample factor
};

struct AberrationParams {
    int mode = 0;              // 0 Radial (lens), 1 Directional
    double amount = 10;        // full-res px: shift at the farthest corner (radial) or everywhere (directional)
    double angle = 0;          // degrees, directional only
    double cx = -1, cy = -1;   // radial centre in buffer px; < 0 = buffer centre
    bool spectral = false;     // smear through the spectrum instead of three clean copies
    double lx0 = -1, ly0 = -1, lx1 = -1, ly1 = -1;  // layer rect in buffer px; < 0 = whole buffer
    double scale = 1;          // downsample factor
};

void pixelSort(RGBA* img, int w, int h, const SortParams& p);
void aberration(RGBA* img, int w, int h, const AberrationParams& p);
void grade(RGBA* img, int w, int h, const GradeParams& p);
void glow(RGBA* img, int w, int h, const GlowParams& p);
void vhs(RGBA* img, int w, int h, const VhsParams& p);
