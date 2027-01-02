// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "launcher_internal.h"

#include <cstdio>

#include "crosspad-gui/components/pad_map.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"

/* The home as a picture of the pads: 1-12 firmwares, 13-16 the launcher's own. */

namespace crosspad_gui::launcher {

namespace {

constexpr int32_t kHead = 28;
constexpr int32_t kIconSide = 24;
constexpr int32_t kEdge = 5;          // the icon and the name from the cell's edge
constexpr int32_t kRing = 1;          // the focus in the gap between the cells: a frame and the pad's number stay seen
constexpr int32_t kStateX = 31;
constexpr int32_t kPlainX = 9;        // the texts beside a coloured edge
constexpr int32_t kNumberW = 17;

struct Map {
    lv_obj_t* line = nullptr;
    lv_obj_t* barBack = nullptr;
    lv_obj_t* bar = nullptr;
    int32_t barW = 0;
    lv_obj_t* placeSub[kPlaces] = {};
    lv_obj_t* updatesStripe = nullptr;
    Corner corner;
    Icon icons[kLauncherFwPads];
};
Map* s;

void on_clicked(lv_event_t* e) {
    if (!click_ok()) return;
    const auto pad = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    if (pad >= kPlacePad) act({kPlace[pad - kPlacePad].act});
    else if (rules().isAllPad(pad)) act({LauncherAct::OpenList});
    else if (const int fw = rules().fwOnPad(pad); fw >= 0 && was_pressed(fw)) act({LauncherAct::Start, static_cast<int16_t>(fw)});
}

void on_held(lv_event_t* e) {
    const auto pad = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    const int fw = rules().fwOnPad(pad);
    if (fw >= 0 && was_pressed(fw) && hold_ok(e)) act({LauncherAct::Options, static_cast<int16_t>(fw)});
}

lv_obj_t* cell(lv_obj_t* root, uint8_t pad, const PadMapRect& r, lv_color_t color) {
    lv_obj_t* c = pad_map_cell(root, r, color, false, kRing);
    void* user = reinterpret_cast<void*>(static_cast<uintptr_t>(pad));
    lv_obj_add_event_cb(c, on_clicked, LV_EVENT_CLICKED, user);
    if (pad < kLauncherFwPads) lv_obj_add_event_cb(c, on_held, LV_EVENT_LONG_PRESSED, user);
    lv_obj_set_user_data(c, user);
    watch_input(c);
    lv_group_add_obj(home_group(), c);
    return c;
}

void firmware_cell(lv_obj_t* root, uint8_t pad, const PadMapRect& r, int fwIndex) {
    const LauncherFw& fw = model().fw[fwIndex];
    const bool isNew = fw.newVersion[0] != '\0';
    const lv_color_t edge = isNew ? kNew : CROSSPAD_THEME_PRIMARY;
    lv_obj_t* c = cell(root, pad, r, edge);
    if (isNew || fwIndex == rules().lastUsed()) lv_obj_set_style_border_width(c, CP_S(2), 0);
    // A border moves what is in the cell; the icon and the texts stay where they are without one.
    const int32_t in = lv_obj_get_style_border_width(c, LV_PART_MAIN) ? 2 : 0;

    Icon& icon = s->icons[pad];
    icon.create(c, kEdge - in, 5 - in, kIconSide, &lv_font_montserrat_18);
    icon.show(fw);

    const bool bad = failed(fw);
    lv_obj_t* st = text_line(c, &lv_font_montserrat_10, bad ? kError : isNew ? kNew : fw.ready ? CROSSPAD_THEME_PRIMARY : kSub,
                             kStateX - in, 10 - in, r.w - kStateX - 5, LV_TEXT_ALIGN_RIGHT);
    lv_label_set_text(st, bad ? "failed" : isNew ? fw.newVersion : fw.ready ? "ready" : "card");

    /* A long name takes the number's place too: the cell's place is the pad's. */
    const char* name = launcherShortName(fw.name);
    lv_point_t size;
    lv_text_get_size(&size, name, &lv_font_montserrat_10, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool number = cp_unscale(size.x) <= r.w - kEdge - kNumberW;
    lv_obj_t* n = text_line(c, &lv_font_montserrat_10, kText, kEdge - in, r.h - 16 - in,
                            r.w - kEdge - (number ? kNumberW : 3), LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(n, name);
    if (number) lv_obj_align(pad_map_number(c, pad + 1), LV_ALIGN_BOTTOM_RIGHT, CP_S(in - 5), CP_S(in - 3));
}

/// Pads 12 "All (n)" and 13-16: a name, a line under it, a coloured edge.
lv_obj_t* plain_cell(lv_obj_t* root, uint8_t pad, const PadMapRect& r, lv_color_t color, const char* name, const char* sub,
                     lv_obj_t** stripe) {
    lv_obj_t* c = cell(root, pad, r, color);
    lv_obj_t* st = pad_map_stripe(c, r, color);
    if (stripe) *stripe = st;
    lv_obj_t* n = text_line(c, &lv_font_montserrat_14, kText, kPlainX, 6, r.w - 13, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(n, name);
    lv_obj_t* l = text_line(c, &lv_font_montserrat_10, kSub, kPlainX, r.h - 16, r.w - kPlainX - kNumberW, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(l, sub);
    pad_map_number(c, pad + 1);
    return l;
}

void empty_cell(lv_obj_t* root, const PadMapRect& r) {
    lv_obj_t* o = lv_obj_create(root);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(r.x), CP_S(r.y));
    lv_obj_set_size(o, CP_S(r.w), CP_S(r.h));
    lv_obj_set_style_radius(o, CP_S(5), 0);
    lv_obj_set_style_border_width(o, CP_S(1), 0);
    lv_obj_set_style_border_color(o, kLine, 0);
    lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
}

lv_obj_t* strip(lv_obj_t* root, int32_t x, int32_t y, int32_t w, lv_color_t color) {
    lv_obj_t* o = lv_obj_create(root);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(x), CP_S(y));
    lv_obj_set_size(o, CP_S(w), CP_S(3));
    lv_obj_set_style_radius(o, CP_S(1), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

} // namespace

void pads_build(lv_obj_t* root, int32_t w, int32_t h, int focusPad) {
    s = new Map{};
    lv_obj_set_style_bg_color(root, kPadMapBg, 0);
    s->corner.create(root, w);
    s->line = text_line(root, &lv_font_montserrat_14, kText, 10, 4, w - 74, LV_TEXT_ALIGN_LEFT);
    s->barW = w - 8;
    s->barBack = strip(root, 4, 23, s->barW, kLine);
    s->bar = strip(root, 4, 23, s->barW, CROSSPAD_THEME_PRIMARY);

    Quiet quiet;
    lv_obj_t* focus = nullptr;
    char text[32];
    for (uint8_t pad = 0; pad < kLauncherPads; ++pad) {   // made in the pads' order: the encoder's too
        const PadMapRect r = pad_map_rect(pad + 1, w, h, kHead);
        if (pad >= kPlacePad) {
            const uint8_t i = pad - kPlacePad;
            const lv_color_t color = i == 3 ? kPadMapDim : lv_color_hex(kPlaceColor);
            s->placeSub[i] = plain_cell(root, pad, r, color, kPlace[i].name, "", i == 1 ? &s->updatesStripe : nullptr);
        } else if (rules().isAllPad(pad)) {
            snprintf(text, sizeof text, "All (%u)", static_cast<unsigned>(rules().count()));
            plain_cell(root, pad, r, CROSSPAD_THEME_PRIMARY, text, "list", nullptr);
        } else if (const int fw = rules().fwOnPad(pad); fw >= 0) {
            firmware_cell(root, pad, r, fw);
        } else {
            empty_cell(root, r);
            continue;
        }
        const int fw = rules().fwOnPad(pad);
        const bool here = focusPad >= 0 ? pad == focusPad : fw >= 0 && fw == rules().lastUsed();
        if (!focus || here) focus = lv_obj_get_child(root, -1);
    }
    if (focus) lv_group_focus_obj(focus);
    pads_refresh();
}

void pads_choose(int fw) {
    if (!s) return;
    Quiet quiet;
    for (uint32_t i = 0; i < lv_obj_get_child_count(home_root()); ++i) {
        lv_obj_t* cell = lv_obj_get_child(home_root(), static_cast<int32_t>(i));
        if (lv_obj_get_group(cell) && pads_fw_at(cell) == fw) return lv_group_focus_obj(cell);   // not on a pad: it stays
    }
}

void pads_refresh() {
    if (!s) return;
    const uint32_t now = lv_tick_get();
    char text[96];
    const LauncherTone tone = launcherTopLine(rules(), model(), now, text, sizeof text);
    line_text(s->line, text);
    cp_style_color(s->line, LV_STYLE_TEXT_COLOR, tone_color(tone));

    const uint32_t left = rules().secondsLeft(now);
    if (lv_obj_has_flag(s->bar, LV_OBJ_FLAG_HIDDEN) != (left == 0)) {
        lv_obj_set_hidden(s->bar, left == 0);
        lv_obj_set_hidden(s->barBack, left == 0);
    }
    if (left) lv_obj_set_width(s->bar, CP_S(s->barW * static_cast<int32_t>(left) * 1000 / static_cast<int32_t>(kLauncherCountdownMs)));

    const bool isNew = launcherNewCount(model()) > 0;
    cp_style_color(s->updatesStripe, LV_STYLE_BG_COLOR, isNew ? kNew : lv_color_hex(kPlaceColor));
    cp_style_color(s->placeSub[1], LV_STYLE_TEXT_COLOR, isNew ? kNew : kSub);
    for (uint8_t i = 0; i < kPlaces; ++i) {
        place_sub(i, text, sizeof text);
        line_text(s->placeSub[i], text);
    }
    s->corner.update();
}

int pads_fw_at(lv_obj_t* cell) {
    // The map's own background bubbles here too; it has no pad.
    return cell == home_root() ? -1 : rules().fwOnPad(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(cell))));
}

int pads_focused() {
    lv_obj_t* o = s ? lv_group_get_focused(home_group()) : nullptr;
    return o ? static_cast<int>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(o))) : -1;
}

bool pads_icons_retry() {
    bool waiting = false;
    if (s) for (Icon& i : s->icons) {
        i.retry();
        waiting |= i.waiting();
    }
    return waiting;
}

const Icon* pads_icon(uint8_t padIdx) { return s && padIdx < kLauncherFwPads ? &s->icons[padIdx] : nullptr; }

void pads_destroy() {
    if (!s) return;
    for (Icon& i : s->icons) i.clear();
    delete s;
    s = nullptr;
}

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
