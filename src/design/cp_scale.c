// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/design/cp_scale.h"

#include "lvgl.h"

#if !defined(ESP_PLATFORM)   /* the board's scale is a constant, in the header */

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

void cp_image_scale(lv_obj_t * img)
{
    if (s_scale == 1.0f || img == NULL) return;
    const void * src = lv_image_get_src(img);
    if (src == NULL || lv_image_src_get_type(src) != LV_IMAGE_SRC_VARIABLE) return;
    lv_image_header_t h;
    if (lv_image_decoder_get_info(src, &h) != LV_RESULT_OK) return;
    /* Only an image the screen did not size: its own pixels, at the scale. */
    if (lv_obj_get_style_width(img, LV_PART_MAIN) == LV_SIZE_CONTENT &&
        lv_obj_get_style_height(img, LV_PART_MAIN) == LV_SIZE_CONTENT) {
        lv_obj_set_size(img, cp_s((int32_t)h.w), cp_s((int32_t)h.h));
    }
    if (lv_image_get_inner_align(img) == LV_IMAGE_ALIGN_DEFAULT ||
        lv_image_get_inner_align(img) == LV_IMAGE_ALIGN_CENTER)
        lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CONTAIN);
    lv_image_set_antialias(img, false);   /* pixel art stays square pixels */
}

#endif

lv_point_t cp_touch_in(const lv_obj_t * obj)
{
    lv_point_t p = {0, 0};
    lv_indev_t * indev = lv_indev_active();
    if (!indev) return p;
    lv_indev_get_point(indev, &p);
    lv_area_t a = {0, 0, 0, 0};
    if (obj) lv_obj_get_coords(obj, &a);
    p.x = cp_unscale(p.x - a.x1);
    p.y = cp_unscale(p.y - a.y1);
    return p;
}
