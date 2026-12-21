// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/design/cp_scale.h"

#include "lvgl.h"

static float s_scale = 1.0f;

float cp_ui_scale(void) { return s_scale; }

void cp_set_ui_scale(float scale) { s_scale = scale > 0.0f ? scale : 1.0f; }

int32_t cp_s(int32_t v)
{
    if (s_scale == 1.0f || LV_COORD_IS_SPEC(v) || v >= LV_RADIUS_CIRCLE || v <= -LV_RADIUS_CIRCLE) return v;
    const float f = (float)v * s_scale;
    return (int32_t)(f < 0 ? f - 0.5f : f + 0.5f);
}

int32_t cp_unscale(int32_t v)
{
    if (s_scale == 1.0f || LV_COORD_IS_SPEC(v) || v >= LV_RADIUS_CIRCLE || v <= -LV_RADIUS_CIRCLE) return v;
    const float f = (float)v / s_scale;
    return (int32_t)(f < 0 ? f - 0.5f : f + 0.5f);
}
