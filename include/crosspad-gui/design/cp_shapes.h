// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file cp_shapes.h
 * @brief Small drawn glyphs: the ones a UI scale above 1 would turn into
 * staircases, and the mains badge of the battery indicators.
 *
 * At scale 1 a screen builds its glyphs from 1 px boxes, which is the design.
 * Above it the same boxes are steps the display can do without, so the shape
 * is drawn with anti-aliased triangles instead.
 */

#include "lvgl.h"

/// A point in design pixels from the object's top left.
typedef struct {
    float x, y;
} cp_point_t;

/**
 * A @p w x @p h design px object which draws @p count triangles (three points
 * each) in its bg_color, at the opacity its parents give it; its own bg_opa
 * stays 0. @p points is kept, not copied. Triangles of one shape overlap
 * rather than share an edge, which anti-aliasing would leave visible.
 */
lv_obj_t * cp_triangles_create(lv_obj_t * parent, int32_t w, int32_t h,
                               const cp_point_t * points, uint32_t count);

/**
 * The battery of a unit which has none: the outline and its nub, 20 x 11
 * design px, with "AC" inside.
 */
lv_obj_t * cp_ac_battery_create(lv_obj_t * parent, lv_color_t color);
