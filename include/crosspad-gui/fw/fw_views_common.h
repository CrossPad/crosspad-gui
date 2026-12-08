// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef USE_LVGL
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"
#include "crosspad-gui/components/ui_tile_grid.h"
#include "crosspad-gui/fw/IFwViewService.h"

/**
 * @file fw_views_common.h
 * @brief What the Firmware views share (fw_*_view.cpp, fw_kit_card.cpp,
 *        fw_actions.cpp): the kit tile and its icon, texts, the slots, the
 *        poll every view's refresh starts with. LVGL thread only.
 */

constexpr int32_t kFwPad = 4;
constexpr uint32_t kFwToastMs = 2500;
constexpr int32_t kFwRadius = 5;
constexpr int32_t kFwStripeW = 4;     // the coloured edge of a row, as on the home map
constexpr int32_t kFwButtonH = 26;

/* The home map's palette: the Firmware screens look like the map they open from. */
static const lv_color_t kFwBg = lv_color_hex(0x16181B);
static const lv_color_t kFwCell = lv_color_hex(0x20242A);
static const lv_color_t kFwText = lv_color_hex(0xE8EAED);
static const lv_color_t kFwDim = lv_color_hex(0x7B828B);
static const lv_color_t kFwWarn = lv_color_hex(0xF5C46A);   // community firmware, a slot that did not start

enum class FwButtonKind : uint8_t {
    Normal,    // a cell-coloured key
    Primary,   // the one thing the screen is for: the theme colour, dark text
};

/** A key in the map's style: 26 px, the label centred (child 0), in `group` when given. */
lv_obj_t *fw_button(lv_obj_t *parent, const char *text, FwButtonKind kind, lv_group_t *group);

/** A section title: small, dim, upper case as written. */
lv_obj_t *fw_section_label(lv_obj_t *parent, const char *text);

/** A rounded cell-coloured box (flex column, padded), the map's tile without the button. */
lv_obj_t *fw_panel(lv_obj_t *parent);

/** The coloured edge on the left of `parent` (a fw_panel, a row): hidden while `color` is unset. */
lv_obj_t *fw_stripe(lv_obj_t *parent);
void fw_stripe_set(lv_obj_t *stripe, bool shown, lv_color_t color);

/** A page's head row: `title` (montserrat_14) on the left, a dim `hint` on the
 *  right (nullptr: none). Local styles: usable before fw_views_acquire(). */
lv_obj_t *fw_page_head(lv_obj_t *parent, const char *title, const char *hint);

/** A small rounded tag: `color` text on a faint fill of the same colour. */
lv_obj_t *fw_tag(lv_obj_t *parent, const char *text, lv_color_t color);

/** The coloured edge of a tile or row. */
enum class FwEdge : uint8_t {
    None,
    Primary,   // the theme colour: on the card (Store), running (More)
    Warn,      // amber: community firmware, a slot that did not start
};

struct FwTileView {
    const char *name;
    const char *meta;   /* version and badges, or why it cannot be used */
    bool dim;
    FwEdge edge = FwEdge::None;
    const char *note = nullptr;   /* a third line in the theme colour ("> 2.0.0 available"); nullptr: none */
};

/** A version short enough for a tile: a build between tags ("1.1.5-5-gaf6d0d8",
 *  git describe) as "1.1.5+5", "-dirty" as a trailing '*'; anything else as given. */
void fw_short_version(const char *version, char *out, size_t n);

struct FwIconKey {
    char pkg[crosspad::kFwPackageNameMax];
    char kit[crosspad::kFwKitMax];
    char version[crosspad::kFwPkgVersionMax];
};

/** The icon files of item `index`; false: it has none (the tile keeps its letter). */
using FwIconFor = bool (*)(uint32_t index, FwIconKey *key);

/** A view's grid: 2 wide tiles a row (icon left, name and version beside it),
 *  as many rows as `height` holds, scrolling. cfg's fill,
 *  clicked, selected, window, user and emptyText are the caller's; the tile
 *  (create, unused) and the geometry are set here. */
lv_obj_t *fw_grid_create(lv_obj_t *parent, lv_group_t *group, crosspad_gui::TileGridConfig cfg, int32_t height);

/** Shows an item in a tile; an icon of another item is let go first. */
void fw_tile_show(lv_obj_t *tile, uint32_t index, const FwTileView &v);

/** Icons for the tiles at least half in view, none for the rest (the PSRAM budget).
 *  Cheap when nothing changed: views call it on every refresh, so a request the
 *  worker's full queue refused is asked again. */
void fw_tile_icons_sync(lv_obj_t *grid, FwIconFor iconFor);

/** Before a grid goes: images detached from their buffers, references released. */
void fw_tile_icons_release(lv_obj_t *grid);

const lv_style_t *fw_views_text_style(void);   /* montserrat_10 in the map's text colour */
const lv_style_t *fw_views_dim_style(void);    /* montserrat_10, dim */
const lv_style_t *fw_views_title_style(void);  /* montserrat_14 in the text colour */

void fw_letter_of(const char *name, char *out, size_t n);        /* first character, ASCII upper-cased */
void fw_format_mb(uint64_t bytes, char *out, size_t n);          /* "2.6 MB" */
void fw_format_date(int64_t unixSeconds, char *out, size_t n);   /* "2026-10-02", "-" for 0 */
const char *fw_strip_v(const char *version);

/** [0] = slot A, [1] = slot B. Re-read (readSlots(), flash) after the
 *  updater or an install/switch flow finished; never on a worker. */
const crosspad::FwSlotInfo *fw_views_slots(void);
/** The next fw_views_slots() reads the table again: an install over the
 *  platform's own console moves a slot without either of those transitions. */
void fw_views_slots_invalidate(void);
char fw_views_slot_of(const char *pkg, bool *running);   /* 'A' / 'B', or 0 */

namespace crosspad_gui { struct ILvglApp; }

/** The registered app a kit's app id names ("pad-mixer" -> "Pad Mixer"):
 *  equal ignoring case, spaces, '-' and '_'. nullptr when none. */
crosspad_gui::ILvglApp *fw_running_app(const char *appId);

/** The first object of `scope` (depth first) in `group`; focuses it. */
bool fw_views_focus_first(lv_obj_t *scope, lv_group_t *group);

/** A view starts / stops: styles, the data, icons. */
void fw_views_acquire(void);
void fw_views_release(void);

/** Every view's refresh calls this first; it runs once per LVGL tick however
 *  many views call it: the data's answers move in, and an updater job or a
 *  flow that just ended rescans the card and reloads the catalog. */
void fw_views_poll(void);

/** Changes whenever an updater job or a flow ended (views redraw their state). */
uint32_t fw_views_updater_gen(void);

/** A view started an updater job: its end moves the generation even when it
 *  ends before the next poll has seen it running. */
void fw_views_job_started(void);

/** A Store or Updates tab became visible: the views' WiFi lease is taken if
 *  not held (a refusal is shown as the reason; no_mem offers network mode on
 *  `tab`, once for this showing), and the catalog is checked when the last
 *  automatic check is a minute old and the lease is held. Nothing is offered
 *  in network mode. */
void fw_views_tab_shown(crosspad_gui::FwNetTab tab, lv_group_t *group);

/** That tab closed: the lease goes with the last tab holding it. */
void fw_views_tab_closed(crosspad_gui::FwNetTab tab);

/** "Check now": a shown tab's refused lease is asked for again, then it always
 *  checks; a refusal is offered/toasted like a press. True: a check started. */
bool fw_views_check_now(crosspad_gui::FwNetTab tab, lv_group_t *group);

/** Why the views' lease is not up, or why the tab's automatic check was refused
 *  (until a press or a job): "" when neither (or still connecting), else an
 *  updater error token (fw_updates_error_text() says it in words). */
const char *fw_views_wifi_reason(void);

/** A view needs the cached catalog: the first user loads it, the last drops it. */
void fw_views_want_store(bool want);

#endif // USE_LVGL
