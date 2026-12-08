// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "crosspad-gui/components/mode_more.h"
#include "lvgl_headless.h"

using namespace crosspad_gui;

namespace {

const ModeEntry kMap[] = {
    {  1, "Sampler", "play", 0, ModeKind::Core, "Sampler",  nullptr, nullptr },
    {  8, "More",    "apps", 0, ModeKind::More, nullptr,    nullptr, nullptr },
    { 16, "Setup",   "",     0, ModeKind::Rare, "Settings", nullptr, nullptr },
};

std::vector<std::string> strings(const std::vector<const char*>& v)
{
    return {v.begin(), v.end()};
}

const char* g_picked = nullptr;
void pick(const char* name) { g_picked = name; }

lv_obj_t* fresh_screen()
{
    lvgl_headless_init();
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_screen_load(scr);
    return scr;
}

} // namespace

TEST_CASE("More lists the apps no pad names, in registry order", "[mode_more]")
{
    const std::vector<const char*> reg{"Settings", "HelloScreen", "Sampler", "PadsLeds"};
    REQUIRE(strings(mode_more_apps(kMap, 3, reg)) ==
            std::vector<std::string>{"HelloScreen", "PadsLeds"});
}

TEST_CASE("More matches names the way the map does: case-insensitive", "[mode_more]")
{
    const std::vector<const char*> reg{"sampler", "SETTINGS", "Motion"};
    REQUIRE(strings(mode_more_apps(kMap, 3, reg)) == std::vector<std::string>{"Motion"});
}

TEST_CASE("More skips null names and is empty when every app has a pad", "[mode_more]")
{
    const std::vector<const char*> reg{nullptr, "Sampler", "Settings"};
    REQUIRE(mode_more_apps(kMap, 3, reg).empty());
}

TEST_CASE("More has a key per app, two a row, and a click picks that app", "[mode_more]")
{
    lv_obj_t* scr = fresh_screen();
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_group_t* group = lv_group_create();
    const std::vector<const char*> names{"HelloScreen", "PadsLeds", "Motion"};
    g_picked = nullptr;

    lv_obj_t* keys = mode_more_build(scr, names, pick, group);

    REQUIRE(keys != nullptr);
    REQUIRE(lv_obj_get_child_count(keys) == 3);
    REQUIRE(lv_group_get_obj_count(group) == 3);
    REQUIRE(lv_group_get_focused(group) == lv_obj_get_child(keys, 0));
    lv_obj_update_layout(scr);
    REQUIRE(lv_obj_get_y(lv_obj_get_child(keys, 0)) == lv_obj_get_y(lv_obj_get_child(keys, 1)));   // side by side
    REQUIRE(lv_obj_get_y(lv_obj_get_child(keys, 2)) > lv_obj_get_y(lv_obj_get_child(keys, 0)));
    lv_obj_send_event(lv_obj_get_child(keys, 1), LV_EVENT_CLICKED, nullptr);
    REQUIRE(g_picked != nullptr);
    REQUIRE(std::string(g_picked) == "PadsLeds");

    lv_group_delete(group);
    lv_obj_delete(scr);
}

TEST_CASE("No other apps: nothing is added", "[mode_more]")
{
    lv_obj_t* scr = fresh_screen();
    g_picked = nullptr;

    REQUIRE(mode_more_build(scr, {}, pick, nullptr) == nullptr);
    REQUIRE(lv_obj_get_child_count(scr) == 0);

    lv_obj_delete(scr);
}

TEST_CASE("More never lists launcher-only actions", "[mode_more]")
{
    // "Power OFF" is registered for the launcher grid; one encoder click on a
    // More row would power the board off. The power button already offers it.
    // "Load App from SD" is the grid's and the list's way to the SD card's
    // firmware; More shows those tiles itself.
    const std::vector<const char*> reg{"Power OFF", "HelloScreen", "power off", "Load App from SD"};
    REQUIRE(strings(mode_more_apps(kMap, 3, reg)) == std::vector<std::string>{"HelloScreen"});
}
