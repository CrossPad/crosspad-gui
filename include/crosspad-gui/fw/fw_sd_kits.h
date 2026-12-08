// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file fw_sd_kits.h
 * @brief The firmware on the SD card as kit tiles, in More (the home map's
 *        page of every other app) and in "Load App from SD" (the grid and list
 *        home screens): one tile per kit -- its newest version on the card or
 *        in a slot -- plus a slot image the card has no copy of, the slots
 *        under "On this board", the rest under "On the SD card". A click runs
 *        it: a switch when the other slot holds it, an install into the other
 *        slot and a restart otherwise. Official firmware runs without a
 *        question, a community build is warned about once (fw_actions). A long
 *        press opens the kit card (pin, delete, details). Took over from the
 *        Firmware app's Library tab. Does nothing on a platform that registered
 *        no IFwViewService. One instance; LVGL thread only.
 */

#ifdef USE_LVGL
#include "lvgl.h"

/** The registered name of the home screens' entry (grid and list; More has the
 *  tiles itself and leaves it out). */
#define FW_SD_APP_NAME "Load App from SD"

/** Appends a status line and the kits' tile grid to `parent` (a flex column):
 *  the grid takes the column's remaining height and scrolls; its tiles join
 *  `group` after what is in it. */
void fw_sd_kits_build(lv_obj_t *parent, lv_group_t *group);

/** The tile grid while it is open (tests, focus); nullptr otherwise. */
lv_obj_t *fw_sd_kits_grid(void);

/** "Load App from SD": a full page of the tiles under a title, for an app's
 *  createFn; fw_sd_app_destroy() is its destroyFn. */
lv_obj_t *fw_sd_app_create(lv_obj_t *parent);
void fw_sd_app_destroy(lv_obj_t *root);

/** More closes: the rows' state goes (the list itself is the caller's to delete),
 *  a kit card or a question opened from a row with it. */
void fw_sd_kits_close(void);

#endif // USE_LVGL
