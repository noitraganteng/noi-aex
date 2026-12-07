// SNPY Chromatic Aberration: splits red / green / blue apart, radially like a lens or along
// an angle. Grows past the layer bounds so fringes on text aren't clipped.
#include "ae_glue.h"
#include <cmath>

enum { P_INPUT = 0, P_MODE, P_AMOUNT, P_ANGLE, P_CENTER, P_SPECTRAL, P_COUNT };

static PF_Err Setup(PF_InData* in_data, PF_OutData* out_data) {
    PF_Err err = PF_Err_NONE;
    PF_ParamDef def;
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Mode", 2, 1, "Radial|Directional", P_MODE);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Amount", -500, 500, -50, 50, 10, 1, PF_ValueDisplayFlag_NONE, 0, P_AMOUNT);
    AEFX_CLR_STRUCT(def);
    PF_ADD_ANGLE("Angle", 0, P_ANGLE);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POINT("Center", 50, 50, 0, P_CENTER);
    AEFX_CLR_STRUCT(def);
    PF_ADD_CHECKBOXX("Spectral", 1, 0, P_SPECTRAL);
    out_data->num_params = P_COUNT;
    return err;
}

static double Pad(ParamReader& pr) { return std::fabs(pr.f(P_AMOUNT)); }

static void Run(ParamReader& pr, RGBA* img, int w, int h, double sx, double sy, double) {
    AberrationParams p;
    p.mode = pr.popup(P_MODE) - 1;
    p.amount = pr.f(P_AMOUNT);
    p.angle = FIX_2_FLOAT(pr.get(P_ANGLE).u.ad.value);
    p.spectral = pr.box(P_SPECTRAL);
    p.scale = (sx + sy) / 2;
    // Point values are layer px at the current resolution; shift them to where the layer sits in the buffer.
    PF_ParamDef c = pr.get(P_CENTER);
    p.cx = FIX_2_FLOAT(c.u.td.x_value) + pr.layer.left;
    p.cy = FIX_2_FLOAT(c.u.td.y_value) + pr.layer.top;
    p.lx0 = pr.layer.left; p.ly0 = pr.layer.top; p.lx1 = pr.layer.right; p.ly1 = pr.layer.bottom;
    if (!pr.err) aberration(img, w, h, p);
}

static const PluginDef kDef = {
    "noi.ChromaticAberration", "Radial or directional RGB split with optional spectral smear.",
    PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_I_EXPAND_BUFFER,
    PF_OutFlag2_SUPPORTS_SMART_RENDER | PF_OutFlag2_FLOAT_COLOR_AWARE | PF_OutFlag2_SUPPORTS_THREADED_RENDERING,
    Setup, Run, Pad,
};

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
                                                     SPBasicSuite*, const char*, const char*) {
    PF_Err result = PF_Err_INVALID_CALLBACK;  // the macro assigns to 'result'
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "noi.ChromaticAberration", "SNPY Aberration",
                                     "noi", AE_RESERVED_INFO, "EffectMain", "");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
                                       PF_ParamDef* params[], PF_LayerDef* output, void* extra) {
    return GlueMain(cmd, in_data, out_data, extra, kDef);
}
