// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file cp_style.h
 * @brief Styles and texts set only when they change.
 *
 * LVGL redraws an object on every lv_obj_set_style_...() and
 * lv_label_set_text(), with the value it already has too. A screen that paints
 * its state on a timer sets what follows that state with these, and draws
 * nothing while the state rests.
 */

#include "lvgl.h"

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/// A colour, for the main part: cp_style_color(o, LV_STYLE_TEXT_COLOR, c).
static inline void cp_style_color(lv_obj_t * obj, lv_style_prop_t prop, lv_color_t color)
{
    lv_style_value_t v;
    if (lv_obj_get_local_style_prop(obj, prop, &v, 0) == LV_STYLE_RES_FOUND && lv_color_eq(v.color, color)) return;
    v.color = color;
    lv_obj_set_local_style_prop(obj, prop, v, 0);
}

/// An opacity, a length or a flag: cp_style_num(o, LV_STYLE_BG_OPA, LV_OPA_50).
static inline void cp_style_num(lv_obj_t * obj, lv_style_prop_t prop, int32_t num)
{
    lv_style_value_t v;
    if (lv_obj_get_local_style_prop(obj, prop, &v, 0) == LV_STYLE_RES_FOUND && v.num == num) return;
    v.num = num;
    lv_obj_set_local_style_prop(obj, prop, v, 0);
}

static inline void cp_label_text(lv_obj_t * label, const char * text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

#ifdef __cplusplus
}
#endif
