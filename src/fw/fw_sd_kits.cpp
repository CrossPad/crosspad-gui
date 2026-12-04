// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_sd_kits.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/fw/IFwViewService.h"
#include "crosspad-gui/fw/fw_actions.h"
#include "crosspad-gui/fw/fw_kit_card.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad/fw/Semver.hpp"
#include "fw_text.h"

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
static constexpr int32_t kRowH = 32;
static constexpr int32_t kRadius = 5;
static constexpr int32_t kTextInset = 10;
static constexpr uint32_t kTickMs = 250;
/* A first scan that found no memory (for its snapshot or the worker) is asked
 * again, waiting twice as long each time, then the section says so. */
static constexpr uint8_t kScanTries = 4;
static constexpr uint32_t kScanRetryMs = 1000;

/* As More's own rows (mode_more.cpp): one list, one look. */
static const lv_color_t kRowColor = lv_color_hex(0x20242A);
static const lv_color_t kText = lv_color_hex(0xE8EAED);
static const lv_color_t kDim = lv_color_hex(0x7B828B);

namespace {
struct Row {
    FwLibItem item;                                  // the kit's newest version, slots merged in
    char runningVersion[crosspad::kFwPkgVersionMax];   // this kit's version running now when it is not `item`, else "" (sorts it beside the running row)
};

struct SdKits {
    lv_obj_t* box;       // the section's rows, after More's app rows
    lv_obj_t* status;
    lv_group_t* group;
    lv_timer_t* timer;
    uint32_t libGen;
    uint32_t updaterGen;
    bool built;
    uint8_t scanTries;
    uint32_t lastScanTick;
    int32_t heldRow;     // the row a long press is on, until it is released; -1 none
    size_t rowCount;
    Row rows[kItemsMax];
    FwLibItem scratch[kItemsMax];   // the card's items with the slots merged in, before grouping by kit
};
}  // namespace

/* PSRAM: ~11 kB that nothing on this screen needs fast. */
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

/* Slot rank: the running kit first, the other slot's second, then the rest. */
static int rank(const Row& r) {
    if (r.item.running || r.runningVersion[0]) return 0;
    return r.item.slot ? 1 : 2;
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

static void meta_of(const Row& r, char* out, size_t n, bool* dim) {
    const FwLibItem& it = r.item;
    *dim = false;
    if (it.onCard && !it.complete) {
        if (downloading_into(it.name)) snprintf(out, n, LV_SYMBOL_DOWNLOAD " %u %%", static_cast<unsigned>(fwViewService().updaterProgress()));
        else snprintf(out, n, "incomplete");
        *dim = true;
        return;
    }
    if (!usable(it)) {
        snprintf(out, n, "%s", crosspad::fwPkgVerdictText(it.verdict));
        *dim = true;
        return;
    }
    if (it.slot && it.slotState == crosspad::FwSlotState::RolledBack) {
        snprintf(out, n, "%s  %c " LV_SYMBOL_WARNING " rolled back", it.version, it.slot);   // it did not start last time
        *dim = true;
        return;
    }
    char where[24] = "";
    if (it.running) snprintf(where, sizeof where, "  " LV_SYMBOL_PLAY "%c", it.slot);
    else if (it.slot) snprintf(where, sizeof where, "  %c", it.slot);
    else if (r.runningVersion[0]) snprintf(where, sizeof where, "  newer");   // than the running row above it
    snprintf(out, n, "%s%s%s%s", it.version[0] ? it.version : "-", where, it.community ? "  " LV_SYMBOL_WARNING : "",
             it.pinned ? "  " LV_SYMBOL_SAVE : "");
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

static const Row* row_of(lv_event_t* e) {
    const auto i = static_cast<size_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    return i < s.rowCount ? &s.rows[i] : nullptr;
}

/* Run the kit: what the other slot holds is switched to, what only the card
 * holds is installed into the other slot first. A rolled-back slot whose
 * package is on the card is written afresh -- the cure a retry is not. */
static void row_clicked_cb(lv_event_t* e) {
    const Row* r = row_of(e);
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

/* The card opens when the hold ends, not when it is recognised: opened under
 * a held encoder, the release would land on the card's Back (the encoder's
 * release clicks whatever its group has focused by then) and close it again. */
static void row_long_pressed_cb(lv_event_t* e) {
    s.heldRow = static_cast<int32_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
}

static void row_released_cb(lv_event_t* e) {
    const auto i = static_cast<int32_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    if (s.heldRow != i) return;
    s.heldRow = -1;
    if (const Row* r = row_of(e)) fw_kit_card_open(target_of(r->item), kFwNetTabStore);
}

static lv_obj_t* row_create(size_t i) {
    const Row& r = s.rows[i];
    lv_obj_t* row = lv_button_create(s.box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), kRowH);
    lv_obj_set_style_radius(row, kRadius, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(row, kRowColor, 0);
    lv_obj_set_style_bg_color(row, lv_color_lighten(kRowColor, 40), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(row, kText, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_width(row, 2, LV_STATE_FOCUS_KEY);
    void* user = reinterpret_cast<void*>(static_cast<uintptr_t>(i));
    lv_obj_add_event_cb(row, row_clicked_cb, LV_EVENT_SHORT_CLICKED, user);
    lv_obj_add_event_cb(row, row_long_pressed_cb, LV_EVENT_LONG_PRESSED, user);
    lv_obj_add_event_cb(row, row_released_cb, LV_EVENT_RELEASED, user);

    char meta[kMetaMax];
    bool dim = false;
    meta_of(r, meta, sizeof meta, &dim);
    lv_obj_t* name = lv_label_create(row);
    lv_obj_set_style_text_color(name, dim ? kDim : kText, 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name, LV_PCT(50));
    lv_label_set_text(name, r.item.displayName);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, kTextInset, 0);
    lv_obj_remove_flag(name, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* m = lv_label_create(row);
    lv_obj_add_style(m, fw_views_text_style(), 0);
    lv_obj_set_style_text_color(m, kDim, 0);
    lv_label_set_text(m, meta);
    lv_obj_align(m, LV_ALIGN_RIGHT_MID, -kTextInset, 0);
    lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
    if (s.group) lv_group_add_obj(s.group, row);
    return row;
}

/* The row the encoder is on, -1 when it is elsewhere. */
static int32_t focused_row(void) {
    lv_obj_t* f = s.group ? lv_group_get_focused(s.group) : nullptr;
    return f && lv_obj_get_parent(f) == s.box ? lv_obj_get_index(f) : -1;
}

static void rebuild(void) {
    FwLibrarySnap* lib = fwViewService().library();
    if (!lib) return;
    const int32_t wasRow = focused_row();
    group_rows(collect(*lib));
    s.heldRow = -1;
    lv_obj_clean(s.box);   // from the timer, never an event of these rows: deleting them now is safe
    for (size_t i = 0; i < s.rowCount; ++i) row_create(i);
    lv_obj_add_flag(s.status, LV_OBJ_FLAG_HIDDEN);
    if (s.rowCount == 0) {
        lv_label_set_text(s.status, "No firmware on the SD card");
        lv_obj_remove_flag(s.status, LV_OBJ_FLAG_HIDDEN);
    }
    if (wasRow >= 0 && s.rowCount > 0) {
        const auto last = static_cast<int32_t>(s.rowCount) - 1;
        lv_group_focus_obj(lv_obj_get_child(s.box, wasRow < last ? wasRow : last));
    }
    fwViewService().uiItems(static_cast<uint32_t>(s.rowCount));
}

/* No snapshot and nothing on its way: the scan failed or was never queued. */
static void retry_first_scan(void) {
    if (fwViewService().library() || fwViewService().dataBusy()) return;
    if (s.scanTries >= kScanTries) {
        lv_label_set_text(s.status, "Could not read the SD card");
        return;
    }
    if (lv_tick_elaps(s.lastScanTick) < (kScanRetryMs << (s.scanTries - 1))) return;
    ++s.scanTries;
    s.lastScanTick = lv_tick_get();
    fwViewService().scanLibrary();
}

static void tick_cb(lv_timer_t*) {
    if (!s_open) return;
    fw_views_poll();   // the card's answers, a kit card's refresh, a pending press's outcome
    const uint32_t gen = fwViewService().libraryGen();
    const uint32_t updaterGen = fw_views_updater_gen();
    if (gen != s.libGen || updaterGen != s.updaterGen || !s.built) {
        if (!fwViewService().library()) {
            retry_first_scan();
            return;
        }
        s.libGen = gen;
        s.updaterGen = updaterGen;
        s.built = true;
        rebuild();
    }
}

void fw_sd_kits_build(lv_obj_t* list, lv_group_t* group) {
    if (s_open || !list || !crosspad_gui::hasFwViewService()) return;
    s_open = true;
    fw_views_acquire();
    memset(&s, 0, sizeof s);   // in place: a value-initialised temporary would be ~11 kB of the LVGL task's stack
    s.group = group;
    s.heldRow = -1;
    lv_obj_t* head = lv_label_create(list);
    lv_obj_add_style(head, fw_views_text_style(), 0);
    lv_obj_set_style_text_color(head, kDim, 0);
    lv_obj_set_style_pad_top(head, kTextInset / 2, 0);
    lv_label_set_text(head, "FIRMWARE ON THE SD CARD  -  hold for details");
    s.status = lv_label_create(list);
    lv_obj_set_style_text_color(s.status, kDim, 0);
    lv_label_set_text(s.status, "Reading the SD card...");
    s.box = lv_obj_create(list);
    lv_obj_remove_style_all(s.box);
    lv_obj_set_size(s.box, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s.box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s.box, kFwPad, 0);
    fwViewService().uiTab("more");
    fwViewService().uiItems(0);
    s.libGen = fwViewService().libraryGen();
    s.updaterGen = fw_views_updater_gen();
    s.scanTries = 1;
    s.lastScanTick = lv_tick_get();
    fwViewService().scanLibrary();
    s.timer = lv_timer_create(tick_cb, kTickMs, nullptr);
}

void fw_sd_kits_close(void) {
    if (!s_open) return;
    s_open = false;
    if (s.timer) lv_timer_delete(s.timer);
    fw_actions_forget();   // first: an open confirm hands the encoder back to the card it came from
    fw_kit_card_close();
    memset(&s, 0, sizeof s);
    fwViewService().uiReset();
    fw_views_release();
}

#endif // USE_LVGL
