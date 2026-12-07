// SNPY Pixel Sort: runs of pixels inside a brightness / hue / saturation band are sorted
// along one direction into glitchy streaks.
#include "ae_glue.h"

enum { P_INPUT = 0, P_DIR, P_SORTBY, P_LOW, P_HIGH, P_MAXLEN, P_RAND, P_INVERT, P_SEED, P_COUNT };

static PF_Err Setup(PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Direction", 4, 3, "Right|Left|Down|Up", P_DIR);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Sort By", 3, 1, "Brightness|Hue|Saturation", P_SORTBY);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Low Threshold", 0, 100, 0, 100, 25, 1, PF_ValueDisplayFlag_PERCENT, 0, P_LOW);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("High Threshold", 0, 100, 0, 100, 90, 1, PF_ValueDisplayFlag_PERCENT, 0, P_HIGH);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Max Length", 0, 10000, 0, 2000, 300, 0, PF_ValueDisplayFlag_NONE, 0, P_MAXLEN);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Length Randomness", 0, 100, 0, 100, 50, 1, PF_ValueDisplayFlag_PERCENT, 0, P_RAND);
    AEFX_CLR_STRUCT(def);
    PF_ADD_CHECKBOXX("Invert Mask", 0, 0, P_INVERT);
    AEFX_CLR_STRUCT(def);
    PF_ADD_SLIDER("Seed", 0, 100000, 0, 1000, 0, P_SEED);
    out_data->num_params = P_COUNT;
    return err;
}

static void Run(ParamReader& pr, RGBA* img, int w, int h, double sx, double sy, double) {
    SortParams p;
    p.direction = pr.popup(P_DIR) - 1;
    p.sortBy = pr.popup(P_SORTBY) - 1;
    p.low = pr.f(P_LOW);
    p.high = pr.f(P_HIGH);
    p.maxLength = pr.f(P_MAXLEN);
    p.randomness = pr.f(P_RAND);
    p.invert = pr.box(P_INVERT);
    p.seed = pr.slider(P_SEED);
    p.scaleX = sx;
    p.scaleY = sy;
    if (!pr.err) pixelSort(img, w, h, p);
}

static const PluginDef kDef = {
    "noi.PixelSort", "Sorts pixel runs inside a brightness, hue or saturation band.",
    PF_OutFlag_DEEP_COLOR_AWARE,
    PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING,
    Setup, Run,
};

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite*, const char*, const char*) {
    PF_Err result = PF_Err_INVALID_CALLBACK;  // the macro assigns to 'result'
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "noi.PixelSort", "SNPY PixelSort", "noi",
                                   AE_RESERVED_INFO, "EffectMain", "");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
                                       PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    return GlueMain(cmd, in_data, out_data, extra, kDef);
}
