// SNPY Grade: one-stop colour grade. Exposure, white balance, lift/gamma/gain, contrast,
// saturation/vibrance, vignette and film grain. Mid-grey (128) wheel colours are neutral.
#include "ae_glue.h"

enum {
    P_INPUT = 0, P_EXPOSURE, P_TEMP, P_TINT,
    P_LIFTCOL, P_LIFT, P_GAMMACOL, P_GAMMA, P_GAINCOL, P_GAIN,
    P_CONTRAST, P_PIVOT, P_SAT, P_VIB,
    P_VIG, P_VIGSIZE, P_VIGSOFT, P_GRAIN, P_GRAINSIZE, P_SEED, P_COUNT
};

static PF_Err Setup(PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
#define SLIDER(name, lo, hi, slo, shi, dflt, prec, disp, id) \
    AEFX_CLR_STRUCT(def); PF_ADD_FLOAT_SLIDERX(name, lo, hi, slo, shi, dflt, prec, disp, 0, id)
#define WHEEL(name, id) AEFX_CLR_STRUCT(def); PF_ADD_COLOR(name, 128, 128, 128, id)
    SLIDER("Exposure", -10, 10, -5, 5, 0, 2, PF_ValueDisplayFlag_NONE, P_EXPOSURE);
    SLIDER("Temperature", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_NONE, P_TEMP);
    SLIDER("Tint", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_NONE, P_TINT);
    WHEEL("Shadows Color", P_LIFTCOL);
    SLIDER("Shadows (Lift)", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_NONE, P_LIFT);
    WHEEL("Midtones Color", P_GAMMACOL);
    SLIDER("Midtones (Gamma)", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_NONE, P_GAMMA);
    WHEEL("Highlights Color", P_GAINCOL);
    SLIDER("Highlights (Gain)", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_NONE, P_GAIN);
    SLIDER("Contrast", 0, 400, 0, 200, 100, 1, PF_ValueDisplayFlag_PERCENT, P_CONTRAST);
    SLIDER("Contrast Pivot", 1, 99, 1, 99, 50, 1, PF_ValueDisplayFlag_PERCENT, P_PIVOT);
    SLIDER("Saturation", 0, 400, 0, 200, 100, 1, PF_ValueDisplayFlag_PERCENT, P_SAT);
    SLIDER("Vibrance", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_PERCENT, P_VIB);
    SLIDER("Vignette", -100, 100, -100, 100, 0, 1, PF_ValueDisplayFlag_PERCENT, P_VIG);
    SLIDER("Vignette Size", 0, 100, 0, 100, 50, 1, PF_ValueDisplayFlag_PERCENT, P_VIGSIZE);
    SLIDER("Vignette Softness", 0, 100, 0, 100, 50, 1, PF_ValueDisplayFlag_PERCENT, P_VIGSOFT);
    SLIDER("Grain", 0, 100, 0, 100, 0, 1, PF_ValueDisplayFlag_PERCENT, P_GRAIN);
    SLIDER("Grain Size", 0.25, 20, 0.25, 6, 1.5, 2, PF_ValueDisplayFlag_NONE, P_GRAINSIZE);
    AEFX_CLR_STRUCT(def);
    PF_ADD_SLIDER("Grain Seed", 0, 100000, 0, 1000, 0, P_SEED);
#undef SLIDER
#undef WHEEL
    out_data->num_params = P_COUNT;
    return err;
}

// 8-bit colour param -> 0..1 with 128 landing exactly on the neutral 0.5.
static void wheel(ParamReader& pr, int id, float out[3]) {
    PF_Pixel c = pr.get(id).u.cd.value;
    out[0] = (c.red - 128) / 255.0f + 0.5f;
    out[1] = (c.green - 128) / 255.0f + 0.5f;
    out[2] = (c.blue - 128) / 255.0f + 0.5f;
}

static void Run(ParamReader& pr, RGBA* img, int w, int h, double sx, double sy, double t) {
    GradeParams p;
    p.exposure = pr.f(P_EXPOSURE);
    p.temperature = pr.f(P_TEMP);
    p.tint = pr.f(P_TINT);
    wheel(pr, P_LIFTCOL, p.liftColor);
    p.lift = pr.f(P_LIFT);
    wheel(pr, P_GAMMACOL, p.gammaColor);
    p.gamma = pr.f(P_GAMMA);
    wheel(pr, P_GAINCOL, p.gainColor);
    p.gain = pr.f(P_GAIN);
    p.contrast = pr.f(P_CONTRAST);
    p.pivot = pr.f(P_PIVOT);
    p.saturation = pr.f(P_SAT);
    p.vibrance = pr.f(P_VIB);
    p.vignette = pr.f(P_VIG);
    p.vigSize = pr.f(P_VIGSIZE);
    p.vigSoftness = pr.f(P_VIGSOFT);
    p.grain = pr.f(P_GRAIN);
    p.grainSize = pr.f(P_GRAINSIZE);
    p.seed = pr.slider(P_SEED);
    p.time = t;
    p.scale = (sx + sy) / 2;
    if (!pr.err) grade(img, w, h, p);
}

static const PluginDef kDef = {
    "noi.Grade", "Exposure, white balance, lift/gamma/gain, contrast, saturation, vignette, grain.",
    // shortcut: NON_PARAM_VARY (grain moves per frame) stops AE caching frames even with Grain 0;
    // switch to PF_Cmd_QUERY_DYNAMIC_FLAGS if grading playback feels slow.
    PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_NON_PARAM_VARY,
    PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING,
    Setup, Run,
};

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite*, const char*, const char*) {
    PF_Err result = PF_Err_INVALID_CALLBACK;  // the macro assigns to 'result'
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "noi.Grade", "SNPY Grade", "noi",
                                     AE_RESERVED_INFO, "EffectMain", "");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
                                       PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    return GlueMain(cmd, in_data, out_data, extra, kDef);
}
