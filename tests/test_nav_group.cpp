// SPDX-License-Identifier: GPL-3.0-or-later
// The encoder's groups: who has it as windows open and close in any order,
// the group an app without one gets, text in the walk, and the watch over the
// focus.
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/nav_group.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;

namespace {

lv_obj_t* button(lv_obj_t* parent, int32_t y)
{
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_set_pos(b, 0, y);
    lv_obj_set_size(b, 60, 20);
    lv_obj_add_event_cb(b, [](lv_event_t*) {}, LV_EVENT_CLICKED, nullptr);
    return b;
}

lv_obj_t* text_page(lv_obj_t* parent)
{
    lv_obj_t* page = lv_obj_create(parent);
    lv_obj_set_size(page, 200, 60);
    lv_obj_t* l = lv_label_create(page);
    lv_label_set_text(l, "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12");
    lv_obj_update_layout(page);
    return page;
}

}  // namespace

TEST_CASE("nav_group: closed in the order they opened, the last one keeps the encoder", "[nav_group]")
{
    guitest::GuiFixture f;
    lv_group_t* a = nav_group_open();
    lv_group_t* b = nav_group_open();
    lv_group_t* const top = b;
    nav_group_close(a);
    CHECK(a == nullptr);
    CHECK(nav_group() == top);
    CHECK(nav_group_is_over(f.group));
    nav_group_close(b);
    CHECK(nav_group() == f.group);   // not the freed one it was opened over
    CHECK_FALSE(nav_group_is_over(f.group));
    f.advance(50);
    CHECK(nav_group() == f.group);
}

TEST_CASE("nav_group: a window opened from another's closing keeps the encoder", "[nav_group]")
{
    guitest::GuiFixture f;
    lv_group_t* first = nav_group_open();
    lv_group_t* second = nav_group_open();   // first's answer opened it
    nav_group_close(first);
    f.advance(50);
    CHECK(nav_group() == second);
    nav_group_close(second);
    CHECK(nav_group() == f.group);
}

TEST_CASE("nav_group: a screen that says nothing gets what a finger can use", "[nav_group]")
{
    guitest::GuiFixture f;
    lv_obj_t* root = lv_obj_create(f.screen);
    lv_obj_t* one = button(root, 0);
    lv_obj_t* box = lv_obj_create(root);     // clickable by LVGL's default, does nothing
    lv_obj_t* two = button(box, 0);
    lv_group_t* g = nav_group_open_for(root);
    REQUIRE(lv_group_get_obj_count(g) == 2);
    CHECK(lv_group_get_obj_by_index(g, 0) == one);
    CHECK(lv_group_get_obj_by_index(g, 1) == two);

    lv_group_focus_obj(two);
    lv_obj_t* three = button(root, 40);
    f.advance(250);
    REQUIRE(lv_group_get_obj_count(g) == 3);
    CHECK(lv_group_get_obj_by_index(g, 2) == three);
    CHECK(lv_group_get_focused(g) == two);

    lv_obj_delete(root);
    f.advance(250);
    CHECK(lv_group_get_obj_count(g) == 0);
    nav_group_close(g);
    f.advance(250);
    CHECK(nav_group() == f.group);
}

TEST_CASE("nav_group: text scrolls under the encoder and lets go at its end", "[nav_group]")
{
    guitest::GuiFixture f;
    lv_group_t* g = nav_group_open();
    lv_obj_t* page = text_page(f.screen);
    nav_add_scroll_area(g, page);
    lv_obj_t* after = button(f.screen, 100);
    lv_group_add_obj(g, after);
    CHECK(lv_group_get_editing(g));

    int turns = 0;
    while (lv_group_get_focused(g) == page && turns < 40) {
        lv_group_send_data(g, LV_KEY_RIGHT);
        ++turns;
    }
    CHECK(turns > 1);
    CHECK(lv_obj_get_scroll_bottom(page) <= 0);
    CHECK(lv_group_get_focused(g) == after);
    CHECK_FALSE(lv_group_get_editing(g));

    lv_group_focus_prev(g);
    CHECK(lv_group_get_focused(g) == page);
    CHECK(lv_group_get_editing(g));

    /* A quick turn is several steps in one read: it goes over the text, and
     * what it stops on must not be left in the text's editing mode, where no
     * turn moves the focus. */
    lv_group_focus_next(g);
    CHECK(lv_group_get_focused(g) == after);
    CHECK_FALSE(lv_group_get_editing(g));
    CHECK_FALSE(lv_obj_has_state(after, LV_STATE_EDITED));
    nav_group_close(g);
}

TEST_CASE("nav_group: the watch brings a lost focus back and shows it", "[nav_group]")
{
    guitest::GuiFixture f;
    nav_watch_start();
    lv_group_t* g = nav_group_open();
    lv_obj_t* box = lv_obj_create(f.screen);
    lv_obj_t* in = button(box, 0);
    lv_obj_t* out = button(f.screen, 200);
    lv_obj_t* bare = lv_obj_create(f.screen);
    lv_obj_remove_style_all(bare);
    lv_obj_set_size(bare, 40, 20);
    for (lv_obj_t* o : {in, out, bare}) lv_group_add_obj(g, o);
    REQUIRE(lv_group_get_focused(g) == in);

    lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);   // LVGL moves on only for the object's own flag
    f.advance(250);
    CHECK(lv_group_get_focused(g) == out);
    CHECK(lv_obj_has_state(out, LV_STATE_FOCUS_KEY));

    lv_group_focus_obj(bare);
    f.advance(250);
    CHECK(lv_obj_get_style_outline_width(bare, LV_PART_MAIN) > 0);

    lv_obj_t* list = lv_obj_create(f.screen);
    lv_obj_set_size(list, 100, 60);
    lv_obj_t* row = nullptr;
    for (int i = 0; i < 10; ++i) row = button(list, i * 30);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_group_add_obj(g, row);
    lv_group_focus_obj(row);
    for (int i = 0; i < 3; ++i) f.advance(120);   // at rest: seen twice in one place
    lv_area_t a, c;
    lv_obj_get_coords(row, &a);
    lv_obj_get_coords(list, &c);
    CHECK(a.y2 <= c.y2);
    CHECK(a.y1 >= c.y1);
    nav_group_close(g);
}

TEST_CASE("nav_group: a list a finger scrolled stays there until the encoder turns", "[nav_group]")
{
    guitest::GuiFixture f;
    static lv_point_t at;
    static bool down;
    down = false;
    lv_indev_t* finger = lv_indev_create();
    lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger, [](lv_indev_t*, lv_indev_data_t* d) {
        d->point = at;
        d->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    });
    nav_watch_start();
    lv_group_t* g = nav_group_open();
    lv_obj_t* list = lv_obj_create(f.screen);
    lv_obj_set_size(list, 200, 100);
    for (int i = 0; i < 12; ++i) lv_group_add_obj(g, button(list, i * 30));
    f.advance(300);

    at = {150, 90};   // beside the rows: the first one keeps the focus
    down = true;
    f.advance(50);
    for (; at.y > 10; at.y -= 10) f.advance(20);
    down = false;
    for (int i = 0; i < 100; ++i) f.advance(20);   // the list glides, a step per look
    const int32_t left = lv_obj_get_scroll_y(list);
    CHECK(left > 40);
    for (int i = 0; i < 25; ++i) f.advance(20);
    CHECK(lv_obj_get_scroll_y(list) == left);

    lv_group_focus_next(g);
    for (int i = 0; i < 50; ++i) f.advance(20);
    CHECK(lv_obj_get_scroll_y(list) < left);
    nav_group_close(g);
    lv_indev_delete(finger);
}

TEST_CASE("nav_group: a window has the only focus mark, and gives it back", "[nav_group]")
{
    guitest::GuiFixture f;
    nav_watch_start();
    lv_obj_t* under = button(f.screen, 0);
    lv_group_add_obj(f.group, under);
    f.advance(150);
    REQUIRE(lv_obj_has_state(under, LV_STATE_FOCUS_KEY));

    lv_group_t* g = nav_group_open();
    lv_obj_t* in = button(f.screen, 40);
    lv_group_add_obj(g, in);
    f.advance(150);
    CHECK_FALSE(lv_obj_has_state(under, LV_STATE_FOCUS_KEY));
    CHECK_FALSE(lv_obj_has_state(under, LV_STATE_FOCUSED));
    CHECK(lv_obj_has_state(in, LV_STATE_FOCUS_KEY));

    nav_group_close(g);
    f.advance(150);
    CHECK(lv_obj_has_state(under, LV_STATE_FOCUSED));
    CHECK(lv_obj_has_state(under, LV_STATE_FOCUS_KEY));
}

TEST_CASE("nav_group: reached or covered, picked or not", "[nav_group]")
{
    guitest::GuiFixture f;
    lv_obj_t* b = button(f.screen, 0);
    lv_obj_update_layout(f.screen);
    CHECK(nav_reached(b));
    const uint32_t events = lv_obj_get_event_count(b);
    nav_set_picked(b, true);
    nav_set_picked(b, true);
    CHECK(lv_obj_get_event_count(b) == events + 1);
    nav_set_picked(b, false);
    CHECK(lv_obj_get_event_count(b) == events);

    lv_obj_t* over = lv_obj_create(f.screen);
    lv_obj_set_size(over, LV_PCT(100), LV_PCT(100));
    lv_obj_update_layout(f.screen);
    CHECK_FALSE(nav_reached(b));
}
