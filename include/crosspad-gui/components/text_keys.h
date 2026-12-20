// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef USE_LVGL
#include <cstdint>

#include "lvgl.h"

namespace crosspad_gui {

// Where the keys of a hardware keyboard (a USB keyboard, the simulator's) go,
// asked of the group the encoder drives.
//
// A text prompt is that whole group, not only its focused object: the focused
// on-screen keyboard's text area, a focused text area, or -- when another
// control of the prompt has the focus (the password eye) -- the text area of
// the shown keyboard in the same group. nullptr = no text field is open; the
// keys navigate, and the platform may give them another job (the pad block).
// `keyboard`, when asked for, gets the on-screen keyboard or nullptr.
// LVGL thread only.
lv_obj_t* text_key_target(lv_group_t* group, lv_obj_t** keyboard = nullptr);

// Types one key: a character, or LV_KEY_BACKSPACE / DEL / LEFT / RIGHT / HOME /
// END / ENTER (Enter is the on-screen keyboard's OK). A key typed while another
// control of the prompt has the focus moves the focus back to the keyboard, so
// the Enter that follows is OK.
//
// false = not typed, the caller navigates with it: no text field is open, the
// key is Up / Down / Tab, or it is Enter while another control has the focus
// (it presses that control). LVGL thread only.
bool text_key_type(lv_group_t* group, uint32_t code);

} // namespace crosspad_gui

#endif // USE_LVGL
