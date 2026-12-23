// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/components/boot_splash.h"
#include "crosspad-gui/design/cp_scale.h"

#include <string>

static lv_obj_t * active_toast = NULL;
static lv_timer_t * toast_timer = NULL;

/* The one waiting for the boot splash to go (boot_splash_covering). */
static struct {
    std::string text;
    uint32_t    duration_ms = 0;
    uint8_t     severity = UI_TOAST_INFO;
} s_held;

static uint32_t s_quietFrom = 0, s_quietMs = 0;

void ui_toast_quiet(uint32_t ms) {
    s_quietFrom = lv_tick_get();
    s_quietMs = ms;
}

bool ui_toast_is_quiet(void) {
    if (s_quietMs && lv_tick_elaps(s_quietFrom) >= s_quietMs) s_quietMs = 0;
    return s_quietMs != 0;
}

static void toast_timer_cb(lv_timer_t * timer) {
    ui_toast_dismiss();
}

void ui_toast_dismiss(void) {
    s_held.text.clear();
    if (toast_timer) {
        lv_timer_delete(toast_timer);
        toast_timer = NULL;
    }
    if (active_toast) {
        lv_obj_delete(active_toast);
        active_toast = NULL;
    }
}

void ui_toast_show(const char * message, uint32_t duration_ms, uint8_t severity) {
    if (ui_toast_is_quiet()) return;
    if (boot_splash_covering()) {
        if (!s_held.text.empty() && severity < s_held.severity) return;
        s_held = {message, duration_ms, severity};
        return;
    }
    ui_toast_dismiss();

    lv_color_t text_color;
    lv_color_t bg_color;
    switch (severity) {
        case UI_TOAST_SUCCESS:
            text_color = lv_color_make(0, 200, 0);
            bg_color = lv_color_make(0, 40, 0);
            break;
        case UI_TOAST_WARNING:
            text_color = CROSSPAD_THEME_PRIMARY;
            bg_color = lv_color_make(40, 40, 0);
            break;
        case UI_TOAST_ERROR:
            text_color = lv_color_make(255, 60, 60);
            bg_color = lv_color_make(40, 0, 0);
            break;
        default:
            text_color = lv_color_white();
            bg_color = lv_color_make(30, 30, 30);
            break;
    }

    active_toast = lv_obj_create(crosspad_gui::getOverlayParent());
    lv_obj_set_size(active_toast, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(active_toast, LV_ALIGN_BOTTOM_MID, 0, CP_S(-8));
    lv_obj_set_style_bg_color(active_toast, bg_color, 0);
    lv_obj_set_style_bg_opa(active_toast, LV_OPA_90, 0);
    lv_obj_set_style_border_color(active_toast, text_color, 0);
    lv_obj_set_style_border_width(active_toast, CP_S(1), 0);
    lv_obj_set_style_radius(active_toast, CP_S(8), 0);
    lv_obj_set_style_pad_hor(active_toast, CP_S(12), 0);
    lv_obj_set_style_pad_ver(active_toast, CP_S(6), 0);
    lv_obj_remove_flag(active_toast, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t * lbl = lv_label_create(active_toast);
    lv_label_set_text(lbl, message);
    lv_obj_set_style_text_color(lbl, text_color, 0);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    /* As wide as its text, but never wider than the screen: sized to the
     * content alone, a long message was centred past both edges and read
     * from neither. A longer one wraps onto more lines, centred. */
    const int32_t screen_w = cp_unscale(lv_display_get_horizontal_resolution(lv_obj_get_display(active_toast)));
    const int32_t max_w = screen_w - 16 - 2 * 12 - 2;   // 8 px each side, the padding, the border
    lv_point_t text_size;
    lv_text_get_size(&text_size, message, &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (cp_unscale(text_size.x) > max_w) {
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(lbl, CP_S(max_w));
        lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    }

    /* Up as long as it takes to read: two words go quickly, two sentences
     * stay. A second at a glance and 50 ms a character (~20 characters a
     * second, read on a device in hand while playing), never under what the
     * caller asked and never over ten seconds. */
    uint32_t chars = 0;
    for (const char * c = message; *c; ++c) chars += ((uint8_t)*c & 0xC0) != 0x80;   // UTF-8: count letters, not bytes
    uint32_t read_ms = 1000 + 50 * chars;
    if (read_ms > 10000) read_ms = 10000;
    toast_timer = lv_timer_create(toast_timer_cb, read_ms > duration_ms ? read_ms : duration_ms, NULL);
    lv_timer_set_repeat_count(toast_timer, 1);
}

void ui_toast_show_held(void) {
    if (s_held.text.empty()) return;
    const auto held = s_held;
    ui_toast_show(held.text.c_str(), held.duration_ms, held.severity);
}

#endif // USE_LVGL
