// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_updates_view.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "crosspad-gui/app/ILvglApp.h"
#include "crosspad-gui/components/app_orchestrator.h"
#include "crosspad-gui/components/settings_ui.h"
#include "crosspad-gui/fw/fw_actions.h"
#include "crosspad-gui/fw/fw_app.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad/app/AppVersions.hpp"
#include "crosspad/fw/FwStore.hpp"
#include "fw_text.h"
#include "crosspad-gui/design/cp_scale.h"

using crosspad_gui::FwLibItem;
using crosspad_gui::FwLibrarySnap;
using crosspad_gui::FwUpdaterState;
using crosspad_gui::fwViewService;
using crosspad_gui::kFwLibMax;
using crosspad_gui::kFwNetTabUpdates;
using crosspad_gui::kFwuErrorMax;
using crosspad_gui::kFwuVersionMax;

static constexpr size_t kStatusMax = 112;
static constexpr size_t kRowTextMax = 96;
static constexpr size_t kDateMax = 16;     // "2026-10-02"
static constexpr size_t kCheckedMax = sizeof "checked " + kDateMax;   // longer than "not checked yet"
static constexpr size_t kTailMax = 4;
static constexpr size_t kRowsMax = crosspad::kFwCatalogKits;
static constexpr size_t kSlotCount = 2;
static constexpr size_t kOwnedMax = kFwLibMax + kSlotCount;   // the library and both slots
static constexpr size_t kHeadlineMax = 32;
static constexpr int32_t kRowH = 40;
static constexpr int32_t kRowPadL = 12;
static constexpr int32_t kRowPadR = 6;
static constexpr int32_t kProgressH = 4;
static constexpr int32_t kProgressMax = 100;
static constexpr char kSettingsApp[] = "Settings";
static constexpr char kSettingsCategory[] = "Updates";   // B's Settings > Updates page
/* A prefix: the radio gate says "no_mem", a job that could not get its heap
 * "no_mem:<where>" -- either way a restart in network mode frees the memory. */
static constexpr char kNoMem[] = "no_mem";

namespace {
struct UpdatesView {
    lv_obj_t* root;
    lv_obj_t* hero;       // the panel on top: how many updates, the status, the keys
    lv_obj_t* headline;
    lv_obj_t* status;     // the line under the headline
    lv_obj_t* progress;   // a download's or an install's bar
    lv_obj_t* runRow;     // "Run the new version"
    lv_obj_t* allBtn;     // "Update all"
    lv_obj_t* listHead;
    lv_obj_t* settingsBtn;   // under the rows: it goes back behind them like the tail
    lv_obj_t* list;
    lv_obj_t* apps;     // "This firmware": the running kit and its apps' versions
    lv_group_t* group;
    lv_obj_t* tail[kTailMax];
    size_t tailCount;
    uint32_t storeGen;
    uint32_t libGen;
    uint32_t updaterGen;
    bool built;
    size_t rowCount;
    crosspad::FwUpdateRow rows[kRowsMax];
    crosspad::FwOwned owned[kOwnedMax];   // scratch for rebuild_rows(): too big for the LVGL task's stack
    FwUpdateAllItem all[kRowsMax];        // scratch for Update all
};
}  // namespace

/* PSRAM: nothing on this screen needs fast RAM. */
CROSSPAD_GUI_PSRAM_BSS static UpdatesView s;

bool fw_updates_is_no_mem(const char* err) {
    return strncmp(err, kNoMem, strlen(kNoMem)) == 0;
}

/* What the user can do about it, in words. */
const char* fw_updates_error_text(const char* err) {
    static const struct { const char* token; const char* text; } kTexts[] = {
        {"disabled", "WiFi is off - see Settings > WiFi"},
        {"no_network", "no WiFi network in reach"},
        {"auth", "wrong WiFi password"},
        {"timeout", "no answer from the WiFi network"},
        {"wifi_timeout", "no answer from the WiFi network"},
        {"lost", "WiFi connection lost"},
        {"card_full", "the SD card is full"},
        {"no_card", "no SD card"},
        {"signature", "the package is not signed by CrossPad"},
        {"mismatch", "the package is not for this CrossPad"},
        {"sha", "the download was damaged"},
        {"network", "the connection was interrupted - try again"},
        {"blocked", "this version is not offered for this CrossPad"},
        {"bad_args", "no such update"},
        {"not_in_catalog", "no such update"},
        {"transfer_mode", "not available while the SD card is a USB drive"},
        {"not_network_mode", "WiFi is not available here"},
        {"http", "crosspad.app refused the request"},
        {"parse", "crosspad.app sent an answer this CrossPad cannot read"},
        {"io", "the SD card could not be written"},
    };
    if (strcmp(err, kNoMem) == 0) return "not enough memory for WiFi";   // the radio gate
    if (fw_updates_is_no_mem(err)) return "not enough memory";           // a job's own heap
    for (const auto& t : kTexts)
        if (strcmp(err, t.token) == 0) return t.text;
    if (strncmp(err, "catalog", strlen("catalog")) == 0) return "crosspad.app did not answer";
    return err;   // install:<reason> and anything new read as they are
}

/* "checked 2026-10-02"; "checked" when the catalog's answer carried no usable
 * Date; "not checked yet" before the first check that succeeded. */
static void checked_text(char* out, size_t n) {
    if (!fwViewService().updaterChecked()) {
        snprintf(out, n, "not checked yet");
        return;
    }
    const int64_t at = fwViewService().updaterLastCheck();
    if (at <= 0) {
        snprintf(out, n, "checked");
        return;
    }
    char date[kDateMax];
    fw_format_date(at, date, sizeof date);
    snprintf(out, n, "checked %s", date);
}

static void status_text(char* out, size_t n) {
    char ver[kFwuVersionMax];
    char err[kFwuErrorMax];
    char checked[kCheckedMax];
    const char* wifi = fw_views_wifi_reason();
    switch (fwViewService().updaterState()) {
        case FwUpdaterState::Checking:
            snprintf(out, n, "Checking...");
            return;
        case FwUpdaterState::Downloading:
            fwViewService().updaterTarget(ver, sizeof ver);
            snprintf(out, n, "Downloading %s... %u %%", ver, static_cast<unsigned>(fwViewService().updaterProgress()));
            return;
        case FwUpdaterState::Installing:
            fwViewService().updaterTarget(ver, sizeof ver);
            snprintf(out, n, "Installing %s... %u %%", ver, static_cast<unsigned>(fwViewService().updaterProgress()));
            return;
        case FwUpdaterState::ReadyToRestart:
            fwViewService().updaterReadyVersion(ver, sizeof ver);
            snprintf(out, n, "%s installed in the other slot", ver);
            return;
        case FwUpdaterState::Failed:
            fwViewService().updaterError(err, sizeof err);
            snprintf(out, n, "Error: %s", fw_updates_error_text(err));
            return;
        default:
            break;
    }
    checked_text(checked, sizeof checked);
    if (wifi[0]) snprintf(out, n, "%s (%s)", fw_updates_error_text(wifi), checked);
    else snprintf(out, n, "Running %s, %s", fwViewService().runningVersion(), checked);
}

void fw_updates_keep_focus_in_view(lv_group_t * group) {
    lv_obj_t * focused = group ? lv_group_get_focused(group) : nullptr;
    if (!focused) return;
    lv_obj_update_layout(focused);
    lv_obj_scroll_to_view_recursive(focused, LV_ANIM_OFF);
}

static void set_shown(lv_obj_t* obj, bool shown) {
    if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == !shown) return;   // unchanged: no repaint
    if (shown) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    /* The press that hid this row left the encoder on it: step on to the next
     * control that can still be reached. */
    lv_obj_t* focused = lv_group_get_focused(s.group);
    const bool hadFocus = focused && lv_obj_get_parent(focused) == obj;
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    if (hadFocus) lv_group_focus_next(s.group);
}

static bool is_beta(const char* kit, void*) { return fwViewService().channelBeta(kit); }

/* Every kit@version the card or a slot holds. */
static size_t owned_kits(crosspad::FwOwned* out, size_t cap) {
    size_t n = 0;
    if (const FwLibrarySnap* lib = fwViewService().library()) {
        for (size_t i = 0; i < lib->count && n < cap; ++i) {
            const FwLibItem& it = lib->items[i];
            if (!it.complete || !it.kit[0]) continue;
            crosspad_gui::fw_text::copy(out[n].kit, it.kit, sizeof out[n].kit);
            crosspad_gui::fw_text::copy(out[n].version, it.version, sizeof out[n].version);
            ++n;
        }
    }
    const crosspad::FwSlotInfo* slots = fw_views_slots();   // a board flashed over USB has its kit in a slot only
    for (size_t i = 0; i < kSlotCount && n < cap; ++i) {
        if (slots[i].state == crosspad::FwSlotState::Empty || !slots[i].kit[0]) continue;
        crosspad_gui::fw_text::copy(out[n].kit, slots[i].kit, sizeof out[n].kit);
        crosspad_gui::fw_text::copy(out[n].version, fw_strip_v(slots[i].version), sizeof out[n].version);
        ++n;
    }
    return n;
}

/* The kit the running slot holds, "" when it has none. */
static const char* running_kit(void) {
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    for (size_t i = 0; i < kSlotCount; ++i)
        if (slots[i].running) return slots[i].kit;
    return "";
}

/* Row `i` as an update: the running kit's is installed and run, any other kit's
 * is downloaded to the card (picked from More later, it runs from there). */
static bool row_item(size_t i, FwUpdateAllItem* out) {
    const crosspad::FwStore* store = fwViewService().store();
    // Rows name indices of the catalog they were built from: a newer one waits for the next rebuild.
    if (!store || i >= s.rowCount || fwViewService().storeGen() != s.storeGen) return false;
    const crosspad::FwUpdateRow& row = s.rows[i];
    if (row.kit >= store->kitCount || row.version >= store->kits[row.kit].count) return false;
    const crosspad::FwStoreKit& k = store->kits[row.kit];
    *out = FwUpdateAllItem{};
    crosspad_gui::fw_text::copy(out->kit, k.kit, sizeof out->kit);
    crosspad_gui::fw_text::copy(out->version, k.versions[row.version].version, sizeof out->version);
    out->community = k.versions[row.version].tier == crosspad::FwTier::Community;
    out->install = strcmp(k.kit, running_kit()) == 0;
    return true;
}

static void update_cb(lv_event_t* e) {
    const auto i = static_cast<size_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    FwUpdateAllItem item;
    if (!row_item(i, &item)) return;
    FwTarget t{};
    crosspad_gui::fw_text::copy(t.kit, item.kit, sizeof t.kit);
    crosspad_gui::fw_text::copy(t.version, item.version, sizeof t.version);
    t.community = item.community;
    fw_action_start(item.install ? crosspad_gui::kFwActInstall : crosspad_gui::kFwActDownload, t, kFwNetTabUpdates,
                    s.group);
}

static void update_all_cb(lv_event_t*) {
    size_t n = 0;
    for (size_t i = 0; i < s.rowCount; ++i)
        if (row_item(i, &s.all[n])) ++n;
    fw_actions_update_all(s.all, n, kFwNetTabUpdates, s.group);
}

/* The row the encoder is on, -1 when it is elsewhere. */
static int32_t focused_row(void) {
    for (lv_obj_t* o = lv_group_get_focused(s.group); o; o = lv_obj_get_parent(o))
        if (lv_obj_get_parent(o) == s.list) return lv_obj_get_index(o);
    return -1;
}

/* New rows join the group after the host's tail: the tail goes back behind
 * them, the encoder staying where it was. */
static void retail(void) {
    lv_obj_t* focused = lv_group_get_focused(s.group);
    if (s.settingsBtn && lv_obj_get_group(s.settingsBtn) == s.group) {
        lv_group_remove_obj(s.settingsBtn);
        lv_group_add_obj(s.group, s.settingsBtn);
    }
    for (size_t i = 0; i < s.tailCount; ++i) {
        if (lv_obj_get_group(s.tail[i]) != s.group) continue;
        lv_group_remove_obj(s.tail[i]);
        lv_group_add_obj(s.group, s.tail[i]);
    }
    if (focused) lv_group_focus_obj(focused);
}

static constexpr char kTab[] = "updates";

/* FW_UI's items while this is the tab on screen: network mode keeps the Store built beside it. */
static void publish_items(void) {
    if (fwViewService().uiTabIs(kTab)) fwViewService().uiItems(static_cast<uint32_t>(s.rowCount));
}

/* One kit's update: its name, "have -> new" under it, the key on the right. */
static void update_row(const char* name, const char* versions, bool running, size_t i) {
    lv_obj_t* row = lv_obj_create(s.list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), CP_S(kRowH));
    lv_obj_set_style_bg_color(row, kFwCell, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, CP_S(kFwRadius), 0);
    lv_obj_set_style_pad_left(row, CP_S(kRowPadL), 0);
    lv_obj_set_style_pad_right(row, CP_S(kRowPadR), 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    fw_stripe_set(fw_stripe(row), running, CROSSPAD_THEME_PRIMARY);   // the firmware running now: it installs and restarts
    lv_obj_t* l = lv_label_create(row);
    lv_obj_add_style(l, fw_views_title_style(), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, LV_PCT(65));
    lv_label_set_text(l, name);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, CP_S(kFwPad));
    lv_obj_t* v = lv_label_create(row);
    lv_obj_add_style(v, fw_views_dim_style(), 0);
    lv_label_set_text(v, versions);
    lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, CP_S(-kFwPad));
    lv_obj_t* b = fw_button(row, "Update", FwButtonKind::Primary, s.group);
    lv_obj_align(b, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(b, update_cb, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
}

static void headline_text(const crosspad::FwStore* store, char* out, size_t n) {
    if (!store) snprintf(out, n, "No catalog yet");
    else if (s.rowCount == 0) snprintf(out, n, "Up to date");
    else if (s.rowCount == 1) snprintf(out, n, "1 update");
    else snprintf(out, n, "%u updates", static_cast<unsigned>(s.rowCount));
}

static void rebuild_rows(void) {
    const crosspad::FwStore* store = fwViewService().store();
    const int32_t wasRow = focused_row();
    s.rowCount = 0;
    if (store) {
        const size_t n = owned_kits(s.owned, kOwnedMax);
        s.rowCount = crosspad::fwStoreUpdates(*store, s.owned, n, is_beta, nullptr, s.rows, kRowsMax);
    }
    lv_obj_clean(s.list);   // from the host's timer, never an event of these rows: deleting them now is safe
    char headline[kHeadlineMax];
    headline_text(store, headline, sizeof headline);
    lv_label_set_text(s.headline, headline);
    lv_obj_set_style_text_color(s.headline, s.rowCount > 0 ? CROSSPAD_THEME_PRIMARY : kFwText, 0);
    set_shown(s.allBtn, s.rowCount > 1);
    set_shown(s.listHead, s.rowCount > 0);
    const char* running = running_kit();
    for (size_t i = 0; i < s.rowCount; ++i) {
        const crosspad::FwStoreKit& k = store->kits[s.rows[i].kit];
        char text[kRowTextMax];
        snprintf(text, sizeof text, "%s  " LV_SYMBOL_RIGHT "  %s", s.rows[i].have, k.versions[s.rows[i].version].version);
        update_row(k.displayName, text, strcmp(k.kit, running) == 0, i);
    }
    if (s.rowCount > 0) retail();
    if (wasRow >= 0) {
        // The encoder was on a row that is gone now: the same place in the new list, else Check now.
        const auto last = static_cast<int32_t>(s.rowCount) - 1;
        if (last < 0) fw_views_focus_first(s.root, s.group);
        else fw_views_focus_first(lv_obj_get_child(s.list, wasRow < last ? wasRow : last), s.group);
    }
    publish_items();
}

/* The view lets go of everything it holds: the lease, the catalog, the views. */
static void forget(void) {
    fw_views_tab_closed(kFwNetTabUpdates);
    memset(&s, 0, sizeof s);   // in place: a value-initialised temporary would be ~2 kB of the LVGL task's stack
    publish_items();
    fw_views_want_store(false);
    fw_views_release();
}

/* A host that deletes the parent without fw_updates_view_close() leaves no
 * dangling root behind and still gives the lease back. */
static void root_deleted_cb(lv_event_t* e) {
    if (lv_event_get_target(e) != s.root) return;   // close() let it go already
    forget();
}

/* A name on the left, its version on the right, in "This firmware". */
static void version_line(const char* name, const char* version, bool head) {
    lv_obj_t* line = lv_obj_create(s.apps);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* n = lv_label_create(line);
    lv_obj_add_style(n, head ? fw_views_title_style() : fw_views_text_style(), 0);
    lv_label_set_text(n, name);
    lv_obj_t* v = lv_label_create(line);
    lv_obj_add_style(v, fw_views_dim_style(), 0);
    lv_label_set_text(v, version);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
}

/* The running kit's version, then every app it was built with and that app's
 * own version: what an update would change. Lines to read, not to press. */
static void build_app_versions(void) {
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    const crosspad::FwSlotInfo* running = slots[0].running ? &slots[0] : slots[1].running ? &slots[1] : nullptr;
    char value[kRowTextMax];
    snprintf(value, sizeof value, "%s", fw_strip_v(fwViewService().runningVersion()));
    version_line(running && running->kit[0] ? running->kit : "Firmware", value, true);
    for (size_t i = 0; i < crosspad::appVersionCount(); ++i) {
        const crosspad::AppVersion* v = crosspad::appVersionGet(i);
        if (!v || !v->appId || !v->appId[0]) continue;
        // The table lists every app submodule on disk; a kit builds only some.
        const crosspad_gui::ILvglApp* app = fw_running_app(v->appId);
        if (!app || !app->getName()) continue;
        const char* version = v->version && v->version[0] ? v->version : v->commit;
        snprintf(value, sizeof value, "%s%s", version ? version : "-", v->dirty ? " *" : "");
        version_line(app->getName(), value, false);
    }
}

static void check_cb(lv_event_t*) { fw_views_check_now(kFwNetTabUpdates, s.group); }

static void run_cb(lv_event_t*) {
    FwTarget t{};
    fwViewService().updaterTargetKit(t.kit, sizeof t.kit);
    fwViewService().updaterReadyVersion(t.version, sizeof t.version);
    fw_action_start(crosspad_gui::kFwActRunNew, t, kFwNetTabUpdates, s.group);
}

/* A cycle after the press, not inside it: opening Settings destroys the
 * Firmware app, this button with it. */
static void open_settings_async(void*) {
    lv_obj_t* container = crosspad_gui::fw_app_container();
    if (!s.root || !container) return;   // the app closed since the press
    for (const auto& app : crosspad_gui::AppOrchestrator::getInstance().getApps()) {
        if (app && strcmp(app->getName(), kSettingsApp) == 0) {
            crosspad_gui::settings_ui_open_next(kSettingsCategory);
            crosspad_gui::AppOrchestrator::onAppSelected(app.get(), container);   // closes the Firmware app first
            return;
        }
    }
}

static void settings_cb(lv_event_t*) { lv_async_call(open_settings_async, nullptr); }

void fw_updates_view_build(lv_obj_t* parent, lv_group_t* group) {
    if (s.root) return;
    fw_views_acquire();
    fw_views_want_store(true);
    s.group = group;
    s.root = lv_obj_create(parent);
    lv_obj_remove_style_all(s.root);
    lv_obj_set_size(s.root, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s.root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s.root, CP_S(kFwPad), 0);
    lv_obj_add_event_cb(s.root, root_deleted_cb, LV_EVENT_DELETE, nullptr);
    // The panel on top: how many updates, what the updater is doing, the keys.
    s.hero = fw_panel(s.root);
    lv_obj_t* top = lv_obj_create(s.hero);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);
    s.headline = lv_label_create(top);
    lv_obj_set_style_text_font(s.headline, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(s.headline, kFwText, 0);
    lv_label_set_text(s.headline, "");
    lv_obj_t* check = fw_button(top, "Check now", FwButtonKind::Normal, group);
    lv_obj_set_style_bg_color(check, kFwBg, 0);   // a key on the panel, not the panel's colour
    lv_obj_align(check, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(check, check_cb, LV_EVENT_CLICKED, nullptr);
    s.status = lv_label_create(s.hero);   // wrapped: the version offered and the error texts are long
    lv_obj_add_style(s.status, fw_views_dim_style(), 0);
    lv_obj_set_width(s.status, LV_PCT(100));
    lv_label_set_long_mode(s.status, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s.status, "");
    s.progress = lv_bar_create(s.hero);
    lv_obj_set_size(s.progress, LV_PCT(100), CP_S(kProgressH));
    lv_bar_set_range(s.progress, 0, kProgressMax);
    lv_obj_set_style_bg_color(s.progress, kFwBg, 0);
    lv_obj_set_style_bg_color(s.progress, CROSSPAD_THEME_PRIMARY, LV_PART_INDICATOR);
    lv_obj_add_flag(s.progress, LV_OBJ_FLAG_HIDDEN);
    s.runRow = fw_button(s.hero, "Run the new version", FwButtonKind::Primary, group);
    lv_obj_set_width(s.runRow, LV_PCT(100));
    lv_obj_add_event_cb(s.runRow, run_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_flag(s.runRow, LV_OBJ_FLAG_HIDDEN);
    s.allBtn = fw_button(s.hero, "Update all", FwButtonKind::Primary, group);
    lv_obj_set_width(s.allBtn, LV_PCT(100));
    lv_obj_add_event_cb(s.allBtn, update_all_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_flag(s.allBtn, LV_OBJ_FLAG_HIDDEN);
    s.listHead = fw_section_label(s.root, "UPDATES");
    lv_obj_add_flag(s.listHead, LV_OBJ_FLAG_HIDDEN);
    s.list = lv_obj_create(s.root);
    lv_obj_remove_style_all(s.list);
    lv_obj_set_size(s.list, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s.list, CP_S(kFwPad), 0);
    fw_section_label(s.root, "THIS FIRMWARE");
    s.apps = fw_panel(s.root);
    if (!fwViewService().networkMode()) {   // Settings is not there in network mode
        lv_obj_t* row = lv_obj_create(s.root);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t* l = lv_label_create(row);
        lv_obj_add_style(l, fw_views_dim_style(), 0);
        lv_label_set_text(l, "Channel, check at startup");
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        s.settingsBtn = fw_button(row, "Settings", FwButtonKind::Normal, group);
        lv_obj_align(s.settingsBtn, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_add_event_cb(s.settingsBtn, settings_cb, LV_EVENT_CLICKED, nullptr);
    }
    build_app_versions();
    s.storeGen = fwViewService().storeGen();
    s.libGen = fwViewService().libraryGen();
    s.updaterGen = fw_views_updater_gen();
    publish_items();
    fwViewService().scanLibrary();
    fw_updates_view_refresh();
}

void fw_updates_view_set_tail(lv_obj_t* const* objs, size_t n) {
    s.tailCount = n < kTailMax ? n : kTailMax;
    for (size_t i = 0; i < s.tailCount; ++i) s.tail[i] = objs[i];
}

void fw_updates_view_shown(void) {
    if (!s.root) return;
    fwViewService().uiTab(kTab);
    fwViewService().uiSel(-1, nullptr, nullptr);
    publish_items();
    fw_views_tab_shown(kFwNetTabUpdates, s.group);
}

void fw_updates_view_refresh(void) {
    if (!s.root) return;
    fw_views_poll();   // a press made on another tab settles here too
    char text[kStatusMax];
    status_text(text, sizeof text);
    if (strcmp(lv_label_get_text(s.status), text) != 0) {
        lv_label_set_text(s.status, text);
        fw_updates_keep_focus_in_view(s.group);
    }
    set_shown(s.runRow, fwViewService().updaterState() == FwUpdaterState::ReadyToRestart);
    const bool moving = fwViewService().updaterState() == FwUpdaterState::Downloading ||
                        fwViewService().updaterState() == FwUpdaterState::Installing;
    if (moving) lv_bar_set_value(s.progress, static_cast<int32_t>(fwViewService().updaterProgress()), LV_ANIM_OFF);
    set_shown(s.progress, moving);
    const uint32_t storeGen = fwViewService().storeGen();
    const uint32_t libGen = fwViewService().libraryGen();
    const uint32_t updaterGen = fw_views_updater_gen();
    if (s.built && storeGen == s.storeGen && libGen == s.libGen && updaterGen == s.updaterGen) return;
    if (!fwViewService().storeLoaded() || !fwViewService().library()) return;   // rows from half the facts would mislead
    s.built = true;
    s.storeGen = storeGen;
    s.libGen = libGen;
    s.updaterGen = updaterGen;
    rebuild_rows();
}

void fw_updates_view_close(void) {
    if (!s.root) return;
    lv_obj_t* root = s.root;
    forget();
    lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);   // nothing draws it again before it goes
    lv_obj_delete_async(root);
}

#endif // USE_LVGL
