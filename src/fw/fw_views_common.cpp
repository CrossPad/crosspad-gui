// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_views_common.h"

#include <cassert>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "crosspad-gui/components/app_orchestrator.h"
#include "crosspad-gui/fw/fw_actions.h"
#include "crosspad-gui/fw/fw_icons.h"
#include "crosspad-gui/fw/fw_kit_card.h"
#include "crosspad-gui/fw/fw_updates_view.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad/net/WifiTypes.hpp"
#include "fw_text.h"
#include "crosspad-gui/design/cp_scale.h"

using crosspad_gui::FwNetTab;
using crosspad_gui::FwUpdaterState;
using crosspad_gui::fwViewService;
using crosspad_gui::kFwNetTabCount;
using crosspad_gui::kFwNetTabStore;
using crosspad_gui::kFwuErrorMax;

static constexpr uint8_t kCols = 2;
static constexpr int32_t kGap = 4;
static constexpr int32_t kHeaderH = 16;
static constexpr int32_t kIconSide = crosspad::kFwIconSide;
static constexpr int32_t kTilePad = 4;
static constexpr int32_t kTileH = kIconSide + 2 * kTilePad;
static constexpr int32_t kTextX = kTilePad + kIconSide + 2 * kTilePad;   // name and version, right of the icon
static constexpr int32_t kTextW = 58;        // % of the tile: what is right of the icon, less a margin
static constexpr int32_t kNameY = 9;
static constexpr int32_t kMetaY = 29;
/* With a note under the version the three lines move up to fit the tile. */
static constexpr int32_t kNameNoteY = 4;
static constexpr int32_t kMetaNoteY = 22;
static constexpr int32_t kNoteY = 36;
static constexpr int32_t kButtonPadH = 10;
static constexpr int32_t kPanelPad = 8;
static constexpr int32_t kTagPadH = 5;
static constexpr int32_t kTagPadV = 1;
static constexpr int32_t kPressedLighten = 40;
static constexpr lv_opa_t kTagFillOpa = LV_OPA_20;
/* An outline drawn inside the tile: a border would move the content when it
 * thickens, and an outline outside is clipped by the grid at its edges. */
static constexpr int32_t kFocusRing = 2;
static constexpr uint64_t kMiB = 1024ull * 1024ull;
static constexpr uint64_t kTenths = 10;
static constexpr uint32_t kNoIndex = UINT32_MAX;
static constexpr unsigned char kUtf8TwoBytes = 0xC0;
static constexpr unsigned char kUtf8ThreeBytes = 0xE0;
static constexpr unsigned char kUtf8FourBytes = 0xF0;

struct TileState {
    uint32_t index;
    uint32_t ticket;
    const lv_image_dsc_t* icon;
    bool noIcon;   // this item has none: do not ask again until the tile shows another
    lv_obj_t* img;
    lv_obj_t* letter;
    lv_obj_t* name;
    lv_obj_t* meta;
    lv_obj_t* note;
    lv_obj_t* stripe;
};

static int s_users;
static lv_style_t s_tile;
static lv_style_t s_tileFocused;
static lv_style_t s_text;
static lv_style_t s_header;
static lv_style_t s_letter;
static lv_style_t s_dim;
static lv_style_t s_title;
static lv_style_t s_button;
static lv_style_t s_buttonPrimary;
static lv_style_t s_buttonPressed;
static lv_style_t s_buttonFocused;
static lv_style_t s_buttonDisabled;
static lv_style_t s_panel;
static lv_style_t s_section;
static bool s_stylesReady;
static crosspad::FwSlotInfo s_slots[2];
static bool s_slotsStale = true;
static uint32_t s_lastPollTick = UINT32_MAX;
static bool s_wasBusy;
static bool s_wasFlow;
static uint32_t s_updaterGen;

static constexpr const char* kLeaseReason = "fw_views";
/* A shown tab checks (C Revision 2); a minute between automatic checks keeps
 * tab flipping from hammering the Worker. Check now always checks. */
static constexpr int64_t kAutoCheckGapUs = 60LL * 1000 * 1000;
static constexpr size_t kLeaseFailMax = sizeof "not_network_mode";   // the longest WifiFail name
static constexpr char kBusy[] = "busy";

static bool s_holding[kFwNetTabCount];   // tabs that hold the lease
static bool s_lease;
static char s_leaseFail[kLeaseFailMax];   // the last refusal, "" while held
static char s_autoRefusal[kFwuErrorMax];   // why the automatic check was refused, shown until a press or a job
static int64_t s_lastAutoCheckUs = -1;
static bool s_autoCheckWanted;   // a tab was shown and its lease and check have not run yet
static bool s_offered;                    // network mode offered during this showing
static int64_t s_offeredAtUs = -1;        // when it was last offered unasked
/* A tab flipped back and forth asks once: an offer declined is not repeated
 * unasked for this long. A press (Check now) asks again at once. */
static constexpr int64_t kReofferGapUs = 10LL * 60 * 1000 * 1000;
static FwNetTab s_shownTab = kFwNetTabStore;
static lv_group_t* s_shownGroup;
static int s_storeUsers;

static lv_style_t* const kStyles[] = {&s_tile,  &s_tileFocused,  &s_text,          &s_header,         &s_letter,
                                       &s_dim,   &s_title,        &s_button,        &s_buttonPrimary,  &s_buttonPressed,
                                       &s_buttonFocused, &s_buttonDisabled, &s_panel, &s_section};

static void styles_init(void) {
    // Rebuilt at every first use: the theme's colours can change in Settings.
    for (lv_style_t* st : kStyles) {
        if (s_stylesReady) lv_style_reset(st);
        lv_style_init(st);
    }
    lv_style_set_bg_color(&s_tile, kFwCell);
    lv_style_set_bg_opa(&s_tile, LV_OPA_COVER);
    lv_style_set_radius(&s_tile, CP_S(kFwRadius));
    lv_style_set_pad_hor(&s_tile, CP_S(kTilePad));
    lv_style_set_outline_width(&s_tileFocused, CP_S(kFocusRing));
    lv_style_set_outline_pad(&s_tileFocused, CP_S(-kFocusRing));
    lv_style_set_outline_color(&s_tileFocused, kFwText);
    lv_style_set_text_font(&s_text, &lv_font_montserrat_10);
    lv_style_set_text_color(&s_text, kFwText);
    lv_style_set_text_font(&s_dim, &lv_font_montserrat_10);
    lv_style_set_text_color(&s_dim, kFwDim);
    lv_style_set_text_font(&s_title, &lv_font_montserrat_14);
    lv_style_set_text_color(&s_title, kFwText);
    lv_style_set_text_font(&s_header, &lv_font_montserrat_10);
    lv_style_set_text_color(&s_header, kFwDim);
    lv_style_set_pad_left(&s_header, CP_S(kFwPad));   // in line with the page head (fw_page_head)
    lv_style_set_text_font(&s_section, &lv_font_montserrat_10);
    lv_style_set_text_color(&s_section, kFwDim);
    lv_style_set_pad_top(&s_section, CP_S(kFwPad));
    lv_style_set_text_font(&s_letter, &lv_font_montserrat_24);
    lv_style_set_text_color(&s_letter, CROSSPAD_THEME_PRIMARY);
    lv_style_set_text_align(&s_letter, LV_TEXT_ALIGN_CENTER);
    lv_style_set_pad_top(&s_letter, CP_S((kIconSide - cp_unscale(lv_font_get_line_height(&lv_font_montserrat_24))) / 2));
    // Keys: the map's cell, its white focus edge; the main one in the theme colour.
    lv_style_set_bg_color(&s_button, kFwCell);
    lv_style_set_bg_opa(&s_button, LV_OPA_COVER);
    lv_style_set_radius(&s_button, CP_S(kFwRadius));
    lv_style_set_text_font(&s_button, &lv_font_montserrat_14);
    lv_style_set_text_color(&s_button, kFwText);
    lv_style_set_pad_hor(&s_button, CP_S(kButtonPadH));
    lv_style_set_border_color(&s_button, kFwText);
    lv_style_set_bg_color(&s_buttonPrimary, CROSSPAD_THEME_PRIMARY);
    lv_style_set_text_color(&s_buttonPrimary, kFwBg);
    lv_style_set_bg_color(&s_buttonPressed, lv_color_lighten(kFwCell, kPressedLighten));
    lv_style_set_border_width(&s_buttonFocused, CP_S(kFocusRing));
    lv_style_set_opa(&s_buttonDisabled, LV_OPA_40);
    lv_style_set_bg_color(&s_panel, kFwCell);
    lv_style_set_bg_opa(&s_panel, LV_OPA_COVER);
    lv_style_set_radius(&s_panel, CP_S(kFwRadius));
    lv_style_set_pad_all(&s_panel, CP_S(kPanelPad));
    lv_style_set_pad_row(&s_panel, CP_S(kFwPad / 2));
    s_stylesReady = true;
}

const lv_style_t* fw_views_text_style(void) { return &s_text; }
const lv_style_t* fw_views_dim_style(void) { return &s_dim; }
const lv_style_t* fw_views_title_style(void) { return &s_title; }

lv_obj_t* fw_button(lv_obj_t* parent, const char* text, FwButtonKind kind, lv_group_t* group) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_add_style(b, &s_button, 0);
    if (kind == FwButtonKind::Primary) lv_obj_add_style(b, &s_buttonPrimary, 0);
    else lv_obj_add_style(b, &s_buttonPressed, LV_STATE_PRESSED);
    lv_obj_add_style(b, &s_buttonFocused, LV_STATE_FOCUS_KEY);
    lv_obj_add_style(b, &s_buttonDisabled, LV_STATE_DISABLED);
    lv_obj_set_size(b, LV_SIZE_CONTENT, CP_S(kFwButtonH));
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (group) lv_group_add_obj(group, b);
    return b;
}

lv_obj_t* fw_section_label(lv_obj_t* parent, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_add_style(l, &s_section, 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t* fw_panel(lv_obj_t* parent) {
    lv_obj_t* p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_add_style(p, &s_panel, 0);
    lv_obj_set_size(p, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

lv_obj_t* fw_stripe(lv_obj_t* parent) {
    lv_obj_t* st = lv_obj_create(parent);
    lv_obj_remove_style_all(st);
    lv_obj_add_flag(st, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN));
    lv_obj_remove_flag(st, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_size(st, CP_S(kFwStripeW), LV_PCT(100));
    lv_obj_set_style_radius(st, CP_S(kFwStripeW / 2), 0);
    lv_obj_set_style_bg_opa(st, LV_OPA_COVER, 0);
    lv_obj_align(st, LV_ALIGN_LEFT_MID, CP_S(-cp_unscale(lv_obj_get_style_pad_left(parent, LV_PART_MAIN))), 0);
    return st;
}

void fw_stripe_set(lv_obj_t* stripe, bool shown, lv_color_t color) {
    if (!stripe) return;
    if (shown && !lv_color_eq(lv_obj_get_style_bg_color(stripe, LV_PART_MAIN), color)) lv_obj_set_style_bg_color(stripe, color, 0);
    if (lv_obj_has_flag(stripe, LV_OBJ_FLAG_HIDDEN) == !shown) return;   // unchanged: no repaint
    if (shown) lv_obj_remove_flag(stripe, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(stripe, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t* fw_page_head(lv_obj_t* parent, const char* title, const char* hint) {
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_remove_flag(row, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_style_pad_hor(row, CP_S(kFwPad), 0);
    lv_obj_t* t = lv_label_create(row);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(t, kFwText, 0);
    lv_label_set_text(t, title);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 0, 0);
    if (hint) {
        lv_obj_t* h = lv_label_create(row);
        lv_obj_set_style_text_font(h, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(h, kFwDim, 0);
        lv_label_set_text(h, hint);
        lv_obj_align(h, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return row;
}

lv_obj_t* fw_tag(lv_obj_t* parent, const char* text, lv_color_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_add_style(l, &s_text, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_bg_color(l, color, 0);
    lv_obj_set_style_bg_opa(l, kTagFillOpa, 0);
    lv_obj_set_style_radius(l, CP_S(kFwRadius), 0);
    lv_obj_set_style_pad_hor(l, CP_S(kTagPadH), 0);
    lv_obj_set_style_pad_ver(l, CP_S(kTagPadV), 0);
    lv_label_set_text(l, text);
    return l;
}

static TileState* state_of(lv_obj_t* tile) {
    lv_obj_t* img = lv_obj_get_child(tile, 0);
    return img ? static_cast<TileState*>(lv_obj_get_user_data(img)) : nullptr;
}

static void set_text(lv_obj_t* label, const char* text) {
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);   // same text: no repaint
}

static void drop_icon(TileState* st) {
    if (st->ticket) fw_icons_cancel(st->ticket);
    st->ticket = 0;
    if (st->icon) {
        lv_image_set_src(st->img, nullptr);   // detached before the buffer can go
        cp_image_scale(st->img);
        fw_icons_release(st->icon);
        st->icon = nullptr;
    }
    lv_obj_add_flag(st->img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(st->letter, LV_OBJ_FLAG_HIDDEN);
}

static void tile_deleted_cb(lv_event_t* e) {
    lv_obj_t* tile = lv_event_get_target_obj(e);
    TileState* st = state_of(tile);
    if (!st) return;
    drop_icon(st);
    lv_obj_set_user_data(st->img, nullptr);
    lv_free(st);
}

/* Children aligned, not placed: the grid resizes its tiles when it is resized.
 * The icon on the left, the name and the version beside it, the map's edge. */
static void tile_create(lv_obj_t* tile, void*) {
    auto* st = static_cast<TileState*>(lv_malloc_zeroed(sizeof(TileState)));
    if (!st) return;   // state_of() finds nothing: the tile stays blank
    lv_obj_add_style(tile, &s_tile, 0);
    lv_obj_add_style(tile, &s_tileFocused, LV_STATE_FOCUSED);
    st->index = kNoIndex;
    st->img = lv_image_create(tile);   // child 0: state_of() finds the state here
    lv_obj_set_size(st->img, CP_S(kIconSide), CP_S(kIconSide));
    lv_obj_align(st->img, LV_ALIGN_LEFT_MID, CP_S(kTilePad), 0);
    lv_obj_add_flag(st->img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_user_data(st->img, st);
    st->letter = lv_label_create(tile);
    lv_obj_add_style(st->letter, &s_letter, 0);
    lv_obj_set_size(st->letter, CP_S(kIconSide), CP_S(kIconSide));
    lv_obj_align(st->letter, LV_ALIGN_LEFT_MID, CP_S(kTilePad), 0);
    lv_label_set_text(st->letter, "");
    st->name = lv_label_create(tile);
    lv_obj_add_style(st->name, &s_title, 0);
    lv_obj_align(st->name, LV_ALIGN_TOP_LEFT, CP_S(kTextX), CP_S(kNameY));
    st->meta = lv_label_create(tile);
    lv_obj_add_style(st->meta, &s_dim, 0);
    lv_obj_align(st->meta, LV_ALIGN_TOP_LEFT, CP_S(kTextX), CP_S(kMetaY));
    // One line each, cut with dots: a long name must not wrap over the version.
    lv_label_set_long_mode(st->name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(st->name, LV_PCT(kTextW), CP_S(cp_unscale(lv_font_get_line_height(&lv_font_montserrat_14))));
    lv_label_set_text(st->name, "");
    lv_label_set_long_mode(st->meta, LV_LABEL_LONG_DOT);
    lv_obj_set_size(st->meta, LV_PCT(kTextW), CP_S(cp_unscale(lv_font_get_line_height(&lv_font_montserrat_10))));
    lv_label_set_text(st->meta, "");
    st->note = lv_label_create(tile);
    lv_obj_add_style(st->note, &s_dim, 0);
    lv_obj_set_style_text_color(st->note, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_align(st->note, LV_ALIGN_TOP_LEFT, CP_S(kTextX), CP_S(kNoteY));
    lv_label_set_long_mode(st->note, LV_LABEL_LONG_DOT);
    lv_obj_set_size(st->note, LV_PCT(kTextW), CP_S(cp_unscale(lv_font_get_line_height(&lv_font_montserrat_10))));
    lv_label_set_text(st->note, "");
    lv_obj_add_flag(st->note, LV_OBJ_FLAG_HIDDEN);
    st->stripe = fw_stripe(tile);
    lv_obj_set_height(st->stripe, CP_S(kTileH - 2 * kTilePad));
    lv_obj_add_event_cb(tile, tile_deleted_cb, LV_EVENT_DELETE, nullptr);
}

static void tile_unused(lv_obj_t* tile, void*) {
    TileState* st = state_of(tile);
    if (!st) return;
    drop_icon(st);
    st->index = kNoIndex;
}

lv_obj_t* fw_grid_create(lv_obj_t* parent, lv_group_t* group, crosspad_gui::TileGridConfig cfg, int32_t height) {
    cfg.cols = kCols;
    cfg.tileH = kTileH;
    cfg.gap = kGap;
    cfg.headerH = kHeaderH;
    cfg.headerStyle = &s_header;
    cfg.create = tile_create;
    cfg.unused = tile_unused;
    lv_obj_t* grid = crosspad_gui::ui_tile_grid_create(parent, group, cfg);
    lv_obj_set_size(grid, LV_PCT(100), CP_S(LV_MAX(height, kTileH)));
    return grid;
}

void fw_tile_show(lv_obj_t* tile, uint32_t index, const FwTileView& v) {
    TileState* st = state_of(tile);
    if (!st) return;
    if (st->index != index) {
        drop_icon(st);
        st->noIcon = false;
        st->index = index;
    }
    char letter[8];
    fw_letter_of(v.name, letter, sizeof letter);
    set_text(st->letter, letter);
    set_text(st->name, v.name);
    set_text(st->meta, v.meta);
    const bool note = v.note && v.note[0];
    set_text(st->note, note ? v.note : "");
    if (lv_obj_has_flag(st->note, LV_OBJ_FLAG_HIDDEN) == note) {   // a refill that keeps the layout moves nothing
        if (note) lv_obj_remove_flag(st->note, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(st->note, LV_OBJ_FLAG_HIDDEN);
        lv_obj_align(st->name, LV_ALIGN_TOP_LEFT, CP_S(kTextX), CP_S(note ? kNameNoteY : kNameY));
        lv_obj_align(st->meta, LV_ALIGN_TOP_LEFT, CP_S(kTextX), CP_S(note ? kMetaNoteY : kMetaY));
    }
    fw_stripe_set(st->stripe, v.edge != FwEdge::None, v.edge == FwEdge::Warn ? kFwWarn : CROSSPAD_THEME_PRIMARY);
    const lv_opa_t opa = v.dim ? LV_OPA_50 : LV_OPA_COVER;
    if (lv_obj_get_style_opa(tile, LV_PART_MAIN) != opa) lv_obj_set_style_opa(tile, opa, 0);   // a refill repaints nothing that stayed
}

static void icon_done(const lv_image_dsc_t* icon, void* user) {
    TileState* st = state_of(static_cast<lv_obj_t*>(user));
    if (!st) {
        if (icon) fw_icons_release(icon);
        return;
    }
    st->ticket = 0;
    if (!icon) {
        st->noIcon = true;
        return;
    }
    st->icon = icon;
    lv_image_set_src(st->img, icon);
    cp_image_scale(st->img);
    lv_obj_remove_flag(st->img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(st->letter, LV_OBJ_FLAG_HIDDEN);
}

struct SyncCtx {
    lv_obj_t* grid;
    FwIconFor iconFor;
};

static void sync_tile(lv_obj_t* tile, uint32_t index, void* user) {
    const auto* c = static_cast<const SyncCtx*>(user);
    TileState* st = state_of(tile);
    if (!st || st->index != index) return;
    if (!crosspad_gui::ui_tile_grid_index_visible(c->grid, index)) {
        drop_icon(st);
        return;
    }
    if (st->icon || st->ticket || st->noIcon) return;
    FwIconKey key{};
    if (!c->iconFor(index, &key)) {
        st->noIcon = true;
        return;
    }
    if (const lv_image_dsc_t* held = fw_icons_acquire(key.pkg, key.kit, key.version)) {
        icon_done(held, tile);   // shown a moment ago (a rescan, a row scrolled back): no card read
        return;
    }
    st->ticket = fw_icons_request(key.pkg, key.kit, key.version, icon_done, tile);   // 0: queue full, next sync retries
}

void fw_tile_icons_sync(lv_obj_t* grid, FwIconFor iconFor) {
    SyncCtx c{grid, iconFor};
    crosspad_gui::ui_tile_grid_for_each(grid, sync_tile, &c);
    fw_icons_trim();   // after the tiles took back what they show again
}

static void release_tile(lv_obj_t* tile, uint32_t, void*) {
    if (TileState* st = state_of(tile)) drop_icon(st);
}

void fw_tile_icons_release(lv_obj_t* grid) {
    crosspad_gui::ui_tile_grid_for_each(grid, release_tile, nullptr);
    fw_icons_trim();
}

void fw_letter_of(const char* name, char* out, size_t n) {
    if (n == 0) return;
    out[0] = '\0';
    if (!name || !name[0] || n < 2) return;
    const unsigned char c = static_cast<unsigned char>(name[0]);
    size_t len = c < kUtf8TwoBytes ? 1 : c < kUtf8ThreeBytes ? 2 : c < kUtf8FourBytes ? 3 : 4;
    if (len >= n) len = n - 1;
    if (strnlen(name, len) < len) len = 1;   // a sequence cut short: just its first byte
    memcpy(out, name, len);
    out[len] = '\0';
    if (len == 1 && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
}

void fw_format_mb(uint64_t bytes, char* out, size_t n) {
    const uint64_t tenths = (bytes * kTenths + kMiB / 2) / kMiB;
    snprintf(out, n, "%u.%u MB", static_cast<unsigned>(tenths / kTenths), static_cast<unsigned>(tenths % kTenths));
}

void fw_format_date(int64_t unixSeconds, char* out, size_t n) {
    if (unixSeconds <= 0) {
        snprintf(out, n, "-");
        return;
    }
    const time_t t = static_cast<time_t>(unixSeconds);
    struct tm tm;
    if (!crosspad_gui::fw_text::utc(t, &tm)) {
        snprintf(out, n, "-");
        return;
    }
    strftime(out, n, "%Y-%m-%d", &tm);
}

const char* fw_strip_v(const char* version) { return version && version[0] == 'v' ? version + 1 : (version ? version : ""); }

static bool all_of(const char* b, const char* e, int (*pred)(int)) {
    if (b >= e) return false;
    for (; b < e; ++b)
        if (!pred(static_cast<unsigned char>(*b))) return false;
    return true;
}

void fw_short_version(const char* version, char* out, size_t n) {
    if (!out || n == 0) return;
    const char* v = fw_strip_v(version);
    const char* end = v + strlen(v);
    static constexpr char kDirty[] = "-dirty";
    constexpr size_t kDirtyLen = sizeof kDirty - 1;
    const bool dirty = static_cast<size_t>(end - v) > kDirtyLen && strcmp(end - kDirtyLen, kDirty) == 0;
    if (dirty) end -= kDirtyLen;
    const char* mark = dirty ? "*" : "";
    // git describe: <tag>-<commits since>-g<hash>
    const char* hash = end;
    while (hash > v && hash[-1] != '-') --hash;
    const char* count = hash > v ? hash - 1 : v;   // the '-' before the hash
    while (count > v && count[-1] != '-') --count;
    if (hash > v && *hash == 'g' && all_of(hash + 1, end, isxdigit) && count > v + 1 &&
        all_of(count, hash - 1, isdigit)) {
        snprintf(out, n, "%.*s+%.*s%s", static_cast<int>(count - 1 - v), v, static_cast<int>(hash - 1 - count), count, mark);
        return;
    }
    snprintf(out, n, "%.*s%s", static_cast<int>(end - v), v, mark);
}

const crosspad::FwSlotInfo* fw_views_slots(void) {
    if (s_slotsStale) {
        fwViewService().readSlots(s_slots);
        s_slotsStale = false;
    }
    return s_slots;
}

void fw_views_slots_invalidate(void) { s_slotsStale = true; }

char fw_views_slot_of(const char* pkg, bool* running) {
    if (running) *running = false;
    if (!pkg || !pkg[0]) return 0;
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    for (int i = 0; i < 2; ++i) {
        if (crosspad_gui::fw_text::casecmp(slots[i].package, pkg) != 0) continue;   // FATFS names: case-insensitive
        if (running) *running = slots[i].running;
        return slots[i].label;
    }
    return 0;
}

static void normalize(const char* in, char* out, size_t n) {   // "Pad Mixer", "pad-mixer" -> "padmixer"
    size_t o = 0;
    for (; *in && o + 1 < n; ++in) {
        char c = *in;
        if (c == ' ' || c == '-' || c == '_') continue;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        out[o++] = c;
    }
    out[o] = '\0';
}

crosspad_gui::ILvglApp* fw_running_app(const char* appId) {
    static constexpr size_t kNormMax = 32;
    if (!appId) return nullptr;
    char want[kNormMax];
    normalize(appId, want, sizeof want);
    for (const auto& app : crosspad_gui::AppOrchestrator::getInstance().getApps()) {
        if (!app || !app->getName()) continue;
        char have[kNormMax];
        normalize(app->getName(), have, sizeof have);
        if (strcmp(want, have) == 0) return app.get();
    }
    return nullptr;
}

bool fw_views_focus_first(lv_obj_t* scope, lv_group_t* group) {
    if (!scope || !group || lv_obj_has_flag(scope, LV_OBJ_FLAG_HIDDEN)) return false;   // nor anything under it
    if (lv_obj_get_group(scope) == group) {
        lv_group_focus_obj(scope);
        return true;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(scope); ++i)
        if (fw_views_focus_first(lv_obj_get_child(scope, static_cast<int32_t>(i)), group)) return true;
    return false;
}

static void offer_network_mode(FwNetTab tab, lv_group_t* group) {
    if (s_offered || fwViewService().networkMode()) return;
    s_offered = true;
    const int64_t now = fwViewService().nowUs();
    if (s_offeredAtUs >= 0 && now - s_offeredAtUs < kReofferGapUs) return;
    s_offeredAtUs = now;
    fwViewService().offerNetworkMode(tab, group);
}

/* The views' lease, taken if not held; a refusal is kept as the reason shown. */
static bool take_lease(void) {
    if (s_lease) return true;
    s_lease = fwViewService().wifiAcquire(kLeaseReason);
    if (s_lease) {
        s_leaseFail[0] = '\0';
    } else {
        crosspad_gui::fw_text::copy(s_leaseFail, crosspad::wifiFailName(fwViewService().wifiFail()),
                sizeof s_leaseFail);
    }
    return s_lease;
}

/* The tab's lease and its own check, once per showing and gap. A trial boot holds both
 * (a crash in the WiFi connect, the radio or TLS would roll a good image back); the poll
 * goes on once the confirm has landed. A Check press is not held and takes the lease itself. */
static void lease_and_check_if_due(FwNetTab tab, lv_group_t* group) {
    if (!s_autoCheckWanted || fwViewService().runningOnTrial()) return;
    s_autoCheckWanted = false;
    if (!take_lease() && fw_updates_is_no_mem(s_leaseFail)) offer_network_mode(tab, group);
    // A refused lease is the reason already shown; a check would only be refused
    // the same way and overwrite the updater's last result with it.
    if (!s_lease) return;
    const int64_t now = fwViewService().nowUs();
    if (s_lastAutoCheckUs >= 0 && now - s_lastAutoCheckUs < kAutoCheckGapUs) return;
    if (fwViewService().updaterBusy() || fwViewService().updaterState() == FwUpdaterState::ReadyToRestart) return;
    s_lastAutoCheckUs = now;
    /* A refusal is shown passively, as the reason: only no_mem leads to a
     * question, nothing else is offered unasked. "busy" is not news. */
    if (fwViewService().checkStart(s_autoRefusal, sizeof s_autoRefusal) || strcmp(s_autoRefusal, kBusy) == 0)
        s_autoRefusal[0] = '\0';
    else if (fw_updates_is_no_mem(s_autoRefusal))
        offer_network_mode(tab, group);
}

void fw_views_tab_shown(FwNetTab tab, lv_group_t* group) {
    s_holding[tab] = true;
    s_shownTab = tab;
    s_shownGroup = group;
    s_offered = false;   // a new showing: one offer at most
    s_autoCheckWanted = true;
    lease_and_check_if_due(tab, group);
}

void fw_views_tab_closed(FwNetTab tab) {
    s_holding[tab] = false;
    for (bool h : s_holding)
        if (h) return;
    if (s_lease) fwViewService().wifiRelease();
    s_lease = false;
    s_autoCheckWanted = false;
    s_autoRefusal[0] = '\0';
    s_shownGroup = nullptr;
}

bool fw_views_check_now(FwNetTab tab, lv_group_t* group) {
    s_offered = false;   // a press is a request of its own
    s_offeredAtUs = -1;
    s_autoRefusal[0] = '\0';
    // What refused the lease when the tab was shown (WiFi off, memory) may be
    // gone now. The check's own lease is its job's: refused, it ends failed with
    // the reason in the status row, and no_mem is offered by fw_actions_tick().
    if (s_holding[tab]) take_lease();
    s_lastAutoCheckUs = fwViewService().nowUs();
    char why[kFwuErrorMax];
    if (fwViewService().checkStart(why, sizeof why)) {
        fw_actions_track_check(tab);
        return true;
    }
    fw_action_refused(why, tab, group);
    return false;
}

const char* fw_views_wifi_reason(void) {
    if (!s_lease) return s_leaseFail;
    if (s_autoRefusal[0] && !fwViewService().updaterBusy()) return s_autoRefusal;
    if (fwViewService().wifiState() != crosspad::WifiLinkState::Failed) return "";
    return crosspad::wifiFailName(fwViewService().wifiFail());
}

void fw_views_want_store(bool want) {
    if (want) {
        if (s_storeUsers++ == 0) fwViewService().loadStore();
    } else if (s_storeUsers > 0 && --s_storeUsers == 0) {
        fwViewService().dropStore();
    }
}

void fw_views_acquire(void) {
    if (s_users++ == 0) {
        styles_init();
        s_slotsStale = true;
        s_wasBusy = fwViewService().updaterBusy();
        s_wasFlow = fwViewService().flowActive();
    }
    fwViewService().dataOpen();
}

void fw_views_release(void) {
    if (s_users > 0 && --s_users == 0) fw_icons_drop_all();
    fwViewService().dataClose();
}

void fw_views_poll(void) {
    const uint32_t now = lv_tick_get();
    if (now == s_lastPollTick) return;
    s_lastPollTick = now;
    fwViewService().dataPoll();
    const bool busy = fwViewService().updaterBusy();
    const bool flow = fwViewService().flowActive();
    if ((s_wasBusy && !busy) || (s_wasFlow && !flow)) {
        // A check rewrote the cache, a download added a package, an install moved a slot.
        s_slotsStale = true;
        ++s_updaterGen;
        fwViewService().scanLibrary();
        if (s_storeUsers > 0) fwViewService().loadStore();
    }
    s_wasBusy = busy;
    s_wasFlow = flow;
    // The radio's own memory gate can refuse after the lease was granted. With
    // a kit card open the offer gives the encoder back to the card (nullptr:
    // the group it had), not to the tab under it.
    if (s_lease && s_shownGroup && fw_updates_is_no_mem(fw_views_wifi_reason()))
        offer_network_mode(s_shownTab, fw_kit_card_is_open() ? nullptr : s_shownGroup);
    if (s_shownGroup) lease_and_check_if_due(s_shownTab, s_shownGroup);
    fw_actions_tick();
    fw_kit_card_refresh();
}

uint32_t fw_views_updater_gen(void) { return s_updaterGen; }

namespace crosspad_gui {

static IFwViewService* s_service = nullptr;

void setFwViewService(IFwViewService* service) { s_service = service; }

bool hasFwViewService() { return s_service != nullptr; }

IFwViewService& fwViewService() {
    assert(s_service != nullptr && "Firmware view service not set! Call setFwViewService() first.");
    return *s_service;
}

} // namespace crosspad_gui

void fw_views_job_started(void) {
    s_wasBusy = true;
    s_autoRefusal[0] = '\0';
}

#endif // USE_LVGL
