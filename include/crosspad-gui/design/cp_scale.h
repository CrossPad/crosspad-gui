// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file cp_scale.h
 * @brief The UI scale: how many display pixels one design pixel is.
 *
 * Screens are designed in pixels of the CrossPad's 320x240 panel. A display
 * with more pixels (the PC simulator on a 1920x1080 monitor) sets a scale
 * above 1 and the platform draws the Montserrat fonts at that many times their
 * size; a screen passes every length through CP_S() so its geometry follows.
 * On the board (ESP_PLATFORM) the scale is the constant 1: CP_S() returns what
 * it is given and compiles to nothing, and the compiler leaves out whatever a
 * screen draws only above scale 1.
 */

#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif


#if defined(ESP_PLATFORM)

static inline float   cp_ui_scale(void) { return 1.0f; }
static inline int32_t cp_s(int32_t v) { return v; }
static inline int32_t cp_unscale(int32_t v) { return v; }
static inline void    cp_image_scale(lv_obj_t * img) { (void)img; }

#else

/// Display pixels per design pixel; 1 unless the platform set another.
float cp_ui_scale(void);

/// Set by the platform before it builds a screen (and again, then rebuilding
/// the screens, when its display changes size).
void cp_set_ui_scale(float scale);

/// A design length in display pixels. LV_PCT(), LV_SIZE_CONTENT and the other
/// special coordinates, LV_RADIUS_CIRCLE and anything as large pass through
/// unchanged.
int32_t cp_s(int32_t v);

/// A display length in design pixels (an area's size, to lay out by).
int32_t cp_unscale(int32_t v);

/// After lv_image_set_src(): an image the screen left at its own size drawn
/// at the UI scale, pixel for pixel. Does nothing at scale 1.
void cp_image_scale(lv_obj_t * img);

#endif

/// The touch being handled (lv_indev_active()), in design pixels from the top
/// left of @p obj, of the display when NULL: what a screen compares with the
/// lengths it lays out by. {0, 0} without a touch.
lv_point_t cp_touch_in(const lv_obj_t * obj);

#ifdef __cplusplus
}
#endif

#define CP_S(v) cp_s(v)

/// The width of a span from design x to x + w, in display pixels, so spans
/// laid side by side meet without a gap or an overlap after rounding.
#define CP_SW(x, w) (cp_s((x) + (w)) - cp_s(x))
