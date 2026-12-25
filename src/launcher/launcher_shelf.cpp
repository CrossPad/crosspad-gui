// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "launcher_internal.h"

#include <cstdio>
#include <cstring>

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/touch_gesture.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "../fw/fw_text.h"

/* The home as a shelf: one large icon, its neighbours beside it. The objects
 * are the same few however many firmwares there are; moving shows other
 * firmwares in them.
 *
 * The encoder: the neighbours are in the group too, but never keep the focus.
 * One that gets it moves the shelf and hands it back to the middle, so each
 * step of a quick turn, which LVGL reads as one, moves the shelf by one. */

namespace crosspad_gui::launcher {

namespace {

constexpr int32_t kBig = 96, kSmall = 48;
constexpr int32_t kFrame = 108;
constexpr int32_t kSideX = 18, kSideY = 70, kFrameY = 36;
constexpr int32_t kBarW = 200, kBarH = 4;
constexpr int32_t kSwipe = 30;                 // of a finger's way along the shelf
constexpr lv_opa_t kSideOpa = 115;             // 45 %
inline const lv_color_t kBg = LV_COLOR_MAKE(0x0C, 0x0D, 0x0F);
inline const lv_color_t kTile = LV_COLOR_MAKE(0x20, 0x24, 0x2A);

/// One place of the shelf: a firmware's icon, or one of the launcher's own.
struct Tile {
    lv_obj_t* box = nullptr;
    Icon icon;
    lv_obj_t* place = nullptr;     // a tile with a symbol, for Store and the like
};

struct Shelf {
    lv_obj_t* root = nullptr;
    lv_obj_t* head = nullptr;
    lv_obj_t* back = nullptr;      // a shelf opened once: to the map
    Corner corner;
    Tile left, middle, right;
    lv_obj_t* badge = nullptr;
    lv_obj_t* name = nullptr;
    lv_obj_t* sub = nullptr;
    lv_obj_t* barBack = nullptr;
    lv_obj_t* bar = nullptr;
    lv_obj_t* foot = nullptr;
    bool onBack = false;           // the focus is on `back`
    bool swiped = false;
    bool moved = false;            // show_place() is due
    lv_point_t from = {};
};
Shelf* s;
size_t s_place;                                 // 0-based; the firmwares, then Store, Updates, Wi-Fi, Setup
char s_placeId[crosspad::kFwKitMax];            // its firmware, "" for one of the launcher's own
uint8_t s_ownPlace;                             // and which of those

size_t places() { return rules().count() + kPlaces; }

void tile_create(Tile& t, lv_obj_t* root, int32_t x, int32_t y, int32_t side, int32_t box, const lv_font_t* font) {
    t.box = lv_button_create(root);
    lv_obj_remove_style_all(t.box);
    lv_obj_set_pos(t.box, CP_S(x), CP_S(y));
    lv_obj_set_size(t.box, CP_S(box), CP_S(box));
    lv_obj_remove_flag(t.box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
    const int32_t in = (box - side) / 2;
    t.place = lv_label_create(t.box);
    lv_obj_set_pos(t.place, CP_S(in), CP_S(in));
    lv_obj_set_size(t.place, CP_S(side), CP_S(side));
    lv_obj_set_style_radius(t.place, CP_S(side / 8), 0);
    lv_obj_set_style_bg_opa(t.place, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t.place, kTile, 0);
    lv_obj_set_style_text_font(t.place, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(t.place, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(t.place, (CP_S(side) - lv_font_get_line_height(&lv_font_montserrat_24)) / 2, 0);
    lv_label_set_text(t.place, "");
    t.icon.create(t.box, in, in, side, font);
}

/// Shows place @p i, or nothing when there is none.
void tile_show(Tile& t, int32_t i) {
    const bool any = i >= 0 && i < static_cast<int32_t>(places());
    const bool fw = any && i < static_cast<int32_t>(rules().count());
    if (fw) t.icon.show(model().fw[rules().fwOnShelf(static_cast<size_t>(i))]);
    else t.icon.clear();
    lv_obj_set_hidden(t.place, !any || fw);
    if (any && !fw) {
        const size_t p = static_cast<size_t>(i) - rules().count();
        cp_label_text(t.place, kPlace[p].symbol);
        cp_style_color(t.place, LV_STYLE_TEXT_COLOR, p == 3 ? kSub : lv_color_hex(kPlaceColor));
    }
    // Not hidden with nothing in it: the encoder's turn at the end has to be seen.
    if (&t != &s->middle) {
        if (any) lv_obj_add_flag(t.box, LV_OBJ_FLAG_CLICKABLE);
        else lv_obj_remove_flag(t.box, LV_OBJ_FLAG_CLICKABLE);
    }
}

int middle_fw() { return rules().fwOnShelf(s_place); }

void name_font(const char* text) {
    lv_obj_set_style_text_font(s->name, font_for(text, cp_unscale(lv_obj_get_style_width(s->name, LV_PART_MAIN)),
                                                 &lv_font_montserrat_18, &lv_font_montserrat_14), 0);
}

void remember_place() {
    const int fw = middle_fw();
    fw_text::copy(s_placeId, fw >= 0 ? model().fw[fw].id : "", sizeof s_placeId);
    s_ownPlace = fw >= 0 ? 0 : static_cast<uint8_t>(s_place - rules().count());
}

void show_place() {
    s->moved = false;
    const auto i = static_cast<int32_t>(s_place);
    tile_show(s->middle, i);
    tile_show(s->left, i - 1);
    tile_show(s->right, i + 1);
    remember_place();
    const int fw = middle_fw();
    const char* name = fw >= 0 ? model().fw[fw].name : kPlace[s_place - rules().count()].name;
    name_font(name);
    line_text(s->name, name);
    const char* badge = fw >= 0 ? model().fw[fw].newVersion : "";
    lv_obj_set_hidden(s->badge, !badge[0]);
    cp_label_text(s->badge, badge);
    shelf_refresh();
}

/// Where the shelf stands in a new list: where it stood, by name and not by
/// number. Until a person has moved it, at the first: the countdown's.
void find_place() {
    if (!touched() || rules().counting()) {
        s_place = 0;
    } else if (!s_placeId[0]) {
        s_place = rules().count() + s_ownPlace;
    } else {
        for (size_t i = 0; i < rules().count(); ++i)
            if (strcmp(model().fw[rules().fwOnShelf(i)].id, s_placeId) == 0) s_place = i;
        s_place = LV_MIN(s_place, places() - 1);   // it is gone
    }
}

void show_moved(void*) {
    if (s && s->moved) show_place();
}

void move(int32_t by) {
    const int32_t to = static_cast<int32_t>(s_place) + by;
    if (to < 0 || to >= static_cast<int32_t>(places())) return;
    s_place = static_cast<size_t>(to);
    remember_place();
    if (s->moved) return;
    s->moved = true;
    lv_async_call(show_moved, nullptr);   // a quick turn is many steps of one read: only where it ends is drawn
}

void on_focused(lv_event_t* e) {
    if (!turned()) return;
    lv_obj_t* o = lv_event_get_target_obj(e);
    if (o == s->back) {
        s->onBack = true;
        return;
    }
    if (o == s->middle.box) return;
    const bool left = o == s->left.box;
    const bool fromBack = s->onBack;
    s->onBack = false;
    Quiet quiet;
    if (left && !fromBack && s_place == 0 && s->back) {   // before the first: the way back to the map
        s->onBack = true;
        lv_group_focus_obj(s->back);
        return;
    }
    if (!fromBack) move(left ? -1 : 1);
    lv_group_focus_obj(s->middle.box);
}

/// This press is a finger's that went along the shelf.
bool swipe(lv_event_t* e) {
    lv_indev_t* in = lv_event_get_indev(e);
    return s->swiped && in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER;
}

void on_clicked(lv_event_t* e) {
    if (!click_ok() || swipe(e)) return;
    lv_obj_t* o = lv_event_get_current_target_obj(e);
    if (o == s->left.box) move(-1);
    else if (o == s->right.box) move(1);
    else if (!was_pressed(middle_fw())) return;
    else if (const int fw = middle_fw(); fw >= 0) act({LauncherAct::Start, static_cast<int16_t>(fw)});
    else act({kPlace[s_place - rules().count()].act});
}

void on_held(lv_event_t* e) {
    const int fw = middle_fw();
    if (fw >= 0 && was_pressed(fw) && !swipe(e) && hold_ok(e)) act({LauncherAct::Options, static_cast<int16_t>(fw)});
}

void on_back_clicked(lv_event_t*) {
    if (click_ok()) leave_shelf_once();
}

/// A finger along the shelf; what it pressed gets no click for it.
void on_finger(lv_event_t* e) {
    lv_indev_t* in = lv_event_get_indev(e);
    if (!in || lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        s->from = p;
        s->swiped = false;
        return;
    }
    const int32_t dx = cp_unscale(p.x - s->from.x), dy = cp_unscale(p.y - s->from.y);
    if (LV_ABS(dx) >= kSwipe && LV_ABS(dx) > LV_ABS(dy)) s->swiped = true;   // a slow one opens no options
    if (lv_event_get_code(e) == LV_EVENT_RELEASED && s->swiped && click_ok()) move(dx < 0 ? 1 : -1);
}

lv_obj_t* strip(lv_obj_t* root, int32_t x, lv_color_t color) {
    lv_obj_t* o = lv_obj_create(root);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(x), CP_S(204));
    lv_obj_set_size(o, CP_S(kBarW), CP_S(kBarH));
    lv_obj_set_style_radius(o, CP_S(2), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

} // namespace

void shelf_build(lv_obj_t* root, int32_t w, bool keepPlace) {
    if (keepPlace) find_place();
    else s_place = 0;

    s = new Shelf{};
    s->root = root;
    lv_obj_set_style_bg_color(root, kBg, 0);
    lv_obj_add_flag(root, kDragsHorizontal);
    s->corner.create(root, w);

    Quiet quiet;
    int32_t headX = 10;
    if (rules().shelfOnce()) {
        s->back = lv_button_create(root);
        lv_obj_remove_style_all(s->back);
        lv_obj_set_size(s->back, CP_S(28), CP_S(26));
        lv_obj_set_style_radius(s->back, CP_S(5), 0);
        lv_obj_t* arrow = text_line(s->back, &lv_font_montserrat_14, CROSSPAD_THEME_PRIMARY, 0, 5, 28, LV_TEXT_ALIGN_CENTER);
        lv_label_set_text(arrow, LV_SYMBOL_LEFT);
        nav_focus_ring(s->back);
        lv_obj_add_event_cb(s->back, on_back_clicked, LV_EVENT_CLICKED, nullptr);
        headX = 30;
    }
    s->head = text_line(root, &lv_font_montserrat_14, kSub, headX, 5, w - 64 - headX, LV_TEXT_ALIGN_LEFT);

    tile_create(s->left, root, kSideX, kSideY, kSmall, kSmall, &lv_font_montserrat_24);
    tile_create(s->middle, root, (w - kFrame) / 2, kFrameY, kBig, kFrame, &lv_font_montserrat_24);
    tile_create(s->right, root, w - kSideX - kSmall, kSideY, kSmall, kSmall, &lv_font_montserrat_24);
    for (Tile* t : {&s->left, &s->right}) {
        lv_obj_set_style_image_opa(t->icon.img, kSideOpa, 0);
        lv_obj_set_style_opa(t->icon.letter, kSideOpa, 0);
        lv_obj_set_style_opa(t->place, kSideOpa, 0);
        lv_obj_remove_flag(t->box, LV_OBJ_FLAG_CLICK_FOCUSABLE);   // a tap moves the shelf once, by its click
    }
    lv_obj_t* frame = s->middle.box;
    lv_obj_set_style_radius(frame, CP_S(16), 0);
    // The frame is there without the focus too (it is on the way back, or a finger was last).
    lv_obj_set_style_outline_width(frame, CP_S(2), 0);
    lv_obj_set_style_outline_pad(frame, CP_S(-2), 0);
    lv_obj_set_style_outline_color(frame, lv_color_hex(0x5C636C), 0);
    lv_obj_set_style_outline_color(frame, lv_color_white(), LV_STATE_FOCUSED);
    lv_obj_add_event_cb(frame, on_held, LV_EVENT_LONG_PRESSED, nullptr);

    for (lv_obj_t* o : {s->back, s->left.box, s->middle.box, s->right.box}) {
        if (!o) continue;
        if (o != s->back) lv_obj_add_event_cb(o, on_clicked, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(o, on_focused, LV_EVENT_FOCUSED, nullptr);
        watch_input(o);
        lv_group_add_obj(home_group(), o);
    }
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED})
        lv_obj_add_event_cb(root, on_finger, code, nullptr);

    s->badge = lv_label_create(root);
    lv_obj_set_style_text_font(s->badge, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s->badge, lv_color_hex(0x1C1200), 0);
    lv_obj_set_style_bg_color(s->badge, kNew, 0);
    lv_obj_set_style_bg_opa(s->badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s->badge, CP_S(10), 0);
    lv_obj_set_style_pad_hor(s->badge, CP_S(9), 0);
    lv_obj_set_style_pad_ver(s->badge, CP_S(2), 0);
    lv_obj_set_pos(s->badge, CP_S(w / 2 + 20), CP_S(28));
    lv_label_set_text(s->badge, "");

    s->name = text_line(root, &lv_font_montserrat_18, kText, 8, 150, w - 16, LV_TEXT_ALIGN_CENTER);
    s->sub = text_line(root, &lv_font_montserrat_14, kSub, 8, 176, w - 16, LV_TEXT_ALIGN_CENTER);
    s->barBack = strip(root, (w - kBarW) / 2, kLine);
    s->bar = strip(root, (w - kBarW) / 2, CROSSPAD_THEME_PRIMARY);
    s->foot = text_line(root, &lv_font_montserrat_14, kSub, 8, 214, w - 16, LV_TEXT_ALIGN_CENTER);

    lv_group_focus_obj(s->middle.box);
    show_place();
}

void shelf_update() {
    if (!s) return;
    find_place();
    show_place();
}

int shelf_fw_at(lv_obj_t* tile) { return s && tile == s->middle.box ? middle_fw() : -1; }

void shelf_refresh() {
    if (!s) return;
    const uint32_t now = lv_tick_get();
    char text[96];
    launcherUpdatesText(model(), text, sizeof text);
    const bool isNew = launcherNewCount(model()) > 0;
    if (!text[0]) fw_text::copy(text, rules().shelfOnce() ? "All firmware" : "Launcher", sizeof text);
    line_text(s->head, text);
    cp_style_color(s->head, LV_STYLE_TEXT_COLOR, isNew ? kNew : kSub);

    const int fw = middle_fw();
    if (fw >= 0) {
        const LauncherFw& f = model().fw[fw];
        const char* state = failed(f) ? "did not start" : fw == rules().lastUsed() ? "last used" : f.ready ? "ready" : "on card";
        snprintf(text, sizeof text, "%s  -  %s", f.version, state);
    } else {
        place_sub(static_cast<uint8_t>(s_place - rules().count()), text, sizeof text);
        if (places() == kPlaces && s_place == 0) fw_text::copy(text, "No firmware yet", sizeof text);   // Store
    }
    line_text(s->sub, text);
    cp_style_color(s->sub, LV_STYLE_TEXT_COLOR, fw >= 0 && failed(model().fw[fw]) ? kError : kSub);

    const uint32_t left = rules().secondsLeft(now);
    if (lv_obj_has_flag(s->bar, LV_OBJ_FLAG_HIDDEN) != (left == 0)) {
        lv_obj_set_hidden(s->bar, left == 0);
        lv_obj_set_hidden(s->barBack, left == 0);
    }
    if (left) {
        lv_obj_set_width(s->bar, CP_S(kBarW * static_cast<int32_t>(left) * 1000 / static_cast<int32_t>(kLauncherCountdownMs)));
        snprintf(text, sizeof text, "Starts in %u s", static_cast<unsigned>(left));
    } else if (fw >= 0) {
        snprintf(text, sizeof text, "%u / %u     Press: start", static_cast<unsigned>(s_place + 1),
                 static_cast<unsigned>(rules().count()));
    } else {
        fw_text::copy(text, "Press: open", sizeof text);
    }
    line_text(s->foot, text);
    cp_style_color(s->foot, LV_STYLE_TEXT_COLOR, left ? CROSSPAD_THEME_PRIMARY : kSub);
    s->corner.update();
}

bool shelf_icons_retry() {
    bool waiting = false;
    if (s) for (Tile* t : {&s->middle, &s->left, &s->right}) {
        t->icon.retry();
        waiting |= t->icon.waiting();
    }
    return waiting;
}

void shelf_destroy() {
    if (!s) return;
    for (Tile* t : {&s->middle, &s->left, &s->right}) t->icon.clear();
    lv_async_call_cancel(show_moved, nullptr);
    lv_obj_remove_event_cb(s->root, on_finger);
    lv_obj_remove_flag(s->root, kDragsHorizontal);
    delete s;
    s = nullptr;
}

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
