// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/fw/fw_actions.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "crosspad-gui/components/ui_modal.h"
#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/fw/fw_updates_view.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad/fw/FwStore.hpp"
#include "crosspad/fw/Semver.hpp"
#include "fw_text.h"

using crosspad_gui::FwLibItem;
using crosspad_gui::FwLibrarySnap;
using crosspad_gui::FwNetTab;
using crosspad_gui::FwUpdaterState;
using crosspad_gui::fwViewService;
using crosspad_gui::kFwNetTabStore;
using crosspad_gui::kFwuErrorMax;
using crosspad_gui::kFwuKitMax;
using crosspad_gui::kFwuVersionMax;

static constexpr char kBusy[] = "busy";
static constexpr size_t kMessageMax = 320;
/* switch_async's argument: non-null moves a RolledBack slot back to Installed first. */
static constexpr uintptr_t kClearRollback = 1;
static constexpr const char* kCommunityText =
    "CrossPad CI built this firmware from community code. The CrossPad team has not tested it. Continue?";
static constexpr const char* kStmProtoOlderWarning =
    "Built for an older pad controller protocol - it may not work.";
// An image with no CPFI block predates fw_confirm_running(): the bootloader
// stages it PENDING_VERIFY like any other trial and nothing in it ever marks
// it valid, so it is rolled back after exactly one boot.
static constexpr const char* kNoDescWarning =
    "This firmware was built before firmware packages existed. It cannot confirm itself "
    "and will be rolled back after one boot.";
// A bootloader without rollback never undoes a firmware that does not start:
// said before every restart into the other slot, as the one-page app said it.
static constexpr const char* kNoRollbackWarning = "Rollback unavailable: old bootloader.";

/* What the user pressed and is still waiting for. Its outcome may ask
 * something; an automatic check never does. */
enum class Pending : uint8_t { None, Check, Download, Install };

/* The press a job belongs to: settled only by that job's end -- the views'
 * updater generation moved past `gen`, and a download is for this kit and
 * version -- never by another job that ended meanwhile. */
struct PendingJob {
    Pending kind;
    uint32_t gen;
    FwNetTab tab;
    bool queued;   // a step of Update all: its end starts the next one
    char kit[crosspad::kFwKitMax];
    char version[32];
};

/* Update all: the updater runs one job at a time, so the updates go one after
 * the other -- downloads first, the running kit's install (and the restart into
 * it) last. Lives while the host does: closing the app drops what is not
 * started yet. */
struct QueueItem {
    char kit[crosspad::kFwKitMax];
    char version[crosspad::kFwPkgVersionMax];
    bool install;
    bool community;
};
struct UpdateQueue {
    uint8_t count;
    uint8_t next;
    uint8_t done;
    uint8_t failed;
    bool asking;   // a question about the batch is still to be answered: nothing starts
    char lastError[kFwuErrorMax];
    QueueItem items[crosspad::kFwCatalogKits];
};

/* The question before an install or a switch: only the community warning is
 * asked as such; the rest is a warning that exists for this one target. */
enum Step : uintptr_t { kStepCommunity, kStepFinal };

/* PSRAM: LVGL-thread text and state nothing needs fast; internal RAM gates the radio. */
CROSSPAD_GUI_PSRAM_BSS static PendingJob s_pending;
CROSSPAD_GUI_PSRAM_BSS static FwTarget s_target;   // what the open dialogs are about
CROSSPAD_GUI_PSRAM_BSS static char s_message[kMessageMax];
CROSSPAD_GUI_PSRAM_BSS static UpdateQueue s_queue;
static crosspad_gui::FwCardAct s_act = crosspad_gui::kFwActDownload;
static FwNetTab s_tab = kFwNetTabStore;
static lv_group_t* s_group;      // nullptr: the host closed, nothing is asked any more
static lv_obj_t* s_dialog;       // our confirm on screen (one at a time: it holds the encoder and the touch)
static bool s_communityAccepted;   // "Continue" on the community warning, remembered once the install starts
static uintptr_t s_hostGen;        // bumped by fw_actions_forget()

/* A start queued for the next LVGL cycle carries the host generation it was
 * asked in, beside its step: a host closed since drops it, even when a host
 * opened again has taken s_group by then. */
static constexpr unsigned kStepBits = 2;
static constexpr uintptr_t kStepMask = (uintptr_t{1} << kStepBits) - 1;
static constexpr uintptr_t kGenMask = UINTPTR_MAX >> kStepBits;
static_assert(kStepFinal <= kStepMask, "every step fits beside the generation");

static void* queued(uintptr_t step) { return reinterpret_cast<void*>(((s_hostGen & kGenMask) << kStepBits) | step); }

static bool still_asked(void* user) {
    return s_group && (reinterpret_cast<uintptr_t>(user) >> kStepBits) == (s_hostGen & kGenMask);
}

static uintptr_t queued_step(void* user) { return reinterpret_cast<uintptr_t>(user) & kStepMask; }

const char* fw_action_label(crosspad_gui::FwCardAct act) {
    switch (act) {
        case crosspad_gui::kFwActDownload:   return "Download";
        case crosspad_gui::kFwActResume:     return "Resume download";
        case crosspad_gui::kFwActInstallRun: return "Run";
        case crosspad_gui::kFwActInstall:    return "Install and run";
        case crosspad_gui::kFwActRun:        return "Run";
        case crosspad_gui::kFwActRunNew:     return "Run the new version";
        case crosspad_gui::kFwActPin:        return "Pin";
        case crosspad_gui::kFwActUnpin:      return "Unpin";
        case crosspad_gui::kFwActDelete:     return "Delete from card";
    }
    return "?";
}

/* A kit card's group goes with the card; a dialog asked after that gives the
 * encoder back to whatever holds it then (nullptr). */
static lv_group_t* live(lv_group_t* group) { return lv_group_is_alive(group) ? group : nullptr; }

/* Every confirm callback clears s_dialog first: the dialog is gone by then. */
static void ask(const char* title, const char* message, const char* yes, const char* no, modal_confirm_cb_t cb,
                void* user, lv_group_t* group) {
    s_dialog = ui_modal_confirm(title, message, yes, no, cb, user, group);
}

static void track(Pending kind, FwNetTab tab, bool queuedStep = false) {
    s_pending.kind = kind;
    s_pending.gen = fw_views_updater_gen();
    s_pending.tab = tab;
    s_pending.queued = queuedStep;
    crosspad_gui::fw_text::copy(s_pending.kit, kind == Pending::Check ? "" : s_target.kit, sizeof s_pending.kit);
    crosspad_gui::fw_text::copy(s_pending.version, kind == Pending::Check ? "" : s_target.version, sizeof s_pending.version);
    fw_views_job_started();
}

/* The updater's running (or last) download is for this kit and version. */
static bool updater_job_is(const char* kit, const char* version) {
    if (!kit[0]) return false;
    char tk[kFwuKitMax];
    char tv[kFwuVersionMax];
    fwViewService().updaterTargetKit(tk, sizeof tk);
    fwViewService().updaterTarget(tv, sizeof tv);
    return strcmp(tk, kit) == 0 && crosspad::compareVersionText(tv, version) == 0;
}

static const crosspad::FwSlotInfo& other_slot(void) {
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    return slots[slots[0].running ? 1 : 0];
}

/* "\n\n<note>" after the first `n` bytes of s_message, when it fits; the new length. */
static int append_note(int n, const char* note) {
    if (n < 0 || n >= static_cast<int>(sizeof s_message)) return n;
    return n + snprintf(s_message + n, sizeof s_message - static_cast<size_t>(n), n ? "\n\n%s" : "%s", note);
}

static int append_rollback_note(int n) { return fwViewService().rollbackSupported() ? n : append_note(n, kNoRollbackWarning); }

/* The community warning was accepted for this install, and the install has started. */
static void remember_community(void) {
    if (s_communityAccepted) fwViewService().ackCommunity(s_target.kit);
    s_communityAccepted = false;
}

void fw_action_refused(const char* why, FwNetTab tab, lv_group_t* group) {
    if (strcmp(why, kBusy) == 0) ui_toast_show("Busy - try again in a moment", kFwToastMs, UI_TOAST_INFO);
    else if (fw_updates_is_no_mem(why) && !fwViewService().networkMode()) fwViewService().offerNetworkMode(tab, live(group));
    else ui_toast_show(fw_updates_error_text(why), kFwToastMs, UI_TOAST_WARNING);
}

void fw_actions_track_check(FwNetTab tab) { track(Pending::Check, tab); }

void fw_actions_forget(void) {
    s_pending.kind = Pending::None;
    s_queue.count = 0;
    s_queue.next = 0;
    s_group = nullptr;
    ++s_hostGen;
    s_communityAccepted = false;
    // Answered "no" for the user: a confirm left over a closed app would act on it.
    if (s_dialog) ui_modal_confirm_dismiss(s_dialog, false);
}

/* The package as the card holds it now; nullptr when it is gone. */
static const FwLibItem* card_item(const char* pkg) {
    const FwLibrarySnap* lib = fwViewService().library();
    if (!lib || !pkg || !pkg[0]) return nullptr;
    for (size_t i = 0; i < lib->count; ++i)
        if (crosspad_gui::fw_text::casecmp(lib->items[i].name, pkg) == 0) return &lib->items[i];
    return nullptr;
}

/* Writing the other slot loses what it holds only when the card has no copy:
 * an empty or rolled-back slot, the same kit (an update of itself) or a
 * complete package on the card is replaced without a word. */
static bool replace_loses_other(const char* kit) {
    const crosspad::FwSlotInfo& other = other_slot();
    if (other.state == crosspad::FwSlotState::Empty || other.state == crosspad::FwSlotState::RolledBack) return false;
    if (kit[0] && strcmp(other.kit, kit) == 0) return false;
    const FwLibItem* copy = card_item(other.package);
    return !(copy && copy->complete);
}

static int replace_note(int n) {
    const crosspad::FwSlotInfo& other = other_slot();
    char note[160];
    snprintf(note, sizeof note, "Slot %c holds %s %s, which is not on the SD card: it will be gone.", other.label,
             other.kit[0] ? other.kit : "another firmware", other.version);
    return append_note(n, note);
}

// ── Switching: the existing overlay, one LVGL cycle after the dialog ─────

/* ui_modal_confirm() gives the encoder group back after its callback returns,
 * which would undo the empty group a flow overlay sets -- so every flow and
 * every follow-up dialog starts one LVGL cycle later. */
static void switch_async(void* clearRollback) {
    if (!fwViewService().flowSwitchAndRestart(clearRollback != nullptr))
        ui_toast_show("Could not start the switch", kFwToastMs, UI_TOAST_WARNING);
}

static void switch_now(void) {
    // A rolled-back slot is offered again rather than locked out: what failed
    // (a missing card, a flat battery) may since have been fixed.
    const bool retry = other_slot().state == crosspad::FwSlotState::RolledBack;
    remember_community();
    lv_async_call(switch_async, retry ? reinterpret_cast<void*>(kClearRollback) : nullptr);
}

static void run_cb(bool yes, void*) {
    s_dialog = nullptr;
    if (yes) switch_now();
}

/* Running what the other slot holds loses nothing, so it is only asked when
 * there is something to warn about. */
static void run_other(void) {
    const crosspad::FwSlotInfo& other = other_slot();
    int n = 0;
    s_message[0] = '\0';
    if (!other.hasDesc) n = append_note(n, kNoDescWarning);
    n = append_rollback_note(n);
    if (n == 0) {
        switch_now();
        return;
    }
    ask("Switch firmware", s_message, "Restart", "Cancel", run_cb, nullptr, live(s_group));
}

// ── Installing ───────────────────────────────────────────────────────────

static void install_from_card_async(void*) {
    if (fwViewService().flowInstallAndRestart(s_target.pkg, s_target.unknownBuild)) remember_community();
    else ui_toast_show("Could not start the install", kFwToastMs, UI_TOAST_WARNING);
}

static void install_from_card_cb(bool yes, void*) {
    s_dialog = nullptr;
    if (yes) lv_async_call(install_from_card_async, nullptr);
}

/* A package on the card into the other slot, then a restart into it. Asked
 * only for what could go wrong: an image that cannot be verified, an older
 * pad-controller protocol, a bootloader without rollback, or a slot whose
 * firmware is not on the card. */
static void install_from_card(void) {
    const crosspad::FwSlotInfo& other = other_slot();
    int n = 0;
    s_message[0] = '\0';
    if (s_target.unknownBuild) {
        n = snprintf(s_message, sizeof s_message,
                     "\"%s\" could not be verified against this board. Installing it to slot %c "
                     "anyway may leave that slot unbootable.", s_target.pkg, other.label);
    }
    if (s_target.stmProtoOlder) n = append_note(n, kStmProtoOlderWarning);
    if (replace_loses_other(s_target.kit)) n = replace_note(n);
    n = append_rollback_note(n);
    if (n == 0) {
        lv_async_call(install_from_card_async, nullptr);
        return;
    }
    ask("Install firmware", s_message, "Install", "Cancel", install_from_card_cb, nullptr, live(s_group));
}

static void download_and_install(void) {
    char why[kFwuErrorMax];
    if (fwViewService().downloadStart(s_target.kit, s_target.version, true, why, sizeof why)) {
        remember_community();
        track(Pending::Install, s_tab);
    } else {
        fw_action_refused(why, s_tab, s_group);
    }
}

/* From the next LVGL cycle, not the Replace dialog's callback: a refusal may
 * offer network mode, which must take the encoder after that dialog gave it back. */
static void download_and_install_async(void* user) {
    if (still_asked(user)) download_and_install();
}

static void replace_cb(bool yes, void*) {
    s_dialog = nullptr;
    if (yes) lv_async_call(download_and_install_async, queued(0));
}

static void final_step(void) {
    switch (s_act) {
        case crosspad_gui::kFwActInstallRun:
            install_from_card();
            return;
        case crosspad_gui::kFwActRun:
            run_other();
            return;
        default:
            break;
    }
    // Install: download, write the other slot, restart into it once it is there.
    if (!replace_loses_other(s_target.kit)) {
        download_and_install();
        return;
    }
    replace_note(0);
    ask("Replace the other firmware?", s_message, "Replace", "Cancel", replace_cb, nullptr, live(s_group));
}

static void next_step(Step from);

static void next_step_async(void* user) {
    if (still_asked(user)) next_step(static_cast<Step>(queued_step(user)));
}

static void step_cb(bool yes, void* step) {
    s_dialog = nullptr;
    if (!yes) return;   // declined: nothing happens (spec §5)
    const auto done = static_cast<Step>(reinterpret_cast<uintptr_t>(step));
    if (done == kStepCommunity) s_communityAccepted = true;
    lv_async_call(next_step_async, queued(static_cast<uintptr_t>(done) + 1));
}

/* Official firmware runs without a question; a community build is warned
 * about once per kit (accepting is remembered on the card). */
static void next_step(Step from) {
    if (from <= kStepCommunity && s_target.community && !fwViewService().communityOk(s_target.kit)) {
        ask("Community firmware", kCommunityText, "Continue", "Cancel", step_cb,
            reinterpret_cast<void*>(kStepCommunity), live(s_group));
        return;
    }
    final_step();
}

// ── Update all ───────────────────────────────────────────────────────────

static void queue_finish(void) {
    const unsigned total = s_queue.count;
    const unsigned failed = s_queue.failed;
    s_queue.count = 0;
    s_queue.next = 0;
    if (failed == 0) {
        ui_toast_show(total == 1 ? "Update downloaded" : "All updates downloaded", kFwToastMs, UI_TOAST_INFO);
        return;
    }
    snprintf(s_message, sizeof s_message, "%u of %u updates failed: %s", failed, total,
             fw_updates_error_text(s_queue.lastError));
    ui_toast_show(s_message, kFwToastMs * 2, UI_TOAST_WARNING);
}

/* The next update in line; false when the updater is busy with something
 * else (the next tick tries again). */
static bool queue_start_next(void) {
    while (s_queue.next < s_queue.count) {
        const QueueItem& q = s_queue.items[s_queue.next];
        s_target = FwTarget{};
        crosspad_gui::fw_text::copy(s_target.kit, q.kit, sizeof s_target.kit);
        crosspad_gui::fw_text::copy(s_target.version, q.version, sizeof s_target.version);
        s_target.community = q.community;
        char why[kFwuErrorMax];
        if (fwViewService().downloadStart(q.kit, q.version, q.install, why, sizeof why)) {
            ++s_queue.next;
            if (q.community) fwViewService().ackCommunity(q.kit);   // accepted for the whole batch
            track(q.install ? Pending::Install : Pending::Download, s_tab, true);
            return true;
        }
        if (strcmp(why, kBusy) == 0) return false;
        if (fw_updates_is_no_mem(why)) {   // nothing after it would get the memory either
            s_queue.count = 0;
            s_queue.next = 0;
            fw_action_refused(why, s_tab, s_group);
            return true;
        }
        ++s_queue.next;
        ++s_queue.failed;
        crosspad_gui::fw_text::copy(s_queue.lastError, why, sizeof s_queue.lastError);
    }
    queue_finish();
    return true;
}

static void drop_community_from_queue(void) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < s_queue.count; ++i)
        if (!s_queue.items[i].community || fwViewService().communityOk(s_queue.items[i].kit)) s_queue.items[n++] = s_queue.items[i];
    s_queue.count = n;
}

static bool queue_loses_other(void) {
    for (uint8_t i = 0; i < s_queue.count; ++i)
        if (s_queue.items[i].install && replace_loses_other(s_queue.items[i].kit)) return true;
    return false;
}

static void drop_installs_from_queue(void) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < s_queue.count; ++i)
        if (!s_queue.items[i].install) s_queue.items[n++] = s_queue.items[i];
    s_queue.count = n;
}

static void queue_go(void) {
    s_queue.asking = false;
    if (s_queue.count > 0) queue_start_next();
}

/* From the next LVGL cycle, as download_and_install_async(). */
static void queue_go_async(void* user) {
    if (still_asked(user)) queue_go();
}

/* Buttons: 0 replace, 1 keep; -1 the dialog was closed, which drops the batch. */
static void queue_replace_cb(int index, void*) {
    s_dialog = nullptr;
    if (index < 0) {
        s_queue.count = 0;
        return;
    }
    if (index == 1) drop_installs_from_queue();
    lv_async_call(queue_go_async, queued(0));
}

/* Asked once for the whole batch, before anything starts. A choice, not a
 * confirm: "Keep it" goes on with the downloads, closing the dialog does not. */
static void queue_ask_replace(void) {
    static const ui_modal_button_t buttons[] = {
        {"Replace", UI_MODAL_BUTTON_PRIMARY},
        {"Keep it", UI_MODAL_BUTTON_NORMAL},
    };
    s_message[0] = '\0';
    replace_note(0);
    s_dialog = ui_modal_choice("Replace the other firmware?", s_message, buttons, 2, 0, queue_replace_cb, nullptr,
                               live(s_group));
}

static void queue_ask_replace_async(void* user) {
    if (still_asked(user)) queue_ask_replace();
}

/* Buttons: 0 update all, 1 skip the community ones; -1 as in queue_replace_cb(). */
static void queue_community_cb(int index, void*) {
    s_dialog = nullptr;
    if (index < 0) {
        s_queue.count = 0;
        return;
    }
    if (index == 1) drop_community_from_queue();
    if (s_queue.count > 0 && queue_loses_other()) lv_async_call(queue_ask_replace_async, queued(0));
    else queue_go();
}

void fw_actions_update_all(const FwUpdateAllItem* items, size_t n, FwNetTab tab, lv_group_t* group) {
    if (s_queue.count > 0 || s_pending.kind != Pending::None) {
        ui_toast_show("Busy - try again in a moment", kFwToastMs, UI_TOAST_INFO);
        return;
    }
    s_queue = UpdateQueue{};
    s_tab = tab;
    s_group = group;
    unsigned community = 0;
    // Downloads first, the running kit's install last: its restart ends the batch.
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < n && s_queue.count < crosspad::kFwCatalogKits; ++i) {
            if (items[i].install != (pass == 1)) continue;
            QueueItem& q = s_queue.items[s_queue.count++];
            crosspad_gui::fw_text::copy(q.kit, items[i].kit, sizeof q.kit);
            crosspad_gui::fw_text::copy(q.version, items[i].version, sizeof q.version);
            q.install = items[i].install;
            q.community = items[i].community;
            if (q.community && !fwViewService().communityOk(q.kit)) ++community;
        }
    }
    if (s_queue.count == 0) return;
    if (community > 0) {
        s_queue.asking = true;
        snprintf(s_message, sizeof s_message,
                 "%u of these updates %s community firmware. CrossPad CI built it from community code; the "
                 "CrossPad team has not tested it. Update %s too?",
                 community, community == 1 ? "is" : "are", community == 1 ? "it" : "them");
        static const ui_modal_button_t buttons[] = {
            {"Update all", UI_MODAL_BUTTON_PRIMARY},
            {"Skip them", UI_MODAL_BUTTON_NORMAL},
        };
        s_dialog = ui_modal_choice("Community firmware", s_message, buttons, 2, 0, queue_community_cb, nullptr,
                                   live(group));
        return;
    }
    if (queue_loses_other()) {
        s_queue.asking = true;
        queue_ask_replace();
        return;
    }
    queue_start_next();
}

bool fw_actions_update_all_running(void) { return s_queue.count > 0; }

/* Dialogs from here open on their own, over whatever is in front: they give
 * the encoder back to the group current now (nullptr), which is right even
 * when another modal is up. */
void fw_actions_tick(void) {
    if (s_dialog) return;   // asked once the user has answered ours
    if (s_pending.kind == Pending::None) {
        if (!s_queue.asking && s_queue.next < s_queue.count && !fwViewService().updaterBusy()) queue_start_next();
        return;
    }
    if (fwViewService().updaterBusy()) return;
    if (fw_views_updater_gen() == s_pending.gen) return;   // its job's end not seen yet
    const PendingJob job = s_pending;
    s_pending.kind = Pending::None;
    if (job.kind != Pending::Check && !updater_job_is(job.kit, job.version)) return;   // another job ended
    char err[kFwuErrorMax];
    fwViewService().updaterError(err, sizeof err);
    const FwUpdaterState st = fwViewService().updaterState();
    if (st == FwUpdaterState::Failed && fw_updates_is_no_mem(err)) {   // the job's lease, or the radio's own gate after it
        s_queue.count = 0;
        s_queue.next = 0;
        if (!fwViewService().networkMode()) fwViewService().offerNetworkMode(job.tab, nullptr);
        return;
    }
    if (job.queued) {
        if (st == FwUpdaterState::Failed) {
            ++s_queue.failed;
            crosspad_gui::fw_text::copy(s_queue.lastError, err, sizeof s_queue.lastError);
        }
        if (s_queue.next >= s_queue.count) {
            const bool restart = job.kind == Pending::Install && st == FwUpdaterState::ReadyToRestart;
            queue_finish();
            if (restart) lv_async_call(switch_async, nullptr);
            return;
        }
        queue_start_next();
        return;
    }
    // Install and run: the user asked for the new version, so it runs as soon
    // as it is in the other slot -- while the app that asked is still open.
    if (job.kind == Pending::Install && st == FwUpdaterState::ReadyToRestart) lv_async_call(switch_async, nullptr);
}

// ── Pin, delete, download ────────────────────────────────────────────────

static void start_download(void) {
    char why[kFwuErrorMax];
    if (fwViewService().downloadStart(s_target.kit, s_target.version, false, why, sizeof why))
        track(Pending::Download, s_tab);
    else
        fw_action_refused(why, s_tab, s_group);
}

/* Deletable now, not only when the dialog opened: a pin, a slot, an install
 * or a download (FW_INSTALL / FW_DOWNLOAD over CDC) may have come since. */
static bool deletable(const char* pkg) {
    fw_views_slots_invalidate();   // read the slots as they are now, not as the last flow left them
    if (fwViewService().flowActive() || fwViewService().installWriting()) return false;
    const FwLibItem* it = card_item(pkg);
    if (!it || it->pinned || fw_views_slot_of(pkg, nullptr)) return false;
    return !(fwViewService().updaterBusy() && updater_job_is(it->kit, it->version));
}

static void delete_cb(bool yes, void*) {
    s_dialog = nullptr;
    if (!yes) return;
    if (!deletable(s_target.pkg)) {
        ui_toast_show("Not deleted - it is pinned, in a slot, installing or in use", kFwToastMs, UI_TOAST_WARNING);
        return;
    }
    const crosspad::FwSlotInfo* slots = fw_views_slots();
    fwViewService().remove(s_target.pkg, slots[0].package, slots[1].package);
}

void fw_action_start(crosspad_gui::FwCardAct act, const FwTarget& t, FwNetTab tab, lv_group_t* group) {
    s_target = t;
    s_act = act;
    s_tab = tab;
    s_group = group;
    s_communityAccepted = false;
    switch (act) {
        case crosspad_gui::kFwActDownload:
        case crosspad_gui::kFwActResume:
            start_download();
            break;
        case crosspad_gui::kFwActInstallRun:
        case crosspad_gui::kFwActInstall:
        case crosspad_gui::kFwActRun:
            next_step(kStepCommunity);
            break;
        case crosspad_gui::kFwActRunNew:
            lv_async_call(switch_async, nullptr);
            break;
        case crosspad_gui::kFwActPin:
            fwViewService().setPinned(t.pkg, true);
            break;
        case crosspad_gui::kFwActUnpin:
            fwViewService().setPinned(t.pkg, false);
            break;
        case crosspad_gui::kFwActDelete:
            snprintf(s_message, sizeof s_message, "Delete %s from the SD card?", t.pkg);
            ask("Delete firmware", s_message, "Delete", "Cancel", delete_cb, nullptr, live(group));
            break;
    }
}

#endif // USE_LVGL
