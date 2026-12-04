// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file fw_sd_kits.h
 * @brief The firmware on the SD card as rows of More (the home map's list of
 *        every other app): one row per kit -- its newest version on the card
 *        or in a slot -- plus a slot image the card has no copy of. A click
 *        runs it: a switch when the other slot holds it, an install into the
 *        other slot and a restart otherwise. Official firmware runs without a
 *        question, a community build is warned about once (fw_actions). A long
 *        press opens the kit card (pin, delete, details). Took over from the
 *        Firmware app's Library tab. Does nothing on a platform that registered
 *        no IFwViewService. One instance; LVGL thread only.
 */

#ifdef USE_LVGL
#include "lvgl.h"

/** Appends a "Firmware on the SD card" header and, once the card is read, a
 *  row per kit to `list` (a flex column); rows join `group` after what is in it. */
void fw_sd_kits_build(lv_obj_t *list, lv_group_t *group);

/** More closes: the rows' state goes (the list itself is the caller's to delete),
 *  a kit card or a question opened from a row with it. */
void fw_sd_kits_close(void);

#endif // USE_LVGL
