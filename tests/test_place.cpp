// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file test_place.cpp
 * @brief Where an app is, on two CrossPads (twin/place.h): said by one, taken
 *        by the other, and nothing taken that is not right in full.
 */
#include <catch2/catch_test_macros.hpp>

#include <string>

#include "crosspad-gui/app/App.hpp"
#include "crosspad-gui/twin/place.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;
namespace live = crosspad::live;

namespace {

int s_page = 0, s_pad = -1, s_went = 0;
int32_t s_bpm = 1200;
bool s_grid = false, s_missing = false;
std::string s_name, s_folder;

void place(Place& p)
{
    int page = s_page, pad = s_pad;
    int32_t bpm = s_bpm;
    bool grid = s_grid;
    std::string name = s_name, folder = s_folder;
    p.num(page, 0, 3);
    p.num(pad, -1, 15);
    p.num(bpm, 200, 3000);
    p.flag(grid);
    p.text(name, 12);
    p.path(folder);
    if (!p.arrived()) return;
    ++s_went;
    s_page = page; s_pad = pad; s_bpm = bpm; s_grid = grid; s_name = name; s_folder = folder;
    if (s_missing) p.later();
}

lv_obj_t* create(lv_obj_t* parent, App*) { Place::set(place); return lv_obj_create(parent); }
void destroy(lv_obj_t* root) { Place::clear(place); if (root) lv_obj_delete(root); }

void home() { s_page = 0; s_pad = -1; s_bpm = 1200; s_grid = false; s_name.clear(); s_folder.clear(); s_went = 0; s_missing = false; }

struct Fixture : guitest::GuiFixture {
    App app{screen, "Test", nullptr, create, destroy};
    Fixture() { home(); app.start(screen); }
    ~Fixture() { app.destroyApp(); }
    live::Place there()
    {
        s_page = 3; s_pad = 15; s_bpm = 1745; s_grid = true; s_name = "Kick 1"; s_folder = "/crosspad/kits";
        const live::Place t = Place::here();
        home();
        return t;
    }
};

} // namespace

TEST_CASE("Place: what one side says, the other takes", "[place]")
{
    Fixture f;
    const live::Place t = f.there();
    CHECK(t.app == "Test");
    CHECK(Place::here() != t);
    REQUIRE(Place::go(t));
    CHECK(s_page == 3); CHECK(s_pad == 15); CHECK(s_bpm == 1745); CHECK(s_grid);
    CHECK(s_name == "Kick 1"); CHECK(s_folder == "/crosspad/kits");
    CHECK(Place::here() == t);
}

TEST_CASE("Place: fewer values, of an older app, keep the rest", "[place]")
{
    Fixture f;
    live::Place t = f.there();
    t.size = 2;                          // the page and the pad
    s_name = "mine";
    REQUIRE(Place::go(t));
    CHECK(s_page == 3); CHECK(s_pad == 15); CHECK(s_bpm == 1200); CHECK(s_name == "mine");
}

TEST_CASE("Place: one value out of its range, and none is taken", "[place]")
{
    Fixture f;
    const live::Place good = f.there();
    for (int cut = 3; cut < good.size; ++cut) {      // cut off in the middle of something
        live::Place t = good;
        t.size = (uint8_t)cut;
        const bool whole = Place::go(t);
        if (!whole) CHECK(s_went == 0);
        home();
    }
    live::Place t = good;
    t.bytes[0] = 4;                      // a page there is not
    CHECK_FALSE(Place::go(t));
    CHECK(s_went == 0);
    for (int at = 0; at < good.size; ++at)
        for (int b = 0; b < 256; ++b) {
            home();
            t = good;
            t.bytes[at] = (uint8_t)b;
            Place::go(t);
            CHECK(s_page <= 3); CHECK(s_pad <= 15); CHECK(s_bpm <= 3000); CHECK(s_name.size() <= 12);
        }
}

TEST_CASE("Place: a folder outside the card is not taken", "[place]")
{
    Fixture f;
    for (const char* bad : {"/crosspad/../../etc", "/..", "..", "etc", "/crosspad\\..\\x", "C:/Users", "/a/../b"}) {
        INFO(bad);
        s_folder = bad;
        const live::Place t = Place::here();
        home();
        CHECK_FALSE(Place::go(t));
        CHECK(s_folder.empty());
        CHECK(s_went == 0);
    }
    s_folder = "/crosspad/a..b/..c";     // dots in a name are a name
    const live::Place t = Place::here();
    home();
    CHECK(Place::go(t));
    CHECK(s_folder == "/crosspad/a..b/..c");
}

TEST_CASE("Place: another app, a place without its content, an app that is gone", "[place]")
{
    Fixture f;
    live::Place t = f.there();
    s_missing = true;
    CHECK_FALSE(Place::go(t));           // asked again later
    CHECK(s_went == 1);
    t.app = "Other";
    CHECK_FALSE(Place::go(t));
    CHECK(s_went == 1);
    f.app.destroyApp();
    CHECK(Place::here().app.empty());
    CHECK(Place::here().size == 0);
}
