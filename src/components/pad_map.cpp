// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/pad_map.h"

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/design/cp_scale.h"

namespace crosspad_gui {

PadMapRect pad_map_rect(uint8_t pad, int32_t w, int32_t h, int32_t head)
{
    constexpr int32_t kMargin = 4, kGap = 4;
    const int32_t cw = (w - 2 * kMargin - 3 * kGap) / 4;
    const int32_t ch = (h - head - kMargin - 3 * kGap) / 4;
    const int32_t col = (pad - 1) % 4, row = 3 - (pad - 1) / 4;
    return {kMargin + col * (cw + kGap), head + row * (ch + kGap), cw, ch};
}

lv_obj_t* pad_map_cell(lv_obj_t* parent, const PadMapRect& r, lv_color_t color, bool outlined, int32_t ringPad)
{
    lv_obj_t* c = lv_button_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, CP_S(r.x), CP_S(r.y));
    lv_obj_set_size(c, CP_S(r.w), CP_S(r.h));
    lv_obj_set_style_radius(c, CP_S(5), 0);
    lv_obj_set_style_bg_opa(c, outlined ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, kPadMapCell, 0);
    lv_obj_set_style_bg_color(c, lv_color_lighten(kPadMapCell, 40), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(c, color, 0);
    lv_obj_set_style_border_width(c, CP_S(outlined ? 1 : 0), 0);
    lv_obj_set_style_outline_color(c, lv_color_white(), 0);
    lv_obj_set_style_outline_width(c, 0, 0);
    lv_obj_set_style_outline_pad(c, 0, 0);
    nav_focus_ring(c, kPadMapText, lv_color_black(), ringPad);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    return c;
}

lv_obj_t* pad_map_stripe(lv_obj_t* cell, const PadMapRect& r, lv_color_t color)
{
    lv_obj_t* stripe = lv_obj_create(cell);
    lv_obj_remove_style_all(stripe);
    lv_obj_set_size(stripe, CP_S(4), CP_S(r.h));
    lv_obj_set_style_radius(stripe, CP_S(2), 0);
    lv_obj_set_style_bg_opa(stripe, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(stripe, color, 0);
    lv_obj_remove_flag(stripe, LV_OBJ_FLAG_CLICKABLE);
    return stripe;
}

lv_obj_t* pad_map_label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text)
{
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_label_set_text(l, text);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

lv_obj_t* pad_map_number(lv_obj_t* cell, uint8_t pad)
{
    char num[4];
    lv_snprintf(num, sizeof num, "%u", static_cast<unsigned>(pad));
    lv_obj_t* n = pad_map_label(cell, &lv_font_montserrat_10, kPadMapDim, num);
    lv_obj_align(n, LV_ALIGN_BOTTOM_RIGHT, CP_S(-5), CP_S(-3));
    return n;
}

} // namespace crosspad_gui

#endif // USE_LVGL
