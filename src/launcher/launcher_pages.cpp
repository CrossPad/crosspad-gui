// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "launcher_internal.h"

#include <cstdio>
#include <cstring>

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/pad_map.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "../fw/fw_text.h"

/* Full-screen pages over the home: "did not start", Setup, a firmware's
 * options. One at a time, each with an encoder group of its own; the power
 * click closes it. */

namespace crosspad_gui {

namespace launcher {

namespace {

constexpr int32_t kRowH = 37, kRowGap = 4;
constexpr int32_t kTitleH = 27;

struct Page {
    lv_obj_t* root = nullptr;
    lv_group_t* group = nullptr;
    uint32_t backToken = 0;
    bool corner = false;
    Corner status;
    Icon icon;
    lv_obj_t* list = nullptr;
    int32_t rowW = 0;
    uint32_t ownRows = 0;          // before the launcher's: "Home screen"
    char id[crosspad::kFwKitMax] = {};
};
Page* p;

struct Pressed {
    void (*fn)(void*);
    void* user;
};

void close_page(bool rootGoes);

bool on_back(void*) {
    if (!p) return false;
    launcher_page_close();
    return true;
}

void open_page() {
    launcher_page_close();
    p = new Page{};
    /* Beside the home, not in it: a view built again leaves the page alone. */
    p->root = lv_obj_create(lv_obj_get_parent(home_root()));
    lv_obj_remove_style_all(p->root);
    lv_obj_set_size(p->root, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(p->root, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_bg_color(p->root, kPadMapBg, 0);
    lv_obj_set_style_bg_opa(p->root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(p->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p->root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(p->root, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(p->root, [](lv_event_t* e) {   // the screen under it was cleared
        if (p && lv_event_get_target_obj(e) == p->root) close_page(true);
    }, LV_EVENT_DELETE, nullptr);
    lv_obj_update_layout(p->root);
    p->group = nav_group_open(home_group());
    p->backToken = ui_back_push(on_back, nullptr);
    cover_changed();
}

/// @p rootGoes: the page's root is being deleted already.
void close_page(bool rootGoes) {
    Page* page = p;
    p = nullptr;
    ui_back_remove(page->backToken);
    page->icon.clear();
    nav_group_close(page->group);
    if (!rootGoes) {
        lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(page->root);   // closed from its own rows
    }
    delete page;
    if (launcher_home_is_open()) launcher_home_resume();
}

int32_t width() { return cp_unscale(lv_obj_get_width(p->root)); }

/// The page's name, a way back for a finger, the corner, a line under them.
void page_title(const char* title) {
    const int32_t w = width();
    lv_obj_t* back = lv_button_create(p->root);
    lv_obj_remove_style_all(back);
    lv_obj_set_size(back, CP_S(w - 64), CP_S(kTitleH));
    lv_obj_t* arrow = text_line(back, &lv_font_montserrat_14, kSub, 8, 5, 16, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(arrow, LV_SYMBOL_LEFT);
    lv_obj_t* l = text_line(back, &lv_font_montserrat_14, kText, 26, 5, w - 64 - 30, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(l, title);
    nav_focus_ring(back);
    lv_obj_add_event_cb(back, [](lv_event_t*) { launcher_page_close(); }, LV_EVENT_CLICKED, nullptr);
    lv_group_add_obj(p->group, back);

    p->corner = true;
    p->status.create(p->root, w);
    lv_obj_t* line = lv_obj_create(p->root);
    lv_obj_remove_style_all(line);
    lv_obj_set_pos(line, 0, CP_S(kTitleH));
    lv_obj_set_size(line, LV_PCT(100), CP_S(1));
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(line, kLine, 0);
}

void make_list(int32_t y) {
    p->rowW = width() - 16;
    p->list = lv_obj_create(p->root);
    lv_obj_remove_style_all(p->list);
    lv_obj_set_pos(p->list, CP_S(8), CP_S(y));
    lv_obj_set_size(p->list, CP_S(p->rowW), CP_S(cp_unscale(lv_obj_get_height(p->root)) - y));
    lv_obj_set_flex_flow(p->list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(p->list, CP_S(kRowGap), 0);
    lv_obj_set_style_pad_bottom(p->list, CP_S(kRowGap), 0);
    lv_obj_set_scroll_dir(p->list, LV_DIR_VER);
}

/// The value's label of a row, its last child but for the arrow's text in it.
lv_obj_t* value_of(lv_obj_t* row) { return lv_obj_get_child(row, 1); }

void set_value(lv_obj_t* row, const char* value, bool opens) {
    char text[64];
    snprintf(text, sizeof text, "%s%s%s", value, value[0] && opens ? "  " : "", opens ? LV_SYMBOL_RIGHT : "");
    cp_label_text(value_of(row), text);
}

lv_obj_t* add_row(const LauncherRow& r) {
    lv_obj_t* row = fw_button(p->list, r.text, FwButtonKind::Normal, p->group);
    lv_obj_set_size(row, CP_S(p->rowW), CP_S(kRowH));
    lv_obj_t* text = lv_obj_get_child(row, 0);
    const int32_t inner = p->rowW - 20;   // fw_button's padding
    lv_point_t size;
    const char* value = r.value ? r.value : "";
    lv_text_get_size(&size, value, &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t valueW = LV_MIN(cp_unscale(size.x) + 28, inner / 2);
    lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
    lv_obj_set_size(text, CP_S(inner - valueW), lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_align(text, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* v = text_line(row, &lv_font_montserrat_14, kSub, 0, 0, inner / 2, LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_user_data(row, reinterpret_cast<void*>(static_cast<uintptr_t>(r.opens)));
    set_value(row, value, r.opens);

    auto* pressed = static_cast<Pressed*>(lv_malloc(sizeof(Pressed)));
    if (!pressed) return row;
    *pressed = {r.pressed, r.user};
    lv_obj_add_event_cb(row, [](lv_event_t* e) {
        const Pressed on = *static_cast<Pressed*>(lv_event_get_user_data(e));   // the page may go with the call
        if (on.fn) on.fn(on.user);
    }, LV_EVENT_CLICKED, pressed);
    lv_obj_add_event_cb(row, [](lv_event_t* e) { lv_free(lv_event_get_user_data(e)); }, LV_EVENT_DELETE, pressed);
    return row;
}

const char* view_name() { return rules().chosenView() == LauncherView::Shelf ? "shelf" : "pads"; }

void next_view(void*) {
    launcher_home_set_view(rules().chosenView() == LauncherView::Shelf ? LauncherView::Pads : LauncherView::Shelf);
    set_value(lv_obj_get_child(p->list, 0), view_name(), false);
}

int index_of(const char* id) {
    for (size_t i = 0; i < rules().count(); ++i)
        if (strcmp(model().fw[i].id, id) == 0) return static_cast<int>(i);
    return -1;
}

/// The firmware to go on with: ready, and not the one that failed.
int other_ready(int failed) {
    for (size_t i = 0; i < rules().count(); ++i) {
        const int fw = rules().fwOnShelf(i);
        if (fw != failed && model().fw[fw].ready) return fw;
    }
    return -1;
}

/// A key of "did not start"; what it starts is found when it is pressed.
void failed_key(int32_t x, int32_t y, int32_t w, const char* text, FwButtonKind kind, lv_event_cb_t cb) {
    lv_obj_t* b = fw_button(p->root, text, kind, p->group);
    lv_obj_set_pos(b, CP_S(x), CP_S(y));
    lv_obj_set_size(b, CP_S(w), CP_S(36));
    lv_obj_t* l = lv_obj_get_child(b, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, CP_S(w - 20), lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
}

void start_from_page(int fw) {
    launcher_page_close();
    if (fw >= 0) act({LauncherAct::Start, static_cast<int16_t>(fw)});
}

} // namespace

void pages_refresh() {
    if (p && p->corner) p->status.update();
}

bool pages_icons_retry() {
    if (!p) return false;
    p->icon.retry();
    return p->icon.waiting();
}

} // namespace launcher

using namespace launcher;

void launcher_failed_open(const char* id, LauncherCause cause) {
    if (!launcher_home_is_open()) return;
    const int fw = index_of(id);
    if (fw < 0) return;
    const LauncherFw& f = model().fw[fw];
    set_failed(f);
    open_page();
    fw_text::copy(p->id, f.id, sizeof p->id);
    const int32_t w = width();
    char text[96];
    snprintf(text, sizeof text, "%s did not start", launcherShortName(f.name));
    lv_obj_t* title = text_line(p->root, font_for(text, w - 16, &lv_font_montserrat_18, &lv_font_montserrat_14), kError, 8, 16,
                                w - 16, LV_TEXT_ALIGN_CENTER);
    lv_label_set_text(title, text);
    p->icon.create(p->root, (w - 64) / 2, 48, 64, &lv_font_montserrat_24);
    p->icon.show(f);
    lv_obj_t* why = text_line(p->root, &lv_font_montserrat_14, kSub, 8, 119, w - 16, LV_TEXT_ALIGN_CENTER);
    lv_label_set_text(why, launcherCauseText(cause));

    const int other = other_ready(fw);
    if (other >= 0) snprintf(text, sizeof text, "Start %s", model().fw[other].name);
    else fw_text::copy(text, "Show the home screen", sizeof text);
    failed_key(8, 146, w - 16, text, FwButtonKind::Primary, [](lv_event_t*) { start_from_page(other_ready(index_of(p->id))); });
    const int32_t half = (w - 24) / 2;
    failed_key(8, 190, half, "Try again", FwButtonKind::Normal, [](lv_event_t*) { start_from_page(index_of(p->id)); });
    failed_key(16 + half, 190, half, "Reinstall", FwButtonKind::Normal, [](lv_event_t*) {
        const int i = index_of(p->id);
        const LauncherHooks h = hooks();
        if (i >= 0 && h.reinstall) h.reinstall(model().fw[i], h.user);
    });
}

void launcher_setup_open(const LauncherRow* rows, size_t count) {
    if (!launcher_home_is_open()) return;
    open_page();
    page_title("Setup");
    make_list(32);
    LauncherRow view;
    view.text = "Home screen";
    view.value = view_name();
    view.pressed = next_view;
    lv_group_focus_obj(add_row(view));
    p->ownRows = 1;
    for (size_t i = 0; i < count; ++i) add_row(rows[i]);
}

void launcher_options_open(const LauncherFw& fw, const LauncherRow* rows, size_t count) {
    if (!launcher_home_is_open()) return;
    open_page();
    page_title(launcherShortName(fw.name));
    const int32_t w = width();
    p->icon.create(p->root, 14, 38, 48, &lv_font_montserrat_24);
    p->icon.show(fw);
    lv_obj_t* name = text_line(p->root, font_for(fw.name, w - 84, &lv_font_montserrat_18, &lv_font_montserrat_14), kText, 74, 40,
                               w - 84, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(name, fw.name);
    char text[64];
    snprintf(text, sizeof text, "%s  -  %s", fw.version, fw.ready ? "ready" : "on card");
    lv_obj_t* ver = text_line(p->root, &lv_font_montserrat_14, kSub, 74, 64, w - 84, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(ver, text);
    make_list(94);
    for (size_t i = 0; i < count; ++i) {
        lv_obj_t* row = add_row(rows[i]);
        if (i == 0) lv_group_focus_obj(row);
    }
}

void launcher_page_close() {
    if (p) close_page(false);
}

bool launcher_page_is_open() { return p != nullptr; }

void launcher_page_set_value(size_t index, const char* value) {
    if (!p || !p->list) return;
    lv_obj_t* row = lv_obj_get_child(p->list, static_cast<int32_t>(index + p->ownRows));
    if (row) set_value(row, value, lv_obj_get_user_data(row) != nullptr);
}

} // namespace crosspad_gui

#endif // USE_LVGL
