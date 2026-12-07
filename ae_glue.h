// After Effects SmartFX plumbing shared by both effects: reads the layer into straight RGBA
// floats, runs a core from fx_core.h, writes it back. Handles 8, 16 and 32 bpc.
#pragma once
#include "AEConfig.h"
#include "entry.h"
#include "SPBasic.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_EffectCBSuites.h"
#include "AE_EffectPixelFormat.h"
#include "AE_Macros.h"
#include "Param_Utils.h"
#include "fx_core.h"

// Must match AE_Effect_Version in the PiPL files (524289 = 1.0.0 develop build 1).
#define FX_VERSION PF_VERSION(1, 0, 0, PF_Stage_DEVELOP, 1)

// Reads parameter values at the current time (SmartRender gets no params[] array).
struct ParamReader {
    PF_InData* in;
    PF_Err err = PF_Err_NONE;
    struct { int left, top, right, bottom; } layer = {};  // layer pixels inside run()'s buffer

    PF_ParamDef get(int idx) {
        PF_ParamDef p;
        AEFX_CLR_STRUCT(p);
        if (!err) err = in->inter.checkout_param(in->effect_ref, idx, in->current_time, in->time_step, in->time_scale, &p);
        if (!err) err = in->inter.checkin_param(in->effect_ref, &p);  // scalar values stay valid in the copy
        return p;
    }
    double f(int idx) { return get(idx).u.fs_d.value; }
    int popup(int idx) { return get(idx).u.pd.value; }   // 1-based
    bool box(int idx) { return get(idx).u.bd.value != 0; }
    int slider(int idx) { return get(idx).u.sd.value; }
};

struct PluginDef {
    const char* name;
    const char* about;
    A_long outFlags, outFlags2;   // must match the PiPL global out flags
    PF_Err (*setup)(PF_InData*, PF_OutData*);
    // sx, sy: downsample factor (1 at full res); t: seconds.
    void (*run)(ParamReader&, RGBA* img, int w, int h, double sx, double sy, double t);
    // Optional: full-res px to grow the output on every side (needs PF_OutFlag_I_EXPAND_BUFFER).
    // run() then gets a buffer covering the layer and the requested output, transparent outside
    // the layer (ParamReader::layer). It may end at the layer edge, so blurs pad internally.
    double (*pad)(ParamReader&) = nullptr;
};

PF_Err GlueMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, void* extra, const PluginDef& def);
