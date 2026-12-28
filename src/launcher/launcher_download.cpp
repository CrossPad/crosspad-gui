// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/launcher/launcher_download.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "crosspad-gui/components/pad_map.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "../fw/fw_text.h"
#include "launcher_page.h"

namespace crosspad_gui {

using namespace launcher;

namespace {

using Stage = LauncherDownloadStage;

constexpr uint32_t kDoneMs = 2000;
constexpr int32_t kX = 24, kBarY = 138, kBarH = 10, kStepW = 88, kStepGap = 4;
constexpr const char* kSteps[] = {"Download", "Check", "Save"};
inline const lv_color_t kStepLeft = LV_COLOR_MAKE(0x3A, 0x40, 0x48);

struct DownloadPage final : ListPage {
    LauncherDownloadHooks hooks;
    LauncherFw fw;
    LauncherDownload now;
    char why[96] = {};
    char note[64] = {};
    bool stopping = false;
    bool turns = false;                  ///< the ring
    Stage under = Stage::Download;       ///< what the last press began on
    int32_t w = 0;

    lv_obj_t* box = nullptr;             ///< all of the screen, over the frame; nullptr: under another page
    lv_obj_t* head = nullptr;            ///< the frame's corner: not here
    lv_group_t* group = nullptr;
    lv_timer_t* leave = nullptr;
    Icon icon;
    lv_obj_t* name = nullptr;
    lv_obj_t* sub = nullptr;
    lv_obj_t* reason = nullptr;
    lv_obj_t* barBack = nullptr;
    lv_obj_t* bar = nullptr;
    lv_obj_t* left = nullptr;
    lv_obj_t* right = nullptr;
    lv_obj_t* ring = nullptr;            ///< while there is no percent
    struct { lv_obj_t* line; lv_obj_t* text; } steps[std::size(kSteps)] = {};
    lv_obj_t* foot = nullptr;
    lv_obj_t* again = nullptr;
    lv_obj_t* back = nullptr;

    Kind kind() const override { return Kind::Download; }
    bool has_rows() const override { return false; }
    const char* title() const override { return "Updates"; }      // never seen
    size_t rows() const override { return 0; }
    void look(size_t, RowLook&) const override {}
    void pressed(size_t) override {}
    void chose() override {}

    void take(const LauncherDownload& d) {
        now = d;
        now.percent = std::min<uint8_t>(d.percent, 100);
        shown_text(d.why ? d.why : "", why, sizeof why);
        shown_text(d.note ? d.note : "", note, sizeof note);
        now.why = now.note = nullptr;
        if (now.stage != Stage::Download) stopping = false;
    }

    // ── Out of it ───────────────────────────────────────────────────────────

    /// The power button, and a press or a touch anywhere.
    void go_back() override {
        switch (now.stage) {
            case Stage::Download: {
                if (stopping || !hooks.cancel) return;
                stopping = true;
                refresh();
                const LauncherDownloadHooks h = hooks;
                h.cancel(h.user);                                 // the page may go with it
                return;
            }
            case Stage::Check:
            case Stage::Save: return;
            case Stage::Done:
            case Stage::Failed: return launcher_page_close();
        }
    }
    void try_again() {
        const LauncherDownloadHooks h = hooks;
        take({});
        refresh();
        h.retry(h.user);
    }
    /// A click is of the stage its press began on: what came meanwhile was not chosen.
    bool counts() { return click_counts() && under == now.stage; }

    /// The page whose object has event @p e; nullptr: it went earlier in this
    /// very event, which still bubbles on from its key.
    static DownloadPage* of(lv_event_t* e) {
        auto* page = static_cast<DownloadPage*>(page_find(Kind::Download));
        lv_obj_t* o = lv_event_get_current_target_obj(e);
        return page && (o == page->box || lv_obj_get_parent(o) == page->box) ? page : nullptr;
    }

    // ── What it is made of ──────────────────────────────────────────────────

    lv_obj_t* strip(int32_t x, int32_t y, int32_t width, int32_t h, lv_color_t color) {
        lv_obj_t* o = lv_obj_create(box);
        lv_obj_remove_style_all(o);
        lv_obj_set_pos(o, CP_S(x), CP_S(y));
        lv_obj_set_size(o, CP_S(width), CP_S(h));
        lv_obj_set_style_radius(o, CP_S(h / 2), 0);
        lv_obj_set_style_bg_color(o, color, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        return o;
    }
    lv_obj_t* addKey(int32_t x, const char* text, FwButtonKind kind, lv_event_cb_t pressed) {
        lv_obj_t* b = fw_button(box, text, kind, nullptr);
        lv_obj_set_pos(b, CP_S(x), CP_S(190));
        lv_obj_set_size(b, CP_S((w - 24) / 2), CP_S(36));
        watch_input(b);
        lv_obj_add_event_cb(b, pressed, LV_EVENT_CLICKED, nullptr);
        return b;
    }

    void on_screen(lv_obj_t* root, lv_group_t* g, Frame& frame) override {
        const lv_font_t* const small = &lv_font_montserrat_14;
        w = frame.w;
        group = g;
        head = frame.head;
        box = lv_obj_create(root);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(box, kPadMapBg, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_remove_flag(box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
        watch_input(box);
        lv_obj_add_event_cb(box, [](lv_event_t* e) {
            if (DownloadPage* self = of(e)) self->under = self->now.stage;
        }, LV_EVENT_PRESSED, nullptr);
        lv_obj_add_event_cb(box, [](lv_event_t* e) {
            DownloadPage* self = of(e);
            if (!self || lv_event_get_target_obj(e) != self->box || self->now.stage == Stage::Failed) return;   // there it has keys
            if (self->counts()) self->go_back();
        }, LV_EVENT_CLICKED, nullptr);

        icon.create(box, (w - 64) / 2, 16, 64, &lv_font_montserrat_24);
        icon.show(fw);
        char shown[64], text[96];
        shown_name(fw, shown, sizeof shown);
        snprintf(text, sizeof text, "%s %s", launcherShortName(shown), fw.newVersion);
        name = text_line(box, font_for(text, w - 16, &lv_font_montserrat_18, small), kText, 8, 86, w - 16, LV_TEXT_ALIGN_CENTER);
        line_text(name, text);
        sub = text_line(box, small, kSub, 8, 110, w - 16, LV_TEXT_ALIGN_CENTER);
        reason = lv_label_create(box);
        lv_obj_set_pos(reason, CP_S(16), CP_S(134));
        lv_obj_set_size(reason, CP_S(w - 32), 3 * lv_font_get_line_height(small));
        lv_obj_set_style_text_font(reason, small, 0);
        lv_obj_set_style_text_color(reason, kSub, 0);
        lv_obj_set_style_text_align(reason, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(reason, LV_LABEL_LONG_DOT);
        lv_label_set_text(reason, "");
        barBack = strip(kX, kBarY, w - 2 * kX, kBarH, kLine);
        bar = strip(kX, kBarY, 1, kBarH, CROSSPAD_THEME_PRIMARY);
        left = text_line(box, small, kText, kX, 153, 100, LV_TEXT_ALIGN_LEFT);
        right = text_line(box, small, kSub, w - kX - 160, 153, 160, LV_TEXT_ALIGN_RIGHT);
        ring = ring_make(box, w - kX - kWaitRing, 153);
        lv_obj_add_flag(ring, LV_OBJ_FLAG_HIDDEN);
        turns = false;
        const int32_t stepsX = (w - 3 * kStepW - 2 * kStepGap) / 2;
        for (size_t i = 0; i < std::size(kSteps); ++i) {
            const int32_t x = stepsX + static_cast<int32_t>(i) * (kStepW + kStepGap);
            steps[i].line = strip(x, 183, kStepW, 3, kStepLeft);
            steps[i].text = text_line(box, small, kSub, x, 189, kStepW, LV_TEXT_ALIGN_LEFT);
            line_text(steps[i].text, kSteps[i]);
        }
        foot = text_line(box, small, kSub, 8, 217, w - 16, LV_TEXT_ALIGN_CENTER);
        again = addKey(8, "Try again", FwButtonKind::Primary, [](lv_event_t* e) {
            DownloadPage* self = of(e);
            if (self && self->counts()) self->try_again();
        });
        back = addKey(16 + (w - 24) / 2, "Back", FwButtonKind::Normal, [](lv_event_t* e) {
            DownloadPage* self = of(e);
            if (self && self->counts()) self->go_back();
        });
        if (!hooks.retry) {
            lv_obj_set_pos(back, CP_S(8), CP_S(190));
            lv_obj_set_width(back, CP_S(w - 16));
        }
        Quiet quiet;
        lv_obj_add_flag(head, LV_OBJ_FLAG_HIDDEN);
        for (lv_obj_t* o : {again, back}) {
            lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            lv_group_add_obj(group, o);
        }
        lv_group_add_obj(group, box);
        lv_group_focus_obj(box);
        refresh();
    }

    void off_screen(bool rootGoes) override {
        if (!box) return;
        if (leave) lv_timer_delete(leave);
        leave = nullptr;
        icon.clear();
        lv_obj_t* const all = box;
        box = nullptr;
        if (rootGoes) return;
        Quiet quiet;
        for (lv_obj_t* o : {all, again, back}) lv_group_remove_obj(o);
        lv_obj_remove_flag(head, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(all, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(all);                                 // closed from one of its keys
    }
    bool icons_retry() override {
        icon.retry();
        return icon.waiting();
    }

    static void show(lv_obj_t* o, bool on) {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) == on) lv_obj_set_hidden(o, !on);
    }

    void refresh() {
        if (!box) return;                                         // under another page: it says it all when it is back
        const bool failed = now.stage == Stage::Failed, done = now.stage == Stage::Done, loads = now.stage == Stage::Download;
        for (lv_obj_t* o : {barBack, left, right, foot}) show(o, !failed);
        for (auto& s : steps) {
            show(s.line, !failed);
            show(s.text, !failed);
        }
        show(reason, failed);
        char text[96];
        if (failed) {
            line_text(sub, "Not installed");
            cp_label_text(reason, why);
        } else if (done) {
            line_text(sub, why[0] ? why : "Installed");
        } else {
            snprintf(text, sizeof text, "You have %s", fw.version);
            line_text(sub, note[0] ? note : fw.version[0] ? text : "New on this CrossPad");
        }
        cp_style_color(sub, LV_STYLE_TEXT_COLOR, failed ? kError : done ? CROSSPAD_THEME_PRIMARY : kSub);

        const int32_t percent = done ? 100 : now.stage == Stage::Check ? 0 : now.percent;
        const int32_t width = (w - 2 * kX) * percent / 100;
        show(bar, !failed && width > 0);
        cp_style_num(bar, LV_STYLE_WIDTH, CP_S(std::max(width, kBarH)));
        snprintf(text, sizeof text, "%d %%", static_cast<int>(percent));
        line_text(left, done ? "" : now.stage == Stage::Check ? "Checking..." : loads && !now.total ? "Connecting..." : text);
        text[0] = '\0';
        if (loads && now.total) {
            char of[16], got[16];
            fw_format_mb(now.total, of, sizeof of);
            fw_format_mb(std::min(now.done, now.total), got, sizeof got);
            if (char* unit = strchr(got, ' ')) *unit = '\0';
            snprintf(text, sizeof text, "%s of %s", got, of);
        }
        line_text(right, text);
        const bool waits = (loads && !now.total) || now.stage == Stage::Check;
        if (waits != turns) ring_turn(ring, turns = waits);
        const size_t at = done ? std::size(kSteps) : static_cast<size_t>(now.stage);
        for (size_t i = 0; i < std::size(kSteps); ++i) {
            cp_style_color(steps[i].line, LV_STYLE_BG_COLOR, i <= at ? lv_color_t(CROSSPAD_THEME_PRIMARY) : kStepLeft);
            cp_style_color(steps[i].text, LV_STYLE_TEXT_COLOR, i == at ? lv_color_t(CROSSPAD_THEME_PRIMARY) : kSub);
        }
        line_text(foot, done ? (note[0] ? note : "Press or touch: back")
                        : !loads ? "Do not turn it off"
                        : stopping ? "Stopping..."
                        : hooks.cancel ? "Press or touch: cancel" : "");
        focus(failed);
        if (done && !leave) {
            leave = lv_timer_create([](lv_timer_t*) { launcher_page_close(); }, kDoneMs, nullptr);
        } else if (!done && leave) {
            lv_timer_delete(leave);
            leave = nullptr;
        }
    }

    /// The encoder has the keys, or all of the page.
    void focus(bool keys) {
        if (lv_obj_get_group(box) == (keys ? nullptr : group)) return;
        Quiet quiet;
        if (keys) {
            show(again, hooks.retry);
            show(back, true);
            lv_group_focus_obj(hooks.retry ? again : back);
            lv_group_remove_obj(box);
        } else {
            lv_group_add_obj(group, box);
            lv_group_focus_obj(box);
            show(again, false);
            show(back, false);
        }
    }
};

DownloadPage* download_page() { return static_cast<DownloadPage*>(page_find(ListPage::Kind::Download)); }

} // namespace

void launcher_download_open(const LauncherDownloadHooks& hooks, const LauncherFw& fw, const LauncherDownload& now) {
    if (!launcher_home_is_open()) return;
    if (DownloadPage* before = download_page()) page_drop(before);
    auto* page = new DownloadPage;
    page->hooks = hooks;
    page->fw = fw;
    page->take(now);
    page_push(page);
}

void launcher_download_update(const LauncherDownload& now) {
    DownloadPage* page = download_page();
    if (!page) return;
    const bool wanted = page->stopping && now.stage == Stage::Failed;
    if (wanted) return page_drop(page);
    page->take(now);
    page->refresh();
}

} // namespace crosspad_gui

#endif // USE_LVGL
