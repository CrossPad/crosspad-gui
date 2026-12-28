// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file launcher_download.h
 * @brief The page over the launcher's home (launcher_home.h) while a new
 *        version is downloaded and written into a slot: how far it is, that it
 *        is done, or why it is not.
 *
 * It downloads nothing: the launcher says how far its job is and is told when
 * a person wants out. LVGL thread only, the hooks' calls too.
 */

#ifdef USE_LVGL
#include "crosspad-gui/launcher/launcher_home.h"

namespace crosspad_gui {

enum class LauncherDownloadStage : uint8_t {
    Download,   ///< to the card, and all before its first byte; the only one a person may cancel
    Check,      ///< the file against its manifest; the slot is erased at its end
    Save,       ///< into the slot
    Done,
    Failed,     ///< `why`
};

struct LauncherDownload {
    LauncherDownloadStage stage = LauncherDownloadStage::Download;
    uint8_t percent = 0;           ///< of Download and Save
    uint32_t done = 0, total = 0;  ///< bytes, of Download; total 0: not known yet
    const char* why = nullptr;     ///< of Failed, in words: "the SD card is full". Of Done: in place of "Installed"
    /// What to know of this firmware before it starts, "To return: hold pad 16
    /// at power-on": under its name on the way, at the foot once it is done.
    const char* note = nullptr;
};

struct LauncherDownloadHooks {
    /// Stop it, please. The page says "Stopping..." until the job has ended,
    /// which is to be reported as Failed (it closes the page), or until it is
    /// too late: Check, Save or Done go on as if nobody had asked.
    /// nullptr: the job cannot be stopped, and the page does not offer it.
    void (*cancel)(void* user) = nullptr;
    /// Once more, after Failed. nullptr: no such key.
    void (*retry)(void* user) = nullptr;
    void* user = nullptr;
};

/// @p fw: whose, copied: `version` is the one there is ("": none), `newVersion`
/// the one that comes. For the launcher itself one made up of its own. There is
/// one such page: another call is in place of the last.
void launcher_download_open(const LauncherDownloadHooks& hooks, const LauncherFw& fw, const LauncherDownload& now);
/// How far it is; the same again draws nothing. Does nothing without the page.
/// Done closes it after 2 s, back to the page it was opened from. Under a page
/// that opened over it it goes on, and says Done once it is seen.
void launcher_download_update(const LauncherDownload& now);

} // namespace crosspad_gui

#endif // USE_LVGL
