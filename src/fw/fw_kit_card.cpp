// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_kit_card.h"

#include <cstdio>
#include <cstring>

#include "crosspad-gui/app/ILvglApp.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/fw/FwCardActions.hpp"
#include "crosspad-gui/fw/fw_icons.h"
#include "crosspad-gui/fw/fw_updates_view.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad/app/AppVersions.hpp"
#include "crosspad/fw/FwStore.hpp"
#include "crosspad/fw/Semver.hpp"
#include "src/misc/cache/instance/lv_image_cache.h"   // lv_image_cache_drop(): lvgl.h stopped exporting it in 9.4
#include "fw_text.h"
#include "crosspad-gui/design/cp_scale.h"

using crosspad_gui::FwLibItem;
using crosspad_gui::FwLibrarySnap;
using crosspad_gui::FwNetTab;
using crosspad_gui::FwUpdaterState;
using crosspad_gui::fwViewService;
using crosspad_gui::kFwNetTabStore;
using crosspad_gui::kFwuErrorMax;
using crosspad_gui::kFwuKitMax;
using crosspad_gui::kFwuVersionMax;

static constexpr int32_t kPad = 6;
static constexpr int32_t kIconSide = 48;
static constexpr int32_t kBackW = 32;
static constexpr int32_t kChipH = 24;
static constexpr int32_t kChipIconSide = 20;
static const lv_color_t kDanger = lv_color_hex(0xFF5C5C);   // the map's Record red
/* Launcher PNGs decode into the shared image cache (48x48 ARGB8888 ~9 kB, 64x64
 * ~16 kB each): a few, dropped again when the card closes. */
static constexpr size_t kChipIconsMax = 4;
static constexpr size_t kTextMax = 128;
static constexpr size_t kNameMax = 16;        // "Slot A" for an image without a kit
static constexpr size_t kSizeTextMax = 16;    // "123.4 MB"
static constexpr size_t kLetterMax = 8;       // one UTF-8 character
static constexpr size_t kSlotTextMax = 8;     // "  " LV_SYMBOL_PLAY "A"
static constexpr size_t kSlots = 2;
static constexpr int kActionCount = 9;
static constexpr const crosspad_gui::FwCardAct kActions[kActionCount] = {
    crosspad_gui::kFwActRunNew, crosspad_gui::kFwActRun,   crosspad_gui::kFwActInstallRun,
    crosspad_gui::kFwActInstall, crosspad_gui::kFwActDownload, crosspad_gui::kFwActResume,
    crosspad_gui::kFwActPin,    crosspad_gui::kFwActUnpin, crosspad_gui::kFwActDelete,
};

namespace {
struct Card {
    lv_obj_t * overlay;
    lv_obj_t * img;
    lv_obj_t * letter;
    lv_obj_t * name;
    lv_obj_t * version;
    lv_obj_t * description;
    lv_obj_t * chips;
    lv_obj_t * tags;
    lv_obj_t * appsHead;
    lv_obj_t * notesHead;
    lv_obj_t * notes;
    lv_obj_t * status;
    lv_obj_t * buttons[kActionCount];
    lv_obj_t * olderBtn;
    lv_obj_t * olderBox;
    lv_group_t * group;
    lv_group_t * prevGroup;
    uint32_t backToken;
    uint32_t iconTicket;
    const lv_image_dsc_t * icon;
    FwTarget target;
    char pkg[crosspad::kFwPackageNameMax];   // the package directory this version has, or would have
    FwNetTab tab;
    uint32_t detailGen;
    uint32_t storeGen;
    bool chipsBuilt;
    lv_obj_t * chipImg[kChipIconsMax];    // their sources leave the image cache with the card
    const char * chipSrc[kChipIconsMax];
};
}  // namespace

/* PSRAM: nothing on this screen needs fast RAM. */
CROSSPAD_GUI_PSRAM_BSS static Card s;
CROSSPAD_GUI_PSRAM_BSS static FwTarget s_opening;   // what the deferred open shows
static FwNetTab s_openingTab = kFwNetTabStore;
static bool s_openPending;                    // an open waits for its LVGL cycle; a close cancels it

static void set_text(lv_obj_t * label, const char * text) {
    if (label && strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void set_hidden(lv_obj_t * obj, bool hidden) {
    if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if (!hidden) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    // The press that hid this button left the encoder on it: step on to one still there.
    const bool hadFocus = s.group && lv_group_get_focused(s.group) == obj;
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    if (hadFocus) lv_group_focus_next(s.group);
}

static lv_obj_t * text_label(lv_obj_t * parent, bool wrap) {
    lv_obj_t * l = lv_label_create(parent);
    lv_obj_add_style(l, fw_views_text_style(), 0);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, wrap ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
    lv_label_set_text(l, "");
    return l;
}

static const FwLibItem * library_item(void) {
    const FwLibrarySnap * lib = fwViewService().library();
    if (!lib || !s.pkg[0]) return nullptr;
    for (size_t i = 0; i < lib->count; ++i)
        if (strcmp(lib->items[i].name, s.pkg) == 0) return &lib->items[i];
    return nullptr;
}

static const crosspad::FwStoreKit * store_kit(int * version) {
    const crosspad::FwStore * store = fwViewService().store();
    const crosspad::FwStoreKit * k = store ? crosspad::fwStoreFind(*store, s.target.kit) : nullptr;
    if (version) *version = k ? crosspad::fwStoreVersionIndex(*k, s.target.version) : -1;
    return k;
}

/* The updater's running (or last) job is this version. An image without a kit
 * is never one: two unparseable versions would compare equal. */
static bool is_this_job(void) {
    if (!s.target.kit[0]) return false;
    char kit[kFwuKitMax];
    char version[kFwuVersionMax];
    fwViewService().updaterTargetKit(kit, sizeof kit);
    fwViewService().updaterTarget(version, sizeof version);
    return strcmp(kit, s.target.kit) == 0 && crosspad::compareVersionText(version, s.target.version) == 0;
}

/* The slot holding this version: by its package, or -- an image whose package
 * is not on the card -- the slot its tile named, while that slot still holds it. */
static char slot_of_target(bool * running) {
    const char byPackage = fw_views_slot_of(s.pkg, running);
    if (byPackage || !s.target.slot) return byPackage;
    const crosspad::FwSlotInfo * slots = fw_views_slots();
    for (size_t i = 0; i < kSlots; ++i) {
        const crosspad::FwSlotInfo & sl = slots[i];
        if (sl.label != s.target.slot || sl.state == crosspad::FwSlotState::Empty) continue;
        if (strcmp(sl.kit, s.target.kit) != 0 || strcmp(fw_strip_v(sl.version), s.target.version) != 0) continue;
        *running = sl.running;
        return sl.label;
    }
    return 0;
}

static const crosspad::FwSlotInfo & slot_info(char label) {
    const crosspad::FwSlotInfo * slots = fw_views_slots();
    return slots[slots[0].label == label ? 0 : 1];
}

static crosspad_gui::FwCardFacts facts(void) {
    crosspad_gui::FwCardFacts f{};
    int vi = -1;
    store_kit(&vi);
    f.inCatalog = vi >= 0;
    if (const FwLibItem * it = library_item()) {
        f.onCard = true;
        f.complete = it->complete;
        f.installable = it->verdict == crosspad::FwPkgVerdict::Ok || it->verdict == crosspad::FwPkgVerdict::UnknownBuild;
        f.pinned = it->pinned;
    }
    bool running = false;
    f.slotLabel = slot_of_target(&running);
    f.slot = !f.slotLabel ? crosspad_gui::FwSlotRole::None : running ? crosspad_gui::FwSlotRole::Running
                                                                 : crosspad_gui::FwSlotRole::Other;
    f.slotRolledBack = f.slot == crosspad_gui::FwSlotRole::Other && slot_info(f.slotLabel).state == crosspad::FwSlotState::RolledBack;
    f.updaterBusy = fwViewService().updaterBusy();
    const bool mine = is_this_job();
    f.busyThis = f.updaterBusy && mine;
    char ready[kFwuVersionMax];
    fwViewService().updaterReadyVersion(ready, sizeof ready);
    f.readyThis = fwViewService().updaterState() == FwUpdaterState::ReadyToRestart && mine && ready[0] &&
                  crosspad::compareVersionText(ready, s.target.version) == 0;
    return f;
}

static void status_text(const crosspad_gui::FwCardFacts & f, const crosspad_gui::FwCardPlan & p, char * out, size_t n) {
    out[0] = '\0';
    char err[kFwuErrorMax];
    if (f.busyThis) {
        snprintf(out, n, "%s... %u %%", fwViewService().updaterState() == FwUpdaterState::Installing ? "Installing" : "Downloading",
                 static_cast<unsigned>(fwViewService().updaterProgress()));
    } else if (f.slot == crosspad_gui::FwSlotRole::Running) {
        snprintf(out, n, "Running now, in slot %c", f.slotLabel);
    } else if (f.slotRolledBack) {
        const int len = snprintf(out, n, "In slot %c - it did not start last time", f.slotLabel);
        const FwLibItem * it = library_item();
        // Reinstall is disabled then: say why, not only that the slot failed.
        if (p.installBlock == crosspad_gui::FwCardBlock::NotInstallable && it && len > 0 && static_cast<size_t>(len) < n)
            snprintf(out + len, n - static_cast<size_t>(len), ". Cannot be reinstalled: %s", crosspad::fwPkgVerdictText(it->verdict));
    } else if (p.deleteBlock == crosspad_gui::FwCardBlock::InSlot) {
        snprintf(out, n, "Installed in slot %c - it cannot be deleted", f.slotLabel);
    } else if (f.slot == crosspad_gui::FwSlotRole::Other) {
        snprintf(out, n, "Installed in slot %c", f.slotLabel);
    } else if (p.installBlock == crosspad_gui::FwCardBlock::NotInstallable) {
        const FwLibItem * it = library_item();
        snprintf(out, n, "Cannot be installed: %s", it ? crosspad::fwPkgVerdictText(it->verdict) : "-");
    } else if (!f.updaterBusy && fwViewService().updaterState() == FwUpdaterState::Failed && is_this_job()) {
        fwViewService().updaterError(err, sizeof err);
        snprintf(out, n, "Failed: %s", fw_updates_error_text(err));
    } else if (f.onCard && !f.complete) {
        snprintf(out, n, "Incomplete download");
    } else if (f.updaterBusy) {
        snprintf(out, n, "Busy with another download");
    }
}

/* A rolled-back other slot is offered both ways: run once more, or written afresh. */
static const char * card_label(crosspad_gui::FwCardAct act, bool rolledBack) {
    if (rolledBack && act == crosspad_gui::kFwActRun) return "Try this slot again";
    if (rolledBack && (act == crosspad_gui::kFwActInstallRun || act == crosspad_gui::kFwActInstall)) return "Reinstall";
    return fw_action_label(act);
}

static void update_actions(void) {
    const crosspad_gui::FwCardFacts f = facts();
    const crosspad_gui::FwCardPlan p = crosspad_gui::fwCardPlan(f);
    for (int i = 0; i < kActionCount; ++i) {
        lv_obj_t * b = s.buttons[i];
        set_hidden(b, !(p.shown & kActions[i]));
        const bool enabled = (p.enabled & kActions[i]) != 0;
        if (lv_obj_has_state(b, LV_STATE_DISABLED) == enabled) {
            if (enabled) lv_obj_remove_state(b, LV_STATE_DISABLED);
            else lv_obj_add_state(b, LV_STATE_DISABLED);
        }
        set_text(lv_obj_get_child(b, 0), card_label(kActions[i], f.slotRolledBack));
    }
    char text[kTextMax];
    status_text(f, p, text, sizeof text);
    set_text(s.status, text);
    set_hidden(s.status, !text[0]);
    // Version line: the version and what the card knows about it.
    char line[kTextMax];
    char slot[kSlotTextMax] = "";
    if (f.slotLabel) snprintf(slot, sizeof slot, "  %s%c", f.slot == crosspad_gui::FwSlotRole::Running ? LV_SYMBOL_PLAY : "", f.slotLabel);
    snprintf(line, sizeof line, "%s%s%s%s", s.target.version[0] ? s.target.version : "-", slot,
             f.onCard && f.complete ? "  " LV_SYMBOL_OK : "", s.target.community ? "  " LV_SYMBOL_WARNING : "");
    set_text(s.version, line);
}

/* An app's own version: the kit's word for it, else -- the image running now --
 * what this firmware was built with. */
static const char * app_version(const crosspad::FwKitDetail & d, uint8_t i) {
    if (d.appVersions[i][0]) return d.appVersions[i];
    bool running = false;
    if (!slot_of_target(&running) || !running) return "";
    for (size_t k = 0; k < crosspad::appVersionCount(); ++k) {
        const crosspad::AppVersion * v = crosspad::appVersionGet(k);
        if (v && v->appId && strcmp(v->appId, d.apps[i]) == 0) return v->version ? v->version : "";
    }
    return "";
}

static void build_chips(const crosspad::FwKitDetail & d) {
    size_t icons = 0;
    for (uint8_t i = 0; i < d.appCount; ++i) {
        lv_obj_t * chip = lv_obj_create(s.chips);
        lv_obj_remove_style_all(chip);
        lv_obj_set_size(chip, LV_SIZE_CONTENT, CP_S(kChipH));
        lv_obj_set_style_bg_color(chip, kFwCell, 0);
        lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(chip, CP_S(kFwRadius), 0);
        lv_obj_set_style_pad_hor(chip, CP_S(kPad / 2), 0);
        lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(chip, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        crosspad_gui::ILvglApp * app = fw_running_app(d.apps[i]);
        if (app && app->getIcon() && icons < kChipIconsMax) {
            lv_obj_t * img = lv_image_create(chip);
            lv_image_set_src(img, app->getIcon());
            cp_image_scale(img);
            s.chipImg[icons] = img;
            s.chipSrc[icons] = app->getIcon();
            ++icons;
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CONTAIN);
            lv_obj_set_size(img, CP_S(kChipIconSide), CP_S(kChipIconSide));
        } else {
            lv_obj_t * l = lv_label_create(chip);
            lv_obj_add_style(l, fw_views_text_style(), 0);
            lv_label_set_text(l, app ? app->getName() : d.apps[i]);
        }
        if (const char * ver = app_version(d, i); ver[0]) {
            lv_obj_t * l = lv_label_create(chip);
            lv_obj_add_style(l, fw_views_dim_style(), 0);
            lv_obj_set_style_pad_left(l, CP_S(kPad / 2), 0);
            lv_label_set_text(l, ver);
        }
    }
    set_hidden(s.appsHead, d.appCount == 0);
    s.chipsBuilt = true;
}

static void show_detail(void) {
    const crosspad::FwKitDetail * d = fwViewService().detail();
    if (!d) {
        set_text(s.description, "...");
        return;
    }
    if (d->displayName[0]) set_text(s.name, d->displayName);
    set_text(s.description, d->description[0] ? d->description : "No description.");
    if (!s.chipsBuilt) build_chips(*d);
    set_text(s.notes, d->notes);
    set_hidden(s.notesHead, !d->notes[0]);
    set_hidden(s.notes, !d->notes[0]);
    // Tags: tier, channel, size, author.
    int vi = -1;
    const crosspad::FwStoreKit * k = store_kit(&vi);
    char size[kSizeTextMax] = "";
    if (k && vi >= 0) fw_format_mb(k->versions[vi].bytes, size, sizeof size);
    else if (const FwLibItem * it = library_item()) fw_format_mb(it->bytes, size, sizeof size);
    lv_obj_clean(s.tags);   // from a refresh, never an event of a tag
    const bool community = d->tier == crosspad::FwTier::Community;
    fw_tag(s.tags, community ? "community" : "official", community ? kFwWarn : CROSSPAD_THEME_PRIMARY);
    if (k && vi >= 0) {
        const bool beta = k->versions[vi].channel == crosspad::FwChannel::Beta;
        fw_tag(s.tags, beta ? "beta" : "stable", beta ? kFwWarn : kFwDim);
    }
    if (size[0]) fw_tag(s.tags, size, kFwDim);
    if (d->author[0]) {
        char by[kTextMax];
        snprintf(by, sizeof by, "by %s", d->author);
        fw_tag(s.tags, by, kFwDim);
    }
}

static void icon_done(const lv_image_dsc_t * icon, void *) {
    s.iconTicket = 0;
    if (!icon) return;
    if (!s.overlay) {
        fw_icons_release(icon);
        return;
    }
    s.icon = icon;
    lv_image_set_src(s.img, icon);
    cp_image_scale(s.img);
    set_hidden(s.img, false);
    set_hidden(s.letter, true);
}

static void action_cb(lv_event_t * e) {
    const auto act = static_cast<crosspad_gui::FwCardAct>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    FwTarget t = s.target;
    crosspad_gui::fw_text::copy(t.pkg, s.pkg, sizeof t.pkg);
    if (const FwLibItem * it = library_item()) {   // what the card holds now, not what the tile knew
        t.unknownBuild = it->verdict == crosspad::FwPkgVerdict::UnknownBuild;
        t.stmProtoOlder = it->stmProtoOlder;
    }
    fw_action_start(act, t, s.tab, s.group);
}

static void older_row_cb(lv_event_t * e) {
    const auto vi = static_cast<int>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    const crosspad::FwStoreKit * k = store_kit(nullptr);
    if (!k || vi >= k->count) return;
    FwTarget t{};
    crosspad_gui::fw_text::copy(t.kit, k->kit, sizeof t.kit);
    crosspad_gui::fw_text::copy(t.version, k->versions[vi].version, sizeof t.version);
    t.community = k->versions[vi].tier == crosspad::FwTier::Community;
    fw_kit_card_open(t, s.tab);
}

static void older_toggle_cb(lv_event_t *) {
    if (!lv_obj_has_flag(s.olderBox, LV_OBJ_FLAG_HIDDEN)) {
        set_hidden(s.olderBox, true);
        return;
    }
    if (lv_obj_get_child_count(s.olderBox) == 0) {
        const crosspad::FwStoreKit * k = store_kit(nullptr);
        uint8_t older[crosspad::kFwCatalogVersions];
        const size_t n = k ? crosspad::fwStoreOlder(*k, older, crosspad::kFwCatalogVersions) : 0;
        for (size_t i = 0; i < n; ++i) {
            const crosspad::FwStoreVersion & v = k->versions[older[i]];
            char size[kSizeTextMax];
            fw_format_mb(v.bytes, size, sizeof size);
            char text[kTextMax];
            snprintf(text, sizeof text, "%s  \xC2\xB7  %s  \xC2\xB7  %s", v.version, size,
                     v.channel == crosspad::FwChannel::Beta ? "beta" : "stable");
            lv_obj_t * row = fw_button(s.olderBox, text, FwButtonKind::Normal, s.group);
            lv_obj_set_width(row, LV_PCT(100));
            lv_obj_add_event_cb(row, older_row_cb, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(older[i])));
        }
    }
    set_hidden(s.olderBox, false);
}

/* A new catalog: the count is worked out again, and rows built from the old
 * one (their indices name its versions) are dropped until asked for again. */
static void update_older(void) {
    const crosspad::FwStoreKit * k = store_kit(nullptr);
    uint8_t older[crosspad::kFwCatalogVersions];
    const size_t n = k ? crosspad::fwStoreOlder(*k, older, crosspad::kFwCatalogVersions) : 0;
    char text[kTextMax];
    snprintf(text, sizeof text, "Older versions (%u)", static_cast<unsigned>(n));
    set_text(lv_obj_get_child(s.olderBtn, 0), text);
    set_hidden(s.olderBox, true);
    lv_obj_clean(s.olderBox);
    set_hidden(s.olderBtn, n == 0);
}

static void back_clicked_cb(lv_event_t *) { lv_async_call([](void *) { fw_kit_card_close(); }, nullptr); }

static bool card_back_cb(void *) {
    fw_kit_card_close();
    return true;
}

static bool primary_act(crosspad_gui::FwCardAct act) {
    return act == crosspad_gui::kFwActRunNew || act == crosspad_gui::kFwActRun || act == crosspad_gui::kFwActInstallRun ||
           act == crosspad_gui::kFwActInstall || act == crosspad_gui::kFwActResume;
}

/* A growing key in a wrapping row: flex sizes a growing item from its
 * min_width, never from its text, so without one every key shares the row and
 * "Delete from card" runs out of its key. With it a row too narrow wraps. */
static void keep_text_width(lv_obj_t * b) {
    lv_obj_t * l = lv_obj_get_child(b, 0);
    lv_point_t size;
    lv_text_get_size(&size, lv_label_get_text(l), lv_obj_get_style_text_font(l, LV_PART_MAIN), 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    lv_obj_set_style_min_width(
        b, CP_S(cp_unscale(size.x) + cp_unscale(lv_obj_get_style_pad_left(b, LV_PART_MAIN)) + cp_unscale(lv_obj_get_style_pad_right(b, LV_PART_MAIN))), 0);
}

static lv_obj_t * box(lv_obj_t * parent, lv_flex_flow_t flow, int32_t gap) {
    lv_obj_t * b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(b, flow);
    lv_obj_set_style_pad_gap(b, CP_S(gap), 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    return b;
}

/* Head (back, icon, name, version), tags, what can be done, then what it is:
 * the keys are on screen without a scroll. */
static void build(void) {
    s.overlay = lv_obj_create(crosspad_gui::getOverlayParent());
    lv_obj_remove_style_all(s.overlay);
    lv_obj_set_size(s.overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s.overlay, kFwBg, 0);
    lv_obj_set_style_bg_opa(s.overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s.overlay, CP_S(kPad), 0);
    lv_obj_set_style_pad_row(s.overlay, CP_S(kPad), 0);
    lv_obj_set_flex_flow(s.overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s.overlay, LV_DIR_VER);
    lv_obj_add_flag(s.overlay, LV_OBJ_FLAG_CLICKABLE);   // touches stop here, not on the tab below

    lv_obj_t * head = box(s.overlay, LV_FLEX_FLOW_ROW, kPad);
    lv_obj_set_height(head, CP_S(kIconSide));
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t * back = fw_button(head, LV_SYMBOL_LEFT, FwButtonKind::Normal, s.group);
    lv_obj_set_size(back, CP_S(kBackW), CP_S(kIconSide));
    lv_obj_add_event_cb(back, back_clicked_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t * iconBox = lv_obj_create(head);
    lv_obj_remove_style_all(iconBox);
    lv_obj_set_size(iconBox, CP_S(kIconSide), CP_S(kIconSide));
    lv_obj_set_style_bg_color(iconBox, kFwCell, 0);
    lv_obj_set_style_bg_opa(iconBox, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(iconBox, CP_S(kFwRadius), 0);
    lv_obj_remove_flag(iconBox, LV_OBJ_FLAG_SCROLLABLE);
    s.img = lv_image_create(iconBox);
    lv_obj_set_size(s.img, CP_S(kIconSide), CP_S(kIconSide));
    lv_obj_add_flag(s.img, LV_OBJ_FLAG_HIDDEN);
    s.letter = lv_label_create(iconBox);
    lv_obj_set_style_text_font(s.letter, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s.letter, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_center(s.letter);
    lv_obj_t * titles = box(head, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(titles, 1);
    lv_obj_set_width(titles, LV_SIZE_CONTENT);
    s.name = text_label(titles, false);
    lv_obj_set_style_text_font(s.name, &lv_font_montserrat_18, 0);
    s.version = text_label(titles, false);
    lv_obj_add_style(s.version, fw_views_dim_style(), 0);

    s.tags = box(s.overlay, LV_FLEX_FLOW_ROW_WRAP, kFwPad);
    s.status = text_label(s.overlay, true);

    lv_obj_t * actions = box(s.overlay, LV_FLEX_FLOW_ROW_WRAP, kPad);
    for (int i = 0; i < kActionCount; ++i) {
        const crosspad_gui::FwCardAct act = kActions[i];
        s.buttons[i] = fw_button(actions, fw_action_label(act),
                                 primary_act(act) ? FwButtonKind::Primary : FwButtonKind::Normal, s.group);
        lv_obj_set_flex_grow(s.buttons[i], 1);
        keep_text_width(s.buttons[i]);
        if (act == crosspad_gui::kFwActDelete) lv_obj_set_style_text_color(s.buttons[i], kDanger, 0);
        lv_obj_add_event_cb(s.buttons[i], action_cb, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(act)));
        lv_obj_add_flag(s.buttons[i], LV_OBJ_FLAG_HIDDEN);
    }

    s.description = text_label(s.overlay, true);
    s.appsHead = fw_section_label(s.overlay, "APPS");
    lv_obj_add_flag(s.appsHead, LV_OBJ_FLAG_HIDDEN);
    s.chips = box(s.overlay, LV_FLEX_FLOW_ROW_WRAP, kPad / 2);
    s.notesHead = fw_section_label(s.overlay, "WHAT'S NEW");
    s.notes = text_label(s.overlay, true);

    s.olderBtn = fw_button(s.overlay, "Older versions", FwButtonKind::Normal, s.group);
    lv_obj_set_width(s.olderBtn, LV_PCT(100));
    lv_obj_add_event_cb(s.olderBtn, older_toggle_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_flag(s.olderBtn, LV_OBJ_FLAG_HIDDEN);
    s.olderBox = box(s.overlay, LV_FLEX_FLOW_COLUMN, kPad / 2);
    lv_obj_add_flag(s.olderBox, LV_OBJ_FLAG_HIDDEN);
}

static void open_async(void *) {
    if (!s_openPending) return;   // the host closed before this cycle came
    s_openPending = false;
    // Taken before a replaced card lets go of its own: a card whose tab closed
    // under it would otherwise free the views' data only to load it again.
    fw_views_acquire();          // the card keeps the data alive even if its tab closes under it
    fw_views_want_store(true);   // a Library card also needs the catalog: in it? older versions?
    if (s.overlay) fw_kit_card_close();
    s = Card{};
    s.target = s_opening;
    s.tab = s_openingTab;
    if (s.target.pkg[0]) crosspad_gui::fw_text::copy(s.pkg, s.target.pkg, sizeof s.pkg);
    else if (s.target.kit[0]) crosspad::fwPackageName(s.target.kit, s.target.version, s.pkg, sizeof s.pkg);
    lv_indev_t * nav = crosspad_gui::getGuiPlatform().getNavigationEncoder();
    s.prevGroup = nav ? lv_indev_get_group(nav) : nullptr;
    s.group = lv_group_create();
    build();
    char name[kNameMax];
    if (s.target.kit[0]) crosspad_gui::fw_text::copy(name, s.target.kit, sizeof name);
    else snprintf(name, sizeof name, "Slot %c", s.target.slot ? s.target.slot : '?');
    char letter[kLetterMax];
    fw_letter_of(name, letter, sizeof letter);
    lv_label_set_text(s.letter, letter);
    lv_label_set_text(s.name, name);
    if (nav) lv_indev_set_group(nav, s.group);
    s.backToken = crosspad_gui::ui_back_push(card_back_cb, nullptr);
    fwViewService().loadDetail(s.target.kit, s.target.version, s.pkg);
    s.detailGen = fwViewService().detailGen();
    s.storeGen = fwViewService().storeGen() - 1;   // older versions are worked out on the first refresh
    if (const lv_image_dsc_t * held = fw_icons_acquire(s.pkg, s.target.kit, s.target.version))
        icon_done(held, nullptr);   // the tile under the card shows it: no card read
    else
        s.iconTicket = fw_icons_request(s.pkg, s.target.kit, s.target.version, icon_done, nullptr);
    fwViewService().uiCard(s.target.kit, s.target.version);
    show_detail();
    fw_kit_card_refresh();
    fw_views_focus_first(s.overlay, s.group);
}

void fw_kit_card_open(const FwTarget & t, FwNetTab tab) {
    s_opening = t;
    s_openingTab = tab;
    s_openPending = true;
    lv_async_call(open_async, nullptr);
}

bool fw_kit_card_is_open(void) { return s.overlay != nullptr; }

void fw_kit_card_close(void) {
    s_openPending = false;
    if (!s.overlay) return;
    if (s.iconTicket) fw_icons_cancel(s.iconTicket);
    if (s.icon) {
        lv_image_set_src(s.img, nullptr);
        cp_image_scale(s.img);
        fw_icons_release(s.icon);
    }
    // The launcher decodes its icons again when it is drawn: the Firmware app
    // does not keep them meanwhile, nor does the radio's PSRAM gate count them.
    for (size_t i = 0; i < kChipIconsMax && s.chipImg[i]; ++i) {
        lv_image_set_src(s.chipImg[i], nullptr);
        cp_image_scale(s.chipImg[i]);
        lv_image_cache_drop(s.chipSrc[i]);
    }
    crosspad_gui::ui_back_remove(s.backToken);
    lv_indev_restore_group(crosspad_gui::getGuiPlatform().getNavigationEncoder(), s.prevGroup);
    lv_group_delete_deferred(s.group);   // closed from its own Back button: the encoder read may still hold it
    lv_obj_add_flag(s.overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(s.overlay);
    s = Card{};
    fwViewService().uiCard(nullptr, nullptr);
    fw_views_want_store(false);
    fw_views_release();
}

void fw_kit_card_refresh(void) {
    if (!s.overlay) return;
    if (fwViewService().detailGen() != s.detailGen) {
        s.detailGen = fwViewService().detailGen();
        show_detail();
    }
    if (fwViewService().storeGen() != s.storeGen) {
        s.storeGen = fwViewService().storeGen();
        update_older();
        show_detail();   // size and channel come from the catalog
    }
    update_actions();
}

#endif // USE_LVGL
