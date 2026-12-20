// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/text_keys.h"

namespace crosspad_gui {

namespace {

bool shown(lv_obj_t* obj) {
    for (; obj; obj = lv_obj_get_parent(obj))
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
    return true;
}

// The on-screen keyboard of the prompt this group belongs to. Every prompt
// makes a group of its own, so a keyboard in the group is that prompt's.
lv_obj_t* keyboard_in(lv_group_t* group) {
    const uint32_t count = lv_group_get_obj_count(group);
    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_t* obj = lv_group_get_obj_by_index(group, i);
        if (obj && lv_obj_check_type(obj, &lv_keyboard_class) && lv_keyboard_get_textarea(obj) && shown(obj))
            return obj;
    }
    return nullptr;
}

// What the on-screen keyboard's OK key does (lv_keyboard_def_event_cb).
void ready(lv_obj_t* kb, lv_obj_t* ta) {
    if (kb && lv_obj_send_event(kb, LV_EVENT_READY, nullptr) != LV_RESULT_OK) return;
    lv_obj_send_event(ta, LV_EVENT_READY, nullptr);
}

bool is_typed(uint32_t code) {
    switch (code) {
    case LV_KEY_BACKSPACE:
    case LV_KEY_DEL:
    case LV_KEY_LEFT:
    case LV_KEY_RIGHT:
    case LV_KEY_HOME:
    case LV_KEY_END:
        return true;
    default:
        return code >= 0x20;   // below: Up, Down, Tab, Esc -- the encoder's
    }
}

} // namespace

lv_obj_t* text_key_target(lv_group_t* group, lv_obj_t** keyboard) {
    if (keyboard) *keyboard = nullptr;
    lv_obj_t* focused = group ? lv_group_get_focused(group) : nullptr;
    if (!focused) return nullptr;
    if (lv_obj_check_type(focused, &lv_textarea_class)) return focused;
    lv_obj_t* kb = lv_obj_check_type(focused, &lv_keyboard_class) ? focused : keyboard_in(group);
    if (!kb) return nullptr;
    if (keyboard) *keyboard = kb;
    return lv_keyboard_get_textarea(kb);
}

bool text_key_type(lv_group_t* group, uint32_t code) {
    lv_obj_t* kb;
    lv_obj_t* ta = text_key_target(group, &kb);
    if (!ta) return false;
    const bool elsewhere = kb && lv_group_get_focused(group) != kb;   // the eye has the focus

    if (code == LV_KEY_ENTER) {
        if (elsewhere) return false;
        ready(kb, ta);
        return true;
    }
    if (!is_typed(code)) return false;

    if (elsewhere) {
        lv_group_focus_obj(kb);
        lv_group_set_editing(group, true);   // the encoder is in the keys again, as on open
    }
    switch (code) {
    case LV_KEY_BACKSPACE: lv_textarea_delete_char(ta); break;
    case LV_KEY_DEL:       lv_textarea_delete_char_forward(ta); break;
    case LV_KEY_LEFT:      lv_textarea_cursor_left(ta); break;
    case LV_KEY_RIGHT:     lv_textarea_cursor_right(ta); break;
    case LV_KEY_HOME:      lv_textarea_set_cursor_pos(ta, 0); break;
    case LV_KEY_END:       lv_textarea_set_cursor_pos(ta, LV_TEXTAREA_CURSOR_LAST); break;
    default:               lv_textarea_add_char(ta, code); break;
    }
    return true;
}

} // namespace crosspad_gui

#endif // USE_LVGL
