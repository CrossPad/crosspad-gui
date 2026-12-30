// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_sd_kits.h"
#include "crosspad-gui/components/nav_group.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/fw/IFwViewService.h"
#include "crosspad-gui/fw/fw_actions.h"
#include "crosspad-gui/fw/fw_kit_card.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad/fw/Semver.hpp"
#include "fw_text.h"
#include "crosspad-gui/design/cp_scale.h"

using crosspad_gui::FwLibItem;
using crosspad_gui::FwLibrarySnap;
using crosspad_gui::FwUpdaterState;
using crosspad_gui::fwViewService;
using crosspad_gui::kFwLibMax;
using crosspad_gui::kFwNetTabStore;
using crosspad_gui::kFwuKitMax;
using crosspad_gui::kFwuVersionMax;

static constexpr size_t kSlots = 2;
static constexpr size_t kItemsMax = kFwLibMax + kSlots;   // every package, and a slot image the card has no copy of
static constexpr size_t kMetaMax = 64;
static constexpr size_t kShortVersionMax = 24;
static constexpr uint32_t kTickMs = 250;
/* A first scan that found no memory (for its snapshot or the worker) is asked
 * again, waiting twice as long each time, then the section says so. */
static constexpr uint8_t kScanTries = 4;
static constexpr uint32_t kScanRetryMs = 1000;

namespace {
struct Row {
    FwLibItem item;                                  // the kit's newest version, slots merged in
    char runningVersion[crosspad::kFwPkgVersionMax];   // this kit's version running now when it is not `item`, else "" (sorts it beside the running row)
    char update[kShortVersionMax];   // the cached catalog's newer version of the kit (its channel), short; "" when none
};

struct SdKits {
    lv_obj_t* grid;      // the kits' tiles; null once LVGL deleted it with its screen
    lv_obj_t* status;
    lv_group_t* group;
    lv_timer_t* timer;
    uint32_t libGen;
    uint32_t updaterGen;
    uint32_t storeGen;
    bool built;
    bool card;   ///< cardPresent() as the page last showed it
    bool unreadable;   ///< cardUnreadable() likewise: which line an absent card gets
    uint8_t scanTries;
    uint32_t lastScanTick;
    size_t rowCount;
    size_t boardCount;   // rows[0 .. boardCount) are in a slot: "On this board"
    Row rows[kItemsMax];
    FwLibItem scratch[kItemsMax];   // the card's items with the slots merged in, before grouping by kit
    crosspad::FwOwned owned[kItemsMax];   // one kit's copies, asked of the catalog
};
}  // namespace

/* PSRAM: ~14 kB that nothing on this screen needs fast. */
CROSSPAD_GUI_PSRAM_BSS static SdKits s;
static bool s_open;

static char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

static int compare_names(const char* a, const char* b) {
    for (;; ++a, ++b) {
        const char ca = ascii_lower(*a);
        const char cb = ascii_lower(*b);
        if (ca != cb || !ca) return static_cast<unsigned char>(ca) - static_cast<unsigned char>(cb);
    }
}

static bool usable(const FwLibItem& it) {
    return it.complete && (it.verdict == crosspad::FwPkgVerdict::Ok || it.verdict == crosspad::FwPkgVerdict::UnknownBuild);
}

/* The rows a kit groups under: its kit id, or -- an image without one -- its own name. */
static const char* key_of(const FwLibItem& it) { return it.kit[0] ? it.kit : it.name; }

/* Which of two items of one kit the row shows: a usable one, then the newer,
 * then the one running (the same version on the card and in a slot). */
static bool better(const FwLibItem& a, const FwLibItem& b) {
    if (usable(a) != usable(b)) return usable(a);
    const int byVersion = crosspad::compareVersionText(a.version, b.version);
    if (byVersion != 0) return byVersion > 0;
    if (a.running != b.running) return a.running;
    return a.slot && !b.slot;
}

/* The running kit first, the other slot's second (both "On this board"), then
 * the card: the running kit's newer version leading it, then the rest. */
static int rank(const Row& r) {
    if (r.item.running) return 0;
    if (r.item.slot) return 1;
    return r.runningVersion[0] ? 2 : 3;
}

static bool before(const Row& a, const Row& b) {
    const int ra = rank(a);
    const int rb = rank(b);
    if (ra != rb) return ra < rb;
    const int byName = compare_names(a.item.displayName, b.item.displayName);
    if (byName != 0) return byName < 0;
    return strcmp(a.item.name, b.item.name) < 0;
}

/* The card's items with the slots on them, and an item of its own for each
 * slot image whose package is not on the card (a board flashed over USB). */
static size_t collect(const FwLibrarySnap& lib) {
    size_t n = 0;
    for (size_t i = 0; i < lib.count && n < kItemsMax; ++i) {
        FwLibItem& it = s.scratch[n++];
        it = lib.items[i];
        it.slot = 0;
        it.running = false;
        it.slotState = crosspad::FwSlotState::Empty;
    }
    const size_t onCard = n;
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    for (size_t k = 0; k < kSlots; ++k) {
        const crosspad::FwSlotInfo& sl = slots[k];
        if (sl.state == crosspad::FwSlotState::Empty) continue;
        bool found = false;
        // FATFS names compare case-insensitively, as the cleanup compares them.
        for (size_t i = 0; i < onCard && sl.package[0]; ++i) {
            if (crosspad_gui::fw_text::casecmp(s.scratch[i].name, sl.package) != 0) continue;
            s.scratch[i].slot = sl.label;
            s.scratch[i].running = sl.running;
            s.scratch[i].slotState = sl.state;
            found = true;
        }
        if (found || n >= kItemsMax) continue;
        FwLibItem& it = s.scratch[n++];
        it = FwLibItem{};
        crosspad_gui::fw_text::copy(it.kit, sl.kit, sizeof it.kit);
        crosspad_gui::fw_text::copy(it.version, fw_strip_v(sl.version), sizeof it.version);
        if (it.kit[0]) crosspad::fwCopyText(it.displayName, sizeof it.displayName, it.kit);
        else snprintf(it.displayName, sizeof it.displayName, "Slot %c", sl.label);
        if (!it.kit[0]) snprintf(it.name, sizeof it.name, "slot-%c", sl.label);   // a key of its own
        it.verdict = crosspad::FwPkgVerdict::Ok;
        it.complete = true;
        it.slot = sl.label;
        it.running = sl.running;
        it.slotState = sl.state;
    }
    return n;
}

/* One row per kit: its best item, and the version of it running now when that is another. */
static void group_rows(size_t n) {
    s.rowCount = 0;
    for (size_t i = 0; i < n; ++i) {
        const FwLibItem& it = s.scratch[i];
        Row* row = nullptr;
        for (size_t r = 0; r < s.rowCount; ++r)
            if (strcmp(key_of(s.rows[r].item), key_of(it)) == 0) row = &s.rows[r];
        if (!row) {
            row = &s.rows[s.rowCount++];
            *row = Row{};
            row->item = it;
        } else if (better(it, row->item)) {
            row->item = it;
        }
    }
    // A slot image is never folded away: the other slot's older (or dev) build
    // of a kit stays one click away, as a switch.
    for (size_t i = 0; i < n && s.rowCount < kItemsMax; ++i) {
        const FwLibItem& it = s.scratch[i];
        if (!it.slot) continue;
        bool shown = false;
        for (size_t r = 0; r < s.rowCount && !shown; ++r)
            shown = s.rows[r].item.slot == it.slot && strcmp(key_of(s.rows[r].item), key_of(it)) == 0;
        if (shown) continue;
        Row& row = s.rows[s.rowCount++];
        row = Row{};
        row.item = it;
    }
    for (size_t r = 0; r < s.rowCount; ++r) {
        Row& row = s.rows[r];
        // A slot image the card has no package of is named by its kit id: the
        // card's package of that kit knows the kit's display name.
        if (!row.item.onCard && row.item.kit[0]) {
            for (size_t i = 0; i < n; ++i) {
                if (s.scratch[i].onCard && strcmp(s.scratch[i].kit, row.item.kit) == 0) {
                    std::memcpy(row.item.displayName, s.scratch[i].displayName, sizeof row.item.displayName);
                    break;
                }
            }
        }
        if (row.item.running || row.item.slot) continue;
        for (size_t i = 0; i < n; ++i) {
            const FwLibItem& it = s.scratch[i];
            if (it.running && strcmp(key_of(it), key_of(row.item)) == 0)
                crosspad_gui::fw_text::copy(row.runningVersion, it.version, sizeof row.runningVersion);
        }
    }
    for (size_t i = 1; i < s.rowCount; ++i) {   // insertion sort: 34 rows at most, stable
        const Row v = s.rows[i];
        size_t j = i;
        for (; j > 0 && before(v, s.rows[j - 1]); --j) s.rows[j] = s.rows[j - 1];
        s.rows[j] = v;
    }
}

/* The package the updater is downloading into right now. */
static bool downloading_into(const char* name) {
    if (fwViewService().updaterState() != FwUpdaterState::Downloading) return false;
    char kit[kFwuKitMax];
    char version[kFwuVersionMax];
    char target[crosspad::kFwPackageNameMax];
    fwViewService().updaterTargetKit(kit, sizeof kit);
    fwViewService().updaterTarget(version, sizeof version);
    crosspad::fwPackageName(kit, version, target, sizeof target);
    return strcmp(target, name) == 0;
}

/* How a tile reads: the version and the state under the name, the edge. A
 * tile's line is ~90 px of montserrat_10 (~16 characters), so a build between
 * tags is shortened (fw_short_version) and community is the Store's mark. */
struct TileLook {
    char meta[kMetaMax];
    char note[kMetaMax];
    bool dim;          // cannot be run as it is
    FwEdge edge;
};

static void look_of(const Row& r, TileLook* out) {
    const FwLibItem& it = r.item;
    *out = TileLook{};
    char v[kShortVersionMax];
    fw_short_version(it.version, v, sizeof v);
    if (it.onCard && !it.complete) {
        if (downloading_into(it.name)) snprintf(out->meta, sizeof out->meta, LV_SYMBOL_DOWNLOAD " %u %%", static_cast<unsigned>(fwViewService().updaterProgress()));
        else snprintf(out->meta, sizeof out->meta, LV_SYMBOL_DOWNLOAD " incomplete");
        out->dim = true;
        return;
    }
    if (!usable(it)) {
        snprintf(out->meta, sizeof out->meta, "%s", crosspad::fwPkgVerdictText(it.verdict));
        out->dim = true;
        return;
    }
    if (it.slot && it.slotState == crosspad::FwSlotState::RolledBack) {
        snprintf(out->meta, sizeof out->meta, LV_SYMBOL_WARNING " did not start");   // last time, in slot it.slot
        out->dim = true;
        out->edge = FwEdge::Warn;
        return;
    }
    int o = 0;
    if (it.running) o = snprintf(out->meta, sizeof out->meta, LV_SYMBOL_PLAY " %s", v[0] ? v : "-");
    else if (it.slot) o = snprintf(out->meta, sizeof out->meta, "%s \xC2\xB7 slot %c", v[0] ? v : "-", it.slot);
    else if (r.runningVersion[0]) o = snprintf(out->meta, sizeof out->meta, "%s \xC2\xB7 newer", v);   // than the one running
    else o = snprintf(out->meta, sizeof out->meta, "%s", v[0] ? v : "-");
    if (it.community && o > 0 && static_cast<size_t>(o) < sizeof out->meta)
        o += snprintf(out->meta + o, sizeof out->meta - static_cast<size_t>(o), " " LV_SYMBOL_WARNING);   // as the Store marks it
    if (it.pinned && o > 0 && static_cast<size_t>(o) < sizeof out->meta)
        snprintf(out->meta + o, sizeof out->meta - static_cast<size_t>(o), " " LV_SYMBOL_SAVE);
    if (it.running) out->edge = FwEdge::Primary;
    else if (it.community) out->edge = FwEdge::Warn;
    if (r.update[0]) snprintf(out->note, sizeof out->note, LV_SYMBOL_RIGHT " %s available", r.update);
}

static FwTarget target_of(const FwLibItem& it) {
    FwTarget t{};
    crosspad_gui::fw_text::copy(t.kit, it.kit, sizeof t.kit);
    crosspad_gui::fw_text::copy(t.version, it.version, sizeof t.version);
    if (it.onCard) crosspad_gui::fw_text::copy(t.pkg, it.name, sizeof t.pkg);
    else t.slot = it.slot;   // a slot image only: the card finds it by its slot
    t.community = it.community;
    t.unknownBuild = it.verdict == crosspad::FwPkgVerdict::UnknownBuild;
    t.stmProtoOlder = it.stmProtoOlder;
    return t;
}

static const Row* row_at(uint32_t index) { return index < s.rowCount ? &s.rows[index] : nullptr; }

static void fill_cb(lv_obj_t* tile, uint32_t index, void*) {
    const Row* r = row_at(index);
    if (!r) return;
    TileLook look;
    look_of(*r, &look);
    FwTileView view{r->item.displayName, look.meta, look.dim};
    view.edge = look.edge;
    view.note = look.note;
    fw_tile_show(tile, index, view);
}

/* Run the kit: what the other slot holds is switched to, what only the card
 * holds is installed into the other slot first. A rolled-back slot whose
 * package is on the card is written afresh -- the cure a retry is not. */
static void clicked_cb(uint32_t index, void*) {
    const Row* r = row_at(index);
    if (!r) return;
    const FwLibItem& it = r->item;
    if (it.running) {
        ui_toast_show("Running now", kFwToastMs, UI_TOAST_INFO);
        return;
    }
    if (!usable(it)) {
        ui_toast_show(it.onCard && !it.complete ? "Not downloaded yet - Firmware > Updates" : crosspad::fwPkgVerdictText(it.verdict),
                      kFwToastMs, UI_TOAST_WARNING);
        return;
    }
    if (fwViewService().updaterBusy() || fwViewService().flowActive()) {
        ui_toast_show("Busy - try again in a moment", kFwToastMs, UI_TOAST_INFO);
        return;
    }
    const bool rolledBack = it.slot && it.slotState == crosspad::FwSlotState::RolledBack;
    crosspad_gui::FwCardAct act;
    if (it.slot && !(rolledBack && it.onCard)) act = crosspad_gui::kFwActRun;
    else act = crosspad_gui::kFwActInstallRun;
    fw_action_start(act, target_of(it), kFwNetTabStore, s.group);
}

/* A long press: the kit card (pin, delete, details), opened on the release. */
static void held_cb(uint32_t index, void*) {
    if (const Row* r = row_at(index)) fw_kit_card_open(target_of(r->item), kFwNetTabStore);
}

static void selected_cb(uint32_t index, void*) {
    const Row* r = row_at(index);
    fwViewService().uiSel(r ? static_cast<int32_t>(index) : -1, r ? r->item.kit : nullptr, r ? r->item.version : nullptr);
}

static bool icon_for(uint32_t index, FwIconKey* key) {
    const Row* r = row_at(index);
    if (!r || r->item.icon == crosspad_gui::FwIconSrc::None) return false;
    if (r->item.icon == crosspad_gui::FwIconSrc::Package) crosspad_gui::fw_text::copy(key->pkg, r->item.name, sizeof key->pkg);
    crosspad_gui::fw_text::copy(key->kit, r->item.kit, sizeof key->kit);
    crosspad_gui::fw_text::copy(key->version, r->item.version, sizeof key->version);
    return true;
}

static void window_cb(void*) {
    if (s.grid) fw_tile_icons_sync(s.grid, icon_for);
}

static void grid_deleted_cb(lv_event_t*) { s.grid = nullptr; }

static bool is_beta(const char* kit, void*) { return fwViewService().channelBeta(kit); }

/* Each row's kit against the cached catalog (no network): a version newer than
 * every copy the board and the card hold, in the kit's channel, is the row's update. */
static void mark_updates(size_t n) {
    const crosspad::FwStore* store = fwViewService().store();
    for (size_t r = 0; r < s.rowCount; ++r) {
        Row& row = s.rows[r];
        row.update[0] = '\0';
        if (!store || !row.item.kit[0]) continue;
        crosspad::FwOwned* owned = s.owned;
        size_t count = 0;
        for (size_t i = 0; i < n; ++i) {
            const FwLibItem& it = s.scratch[i];
            if (strcmp(it.kit, row.item.kit) != 0) continue;
            crosspad_gui::fw_text::copy(owned[count].kit, it.kit, sizeof owned[count].kit);
            crosspad_gui::fw_text::copy(owned[count].version, it.version, sizeof owned[count].version);
            ++count;
        }
        crosspad::FwUpdateRow up;
        if (crosspad::fwStoreUpdates(*store, owned, count, is_beta, nullptr, &up, 1) == 1)
            fw_short_version(fw_strip_v(store->kits[up.kit].versions[up.version].version), row.update, sizeof row.update);
    }
}

/* Why the card's packages are not listed. An unreadable card may also be one
 * with a bad contact, so the line does not name exFAT. */
static const char* no_card_text(void) {
    return s.unreadable ? "Card not readable: format it as FAT32" : "No SD card inserted";
}

static void rebuild(void) {
    FwLibrarySnap* lib = fwViewService().library();
    if (!lib || !s.grid) return;
    const size_t items = collect(*lib);
    group_rows(items);
    mark_updates(items);
    s.boardCount = 0;
    while (s.boardCount < s.rowCount && s.rows[s.boardCount].item.slot) ++s.boardCount;
    crosspad_gui::TileGridSection sections[2];
    uint8_t n = 0;
    if (s.boardCount) sections[n++] = {"ON THIS BOARD", static_cast<uint32_t>(s.boardCount)};
    if (s.rowCount > s.boardCount) sections[n++] = {"ON THE SD CARD", static_cast<uint32_t>(s.rowCount - s.boardCount)};
    crosspad_gui::ui_tile_grid_set_sections(s.grid, sections, n);   // keeps the selection, clamped
    crosspad_gui::ui_tile_grid_refill_all(s.grid);
    // Without a card the slots' images are still listed: the line says why nothing else is.
    if (s.card) {
        lv_obj_add_flag(s.status, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(s.status, no_card_text());
        lv_obj_remove_flag(s.status, LV_OBJ_FLAG_HIDDEN);
    }
    fwViewService().uiItems(static_cast<uint32_t>(s.rowCount));
    window_cb(nullptr);
}

/* The encoder onto the first kit once there are kits, unless it is on
 * something of the caller's already (an app key of More's). */
static void focus_first_tile(void) {
    if (!s.group || !s.grid || s.rowCount == 0) return;
    lv_obj_t* f = lv_group_get_focused(s.group);
    if (f && lv_obj_get_parent(f) != s.grid) return;
    crosspad_gui::ui_tile_grid_select(s.grid, 0, true);
}

/* No snapshot and nothing on its way: the scan failed or was never queued. */
static void retry_first_scan(void) {
    if (fwViewService().library() || fwViewService().dataBusy()) return;
    if (s.scanTries >= kScanTries) {
        lv_label_set_text(s.status, s.card ? "Could not read the SD card" : no_card_text());
        return;
    }
    if (lv_tick_elaps(s.lastScanTick) < (kScanRetryMs << (s.scanTries - 1))) return;
    ++s.scanTries;
    s.lastScanTick = lv_tick_get();
    fwViewService().scanLibrary();
}

static void tick_cb(lv_timer_t*) {
    if (!s_open || !s.grid) return;
    fw_views_poll();   // the card's answers, a kit card's refresh, a pending press's outcome
    const uint32_t gen = fwViewService().libraryGen();
    const uint32_t updaterGen = fw_views_updater_gen();
    const uint32_t storeGen = fwViewService().storeGen();
    const bool card = fwViewService().cardPresent();
    const bool unreadable = fwViewService().cardUnreadable();
    if (card != s.card || unreadable != s.unreadable) {   // a card went in or came out: its packages appear or go
        s.card = card;
        s.unreadable = unreadable;
        s.built = false;
        fwViewService().scanLibrary();
    }
    if (gen != s.libGen || updaterGen != s.updaterGen || storeGen != s.storeGen || !s.built) {
        if (!fwViewService().library()) {
            retry_first_scan();
            return;
        }
        s.libGen = gen;
        s.updaterGen = updaterGen;
        s.storeGen = storeGen;
        const bool first = !s.built;
        s.built = true;
        rebuild();
        if (first) focus_first_tile();
        return;
    }
    // A download's percentage; tiles whose text did not change repaint nothing.
    if (fwViewService().updaterState() == FwUpdaterState::Downloading) crosspad_gui::ui_tile_grid_refill_all(s.grid);
    window_cb(nullptr);   // icons the worker's full queue refused before are asked again
}

void fw_sd_kits_build(lv_obj_t* parent, lv_group_t* group) {
    if (s_open || !parent || !crosspad_gui::hasFwViewService()) return;
    s_open = true;
    fw_views_acquire();
    fw_views_want_store(true);   // the cached catalog: which kits have a newer version
    memset(&s, 0, sizeof s);   // in place: a value-initialised temporary would be ~14 kB of the LVGL task's stack
    s.group = group;
    s.status = lv_label_create(parent);
    lv_obj_add_style(s.status, fw_views_dim_style(), 0);
    s.card = fwViewService().cardPresent();
    s.unreadable = fwViewService().cardUnreadable();
    lv_label_set_text(s.status, s.card ? "Reading the SD card..." : no_card_text());
    crosspad_gui::TileGridConfig cfg;
    cfg.fill = fill_cb;
    cfg.clicked = clicked_cb;
    cfg.held = held_cb;
    cfg.selected = selected_cb;
    cfg.window = window_cb;
    cfg.emptyText = "No firmware on the SD card";
    s.grid = fw_grid_create(parent, group, cfg, 0);
    lv_obj_set_flex_grow(s.grid, 1);   // the rest of the column, whatever the caller put above
    lv_obj_add_event_cb(s.grid, grid_deleted_cb, LV_EVENT_DELETE, nullptr);
    fwViewService().uiTab("more");
    fwViewService().uiItems(0);
    s.libGen = fwViewService().libraryGen();
    s.updaterGen = fw_views_updater_gen();
    s.storeGen = fwViewService().storeGen();
    s.scanTries = 1;
    s.lastScanTick = lv_tick_get();
    fwViewService().scanLibrary();
    s.timer = lv_timer_create(tick_cb, kTickMs, nullptr);
}

lv_obj_t* fw_sd_kits_grid(void) { return s_open ? s.grid : nullptr; }

void fw_sd_kits_close(void) {
    if (!s_open) return;
    s_open = false;
    if (s.timer) lv_timer_delete(s.timer);
    fw_actions_forget();   // first: an open confirm hands the encoder back to the card it came from
    fw_kit_card_close();
    if (s.grid) {
        lv_obj_remove_event_cb(s.grid, grid_deleted_cb);
        fw_tile_icons_release(s.grid);
    }
    memset(&s, 0, sizeof s);
    fwViewService().uiReset();
    fw_views_want_store(false);
    fw_views_release();
}

/* "Load App from SD": the tiles as an app's page. */
static lv_group_t* s_appGroup;

lv_obj_t* fw_sd_app_create(lv_obj_t* parent) {
    lv_obj_t* root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(root, kFwBg, 0);
    lv_obj_set_style_pad_all(root, CP_S(kFwPad), 0);
    lv_obj_set_style_pad_row(root, CP_S(kFwPad), 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    fw_page_head(root, FW_SD_APP_NAME, "hold a kit: details");
    s_appGroup = crosspad_gui::nav_group_open();
    fw_sd_kits_build(root, s_appGroup);
    return root;
}

void fw_sd_app_destroy(lv_obj_t* root) {
    fw_sd_kits_close();
    crosspad_gui::nav_group_close(s_appGroup);
    if (root) lv_obj_delete_async(root);
}

#endif // USE_LVGL
