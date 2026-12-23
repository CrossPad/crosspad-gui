// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef USE_LVGL
#include "lvgl.h"

/// Toast severity: an ordinary message.
#define UI_TOAST_INFO    0
/// Toast severity: something worked.
#define UI_TOAST_SUCCESS 1
/// Toast severity: a warning.
#define UI_TOAST_WARNING 2
/// Toast severity: something failed.
#define UI_TOAST_ERROR   3

/// Show a temporary message at the bottom of the screen, coloured by
/// @p severity (UI_TOAST_*), for @p duration_ms or as long as the message
/// takes to read, whichever is longer. It replaces a toast already shown.
/// While the boot splash is up it waits, and only the last one of the most
/// severe is kept.
void ui_toast_show(const char * message, uint32_t duration_ms = 2000, uint8_t severity = UI_TOAST_INFO);

/// Dismiss any active toast immediately, or the one waiting for the splash.
void ui_toast_dismiss(void);

/// The splash has gone: show the toast which waited for it, if any.
void ui_toast_show_held(void);

/** For the next @p ms nothing tells its news (toasts, the kit loader's bar): a
 *  view that came late opens an app the CrossPad has had open for long. */
void ui_toast_quiet(uint32_t ms);
bool ui_toast_is_quiet(void);

#endif // USE_LVGL
