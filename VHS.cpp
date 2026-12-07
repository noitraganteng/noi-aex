// SNPY VHS: analog tape look. Colour bleed and shift, tracking jitter, a rolling noisy
// tracking band, tape noise, scanlines and washed-out colour. Animates on its own over time.
// The controls sit in folders.
#include "ae_glue.h"

// Disk IDs: saved projects find each control by these, so they never change. New ones go last.
enum { ID_SHIFT = 1, ID_BLEED, ID_SAT, ID_NOISE, ID_SCAN, ID_TRACK, ID_BAND, ID_BANDSPEED, ID_WAVE, ID_SEED,
       ID_SOFT, ID_SHARP, ID_GHOST, ID_FADE, ID_WARM, ID_HEAD, ID_LINES, ID_SNOW, ID_WOBBLE,
       ID_LOOK /* removed, reserved */, ID_G_PIC, ID_G_PIC_END, ID_G_COL, ID_G_COL_END, ID_G_DIST, ID_G_DIST_END, ID_G_NOISE, ID_G_NOISE_END };

// Indices: the order shown in Effect Controls (and in params[]).
enum { P_INPUT = 0,
       P_G_PIC, P_SOFT, P_SHARP, P_GHOST, P_FADE, P_WARM, P_SAT, P_G_PIC_END,
       P_G_COL, P_SHIFT, P_BLEED, P_G_COL_END,
       P_G_DIST, P_WOBBLE, P_TRACK, P_HEAD, P_BAND, P_BANDSPEED, P_G_DIST_END,
       P_G_NOISE, P_NOISE, P_SNOW, P_LINES, P_SCAN, P_G_NOISE_END,
       P_SEED, P_COUNT };

// Defaults, in this control order.
static const int kDefParams[] = { P_SOFT, P_SHARP, P_GHOST, P_FADE, P_WARM, P_SAT, P_SHIFT, P_BLEED, P_WOBBLE, P_TRACK,
                                  P_HEAD, P_BAND, P_BANDSPEED, P_NOISE, P_SNOW, P_LINES, P_SCAN };
//                                  soft sharp ghost fade warm  sat shift bleed wobble track head band speed noise snow lines scan
static const double kDefaults[] = {    3,   25,    0,   0,   0, 100,   17,   30,    20,    0,   0,   0,   82,    0,   0,    0,   0 };
static double dv(int param) {
    for (int i = 0; i < 17; i++) if (kDefParams[i] == param) return kDefaults[i];
    return 0;
}

static PF_Err Setup(PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
    const PF_ParamFlags S = 0;

    PF_ADD_TOPICX("Picture", 0, ID_G_PIC);
    PF_ADD_FLOAT_SLIDERX("Blur", 0, 50, 0, 20, dv(P_SOFT), 1, PF_ValueDisplayFlag_NONE, S, ID_SOFT);
    PF_ADD_FLOAT_SLIDERX("Edge Halo", 0, 200, 0, 200, dv(P_SHARP), 1, PF_ValueDisplayFlag_PERCENT, S, ID_SHARP);
    PF_ADD_FLOAT_SLIDERX("Ghosting", 0, 100, 0, 100, dv(P_GHOST), 1, PF_ValueDisplayFlag_PERCENT, S, ID_GHOST);
    PF_ADD_FLOAT_SLIDERX("Faded Blacks", 0, 100, 0, 100, dv(P_FADE), 1, PF_ValueDisplayFlag_PERCENT, S, ID_FADE);
    PF_ADD_FLOAT_SLIDERX("Warmth", -100, 100, -100, 100, dv(P_WARM), 1, PF_ValueDisplayFlag_PERCENT, S, ID_WARM);
    PF_ADD_FLOAT_SLIDERX("Saturation", 0, 200, 0, 200, dv(P_SAT), 1, PF_ValueDisplayFlag_PERCENT, S, ID_SAT);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_PIC_END);

    PF_ADD_TOPICX("Color Smear", PF_ParamFlag_START_COLLAPSED, ID_G_COL);
    PF_ADD_FLOAT_SLIDERX("Color Offset", -200, 200, -30, 30, dv(P_SHIFT), 1, PF_ValueDisplayFlag_NONE, S, ID_SHIFT);
    PF_ADD_FLOAT_SLIDERX("Color Blur", 0, 200, 0, 40, dv(P_BLEED), 1, PF_ValueDisplayFlag_NONE, S, ID_BLEED);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_COL_END);

    PF_ADD_TOPICX("Distortion", PF_ParamFlag_START_COLLAPSED, ID_G_DIST);
    PF_ADD_FLOAT_SLIDERX("Wavy Band", 0, 100, 0, 100, dv(P_WOBBLE), 1, PF_ValueDisplayFlag_PERCENT, S, ID_WOBBLE);
    PF_ADD_FLOAT_SLIDERX("Line Jitter", 0, 100, 0, 100, dv(P_TRACK), 1, PF_ValueDisplayFlag_PERCENT, S, ID_TRACK);
    PF_ADD_FLOAT_SLIDERX("Bottom Tear", 0, 100, 0, 100, dv(P_HEAD), 1, PF_ValueDisplayFlag_PERCENT, S, ID_HEAD);
    PF_ADD_FLOAT_SLIDERX("Noisy Band", 0, 100, 0, 100, dv(P_BAND), 1, PF_ValueDisplayFlag_PERCENT, S, ID_BAND);
    PF_ADD_FLOAT_SLIDERX("Band Speed", -100, 100, -100, 100, dv(P_BANDSPEED), 1, PF_ValueDisplayFlag_PERCENT, S, ID_BANDSPEED);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_DIST_END);

    PF_ADD_TOPICX("Noise & Lines", PF_ParamFlag_START_COLLAPSED, ID_G_NOISE);
    PF_ADD_FLOAT_SLIDERX("Grain", 0, 100, 0, 100, dv(P_NOISE), 1, PF_ValueDisplayFlag_PERCENT, S, ID_NOISE);
    PF_ADD_FLOAT_SLIDERX("Static Snow", 0, 100, 0, 100, dv(P_SNOW), 1, PF_ValueDisplayFlag_PERCENT, S, ID_SNOW);
    PF_ADD_FLOAT_SLIDERX("White Lines", 0, 100, 0, 100, dv(P_LINES), 1, PF_ValueDisplayFlag_PERCENT, S, ID_LINES);
    PF_ADD_FLOAT_SLIDERX("Scanlines", 0, 100, 0, 100, dv(P_SCAN), 1, PF_ValueDisplayFlag_PERCENT, S, ID_SCAN);
    AEFX_CLR_STRUCT(def);
    PF_END_TOPIC(ID_G_NOISE_END);

    AEFX_CLR_STRUCT(def);
    PF_ADD_SLIDER("Random Seed", 0, 100000, 0, 1000, 0, ID_SEED);
    out_data->num_params = P_COUNT;
    return err;
}

static void Run(ParamReader& pr, RGBA* img, int w, int h, double sx, double sy, double t) {
    VhsParams p;
    p.colorShift = pr.f(P_SHIFT);
    p.colorBleed = pr.f(P_BLEED);
    p.saturation = pr.f(P_SAT);
    p.noise = pr.f(P_NOISE);
    p.scanlines = pr.f(P_SCAN);
    p.tracking = pr.f(P_TRACK);
    p.band = pr.f(P_BAND);
    p.bandSpeed = pr.f(P_BANDSPEED);
    p.wave = 0;  // Sway control removed; ID_WAVE stays reserved
    p.seed = pr.slider(P_SEED);
    p.softness = pr.f(P_SOFT);
    p.sharpen = pr.f(P_SHARP);
    p.ghost = pr.f(P_GHOST);
    p.fade = pr.f(P_FADE);
    p.warmth = pr.f(P_WARM);
    p.headSwitch = pr.f(P_HEAD);
    p.trackLines = pr.f(P_LINES);
    p.snow = pr.f(P_SNOW);
    p.wobble = pr.f(P_WOBBLE);
    p.time = t;
    p.scaleX = sx;
    p.scaleY = sy;
    if (!pr.err) vhs(img, w, h, p);
}

static const PluginDef kDef = {
    "noi.VHS", "Analog tape look.",
    PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_NON_PARAM_VARY,  // noise and band move with time
    PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING,
    Setup, Run,
};

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite*, const char*, const char*) {
    PF_Err result = PF_Err_INVALID_CALLBACK;  // the macro assigns to 'result'
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "noi.VHS", "SNPY VHS", "noi",
                                   AE_RESERVED_INFO, "EffectMain", "");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
                                       PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    return GlueMain(cmd, in_data, out_data, extra, kDef);
}
