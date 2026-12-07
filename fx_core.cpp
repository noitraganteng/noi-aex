#include "fx_core.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// Integer hash -> [0, 1). Same bits as the JS version, so a frame always renders the same way.
static double hash01(uint32_t n) {
    n = (n ^ 61u) ^ (n >> 16);
    n = n + (n << 3);
    n = n ^ (n >> 4);
    n = n * 0x27d4eb2du;
    n = n ^ (n >> 15);
    return n / 4294967296.0;
}
// JS adds as doubles then truncates to int32; int64 -> uint32 wraps the same way.
static double hashI(int64_t n) { return hash01((uint32_t)n); }

static double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int to255(float v) { return v <= 0 ? 0 : (v >= 1 ? 255 : (int)(v * 255.0f + 0.5f)); }

// ── Pixel Sort ──────────────────────────────────────────────────────────

static int sortKey(const RGBA& c, int mode) {
    int r = to255(c.r), g = to255(c.g), b = to255(c.b);
    if (mode == 1) {                                      // hue, 0..255
        int mx = std::max({r, g, b}), mn = std::min({r, g, b}), ch = mx - mn;
        if (ch == 0) return 0;
        double hh = mx == r ? std::fmod((double)(g - b) / ch + 6, 6)
                  : (mx == g ? (double)(b - r) / ch + 2 : (double)(r - g) / ch + 4);
        return std::min(255, (int)(hh * 42.5));
    }
    if (mode == 2) {                                      // saturation, 0..255
        int M = std::max({r, g, b});
        return M == 0 ? 0 : (M - std::min({r, g, b})) * 255 / M;
    }
    return (54 * r + 183 * g + 19 * b) >> 8;              // brightness
}

void pixelSort(RGBA* img, int w, int h, const SortParams& p) {
    if (w <= 0 || h <= 0) return;
    bool horizontal = p.direction <= 1;
    bool reverse = p.direction == 1 || p.direction == 3;
    int lo = (int)std::lround(clampd(p.low, 0, 100) * 2.55);
    int hi = (int)std::lround(clampd(p.high, 0, 100) * 2.55);
    double rnd = clampd(p.randomness, 0, 100) / 100;
    int64_t seed = (int64_t)std::lround(clampd(p.seed, 0, 1000000)) * 7919;
    int n = horizontal ? w : h, lines = horizontal ? h : w;
    size_t step = horizontal ? 1 : (size_t)w;
    double scale = horizontal ? p.scaleX : p.scaleY;
    int maxL = p.maxLength > 0 ? std::max(2, (int)std::lround(p.maxLength * scale)) : n;

    // Brightness: short runs touching a pixel above High are left alone, so specks and slivers
    // inside highlights (skin, white cloth) don't break into holes. Long runs still sort.
    const bool guardHi = p.sortBy == 0 && !p.invert;
    const int minRun = std::max(2, (int)std::lround(16 * scale));

    // Lines are independent: split them across cores, each chunk with its own scratch.
    parallelFor(lines, (size_t)w * h * 2, [&](int L0, int L1) {
    std::vector<uint8_t> keys(n), mask(n);
    std::vector<RGBA> vals(n);
    int count[257];
    auto hotAt = [&](int i) { return vals[i].a > 0 && keys[i] > hi; };
    for (int L = L0; L < L1; L++) {
        size_t base = horizontal ? (size_t)L * w : (size_t)L;
        for (int i = 0; i < n; i++) {
            const RGBA& c = img[base + i * step];
            vals[i] = c;
            if (c.a <= 0) { keys[i] = 0; mask[i] = 0; continue; }
            int k = sortKey(c, p.sortBy);
            keys[i] = (uint8_t)k;
            mask[i] = ((k >= lo && k <= hi) != p.invert) ? 1 : 0;
        }
        int i = 0;
        while (i < n) {
            if (!mask[i]) { i++; continue; }
            int s = i, limit = maxL;
            if (rnd > 0) limit = std::max(2, (int)std::lround(maxL * (1 - rnd * hashI(seed + (int64_t)L * 104729 + s))));
            while (i < n && mask[i] && i - s < limit) i++;
            int e = i;
            if (e - s < 2) continue;
            if (guardHi && e - s < minRun && ((s > 0 && hotAt(s - 1)) || (e < n && hotAt(e)))) continue;
            // Counting sort of the span by key (stable), written back ascending or descending.
            std::fill(count, count + 257, 0);
            for (int a = s; a < e; a++) count[keys[a] + 1]++;
            for (int c = 1; c < 257; c++) count[c] += count[c - 1];
            for (int a = s; a < e; a++) {
                int pos = count[keys[a]]++;
                int at = reverse ? e - 1 - pos : s + pos;
                img[base + at * step] = vals[a];
            }
        }
    }
    });
}

// ── Glow ────────────────────────────────────────────────────────────────
// Bright pass -> Gaussian pyramid (each level ~2x the blur of the one before) -> levels added
// back up with falloff weights. Many stacked blur sizes give the long, soft tail; the cost
// barely grows with radius because the wide levels are tiny.

struct Plane {  // premultiplied RGB
    int w = 0, h = 0;
    std::vector<float> c;
    float* at(int x, int y) { return &c[((size_t)y * w + x) * 3]; }
};

// Separable [1 4 6 4 1] / 16 blur, edges clamped. Horizontal into a temp plane, then vertical
// back, both walking rows so memory is read in order and rows split across threads.
static void tent(Plane& m) {
    static const float k[5] = { 1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f };
    const int w = m.w, h = m.h, stride = w * 3;
    std::vector<float> tmp(m.c.size());
    parallelFor(h, (size_t)w * h, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            const float* s = &m.c[(size_t)y * stride];
            float* d = &tmp[(size_t)y * stride];
            for (int x = 0; x < w; x++) {
                float r = 0, g = 0, b = 0;
                for (int t = -2; t <= 2; t++) {
                    const float* p = s + std::clamp(x + t, 0, w - 1) * 3;
                    r += p[0] * k[t + 2]; g += p[1] * k[t + 2]; b += p[2] * k[t + 2];
                }
                d[x * 3] = r; d[x * 3 + 1] = g; d[x * 3 + 2] = b;
            }
        }
    });
    parallelFor(h, (size_t)w * h, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            const float* rows[5];
            for (int t = -2; t <= 2; t++) rows[t + 2] = &tmp[(size_t)std::clamp(y + t, 0, h - 1) * stride];
            float* d = &m.c[(size_t)y * stride];
            for (int i = 0; i < stride; i++)
                d[i] = rows[0][i] * k[0] + rows[1][i] * k[1] + rows[2][i] * k[2] + rows[3][i] * k[3] + rows[4][i] * k[4];
        }
    });
}

static Plane half(Plane& s) {  // 2x2 average
    Plane d;
    d.w = (s.w + 1) / 2; d.h = (s.h + 1) / 2;
    d.c.assign((size_t)d.w * d.h * 3, 0);
    parallelFor(d.h, (size_t)d.w * d.h, [&](int ya, int yb) {
        for (int y = ya; y < yb; y++)
            for (int x = 0; x < d.w; x++) {
                int x0 = 2 * x, y0 = 2 * y, x1 = std::min(x0 + 1, s.w - 1), y1 = std::min(y0 + 1, s.h - 1);
                float* o = d.at(x, y);
                for (int ch = 0; ch < 3; ch++)
                    o[ch] = 0.25f * (s.at(x0, y0)[ch] + s.at(x1, y0)[ch] + s.at(x0, y1)[ch] + s.at(x1, y1)[ch]);
            }
    });
    return d;
}

// dst = dst * wd + bilinear upsample of src.
static void addUp(Plane& dst, float wd, Plane& src) {
    // Exactly 0.5: src came from half(), ceil-sized, so src.w / dst.w would drift on odd sizes.
    const double fx = 0.5, fy = 0.5;
    parallelFor(dst.h, (size_t)dst.w * dst.h, [&](int ya, int yb) {
    for (int y = ya; y < yb; y++) {
        double sy = std::clamp((y + 0.5) * fy - 0.5, 0.0, src.h - 1.0);
        int y0 = (int)sy, y1 = std::min(y0 + 1, src.h - 1);
        float ty = (float)(sy - y0);
        for (int x = 0; x < dst.w; x++) {
            double sx = std::clamp((x + 0.5) * fx - 0.5, 0.0, src.w - 1.0);
            int x0 = (int)sx, x1 = std::min(x0 + 1, src.w - 1);
            float tx = (float)(sx - x0);
            float* d = dst.at(x, y);
            for (int ch = 0; ch < 3; ch++) {
                float a = src.at(x0, y0)[ch] + (src.at(x1, y0)[ch] - src.at(x0, y0)[ch]) * tx;
                float b = src.at(x0, y1)[ch] + (src.at(x1, y1)[ch] - src.at(x0, y1)[ch]) * tx;
                d[ch] = d[ch] * wd + a + (b - a) * ty;
            }
        }
    }
    });
}

void glow(RGBA* img, int w, int h, const GlowParams& p) {
    if (w <= 0 || h <= 0) return;
    double radius = std::max(1.0, p.radius * p.scale);
    float th = (float)(clampd(p.threshold, 0, 100) / 100), soft = (float)(clampd(p.softness, 0, 100) / 100);
    float tintAmt = (float)(clampd(p.tintAmount, 0, 100) / 100);
    // Brightness falls off as ~1 / distance^e. A Gaussian of size 2^i peaks at w / 4^i, so level
    // weight 2^(i * (2 - e)) gives that curve. Falloff 0..100% -> e 0.5..2.5 (25% = e 1, fitted default).
    double e = 0.5 + clampd(p.falloff, 0, 100) / 100 * 2;

    // Linear light: dim halo values come out much brighter after re-encoding, the way light adds.
    auto dec = [&](float v) { return p.linear && v > 0 ? std::pow(v, 2.2f) : v; };
    auto enc = [&](float v) { return p.linear && v > 0 ? std::pow(v, 1 / 2.2f) : v; };
    if (p.linear)
        parallelFor(h, (size_t)w * h, [&](int y0, int y1) {
            for (size_t i = (size_t)y0 * w; i < (size_t)y1 * w; i++) { RGBA& s = img[i]; if (s.a > 0) { s.r = dec(s.r); s.g = dec(s.g); s.b = dec(s.b); } }  // colour under alpha 0 is never used
        });

    // Level i has a blur of roughly 2^i px and reaches ~4x that. The widest level must fade out
    // within `radius`, or the glow is cut off in a box.
    int levels = std::clamp((int)std::floor(std::log2(radius / 4)) + 1, 1, 16);
    // Big radii start the pyramid at level s0 (2^s0 px blocks): levels below s carry only a few %
    // of the glow, and full-res planes made radius > 500 slow. Their weight moves to level s0.
    const int s0 = std::clamp((int)std::floor(std::log2(radius / 128)), 0, std::min(3, levels - 1));
    const int f = 1 << s0;
    // Planes reach `radius` past the buffer, which may end at the layer edge, so wide levels fade
    // into transparent margin instead of piling up at the border. M is a multiple of f.
    const int M = ((int)std::ceil(radius) + f - 1) / f * f;

    // 1. Bright pass, premultiplied, averaged into f x f blocks.
    Plane base;
    base.w = (w + 2 * M + f - 1) / f; base.h = (h + 2 * M + f - 1) / f;
    base.c.assign((size_t)base.w * base.h * 3, 0);
    const float inv = 1.0f / (f * f);
    parallelFor(base.h, (size_t)w * h, [&](int Y0, int Y1) {
        for (int Y = Y0; Y < Y1; Y++) {
            int ya = std::max(Y * f - M, 0), yb = std::min(Y * f - M + f, h);
            if (ya >= yb) continue;
            for (int X = 0; X < base.w; X++) {
                int xa = std::max(X * f - M, 0), xb = std::min(X * f - M + f, w);
                float r = 0, g = 0, b = 0;
                for (int y = ya; y < yb; y++)
                    for (int x = xa; x < xb; x++) {
                        const RGBA& c = img[(size_t)y * w + x];
                        if (c.a <= 0) continue;
                        float lum = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
                        float k = soft > 0 ? (float)clampd((lum - th) / soft, 0, 1) : (lum >= th ? 1.f : 0.f);
                        k = k * k * (3 - 2 * k) * c.a;
                        r += c.r * k; g += c.g * k; b += c.b * k;
                    }
                float* o = base.at(X, Y);
                o[0] = r * inv; o[1] = g * inv; o[2] = b * inv;
            }
        }
    });

    // 2. Pyramid from level s0 up.
    std::vector<Plane> pyr;
    pyr.push_back(std::move(base));
    tent(pyr[0]);
    while (s0 + (int)pyr.size() < levels && pyr.back().w > 1 && pyr.back().h > 1) {
        Plane next = half(pyr.back());
        tent(next);
        pyr.push_back(std::move(next));
    }
    levels = s0 + (int)pyr.size();
    const int n = (int)pyr.size();

    // 3. Collapse coarse to fine. Not energy-normalised: a glow is extra light, and normalising
    // left thin shapes (text) with almost no halo. Dividing by the mean weight keeps the
    // brightness in range at any Falloff without flattening the halo.
    std::vector<double> wt(levels);
    double sum = 0;
    // The exp() term rolls the tail off smoothly toward `radius` instead of a hard stop.
    for (int i = 0; i < levels; i++)
        sum += wt[i] = std::pow(2.0, i * (2 - e)) * std::exp(-std::pow(2.0, i) * std::max(0.0, p.cutoff) / radius);
    sum /= levels * 0.288;  // fitted with cutoff 20 / falloff 25% to a measured reference halo (rms 3.7/255)
    for (int i = 0; i < s0; i++) wt[s0] += wt[i];  // skipped fine levels fold into level s0
    // acc_j = w_j * L_j + up(acc_{j+1}); scale the stored level by w_j before adding the coarser sum.
    for (float& v : pyr[n - 1].c) v *= (float)(wt[s0 + n - 1] / sum);
    for (int j = n - 2; j >= 0; j--) addUp(pyr[j], (float)(wt[s0 + j] / sum), pyr[j + 1]);
    Plane& g = pyr[0];

    // 4. Tint, then add over the layer (or alone) and go back to straight alpha. Buffer pixel
    // (x, y) sits at plane coords ((x + M + 0.5) / f - 0.5, ...): bilinear upsample from level s0.
    struct Tap { int i0, i1; float t; };
    auto taps = [&](int len, int plen) {
        std::vector<Tap> v(len);
        for (int i = 0; i < len; i++) {
            double u = std::clamp((i + M + 0.5) / f - 0.5, 0.0, plen - 1.0);
            int i0 = (int)u;
            v[i] = { i0, std::min(i0 + 1, plen - 1), (float)(u - i0) };
        }
        return v;
    };
    const std::vector<Tap> tx = taps(w, g.w), ty = taps(h, g.h);
    float inten = (float)std::max(0.0f, (float)p.intensity);
    parallelFor(h, (size_t)w * h * 4, [&](int y0, int y1) {
    for (int y = y0; y < y1; y++)
    for (int x = 0; x < w; x++) {
        size_t i = (size_t)y * w + x;
        const Tap& X = tx[x];
        const Tap& Y = ty[y];
        float up[3];
        for (int ch = 0; ch < 3; ch++) {
            float a = g.at(X.i0, Y.i0)[ch] + (g.at(X.i1, Y.i0)[ch] - g.at(X.i0, Y.i0)[ch]) * X.t;
            float b = g.at(X.i0, Y.i1)[ch] + (g.at(X.i1, Y.i1)[ch] - g.at(X.i0, Y.i1)[ch]) * X.t;
            up[ch] = a + (b - a) * Y.t;
        }
        float r = up[0] * inten, gg = up[1] * inten, b = up[2] * inten;
        if (tintAmt > 0) {
            float lum = 0.2126f * r + 0.7152f * gg + 0.0722f * b;
            r += (lum * p.tint[0] - r) * tintAmt;
            gg += (lum * p.tint[1] - gg) * tintAmt;
            b += (lum * p.tint[2] - b) * tintAmt;
        }
        RGBA& s = img[i];
        float sa = p.glowOnly ? 0 : s.a;
        float sr = s.r * sa, sg = s.g * sa, sb = s.b * sa;  // premultiplied source
        // Screen: glow fills only the room left below white, so video doesn't blow out. HDR (>1) adds.
        auto mix = [&](float src, float gl) { return p.screen ? src + gl * std::max(0.0f, 1 - src) : src + gl; };
        float pr = mix(sr, r), pg = mix(sg, gg), pb = mix(sb, b);
        // Encode the result as it shows over black, then give it the alpha that shows it: on a
        // transparent layer the halo then looks the same as on an opaque one (alpha is not
        // gamma-encoded, so a linear-light halo stored in alpha came out dim and short).
        // Half-transparent source pixels (anti-aliased edges): enc(premultiplied) overstates them
        // by E; remove E where there is no glow, fading it out as the glow fills the pixel
        // (removing all of it left dark seams around glowing text).
        float D[3];
        const float P[3] = { pr, pg, pb }, S[3] = { sr, sg, sb }, C[3] = { s.r, s.g, s.b }, G[3] = { r, gg, b };
        for (int ch = 0; ch < 3; ch++) {
            D[ch] = enc(P[ch]);
            if (sa > 0 && sa < 1) {
                float E = enc(S[ch]) - enc(C[ch]) * sa;
                D[ch] -= E * (1 - std::clamp(enc(G[ch]), 0.0f, 1.0f));
            }
        }
        float a = std::min(1.0f, std::max(sa, std::max({ D[0], D[1], D[2] })));
        if (a <= 0) { s = { 0, 0, 0, 0 }; continue; }
        s = { D[0] / a, D[1] / a, D[2] / a, a };
    }
    });
}

// ── Chromatic Aberration ────────────────────────────────────────────────
// Red, green and blue are each sampled from a different place: pulled apart along an angle,
// or scaled about a centre like a cheap lens. Sampling is premultiplied, so edges of
// transparent layers (text) get coloured fringes instead of dark ones.

void aberration(RGBA* img, int w, int h, const AberrationParams& p) {
    if (w <= 0 || h <= 0 || p.amount == 0) return;
    std::unique_ptr<RGBA[]> srcBuf(new RGBA[(size_t)w * h]);  // no zero-fill: every pixel is written below
    RGBA* src = srcBuf.get();
    parallelFor(h, (size_t)w * h, [&](int y0, int y1) {
        for (size_t i = (size_t)y0 * w, e = (size_t)y1 * w; i < e; i++) { RGBA c = img[i]; src[i] = { c.r * c.a, c.g * c.a, c.b * c.a, c.a }; }
    });

    // Bilinear, transparent outside the buffer.
    auto at = [&](int x, int y) -> RGBA {
        return (x < 0 || y < 0 || x >= w || y >= h) ? RGBA{ 0, 0, 0, 0 } : src[(size_t)y * w + x];
    };
    // Layer rect inside the (padded) buffer. Pixels inside it sample clamped to its edge, so a
    // full-frame layer doesn't lose a channel at the border (that showed as a yellow frame).
    double lx0 = p.lx0 >= 0 ? p.lx0 : 0, ly0 = p.ly0 >= 0 ? p.ly0 : 0;
    double lx1 = p.lx1 >= 0 ? p.lx1 : w, ly1 = p.ly1 >= 0 ? p.ly1 : h;
    auto sample = [&](double x, double y, bool clampNow) -> RGBA {
        if (clampNow) { x = std::clamp(x, lx0 + 0.5, lx1 - 0.5); y = std::clamp(y, ly0 + 0.5, ly1 - 0.5); }
        x -= 0.5; y -= 0.5;
        int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
        float tx = (float)(x - x0), ty = (float)(y - y0);
        RGBA a, b, c, d;
        if (x0 >= 0 && y0 >= 0 && x0 + 1 < w && y0 + 1 < h) {  // common case: no bounds checks
            const RGBA* q = &src[(size_t)y0 * w + x0];
            a = q[0]; b = q[1]; c = q[w]; d = q[w + 1];
        } else { a = at(x0, y0); b = at(x0 + 1, y0); c = at(x0, y0 + 1); d = at(x0 + 1, y0 + 1); }
        auto lerp = [&](float u, float v, float wv, float z) {
            float top = u + (v - u) * tx, bot = wv + (z - wv) * tx;
            return top + (bot - top) * ty;
        };
        return { lerp(a.r, b.r, c.r, d.r), lerp(a.g, b.g, c.g, d.g), lerp(a.b, b.b, c.b, d.b), lerp(a.a, b.a, c.a, d.a) };
    };

    double amt = p.amount * p.scale;
    double cx = p.cx >= 0 ? p.cx : w / 2.0, cy = p.cy >= 0 ? p.cy : h / 2.0;
    double far = 0;  // radial: distance to the layer's farthest corner gets the full `amount`
    for (double X : { lx0, lx1 }) for (double Y : { ly0, ly1 }) far = std::max(far, std::hypot(X - cx, Y - cy));
    double k = far > 0 ? amt / far : 0;
    double rad = p.angle * 3.14159265358979 / 180, dx = std::cos(rad) * amt, dy = std::sin(rad) * amt;

    // Taps along t in [-1, 1]: red at -1, green at 0, blue at +1. Spectral spreads each channel
    // over a triangle of neighbouring taps, so the colours blend into a rainbow smear.
    const int taps = p.spectral ? 15 : 3;
    std::vector<double> tt(taps), wr(taps), wg(taps), wb(taps);
    double sr = 0, sg = 0, sb = 0;
    for (int i = 0; i < taps; i++) {
        double t = -1 + 2.0 * i / (taps - 1);
        tt[i] = t;
        auto tri = [&](double c) { return p.spectral ? std::max(0.0, 1 - std::fabs(t - c) * 1.5) : (std::fabs(t - c) < 1e-9 ? 1.0 : 0.0); };
        sr += wr[i] = tri(-1); sg += wg[i] = tri(0); sb += wb[i] = tri(1);
    }

    std::vector<int> live;  // taps with any weight
    for (int i = 0; i < taps; i++) if (wr[i] != 0 || wg[i] != 0 || wb[i] != 0) live.push_back(i);

    parallelFor(h, (size_t)w * h * live.size(), [&](int ya, int yb) {
    for (int y = ya; y < yb; y++)
        for (int x = 0; x < w; x++) {
            double px = x + 0.5, py = y + 0.5;
            bool clampNow = px > lx0 && px < lx1 && py > ly0 && py < ly1;  // outside: fringes may spill into the pad
            double r = 0, g = 0, b = 0, ar = 0, ag = 0, ab = 0;
            for (int i : live) {
                double sx, sy;
                // Radial: red samples nearer the centre, so red comes out enlarged (outer red fringe).
                if (p.mode == 0) { double f = 1 + tt[i] * k; sx = cx + (px - cx) * f; sy = cy + (py - cy) * f; }
                else { sx = px + tt[i] * dx; sy = py + tt[i] * dy; }
                RGBA s = sample(sx, sy, clampNow);
                r += s.r * wr[i]; ar += s.a * wr[i];
                g += s.g * wg[i]; ag += s.a * wg[i];
                b += s.b * wb[i]; ab += s.a * wb[i];
            }
            r /= sr; g /= sg; b /= sb; ar /= sr; ag /= sg; ab /= sb;
            float a = (float)std::min(1.0, std::max({ ar, ag, ab }));
            img[(size_t)y * w + x] = a > 0 ? RGBA{ (float)(r / a), (float)(g / a), (float)(b / a), a } : RGBA{ 0, 0, 0, 0 };
        }
    });
}

// ── Grade ───────────────────────────────────────────────────────────────
// Exposure -> white balance -> lift/gamma/gain -> contrast -> saturation/vibrance
// -> vignette -> grain. RGB only; alpha is left alone. No upper clamp, so 32 bpc keeps HDR.

static double smooth01(double e0, double e1, double x) {
    double t = e1 > e0 ? clampd((x - e0) / (e1 - e0), 0, 1) : (x >= e0 ? 1 : 0);
    return t * t * (3 - 2 * t);
}

// Smooth value noise in [0, 1): hashed lattice, bilinear with smoothstep weights.
static double valueNoise(double x, double y, int64_t seed) {
    int64_t xi = (int64_t)std::floor(x), yi = (int64_t)std::floor(y);
    double tx = x - xi, ty = y - yi;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    auto h = [&](int64_t a, int64_t b) { return hashI(seed + a * 73856093 + b * 19349663); };
    double top = h(xi, yi) + (h(xi + 1, yi) - h(xi, yi)) * tx;
    double bot = h(xi, yi + 1) + (h(xi + 1, yi + 1) - h(xi, yi + 1)) * tx;
    return top + (bot - top) * ty;
}

void grade(RGBA* img, int w, int h, const GradeParams& p) {
    if (w <= 0 || h <= 0) return;
    double expo = std::pow(2.0, clampd(p.exposure, -20, 20));
    double temp = clampd(p.temperature, -100, 100) / 100 * 0.3, tnt = clampd(p.tint, -100, 100) / 100 * 0.3;
    double wb[3] = { expo * (1 + temp), expo * (1 - tnt), expo * (1 - temp) };

    // Lift adds in the shadows, gamma bends the mids, gain scales the highlights.
    double lift[3], gam[3], gain[3];
    for (int c = 0; c < 3; c++) {
        lift[c] = clampd(p.lift, -100, 100) / 100 * 0.5 + (p.liftColor[c] - 0.5) * 0.5;
        gam[c] = std::pow(2.0, clampd(p.gamma, -100, 100) / 100 + (p.gammaColor[c] - 0.5) * 2);
        gain[c] = std::max(0.0, 1 + clampd(p.gain, -100, 100) / 100) * std::pow(2.0, (p.gainColor[c] - 0.5) * 2);
    }
    double con = std::max(0.0, p.contrast) / 100, piv = clampd(p.pivot, 1, 99) / 100;
    double sat = std::max(0.0, p.saturation) / 100, vib = clampd(p.vibrance, -100, 100) / 100;

    double vig = clampd(p.vignette, -100, 100) / 100;
    double vIn = clampd(p.vigSize, 0, 100) / 100, vOut = vIn + clampd(p.vigSoftness, 0, 100) / 100 + 1e-3;
    double cx = w / 2.0, cy = h / 2.0, halfDiag = std::sqrt(cx * cx + cy * cy);

    double grain = clampd(p.grain, 0, 100) / 100 * 0.25;
    double gs = std::max(0.25, p.grainSize * p.scale);
    int64_t gseed = (int64_t)std::lround(clampd(p.seed, 0, 1000000)) * 2654435761LL + (int64_t)std::floor(p.time * 30) * 40503;

    // pow is most of the cost: skip it where the control is neutral (gamma 1, contrast 100%).
    bool gamOn[3], conOn = con != 1;
    double igam[3];
    for (int k = 0; k < 3; k++) { igam[k] = 1 / gam[k]; gamOn[k] = gam[k] != 1; }

    parallelFor(h, (size_t)w * h * 8, [&](int y0, int y1) {
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < w; x++) {
            RGBA& px = img[(size_t)y * w + x];
            double c[3] = { px.r * wb[0], px.g * wb[1], px.b * wb[2] };
            for (int k = 0; k < 3; k++) {
                double v = std::max(0.0, c[k] + lift[k] * (1 - std::min(1.0, c[k])));
                v = gain[k] * (gamOn[k] ? std::pow(v, igam[k]) : v);
                c[k] = v > 0 ? (conOn ? piv * std::pow(v / piv, con) : v) : 0;
            }
            double lum = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
            double mx = std::max({ c[0], c[1], c[2] }), mn = std::min({ c[0], c[1], c[2] });
            double curSat = mx > 0 ? (mx - mn) / mx : 0;
            double s = sat * (1 + vib * (1 - curSat));  // vibrance pushes dull colours more
            double f = 1;
            if (vig != 0) {
                double dx = (x + 0.5 - cx) / halfDiag, dy = (y + 0.5 - cy) / halfDiag;
                f = 1 - vig * smooth01(vIn, vOut, std::sqrt(dx * dx + dy * dy) * 1.41421356);
            }
            double n = grain > 0 ? (valueNoise((x + 0.5) / gs, (y + 0.5) / gs, gseed) - 0.5) * grain : 0;
            for (int k = 0; k < 3; k++) c[k] = std::max(0.0, (lum + (c[k] - lum) * s) * f + n);
            px.r = (float)c[0]; px.g = (float)c[1]; px.b = (float)c[2];
        }
    });
}

// ── VHS ─────────────────────────────────────────────────────────────────

// Running box average of src (radius r, edges clamped) into dst.
static void boxRow(const float* src, float* dst, int w, int r) {
    if (r < 1) { std::copy(src, src + w, dst); return; }
    double s = 0;
    int k = 2 * r + 1;
    for (int x = -r; x <= r; x++) s += src[x < 0 ? 0 : (x >= w ? w - 1 : x)];
    for (int x = 0; x < w; x++) {
        dst[x] = (float)(s / k);
        int add = x + r + 1, sub = x - r;
        s += src[add >= w ? w - 1 : add] - src[sub < 0 ? 0 : sub];
    }
}

void vhs(RGBA* img, int w, int h, const VhsParams& p) {
    if (w <= 0 || h <= 0) return;
    double t = p.time;
    int64_t frame = (int64_t)std::floor(t * 30);            // tape noise changes at 30 fps
    int64_t seed = (int64_t)std::lround(clampd(p.seed, 0, 1000000)) * 1013;
    double sat = clampd(p.saturation, 0, 200) / 100;
    double noise = clampd(p.noise, 0, 100) / 100;
    double scan = clampd(p.scanlines, 0, 100) / 100;
    double track = clampd(p.tracking, 0, 100) / 100;
    double band = clampd(p.band, 0, 100) / 100;
    double bandSpeed = clampd(p.bandSpeed, -100, 100) / 100;
    double sx = p.scaleX, sy = p.scaleY;

    int cs = (int)std::lround(p.colorShift * sx);
    int rb = (int)std::lround(std::max(0.0, p.colorBleed) * sx / 2);
    int blockH = std::max(1, (int)std::lround(3 * sy));     // jitter moves rows in small blocks
    int slPeriod = std::max(2, (int)std::lround(3 * sy));   // scanline period
    double bandH = h * 0.09, cycle = h + bandH * 2;
    double bandPos = std::fmod(std::fmod(t * bandSpeed * 0.35 + hashI(seed + 7), 1.0) + 1, 1.0) * cycle - bandH;
    double jitterPx = track * 18 * sx, waveB = std::max(0.0, p.wave) * sx;

    // Tape look.
    int rl = (int)std::lround(std::max(0.0, p.softness) * sx / 2);
    double sharp = clampd(p.sharpen, 0, 200) / 100 * 1.5;
    int rs = std::max(1, (int)std::lround(2 * sx));                 // halo width
    double ghost = clampd(p.ghost, 0, 100) / 100 * 0.35;
    int gOff = std::max(1, (int)std::lround(7 * sx));
    double fade = clampd(p.fade, 0, 100) / 100;
    double lift = fade * 0.14, gain = 1 - fade * 0.2;
    double warm = clampd(p.warmth, -100, 100) / 100;
    double head = clampd(p.headSwitch, 0, 100) / 100;
    double headH = std::max(2.0, h * 0.035);
    double lines = clampd(p.trackLines, 0, 100) / 100;
    double snow = clampd(p.snow, 0, 100) / 100;
    int streak = std::max(2, (int)std::lround(6 * sx));
    // Band wobble (vertical smear): inside the rolling band, the picture just below its top edge is
    // dragged down into a flat, straight-edged block.
    double wob = clampd(p.wobble, 0, 100) / 100;
    // It also lurches: every 3 frames the band jumps a little and its reach pulses.
    int64_t beat = frame / 3;
    double boxTop = bandPos - bandH + (hashI(seed + beat * 4099) - 0.5) * bandH * 0.6 * wob;
    double boxH = 2 * bandH * (0.75 + 0.25 * std::sin(t * 3.1)) * (0.4 + 0.6 * wob);
    // The smear runs 3 times over, each pass dragging the already-smeared rows again: the look of
    // three stacked copies of the effect, in one.
    int boxY0 = std::max(0, (int)std::floor(boxTop)), boxY1 = std::min(h, (int)std::ceil(boxTop + boxH));
    if (wob > 0 && boxY1 > boxY0) {
        const double stretch = 0.12;
        // The bottom edge fades back to the picture over a few rows, so it reads soft, not boxy.
        double feather = std::max(1.0, std::min(boxH * 0.3, 14 * sy));
        std::vector<RGBA> src;  // the box rows before this pass; every row a pass reads lies inside the box
        for (int pass = 0; pass < 3; pass++) {
            src.assign(img + (size_t)boxY0 * w, img + (size_t)boxY1 * w);
            for (int y = boxY0; y < boxY1; y++) {
                if (y < boxTop) continue;
                double edge = std::clamp((boxTop + boxH - y) / feather, 0.0, 1.0);
                float m = (float)((0.8 + 0.2 * wob) * edge * edge * (3 - 2 * edge));
                double fy = std::clamp(boxTop + (y - boxTop) * stretch, (double)boxY0, boxY1 - 1.0);  // rows near the top edge, dragged down
                int ya = (int)fy, yb = std::min(ya + 1, boxY1 - 1);
                float ty = (float)(fy - ya);
                const RGBA *ra = &src[(size_t)(ya - boxY0) * w], *rb2 = &src[(size_t)(yb - boxY0) * w];
                RGBA* o = img + (size_t)y * w;
                for (int x = 0; x < w; x++) {
                    const RGBA &pa = ra[x], &pb = rb2[x];
                    RGBA d = { pa.r + (pb.r - pa.r) * ty, pa.g + (pb.g - pa.g) * ty, pa.b + (pb.b - pa.b) * ty, pa.a + (pb.a - pa.a) * ty };
                    o[x] = { o[x].r + (d.r - o[x].r) * m, o[x].g + (d.g - o[x].g) * m, o[x].b + (d.b - o[x].b) * m, o[x].a + (d.a - o[x].a) * m };
                }
            }
        }
    }
    // Up to 3 bright tracking lines this frame, each from a random x to the right edge.
    struct TLine { double y, x0, thick; };
    std::vector<TLine> tl;
    for (int i = 0; i < 3 && lines > 0; i++)
        if (hashI(seed + frame * 5381 + i * 7) < lines * 0.45)
            tl.push_back({ hashI(seed + frame * 6151 + i * 13) * h, hashI(seed + frame * 7919 + i * 3) * w * 0.7,
                           std::max(1.0, sy * (1 + 2 * hashI(seed + frame * 3571 + i))) });

    parallelFor(h, (size_t)w * h * 4, [&](int y0, int y1) {
    std::vector<RGBA> row(w);
    std::vector<float> Y(w), U(w), V(w), A(w), Ub(w), Vb(w), Ys(w), Yt(w), Yh(w);

    for (int y = y0; y < y1; y++) {
        RGBA* line = img + (size_t)y * w;
        std::copy(line, line + w, row.begin());
        bool inBox = wob > 0 && y >= boxTop && y < boxTop + boxH;
        // Horizontal displacement of this row: slow wave + random tracking blocks + band.
        double shift = waveB * std::sin((double)y / h * 6.2832 * 3 + t * 2.1);
        // Head switching: the bottom lines tear sideways more toward the edge, and hiss.
        double headAmt = 0;
        if (head > 0 && y >= h - headH) {
            headAmt = head * (y - (h - headH)) / headH;
            shift += headAmt * (30 + 40 * hashI(seed + frame * 211 + y / 2)) * sx;
        }
        int64_t blk = y / blockH;
        if (track > 0 && !inBox && hashI(seed + frame * 7349 + blk * 31) < 0.06 + track * 0.22)
            shift += (hashI(seed + frame * 104723 + blk * 17) - 0.5) * 2 * jitterPx;
        double bandAmt = 0;
        if (band > 0 && !inBox) {  // the box itself stays steady: no sideways jitter
            double dist = std::fabs(y - bandPos);
            if (dist < bandH) {
                bandAmt = band * (1 - dist / bandH);
                shift += (hashI(seed + frame * 92821 + y) - 0.3) * bandAmt * 30 * sx;
            }
        }
        int sh = (int)std::floor(shift);
        float fr = (float)(shift - sh);  // sub-pixel, so smooth waves don't step

        for (int x = 0; x < w; x++) {
            const RGBA& c0 = row[std::clamp(x - sh, 0, w - 1)];
            const RGBA& c1 = row[std::clamp(x - sh - 1, 0, w - 1)];
            RGBA c = fr > 0 ? RGBA{ c0.r + (c1.r - c0.r) * fr, c0.g + (c1.g - c0.g) * fr, c0.b + (c1.b - c0.b) * fr, c0.a + (c1.a - c0.a) * fr } : c0;
            float lum = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
            Y[x] = lum; U[x] = c.b - lum; V[x] = c.r - lum; A[x] = c.a;
        }
        boxRow(U.data(), Ub.data(), w, rb);
        boxRow(V.data(), Vb.data(), w, rb);
        // Soft luma (two box passes ~ Gaussian), then the edge-enhancement halo VHS decks add.
        const float* Yl = Y.data();
        if (rl > 0) { boxRow(Y.data(), Yt.data(), w, rl); boxRow(Yt.data(), Ys.data(), w, rl); Yl = Ys.data(); }
        if (sharp > 0) { boxRow(Yl, Yt.data(), w, rs); boxRow(Yt.data(), Yh.data(), w, rs); }

        double lineAmt = 0, lineX0 = w;
        for (const TLine& L : tl)
            if (std::fabs(y + 0.5 - L.y) < L.thick) { lineAmt = std::max(lineAmt, 1 - std::fabs(y + 0.5 - L.y) / L.thick); lineX0 = std::min(lineX0, L.x0); }

        double dark = ((int)std::floor(y / (slPeriod / 2.0)) % 2 == 1) ? 1 - scan * 0.45 : 1;
        double nAmt = (noise * 70 + bandAmt * 140 + headAmt * 200) / 255;  // JS works in 0..255
        int64_t rowKey = seed + (frame * 131 + y) * 8191;
        int64_t sOff = (int64_t)(hashI(rowKey + 3) * streak);  // streaks don't line up row to row
        for (int x = 0; x < w; x++) {
            int cx = std::clamp(x - cs, 0, w - 1);
            double Yo = Yl[x];
            if (sharp > 0) Yo += (Yl[x] - Yh[x]) * sharp;
            if (ghost > 0) Yo += (Yl[std::max(0, x - gOff)] - Yo) * ghost;
            if (nAmt > 0) Yo += (hashI(rowKey + x) - 0.5) * nAmt;
            if (snow > 0) {  // short horizontal streaks, brightest in the middle
                int64_t seg = (x + sOff) / streak;
                if (hashI(rowKey * 7 + seg * 2654435761LL) < snow * 0.06) {
                    double u = (double)((x + sOff) % streak) / streak;
                    Yo += (0.5 + 0.5 * hashI(rowKey + seg)) * (1 - std::fabs(2 * u - 1)) * (0.4 + snow);
                }
            }
            if (lineAmt > 0 && x >= lineX0)  // a bright, slightly broken tracking line
                Yo += (0.6 + 0.4 * hashI(rowKey * 3 + x / streak)) * lineAmt * (1 - Yo * 0.5);
            double uu = Ub[cx] * sat, vv = Vb[cx] * sat;
            double R0 = Yo + vv, B0 = Yo + uu;
            double G0 = (Yo - 0.299 * R0 - 0.114 * B0) / 0.587;
            if (fade > 0) { R0 = lift + R0 * gain; G0 = lift + G0 * gain; B0 = lift + B0 * gain; }
            if (warm != 0) { R0 *= 1 + warm * 0.06; G0 *= 1 + warm * 0.015; B0 *= 1 - warm * 0.08; }
            line[x] = { (float)std::max(0.0, R0 * dark), (float)std::max(0.0, G0 * dark),
                        (float)std::max(0.0, B0 * dark), A[x] };
        }
    }
    });
}
