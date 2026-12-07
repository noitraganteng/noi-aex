// SNPY Glow: soft, long-tailed glow built from stacked blur sizes. Grows past the layer
// bounds, works in 32 bpc so HDR highlights bloom.
#include "ae_glue.h"

// Disk IDs: saved projects find each control by these, so they never change. New ones go last.
enum { ID_RADIUS = 1, ID_INTENSITY, ID_THRESHOLD, ID_SOFTNESS, ID_FALLOFF, ID_TINT, ID_TINTAMT, ID_GLOWONLY,
       ID_BLEND, ID_LINEAR, ID_G_BRIGHT, ID_G_BRIGHT_END, ID_G_COLOR, ID_G_COLOR_END, ID_G_ADV, ID_G_ADV_END };

// Indices: the order shown in Effect Controls. Everyday controls on top, the rest in folders.
enum { P_INPUT = 0, P_RADIUS, P_INTENSITY, P_GLOWONLY,
       P_G_BRIGHT, P_THRESHOLD, P_SOFTNESS, P_G_BRIGHT_END,
       P_G_COLOR, P_TINT, P_TINTAMT, P_G_COLOR_END,
       P_G_ADV, P_FALLOFF, P_BLEND, P_LINEAR, P_G_ADV_END, P_COUNT };

static PF_Err Setup(PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
    PF_ADD_FLOAT_SLIDERX("Radius", 1, 4000, 1, 2000, 1000, 0, PF_ValueDisplayFlag_NONE, 0, ID_RADIUS);
    PF_ADD_FLOAT_SLIDERX("Intensity", 0, 100, 0, 10, 1, 2, PF_ValueDisplayFlag_NONE, 0, ID_INTENSITY);
    PF_ADD_CHECKBOXX("Glow Only", 0, 0, ID_GLOWONLY);

    PF_ADD_TOPICX("What Glows", PF_ParamFlag_START_COLLAPSED, ID_G_BRIGHT);
    PF_ADD_FLOAT_SLIDERX("Only Brighter Than", 0, 100, 0, 100, 0, 1, PF_ValueDisplayFlag_PERCENT, 0, ID_THRESHOLD);
    PF_ADD_FLOAT_SLIDERX("Edge Softness", 0, 100, 0, 100, 20, 1, PF_ValueDisplayFlag_PERCENT, 0, ID_SOFTNESS);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_BRIGHT_END);

    PF_ADD_TOPICX("Color", PF_ParamFlag_START_COLLAPSED, ID_G_COLOR);
    AEFX_CLR_STRUCT(def);
    PF_ADD_COLOR("Tint Color", 255, 200, 140, ID_TINT);
    PF_ADD_FLOAT_SLIDERX("Tint Amount", 0, 100, 0, 100, 0, 1, PF_ValueDisplayFlag_PERCENT, 0, ID_TINTAMT);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_COLOR_END);

    PF_ADD_TOPICX("Advanced", PF_ParamFlag_START_COLLAPSED, ID_G_ADV);
    PF_ADD_FLOAT_SLIDERX("Falloff", 0, 100, 0, 100, 25, 1, PF_ValueDisplayFlag_PERCENT, 0, ID_FALLOFF);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Blend Mode", 2, 1, "Screen|Add", ID_BLEND);
    PF_ADD_CHECKBOXX("Linear Light", 1, 0, ID_LINEAR);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_ADV_END);
    out_data->num_params = P_COUNT;
    return err;
}

// Slider values read like Deep Glow 2's Radius / Exposure: fitted so Radius 1000, Intensity 1
// matches its Radius 1000, Exposure 1 (transparent text layer in a 960x720 comp, rms 2.6/255).
static const double kRadiusScale = 1.0, kIntensityScale = 2.35;

static double Radius(ParamReader& pr) { return pr.f(P_RADIUS) * kRadiusScale; }
// The displayed tail reaches ~1.1 x radius; the buffer must go past it or it ends in a box.
static double Pad(ParamReader& pr) { return Radius(pr) * 1.25; }

static void Run(ParamReader& pr, RGBA* img, int w, int h, double sx, double sy, double) {
    GlowParams p;
    p.radius = Radius(pr);
    p.intensity = pr.f(P_INTENSITY) * kIntensityScale;
    p.threshold = pr.f(P_THRESHOLD);
    p.softness = pr.f(P_SOFTNESS);
    p.falloff = pr.f(P_FALLOFF);
    PF_Pixel c = pr.get(P_TINT).u.cd.value;
    p.tint[0] = c.red / 255.0f; p.tint[1] = c.green / 255.0f; p.tint[2] = c.blue / 255.0f;
    p.tintAmount = pr.f(P_TINTAMT);
    p.glowOnly = pr.box(P_GLOWONLY);
    p.screen = pr.popup(P_BLEND) == 1;
    p.linear = pr.box(P_LINEAR);
    p.scale = (sx + sy) / 2;
    if (!pr.err) glow(img, w, h, p);
}

static const PluginDef kDef = {
    "noi.Glow", "Soft long-tail glow from stacked blur sizes.",
    PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_I_EXPAND_BUFFER,
    PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING,
    Setup, Run, Pad,
};

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite*, const char*, const char*) {
    PF_Err result = PF_Err_INVALID_CALLBACK;  // the macro assigns to 'result'
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "noi.Glow", "SNPY Glow", "noi",
                                     AE_RESERVED_INFO, "EffectMain", "");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
                                       PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    return GlueMain(cmd, in_data, out_data, extra, kDef);
}
