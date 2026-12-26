// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file pad_map.h
 * @brief The cells of a screen that is a picture of the 16 pads: Studio's MODE
 *        map (mode_overlay.h) and the launcher's (launcher/launcher_home.h).
 *
 * Pad 1 is bottom left, pad 16 top right. Lengths are design pixels.
 */

#ifdef USE_LVGL
#include <cstdint>
#include "lvgl.h"

namespace crosspad_gui {

inline const lv_color_t kPadMapBg   = LV_COLOR_MAKE(0x16, 0x18, 0x1B);
inline const lv_color_t kPadMapCell = LV_COLOR_MAKE(0x20, 0x24, 0x2A);
inline const lv_color_t kPadMapText = LV_COLOR_MAKE(0xE8, 0xEA, 0xED);
inline const lv_color_t kPadMapDim  = LV_COLOR_MAKE(0x7B, 0x82, 0x8B);

struct PadMapRect { int32_t x, y, w, h; };

/// Where pad 1-16 is on a map of @p w x @p h under a head of @p head.
PadMapRect pad_map_rect(uint8_t pad, int32_t w, int32_t h, int32_t head);

/// A button with the map's look and its focus ring, @p ringPad from its edge.
/// @p outlined: a frame in @p color instead of a fill.
lv_obj_t* pad_map_cell(lv_obj_t* parent, const PadMapRect& r, lv_color_t color, bool outlined, int32_t ringPad = -2);

/// The coloured edge on the left of a cell.
lv_obj_t* pad_map_stripe(lv_obj_t* cell, const PadMapRect& r, lv_color_t color);

/// One line of text, cut at its width; a press goes to what is under it.
lv_obj_t* pad_map_label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text);

/// The pad's number, bottom right.
lv_obj_t* pad_map_number(lv_obj_t* cell, uint8_t pad);

} // namespace crosspad_gui

#endif // USE_LVGL
