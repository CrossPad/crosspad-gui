// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file nav_group.h
 * @brief Who the navigation encoder works for: one LVGL group per screen, one
 *        more per window over it.
 *
 * Every screen has to work with the encoder and the power button alone, on
 * the board and in the simulator. What an app author does for that:
 *
 * - A screen, and every window over it, opens a group of its own with
 *   nav_group_open() and closes it with nav_group_close(). The encoder goes
 *   to what was opened last and falls back to what is under it, in whatever
 *   order the windows go. An app that opens none gets one of everything a
 *   finger can use on it, in the order it was made (AppBase::start()).
 * - Everything a finger can press is in that group, in reading order. An
 *   object that is LV_OBJ_FLAG_CLICKABLE and does nothing drops the flag; a
 *   gesture with no object of its own (a long press, a drag) has a key too.
 * - Text longer than the screen is in the walk too: nav_add_scroll_area().
 * - Show the focus: the theme gives a widget a white outline; an object
 *   whose styles were removed, or whose container would cut an outline, gets
 *   nav_focus_ring() or its own look for LV_STATE_FOCUS_KEY, one that can be
 *   seen at 320x240.
 * - One thing looks focused. What the keys act on while the encoder is on
 *   them (a strip, a slot, a row) is nav_set_picked(), or has a frame in
 *   kNavPicked: never one as bright as the focus.
 * - After a list is built again the focus goes back to the same row, or to
 *   its neighbour when that row is gone.
 * - Hide what the encoder cannot use with LV_OBJ_FLAG_HIDDEN or
 *   LV_STATE_DISABLED: the walk skips both.
 * - A window closes on the power click (ui_back_push()) as on its own key.
 *
 * nav_watch_start() is the net under this: a focus that ended on something
 * hidden, disabled or scrolled away is moved or brought back into view, and
 * one that looks like nothing gets a ring.
 *
 * `scripts/encoder_walk.py` of crosspad-pc walks every screen this way and
 * lists what it cannot reach or see.
 */

#ifdef USE_LVGL
#include "lvgl.h"

namespace crosspad_gui {

/// The platform's navigation encoder; nullptr without one.
lv_indev_t * nav_encoder();

/// The group the encoder is on; nullptr without one.
lv_group_t * nav_group();

/// Put the encoder on @p group; nothing happens with nullptr.
void nav_set_group(lv_group_t * group);

/// A new group for a screen or a window, with the encoder on it. Closing it
/// gives the encoder back to @p back, or to the group it was on.
lv_group_t * nav_group_open(lv_group_t * back = nullptr);

/// Close a group nav_group_open() made and null the pointer. The encoder, if
/// it was on it, goes to the group under it; a window still open over it
/// falls back past it from now on. Fine from the group's own button's CLICKED.
/// Does nothing with nullptr.
void nav_group_close(lv_group_t *& group);

/// True when the encoder is on a group opened over @p below, at any depth.
bool nav_group_is_over(const lv_group_t * below);

/// nav_group_open() for a screen that does not say what is on it: the group
/// holds, and goes on holding as they come and go, everything on @p root a
/// finger can use, and the text on it that is longer than its box.
lv_group_t * nav_group_open_for(lv_obj_t * root);

/// True when a finger can do something with @p obj: it takes presses, and it
/// or what its events bubble to has a handler for one.
bool nav_acts(lv_obj_t * obj);

/// Watch the encoder's focus from now on (see the top of this file). Called
/// with the main screen; again does nothing.
void nav_watch_start();

/// Put something that is read, not pressed (a page of text), in @p group: a
/// turn scrolls it, and past its end goes on to the next object. It needs no
/// click to get into nor out of, and the power click is not spent on it.
void nav_add_scroll_area(lv_group_t * group, lv_obj_t * area);

/// Whether a press on the middle of @p obj reaches it, or something in it:
/// it is on the display and nothing is drawn over it.
bool nav_reached(lv_obj_t * obj);

/// The frame round what the keys act on while the focus is on them.
inline const lv_color_t kNavPicked = LV_COLOR_MAKE(0x5C, 0x63, 0x6C);

/// Draw that frame at the edge of @p obj, or take it away.
void nav_set_picked(lv_obj_t * obj, bool picked);

/// The focus as two lines, 2 px each: @p color, and @p inner right inside it,
/// so that it reads on a dark, a light and a coloured object alike. At
/// @p pad from the object's edge; -2 keeps it inside, where no container cuts
/// it. A slider gets one line, round its track.
void nav_focus_ring(lv_obj_t * obj, lv_color_t color = lv_color_white(), lv_color_t inner = lv_color_black(),
                    int32_t pad = -2);

} // namespace crosspad_gui

#endif // USE_LVGL
