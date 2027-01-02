// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "launcher_page.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <vector>

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/pad_map.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "../fw/fw_text.h"

/* Full-screen pages over the home: "did not start", the menu, the settings, a
 * firmware's options. All but the first are lists on one screen; one opened
 * from another leads back to it. The encoder has a group of its own there.
 *
 * A page that goes may tell the launcher (its destructor does), and that may
 * close pages or the home: what is taken out of here is held until all is in
 * place again, and `p` and the home are not used after that. */

namespace crosspad_gui {

namespace launcher {

namespace {

constexpr size_t kDepth = 5;

struct Page {
    lv_obj_t* root = nullptr;
    lv_group_t* group = nullptr;
    uint32_t backToken = 0;
    // A list:
    Frame frame;
    RowList list;
    std::unique_ptr<ListPage> stack[kDepth];
    size_t depth = 0;
    // "Did not start":
    Icon icon;
    char id[crosspad::kFwKitMax] = {};
    bool down = false;             ///< the last press began here, and since power-up

    ListPage* top() const { return depth ? stack[depth - 1].get() : nullptr; }
    bool rows() const { return depth && top()->has_rows(); }
};
Page* p;

std::unique_ptr<Page> take_page(bool rootGoes);
void close_page(bool rootGoes);

bool on_back(void*) {
    if (!p) return false;
    if (ListPage* top = p->top()) top->go_back();
    else launcher_page_close();
    return true;
}

/// Returns what was open, for the caller to hold until it is done.
[[nodiscard]] std::unique_ptr<Page> open_page() {
    std::unique_ptr<Page> before = take_page(false);
    p = new Page{};
    /* Beside the home, not in it: a view built again leaves the page alone. */
    p->root = lv_obj_create(lv_obj_get_parent(home_root()));
    lv_obj_remove_style_all(p->root);
    lv_obj_set_size(p->root, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(p->root, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_bg_color(p->root, kListBg, 0);
    lv_obj_set_style_bg_opa(p->root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(p->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(p->root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(p->root, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_add_event_cb(p->root, [](lv_event_t* e) {   // the screen under it was cleared
        if (p && lv_event_get_target_obj(e) == p->root) close_page(true);
    }, LV_EVENT_DELETE, nullptr);
    lv_obj_add_event_cb(p->root, [](lv_event_t* e) {
        if (p) p->down = !rules().ignored(input_of(lv_event_get_indev(e)));
    }, LV_EVENT_PRESSED, nullptr);
    for (lv_event_code_t code : {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
        lv_obj_add_event_cb(p->root, [](lv_event_t* e) {
            if (p) rules().release(input_of(lv_event_get_indev(e)));
        }, code, nullptr);
    lv_obj_update_layout(p->root);
    p->group = nav_group_open(home_group());
    p->backToken = ui_back_push(on_back, nullptr);
    cover_changed();
    return before;
}

/// All of it off the screen. @p rootGoes: the page's root is being deleted already.
std::unique_ptr<Page> take_page(bool rootGoes) {
    std::unique_ptr<Page> page(p);
    p = nullptr;
    if (!page) return page;
    ui_back_remove(page->backToken);
    if (ListPage* top = page->top()) top->off_screen(true);
    page->list.destroy();
    page->icon.clear();
    nav_group_close(page->group);
    if (!rootGoes) {
        lv_obj_remove_event_cb_with_user_data(page->root, nullptr, nullptr);   // all of ours
        lv_obj_add_flag(page->root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_delete_async(page->root);   // closed from its own rows
    }
    return page;
}

void close_page(bool rootGoes) {
    const std::unique_ptr<Page> gone = take_page(rootGoes);
    launcher_home_resume();
}

int32_t width() { return cp_unscale(lv_obj_get_width(p->root)); }

void show_top() {
    ListPage* top = p->top();
    p->frame.set_head(LV_SYMBOL_LEFT, top->title());
    p->list.set_hidden(!p->rows());
    int row = top->wasOn;
    for (size_t i = 0; row >= 0 && i < top->rows(); ++i)
        if (top->key(i) == top->wasKey) {
            row = static_cast<int>(i);
            break;
        }
    p->list.show(*top, row);
    p->down = false;                   // what is held now began on another page
    top->on_screen(p->root, p->group, p->frame);
}

/// The top page off the screen: one comes over it, or it goes.
void hide_top() {
    ListPage* top = p->top();
    if (p->rows()) {
        top->wasOn = p->list.chosen();
        if (top->wasOn >= 0) top->wasKey = top->key(static_cast<size_t>(top->wasOn));
    }
    top->off_screen(false);
}

/// Out of the stack, wherever it is.
std::unique_ptr<ListPage> take(size_t at) {
    std::unique_ptr<ListPage> page = std::move(p->stack[at]);
    std::move(p->stack + at + 1, p->stack + p->depth, p->stack + at);
    --p->depth;
    return page;
}

/// The oldest that leads somewhere and nothing more; nullptr: each is waited
/// for, or a password's page asks through it.
std::unique_ptr<ListPage> make_room() {
    for (size_t i = 0; i < p->depth; ++i) {
        const ListPage::Kind kind = p->stack[i]->kind();
        if (kind != ListPage::Kind::Wifi && kind != ListPage::Kind::Keys && kind != ListPage::Kind::Download) return take(i);
    }
    return nullptr;
}

int index_of(const char* id) {
    for (size_t i = 0; i < rules().count(); ++i)
        if (strcmp(model().fw[i].id, id) == 0) return static_cast<int>(i);
    return -1;
}

// ── The menu ────────────────────────────────────────────────────────────────

struct MenuPage final : ListPage {
    static constexpr struct {
        const char* text;
        LauncherAct act;
    } kRows[] = {{"Get more apps", LauncherAct::Store},
                 {"Updates", LauncherAct::Updates},
                 {"Wi-Fi", LauncherAct::Wifi},
                 {"Settings", LauncherAct::Setup}};

    const char* title() const override { return "Menu"; }
    size_t rows() const override { return std::size(kRows); }
    void look(size_t row, RowLook& out) const override {
        fw_text::copy(out.text, kRows[row].text, sizeof out.text);
        if (kRows[row].act == LauncherAct::Updates) {
            launcherUpdatesShort(model(), out.right, sizeof out.right);
            if (launcherNewCount(model())) out.rightIs = RowLook::Right::Badge;
        } else if (kRows[row].act == LauncherAct::Wifi) {
            place_sub(2, out.right, sizeof out.right);
            const char* net = model().network;
            if (strcmp(out.right, "on") == 0 && net && net[0]) shown_text(net, out.right, sizeof out.right);
            else if (!out.right[0]) fw_text::copy(out.right, "not connected", sizeof out.right);
        }
        if (out.right[0] && out.rightIs == RowLook::Right::None) out.rightIs = RowLook::Right::Text;
    }
    void pressed(size_t row) override { act({kRows[row].act}); }
    const char* hint(int row) const override { return row < 0 ? "Press: back" : "Press: open"; }
};

// ── The launcher's own rows: settings, a firmware's options ─────────────────

struct RowsPage final : ListPage {
    struct Row {
        char text[64];
        char sub[64];
        char value[40];
        char heading[24];
        char hint[40];
        LauncherFw fw;                   ///< whose icon; none without an id
        LauncherSwitch toggle;
        bool badge;
        void (*pressed)(void*);
        void* user;
    };
    char name[64] = {};
    bool settings = false;               ///< "Home screen" is before them
    std::vector<Row> own;

    void add(const LauncherRow* rows, size_t count) {
        own.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            Row r{};
            shown_text(rows[i].text ? rows[i].text : "", r.text, sizeof r.text);
            shown_text(rows[i].sub ? rows[i].sub : "", r.sub, sizeof r.sub);
            shown_text(rows[i].value ? rows[i].value : "", r.value, sizeof r.value);
            shown_text(rows[i].heading ? rows[i].heading : "", r.heading, sizeof r.heading);
            shown_text(rows[i].hint ? rows[i].hint : "", r.hint, sizeof r.hint);
            if (rows[i].icon) r.fw = *rows[i].icon;
            r.toggle = rows[i].toggle;
            r.badge = rows[i].badge;
            r.pressed = rows[i].pressed;
            r.user = rows[i].user;
            own.push_back(r);
        }
    }
    Row* at(size_t index) { return index < own.size() ? &own[index] : nullptr; }

    Kind kind() const override { return Kind::Rows; }
    const char* title() const override { return name; }
    size_t rows() const override { return own.size() + (settings ? 1 : 0); }
    void look(size_t row, RowLook& out) const override {
        if (settings && row == 0) {
            const LauncherView v = rules().chosenView();
            fw_text::copy(out.text, "Home screen", sizeof out.text);
            fw_text::copy(out.right, v == LauncherView::List ? "list" : v == LauncherView::Shelf ? "shelf" : "pads", sizeof out.right);
            out.rightIs = RowLook::Right::Text;
            return;
        }
        const Row& r = own[row - (settings ? 1 : 0)];
        fw_text::copy(out.text, r.text, sizeof out.text);
        fw_text::copy(out.sub, r.sub, sizeof out.sub);
        fw_text::copy(out.right, r.value, sizeof out.right);
        if (r.fw.id[0]) out.icon = &r.fw;
        out.rightIs = r.toggle != LauncherSwitch::None ? (r.toggle == LauncherSwitch::On ? RowLook::Right::On : RowLook::Right::Off)
                    : !r.value[0] ? RowLook::Right::None : r.badge ? RowLook::Right::Badge : RowLook::Right::Text;
    }
    const char* heading(size_t row) const override {
        if (settings && row == 0) return nullptr;
        const Row& r = own[row - (settings ? 1 : 0)];
        return r.heading[0] ? r.heading : nullptr;
    }
    const char* hint(int row) const override {
        const int i = row - (settings ? 1 : 0);
        return row >= 0 && i >= 0 && own[i].hint[0] ? own[i].hint : ListPage::hint(row);
    }
    void pressed(size_t row) override {
        if (settings && row == 0) {
            const LauncherView v = rules().chosenView();
            launcher_home_set_view(v == LauncherView::List ? LauncherView::Shelf
                                   : v == LauncherView::Shelf ? LauncherView::Pads : LauncherView::List);
            return page_refresh();
        }
        const Row on = own[row - (settings ? 1 : 0)];   // the page may go with the call
        if (on.pressed) on.pressed(on.user);
    }
};

RowsPage* top_rows() {
    ListPage* top = p ? p->top() : nullptr;
    return top && top->kind() == ListPage::Kind::Rows ? static_cast<RowsPage*>(top) : nullptr;
}

// ── "Did not start" ─────────────────────────────────────────────────────────

/// The firmware to go on with: ready, and not the one that failed.
int other_ready(int failed) {
    for (size_t i = 0; i < rules().count(); ++i) {
        const int fw = rules().fwOnShelf(i);
        if (fw != failed && model().fw[fw].ready) return fw;
    }
    return -1;
}

/// A key of "did not start"; what it starts is found when it is pressed.
void failed_key(int32_t x, int32_t y, int32_t w, const char* text, FwButtonKind kind, void (*pressed)()) {
    lv_obj_t* b = fw_button(p->root, text, kind, p->group);
    lv_obj_set_pos(b, CP_S(x), CP_S(y));
    lv_obj_set_size(b, CP_S(w), CP_S(36));
    lv_obj_t* l = lv_obj_get_child(b, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, CP_S(w - 20), lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    watch_input(b);
    lv_obj_add_event_cb(b, [](lv_event_t* e) {
        if (p && p->down) reinterpret_cast<void (*)()>(lv_event_get_user_data(e))();   // else held since before this page
    }, LV_EVENT_CLICKED, reinterpret_cast<void*>(pressed));
}

void start_from_page(int fw) {
    launcher_page_close();
    if (fw >= 0) act({LauncherAct::Start, static_cast<int16_t>(fw)});
}

} // namespace

// ── Lists ───────────────────────────────────────────────────────────────────

void ListPage::corner() { launcher_page_close(); }

bool ListPage::click_counts() { return p->down; }

void ListPage::chose() { p->frame.set_foot(hint(p->list.chosen()), kSub, ""); }

void page_push(ListPage* page) {
    std::unique_ptr<Page> before;
    std::unique_ptr<ListPage> oldest;
    if (p && p->depth) hide_top();
    if (p && p->depth == kDepth) oldest = make_room();
    if (!p || !p->depth || p->depth == kDepth) {
        before = open_page();
        const int32_t h = cp_unscale(lv_obj_get_height(p->root));
        p->frame.create(p->root, width(), h);
        p->list.create(p->root, p->group, p->frame.head, Frame::kTop, width(), p->frame.body());
    }
    p->stack[p->depth++].reset(page);
    show_top();
}

void page_drop(ListPage* page) {
    if (page == page_top()) return launcher_page_close();
    for (size_t i = 0; p && i < p->depth; ++i)
        if (p->stack[i].get() == page) {
            const std::unique_ptr<ListPage> gone = take(i);
            return;
        }
}

ListPage* page_at(size_t i) { return p && i < p->depth ? p->stack[p->depth - 1 - i].get() : nullptr; }

ListPage* page_top() { return page_at(0); }

ListPage* page_find(ListPage::Kind kind) {
    for (size_t i = p ? p->depth : 0; i-- > 0;)
        if (p->stack[i]->kind() == kind) return p->stack[i].get();
    return nullptr;
}

void page_update() {
    if (p && p->rows()) p->list.update();
}

void page_refresh() {
    if (p && p->rows()) p->list.refresh();
}

Frame& page_frame() { return p->frame; }

void pages_refresh() {
    if (!page_top()) return;
    page_refresh();
    p->frame.corner.update();
}

bool pages_icons_retry() {
    if (!p) return false;
    if (ListPage* top = p->top()) {
        const bool rows = p->rows() && p->list.icons_retry();
        return top->icons_retry() || rows;
    }
    p->icon.retry();
    return p->icon.waiting();
}

void launcher_menu_open() { page_push(new MenuPage); }

} // namespace launcher

using namespace launcher;

void launcher_failed_open(const char* id, LauncherCause cause) {
    if (!launcher_home_is_open()) return;
    const int fw = index_of(id);
    if (fw < 0) return;
    const LauncherFw& f = model().fw[fw];
    set_failed(f);
    const std::unique_ptr<Page> before = open_page();
    lv_obj_set_style_bg_color(p->root, kPadMapBg, 0);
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
    failed_key(8, 146, w - 16, text, FwButtonKind::Primary, [] { start_from_page(other_ready(index_of(p->id))); });
    const int32_t half = (w - 24) / 2;
    failed_key(8, 190, half, "Try again", FwButtonKind::Normal, [] { start_from_page(index_of(p->id)); });
    failed_key(16 + half, 190, half, "Reinstall", FwButtonKind::Normal, [] {
        const int i = index_of(p->id);
        const LauncherHooks h = hooks();
        if (i >= 0 && h.reinstall) h.reinstall(model().fw[i], h.user);
    });
}

void launcher_setup_open(const LauncherRow* rows, size_t count) {
    if (!launcher_home_is_open()) return;
    auto* page = new RowsPage;
    fw_text::copy(page->name, "Settings", sizeof page->name);
    page->settings = true;
    page->add(rows, count);
    page_push(page);
}

void launcher_options_open(const LauncherFw& fw, const LauncherRow* rows, size_t count) {
    if (!launcher_home_is_open()) return;
    auto* page = new RowsPage;
    shown_name(fw, page->name, sizeof page->name);
    page->add(rows, count);
    page_push(page);
}

void launcher_page_close() {
    if (!p) return;
    if (p->depth < 2) return close_page(false);
    hide_top();
    const std::unique_ptr<ListPage> gone = take(p->depth - 1);
    show_top();
}

void launcher_pages_close() {
    if (p) close_page(false);
}

std::shared_ptr<void> launcher::pages_take() { return take_page(false); }

bool launcher_page_is_open() { return p != nullptr; }

void launcher_page_set_value(size_t index, const char* value) {
    RowsPage* page = top_rows();
    RowsPage::Row* row = page ? page->at(index) : nullptr;
    if (!row) return;
    shown_text(value ? value : "", row->value, sizeof row->value);
    page_refresh();
}

void launcher_page_set_switch(size_t index, bool on) {
    RowsPage* page = top_rows();
    RowsPage::Row* row = page ? page->at(index) : nullptr;
    if (!row) return;
    row->toggle = on ? LauncherSwitch::On : LauncherSwitch::Off;
    page_refresh();
}

} // namespace crosspad_gui

#endif // USE_LVGL
