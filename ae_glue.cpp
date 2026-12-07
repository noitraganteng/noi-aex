#include "ae_glue.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <new>
#include <type_traits>
#include <vector>

template <class P> static constexpr float chanMax() {
    if constexpr (std::is_same_v<P, PF_Pixel>) return 255.0f;
    else if constexpr (std::is_same_v<P, PF_Pixel16>) return (float)PF_MAX_CHAN16;  // 32768
    else return 1.0f;
}

// Fills the whole stride x rows buffer: w x h input pixels at (ox, oy), transparent elsewhere.
template <class P> static void load(const PF_EffectWorld* wd, RGBA* img, int w, int h, int stride, int rows, int ox, int oy) {
    const float k = 1.0f / chanMax<P>();
    parallelFor(rows, (size_t)stride * rows, [&](int y0, int y1) {
        for (int yy = y0; yy < y1; yy++) {
            RGBA* line = img + (size_t)yy * stride;
            int y = yy - oy;
            if (y < 0 || y >= h) { std::fill(line, line + stride, RGBA{ 0, 0, 0, 0 }); continue; }
            std::fill(line, line + ox, RGBA{ 0, 0, 0, 0 });
            std::fill(line + ox + w, line + stride, RGBA{ 0, 0, 0, 0 });
            const P* row = (const P*)((const char*)wd->data + (size_t)y * wd->rowbytes);
            RGBA* dst = line + ox;
            for (int x = 0; x < w; x++)
                dst[x] = { row[x].red * k, row[x].green * k, row[x].blue * k, row[x].alpha * k };
        }
    });
}

// Writes w x h output pixels from img (row stride `stride`) starting at (sx, sy).
template <class P> static void store(PF_EffectWorld* wd, const RGBA* img, int w, int h, int stride, int sx, int sy) {
    parallelFor(h, (size_t)w * h, [&](int y0, int y1) {
    for (int y = y0; y < y1; y++) {
        P* row = (P*)((char*)wd->data + (size_t)y * wd->rowbytes);
        for (int x = 0; x < w; x++) {
            const RGBA& c = img[(size_t)(y + sy) * stride + sx + x];
            if constexpr (std::is_same_v<P, PF_PixelFloat>) {
                row[x].red = c.r; row[x].green = c.g; row[x].blue = c.b; row[x].alpha = c.a;
            } else {
                using C = decltype(row[x].red);
                auto q = [](float v) { return (C)(std::clamp(v, 0.0f, 1.0f) * chanMax<P>() + 0.5f); };
                row[x].red = q(c.r); row[x].green = q(c.g); row[x].blue = q(c.b); row[x].alpha = q(c.a);
            }
        }
    }
    });
}

static double ratio(const PF_RationalScale& s) { return s.den ? (double)s.num / s.den : 1.0; }

// Layer-space rects PreRender hands to SmartRender: input pixels, work buffer, output pixels.
struct Rects { PF_LRect in, buf, out; };

static PF_Err PreRender(PF_InData* in_data, PF_PreRenderExtra* extra, const PluginDef& def) {
    PF_Err err = PF_Err_NONE;
    PF_RenderRequest req = extra->input->output_request;
    // Both effects work on whole rows/columns, so ask for the whole layer instead of a tile.
    // shortcut: pixels an upstream effect grows outside the layer bounds are cropped; use max_result_rect if that matters.
    req.rect.left = 0;
    req.rect.top = 0;
    req.rect.right = (A_long)std::ceil(in_data->width * ratio(in_data->downsample_x));
    req.rect.bottom = (A_long)std::ceil(in_data->height * ratio(in_data->downsample_y));
    req.preserve_rgb_of_zero_alpha = 1;

    PF_CheckoutResult in_result;
    ERR(extra->cb->checkout_layer(in_data->effect_ref, 0, 0, &req, in_data->current_time,
                                  in_data->time_step, in_data->time_scale, &in_result));
    A_long px = 0, py = 0;
    if (!err && def.pad) {
        ParamReader pr{ in_data };
        double pad = std::max(0.0, def.pad(pr));
        err = pr.err;
        px = (A_long)std::ceil(pad * ratio(in_data->downsample_x));
        py = (A_long)std::ceil(pad * ratio(in_data->downsample_y));
    }
    if (!err) {
        // The effect runs on the whole input grown by the pad (buf), but AE only accepts a result
        // inside what it asked for, so the output is buf clipped to the request.
        Rects* rd = new Rects;
        rd->in = in_result.result_rect;
        PF_LRect grown = rd->in;
        grown.left -= px; grown.right += px; grown.top -= py; grown.bottom += py;
        const PF_LRect& q = extra->input->output_request.rect;
        rd->out = { std::max(grown.left, q.left), std::max(grown.top, q.top),
                    std::min(grown.right, q.right), std::min(grown.bottom, q.bottom) };
        if (rd->out.right <= rd->out.left || rd->out.bottom <= rd->out.top) rd->out = { 0, 0, 0, 0 };
        // Only the layer and the requested output: a full-frame layer with a big pad would
        // otherwise be processed many times its size for pixels AE never shows.
        rd->buf = rd->in;
        if (rd->out.right > rd->out.left)
            rd->buf = { std::min(rd->in.left, rd->out.left), std::min(rd->in.top, rd->out.top),
                        std::max(rd->in.right, rd->out.right), std::max(rd->in.bottom, rd->out.bottom) };

        PF_LRect m = in_result.max_result_rect;
        m.left -= px; m.right += px; m.top -= py; m.bottom += py;
        extra->output->result_rect = rd->out;
        extra->output->max_result_rect = m;
        extra->output->pre_render_data = rd;
        extra->output->delete_pre_render_data_func = [](void* p) { delete (Rects*)p; };
    }
    return err;
}

static PF_Err SmartRender(PF_InData* in_data, PF_SmartRenderExtra* extra, const PluginDef& def) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    PF_EffectWorld *input = nullptr, *output = nullptr;
    ERR(extra->cb->checkout_layer_pixels(in_data->effect_ref, 0, &input));
    ERR(extra->cb->checkout_output(in_data->effect_ref, &output));

    if (!err && input && output) {
        PF_PixelFormat fmt = PF_PixelFormat_INVALID;
        PF_WorldSuite2* ws = nullptr;
        if (in_data->pica_basicP->AcquireSuite(kPFWorldSuite, kPFWorldSuiteVersion2, (const void**)&ws) || !ws) {
            err = PF_Err_BAD_CALLBACK_PARAM;
        } else {
            err = ws->PF_GetPixelFormat(output, &fmt);
            in_data->pica_basicP->ReleaseSuite(kPFWorldSuite, kPFWorldSuiteVersion2);
        }

        const Rects* rd = (const Rects*)extra->input->pre_render_data;
        if (!err && !rd) err = PF_Err_BAD_CALLBACK_PARAM;
        int w = 0, h = 0, iw = 0, ih = 0, ox = 0, oy = 0, sx = 0, sy = 0, ow = 0, oh = 0;
        if (!err) {
            w = rd->buf.right - rd->buf.left; h = rd->buf.bottom - rd->buf.top;
            ox = rd->in.left - rd->buf.left; oy = rd->in.top - rd->buf.top;          // input inside buf
            iw = std::min<int>(input->width, w - ox); ih = std::min<int>(input->height, h - oy);
            sx = rd->out.left - rd->buf.left; sy = rd->out.top - rd->buf.top;        // output inside buf
            ow = std::min<int>(output->width, w - sx); oh = std::min<int>(output->height, h - sy);
        }
        if (!err && w > 0 && h > 0 && ow > 0 && oh > 0) {
            std::unique_ptr<RGBA[]> img(new RGBA[(size_t)w * h]);  // uninitialized: load() fills every pixel
            switch (fmt) {
            case PF_PixelFormat_ARGB32:  load<PF_Pixel>(input, img.get(), iw, ih, w, h, ox, oy); break;
            case PF_PixelFormat_ARGB64:  load<PF_Pixel16>(input, img.get(), iw, ih, w, h, ox, oy); break;
            case PF_PixelFormat_ARGB128: load<PF_PixelFloat>(input, img.get(), iw, ih, w, h, ox, oy); break;
            default: err = PF_Err_BAD_CALLBACK_PARAM;
            }
            if (!err) {
                ParamReader pr{ in_data };
                pr.layer = { ox, oy, ox + iw, oy + ih };
                def.run(pr, img.get(), w, h, ratio(in_data->downsample_x), ratio(in_data->downsample_y),
                        (double)in_data->current_time / (in_data->time_scale ? in_data->time_scale : 1));
                err = pr.err;
            }
            if (!err) {
                switch (fmt) {
                case PF_PixelFormat_ARGB32:  store<PF_Pixel>(output, img.get(), ow, oh, w, sx, sy); break;
                case PF_PixelFormat_ARGB64:  store<PF_Pixel16>(output, img.get(), ow, oh, w, sx, sy); break;
                default:                     store<PF_PixelFloat>(output, img.get(), ow, oh, w, sx, sy); break;
                }
            }
        }
    }
    ERR2(extra->cb->checkin_layer_pixels(in_data->effect_ref, 0));
    return err;
}

PF_Err GlueMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, void* extra, const PluginDef& def) {
    try {
        switch (cmd) {
        case PF_Cmd_ABOUT:
            snprintf(out_data->return_msg, sizeof(out_data->return_msg), "%s v1.0\r%s", def.name, def.about);
            return PF_Err_NONE;
        case PF_Cmd_GLOBAL_SETUP:
            out_data->my_version = FX_VERSION;
            out_data->out_flags = def.outFlags;
            out_data->out_flags2 = def.outFlags2;
            return PF_Err_NONE;
        case PF_Cmd_PARAMS_SETUP:
            return def.setup(in_data, out_data);
        case PF_Cmd_SMART_PRE_RENDER:
            return PreRender(in_data, (PF_PreRenderExtra*)extra, def);
        case PF_Cmd_SMART_RENDER:
            return SmartRender(in_data, (PF_SmartRenderExtra*)extra, def);
        default:
            return PF_Err_NONE;
        }
    } catch (const std::bad_alloc&) {
        return PF_Err_OUT_OF_MEMORY;
    } catch (...) {
        return PF_Err_INTERNAL_STRUCT_DAMAGED;
    }
}
