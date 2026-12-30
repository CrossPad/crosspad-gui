// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/main_screen.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;

/* An app is drawn over the home screen, which stays where it was. With a
 * container LVGL cannot take for solid, every area of every app is drawn with
 * the home screen under it. */
TEST_CASE("the home screen is not drawn under an app")
{
    guitest::GuiFixture f;
    lv_obj_t* parent = lv_obj_create(f.screen);
    MainScreenConfig config;
    config.style = crosspad::LauncherStyle::Grid;
    const MainScreenResult r = build_main_screen(parent, nullptr, 0, config);
    REQUIRE(r.app_container);

    int home = 0, app = 0;
    const auto count = [](lv_event_t* e) { ++*static_cast<int*>(lv_event_get_user_data(e)); };
    lv_obj_t* tile = lv_obj_create(r.app_container);
    lv_obj_add_flag(tile, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(tile, 100, 100);
    lv_obj_add_event_cb(tile, count, LV_EVENT_DRAW_MAIN, &home);
    lv_refr_now(nullptr);
    CHECK(home > 0);

    lv_obj_t* root = lv_obj_create(r.app_container);
    lv_obj_remove_style_all(root);
    lv_obj_add_flag(root, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(root, count, LV_EVENT_DRAW_MAIN, &app);
    lv_refr_now(nullptr);
    home = app = 0;
    lv_obj_invalidate(root);
    lv_refr_now(nullptr);
    CHECK(app > 0);
    CHECK(home == 0);
}
