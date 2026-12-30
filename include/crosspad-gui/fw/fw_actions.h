// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef USE_LVGL
#include "lvgl.h"
#include "crosspad-gui/fw/FwCardActions.hpp"
#include "crosspad-gui/fw/IFwViewService.h"

/**
 * @file fw_actions.h
 * @brief What a kit card's button, an Updates row or a firmware row of More
 *        does. Official firmware runs without a question; asked are only the
 *        community warning (once per kit), "replace the other firmware?" when
 *        the slot to be written holds firmware the SD card has no copy of, and
 *        the warnings that exist for one target (an unverifiable image, an
 *        older pad-controller protocol, a bootloader without rollback). An
 *        Install runs the new version as soon as it is in the other slot.
 *        Update all asks the replace question once for the whole batch.
 *        LVGL thread only.
 */

struct FwTarget {
    char kit[crosspad::kFwKitMax];
    char version[crosspad::kFwPkgVersionMax];   /* the catalog's version, or the image's without its 'v' */
    char pkg[crosspad::kFwPackageNameMax];          /* the package directory; "" when not on the card */
    char slot;                   /* 'A' / 'B': the slot image a Library tile showed, its package not on the card */
    bool community;
    bool unknownBuild;           /* an image without CPFI: installed only after its warning */
    bool stmProtoOlder;          /* built for an older pad-controller protocol: said in the confirm */
};

const char *fw_action_label(crosspad_gui::FwCardAct act);

/** One update of Update all: `install` for the running kit (download, write
 *  the other slot, restart into it), download only for the rest. */
struct FwUpdateAllItem {
    char kit[crosspad::kFwKitMax];
    char version[crosspad::kFwPkgVersionMax];
    bool install;
    bool community;
};

/** Every update, one after the other: downloads first, the install last (its
 *  restart ends the batch). Community builds not accepted before are asked
 *  about once for the whole batch; so is an install that would overwrite a slot
 *  whose firmware is not on the card (keeping it leaves the install out). Closing
 *  either question drops the batch. Lives while the host does. */
void fw_actions_update_all(const FwUpdateAllItem *items, size_t n, crosspad_gui::FwNetTab tab, lv_group_t *group);

/** Update all has updates left to start or running. */
bool fw_actions_update_all_running(void);

/** `tab`: where a no_mem refusal offers network mode; `group`: where a dialog gives the encoder back. */
void fw_action_start(crosspad_gui::FwCardAct act, const FwTarget &t, crosspad_gui::FwNetTab tab, lv_group_t *group);

/** A press the updater refused at once, `why` its refusal token: "Busy", the
 *  reason in words, or -- no_mem -- the offer of network mode. */
void fw_action_refused(const char *why, crosspad_gui::FwNetTab tab, lv_group_t *group);

/** A user's check is running: a no_mem outcome (the radio's gate after the lease) offers network mode once. */
void fw_actions_track_check(crosspad_gui::FwNetTab tab);

/** From fw_views_poll(), whichever tab is shown: settles a press whose own job ended. */
void fw_actions_tick(void);

/** The host goes (the Firmware app's or the network-mode screen's teardown,
 *  More closing, never a tab switch): the pending press and what Update all
 *  has not started are dropped and an open confirm is answered "no", so
 *  nothing acts on a closed app. */
void fw_actions_forget(void);

#endif // USE_LVGL
