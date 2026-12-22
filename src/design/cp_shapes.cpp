// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/design/cp_shapes.h"

#include "crosspad-gui/design/cp_design.h"
#include "crosspad-gui/design/cp_scale.h"

namespace {

struct Shape {
    const cp_point_t * points;
    uint32_t count;
};

void shape_cb(lv_event_t * e)
{
    lv_obj_t * o = lv_event_get_current_target_obj(e);
    const Shape * s = static_cast<const Shape *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        delete s;
        return;
    }
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const float k = cp_ui_scale();

    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.color = lv_obj_get_style_bg_color(o, LV_PART_MAIN);
    dsc.opa = lv_obj_get_style_opa_recursive(o, LV_PART_MAIN);
    for (uint32_t t = 0; t < s->count; t++) {
        for (int i = 0; i < 3; i++) {
            const cp_point_t & p = s->points[t * 3 + i];
            dsc.p[i].x = a.x1 + (lv_value_precise_t)(p.x * k);
            dsc.p[i].y = a.y1 + (lv_value_precise_t)(p.y * k);
        }
        lv_draw_triangle(lv_event_get_layer(e), &dsc);
    }
}

lv_obj_t * plain(lv_obj_t * parent, int32_t x, int32_t y, int32_t w, int32_t h)
{
    lv_obj_t * o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(x), CP_S(y));
    lv_obj_set_size(o, CP_SW(x, w), CP_SW(y, h));
    lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    return o;
}

} // namespace

lv_obj_t * cp_triangles_create(lv_obj_t * parent, int32_t w, int32_t h,
                               const cp_point_t * points, uint32_t count)
{
    lv_obj_t * o = plain(parent, 0, 0, w, h);
    Shape * s = new Shape{points, count};
    lv_obj_add_event_cb(o, shape_cb, LV_EVENT_DRAW_MAIN, s);
    lv_obj_add_event_cb(o, shape_cb, LV_EVENT_DELETE, s);
    return o;
}

lv_obj_t * cp_ac_battery_create(lv_obj_t * parent, lv_color_t color)
{
    lv_obj_t * o = plain(parent, 0, 0, 20, 11);

    lv_obj_t * body = plain(o, 0, 0, 18, 11);
    lv_obj_set_style_border_width(body, CP_S(1), 0);
    lv_obj_set_style_border_color(body, color, 0);
    lv_obj_set_style_radius(body, CP_S(2), 0);

    lv_obj_t * nub = plain(o, 18, 3, 2, 5);
    lv_obj_set_style_bg_color(nub, color, 0);
    lv_obj_set_style_bg_opa(nub, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(nub, CP_S(1), 0);

    /* The pixel face's capitals are 7 px: 1 px clear of the outline above and
     * below. Placed over the outline rather than inside its content area, so
     * the offsets are from the whole 18 x 11. */
    lv_obj_t * l = lv_label_create(o);
    lv_obj_set_style_text_font(l, CP_FONT_PIXEL, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_line_space(l, 0, 0);
    lv_obj_set_style_text_letter_space(l, CP_S(1), 0);
    lv_label_set_text(l, "AC");
    lv_obj_set_pos(l, CP_S(3), CP_S(2));
    return o;
}

#endif
