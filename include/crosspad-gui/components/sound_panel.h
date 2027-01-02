// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * The quick-settings drawer's USB and REC pages: what goes to the computer,
 * and a take of any app onto the card (crosspad::ISoundPanel). The drawer
 * (status_bar.cpp) owns the panel, its tabs and its encoder group; a page is
 * the rows between them, in the look of the drawer's own.
 */
#ifdef USE_LVGL

#include "lvgl.h"

namespace crosspad_gui {

enum class PanelTab : uint8_t { Sound, Usb, Rec };

/// The platform has an ISoundPanel: the drawer then has tabs.
bool sound_panel_available();

/// Fill @p body, @p height px tall at scale 1, with @p tab's rows and add what
/// the encoder reaches to @p group. Not for PanelTab::Sound.
void sound_panel_open_page(lv_obj_t* body, lv_group_t* group, PanelTab tab, int32_t height);

/// Before the page's objects go: its timer, its listening and its audition
/// stop. A take goes on.
void sound_panel_close_page();

/// A take of the panel is open.
bool sound_panel_recording();

/// "■ 0:12" while a take of the panel is open, else "REC".
void sound_panel_rec_text(char* buf, size_t n);

} // namespace crosspad_gui

#endif // USE_LVGL
