// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's home on a screen: both views with few and many firmwares,
// driven by the pads, the encoder, a finger and the power button.
#include <map>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/fw/fw_icons.h"
#include "crosspad-gui/launcher/launcher_home.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/styles/styles.h"
#include "fw_fake_service.h"
#include "gui_test_platform.h"
#include "lvgl_headless.h"

using namespace crosspad_gui;

namespace {

int s_turn = 0;
bool s_knob = false, s_finger = false;
lv_point_t s_at = {0, 0};
uint32_t s_invalidated = 0;
void count_inv(lv_event_t*) { ++s_invalidated; }

std::vector<LauncherFw> firmwares(size_t n) {
    static const char* const names[] = {"CrossPad Studio", "DOOM", "REPS", "Pong", "SDR receiver", "Granular Texture Station",
                                        "A name that is as long as a name can be"};
    std::vector<LauncherFw> v(n);
    for (size_t i = 0; i < n; ++i) {
        LauncherFw& f = v[i];
        f = LauncherFw{};
        snprintf(f.id, sizeof f.id, "fw%u", static_cast<unsigned>(i));
        if (i < std::size(names)) snprintf(f.name, sizeof f.name, "%s", names[i]);
        else snprintf(f.name, sizeof f.name, "Community %u", static_cast<unsigned>(i));
        snprintf(f.version, sizeof f.version, "1.%u.0", static_cast<unsigned>(i));
        snprintf(f.pkg, sizeof f.pkg, "%s-%s", f.id, f.version);
        f.ready = i < 2;
        f.lastUsed = i == 0;
    }
    launcherAssignPads(v.data(), n);
    return v;
}

struct Rig : guitest::GuiFixture {
    guitest::FakeFwService svc;
    lv_indev_t* finger = nullptr;
    std::vector<LauncherFw> list;
    LauncherModel model;
    LauncherHooks hooks;
    LauncherView stored;
    std::string did;             ///< what the hooks were told
    bool closeOnStart = false;
    bool refuse = false;

    explicit Rig(size_t n, LauncherView view, LauncherBegin begin = {}) : stored(view) {
        s_turn = 0;
        s_knob = begin.encoderHeld;
        s_finger = false;
        initStyles();
        setFwViewService(&svc);
        svc.iconsValid = true;
        lv_indev_set_read_cb(gui.encoder, [](lv_indev_t*, lv_indev_data_t* d) {
            d->state = s_knob ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
            d->enc_diff = static_cast<int16_t>(s_turn);
            s_turn = 0;
        });
        finger = lv_indev_create();
        lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(finger, [](lv_indev_t*, lv_indev_data_t* d) {
            d->point = s_at;
            d->state = s_finger ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        });
        list = firmwares(n);
        use();
        hooks.user = this;
        hooks.start = [](const LauncherFw& fw, bool byItself, void* u) {
            Rig& r = *static_cast<Rig*>(u);
            r.did += std::string(byItself ? "auto:" : "start:") + fw.id + " ";
            if (r.closeOnStart) launcher_home_close();
            return !r.refuse;
        };
        hooks.options = [](const LauncherFw& fw, void* u) {
            static_cast<Rig*>(u)->did += std::string("options:") + fw.id + " ";
            const LauncherRow rows[] = {{"Start"}, {"Pad", "3"}, {"Delete from card"}};
            launcher_options_open(fw, rows, std::size(rows));
        };
        hooks.reinstall = [](const LauncherFw& fw, void* u) { static_cast<Rig*>(u)->did += std::string("reinstall:") + fw.id + " "; };
        hooks.store = [](void* u) { static_cast<Rig*>(u)->did += "store "; };
        hooks.updates = [](void* u) { static_cast<Rig*>(u)->did += "updates "; };
        hooks.wifi = [](void* u) { static_cast<Rig*>(u)->did += "wifi "; };
        hooks.setup = [](void* u) {
            static_cast<Rig*>(u)->did += "setup ";
            const LauncherRow rows[] = {{"Wi-Fi", "off"}, {"About"}};
            launcher_setup_open(rows, std::size(rows));
        };
        hooks.getView = [](void* u) { return static_cast<Rig*>(u)->stored; };
        hooks.setView = [](LauncherView v, void* u) { static_cast<Rig*>(u)->stored = v; };
        launcher_home_open(screen, hooks, begin, model);
    }
    ~Rig() {
        launcher_home_close();
        run(20);
        CHECK(svc.iconsHeld == 0);
        lv_indev_delete(finger);
        setFwViewService(nullptr);
    }
    void use() {
        model.fw = list.data();
        model.count = list.size();
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) advance(10);
    }
    void turn(int by) {
        s_turn = by;
        run(60);
    }
    void press(uint32_t ms = 60) {
        s_knob = true;
        run(ms);
        s_knob = false;
        run(60);
    }
    void tap(int32_t x, int32_t y, uint32_t ms = 60) {
        s_at = {x, y};
        s_finger = true;
        run(ms);
        s_finger = false;
        run(60);
    }
    void swipe(int32_t from, int32_t to, uint32_t slowMs = 0) {
        s_at = {from, 90};
        s_finger = true;
        run(40);
        for (int i = 1; i <= 5; ++i) {
            s_at.x = from + (to - from) * i / 5;
            run(20 + slowMs / 5);
        }
        s_finger = false;
        run(60);
    }
    void hit(uint8_t pad, uint32_t ms = 80) {
        padManager.handlePadPress(pad, 100);
        run(ms);
        padManager.handlePadRelease(pad);
        run(20);
    }
};

bool visible(lv_obj_t* o) {
    for (; o; o = lv_obj_get_parent(o))
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    return true;
}

void walk(lv_obj_t* o, std::vector<lv_obj_t*>& out) {
    out.push_back(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) walk(lv_obj_get_child(o, static_cast<int32_t>(i)), out);
}
std::vector<lv_obj_t*> all(lv_obj_t* root) {
    std::vector<lv_obj_t*> v;
    walk(root, v);
    return v;
}

bool shows(lv_obj_t* root, const std::string& text) {
    for (lv_obj_t* o : all(root))
        if (lv_obj_check_type(o, &lv_label_class) && visible(o) && text == lv_label_get_text(o)) return true;
    return false;
}

lv_group_t* knob_group(Rig& r) { return lv_indev_get_group(r.gui.encoder); }

std::string focused_text(Rig& r) {
    lv_obj_t* f = lv_group_get_focused(knob_group(r));
    std::string text;
    if (!f) return text;
    for (lv_obj_t* o : all(f))
        if (lv_obj_check_type(o, &lv_label_class) && visible(o) && lv_label_get_text(o)[0]) text += std::string(lv_label_get_text(o)) + "|";
    return text;
}

/// Every visible text is within its parent, and none lies on another.
void check_layout(lv_obj_t* root) {
    lv_obj_update_layout(root);
    /// What its containers leave of an area; false: nothing.
    const auto seen = [](lv_obj_t* o, lv_area_t& a) {
        for (lv_obj_t* c = lv_obj_get_parent(o); c; c = lv_obj_get_parent(c)) {
            lv_area_t box;
            lv_obj_get_coords(c, &box);
            a = {LV_MAX(a.x1, box.x1), LV_MAX(a.y1, box.y1), LV_MIN(a.x2, box.x2), LV_MIN(a.y2, box.y2)};
        }
        return a.x1 <= a.x2 && a.y1 <= a.y2;
    };
    std::vector<lv_obj_t*> labels;
    for (lv_obj_t* o : all(root)) {
        if (!lv_obj_check_type(o, &lv_label_class) || !visible(o) || !lv_label_get_text(o)[0]) continue;
        labels.push_back(o);
        lv_area_t a, p;
        lv_obj_get_coords(o, &a);
        lv_obj_get_coords(lv_obj_get_parent(o), &p);
        if (lv_obj_has_flag(lv_obj_get_parent(o), LV_OBJ_FLAG_SCROLLABLE)) p.y1 = LV_COORD_MIN, p.y2 = LV_COORD_MAX;
        INFO(lv_label_get_text(o));
        CHECK(a.x1 >= p.x1);
        CHECK(a.x2 <= p.x2);
        CHECK(a.y1 >= p.y1);
        CHECK(a.y2 <= p.y2);
    }
    const auto ink = [](lv_obj_t* o) {   // where the letters are, not the box
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        lv_point_t size;
        lv_text_get_size(&size, lv_label_get_text(o), lv_obj_get_style_text_font(o, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const int32_t box = lv_area_get_width(&a), w = LV_MIN(size.x, box);
        const lv_text_align_t align = lv_obj_get_style_text_align(o, LV_PART_MAIN);
        if (align == LV_TEXT_ALIGN_RIGHT) a.x1 = a.x2 - w + 1;
        else if (align == LV_TEXT_ALIGN_CENTER) a.x1 += (box - w) / 2;
        a.x2 = a.x1 + w - 1;
        return a;
    };
    for (size_t i = 0; i < labels.size(); ++i)
        for (size_t k = i + 1; k < labels.size(); ++k) {
            lv_area_t a = ink(labels[i]), b = ink(labels[k]);
            if (!seen(labels[i], a) || !seen(labels[k], b)) continue;
            INFO(lv_label_get_text(labels[i]) << " / " << lv_label_get_text(labels[k]));
            const bool apart = a.x1 > b.x2 || b.x1 > a.x2 || a.y1 > b.y2 || b.y1 > a.y2;
            CHECK(apart);
        }
}

uint32_t used_memory() {
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    return static_cast<uint32_t>(m.total_size - m.free_size);
}

LauncherBegin opened(LauncherOpened how) {
    LauncherBegin b;
    b.how = how;
    return b;
}

constexpr LauncherView kPads = LauncherView::Pads, kShelf = LauncherView::Shelf, kList = LauncherView::List;

}  // namespace

TEST_CASE("launcher home: every view lays out 0 to 120 firmwares without a text over another", "[launcher_home]")
{
    const size_t n = GENERATE(0u, 1u, 3u, 8u, 9u, 12u, 13u, 23u, 60u, 120u);
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    const bool counting = GENERATE(true, false);
    Rig r(n, view);
    if (n > 0) snprintf(r.list[0].newVersion, sizeof r.list[0].newVersion, "10.12.3-rc1");
    r.model.updates = LauncherUpdates::Done;
    launcher_home_update(r.model);
    if (!counting) launcher_home_input();
    r.run(300);
    check_layout(r.screen);
    const size_t stops = lv_group_get_obj_count(knob_group(r));
    CHECK(stops == (view == kList ? 7u : view == kShelf ? 3u : 4u + std::min<size_t>(n, 12)));
}

TEST_CASE("launcher home: the countdown starts the last used firmware, once", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view);
    r.run(9900);
    CHECK(r.did.empty());
    r.run(200);
    CHECK(r.did == "auto:fw0 ");
    r.run(20000);
    r.hit(12);             // the launcher has the screen until it gives it back
    r.press();
    CHECK(r.did == "auto:fw0 ");
    launcher_home_resume();
    r.run(20000);
    CHECK(r.did == "auto:fw0 ");
}

TEST_CASE("launcher home: a start the launcher refuses leaves the home as it was", "[launcher_home]")
{
    Rig r(3, kPads);
    r.refuse = true;
    r.hit(1);
    r.hit(1);
    CHECK(r.did == "start:fw1 start:fw1 ");
}

TEST_CASE("launcher home: the launcher may close the home from its hook", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view);
    r.closeOnStart = true;
    SECTION("the countdown") { r.run(11000); }
    SECTION("a finger") { r.tap(view == kPads ? 40 : 160, view == kPads ? 200 : view == kShelf ? 90 : 60); }
    SECTION("the encoder") {
        launcher_home_input();
        r.press();
    }
    CHECK_FALSE(r.did.empty());
    CHECK_FALSE(launcher_home_is_open());
    r.run(500);
    CHECK(lv_obj_get_child_count(r.screen) == 0);
    CHECK(knob_group(r) == r.group);
    CHECK(r.padManager.getActivePadLogic().empty());
}

TEST_CASE("launcher home: the map's pads start, open options and the launcher's own", "[launcher_home]")
{
    Rig r(3, kPads);
    SECTION("hit") {
        r.hit(1);
        CHECK(r.did == "start:fw1 ");
    }
    SECTION("hold") {
        r.hit(2, 700);
        CHECK(r.did == "options:fw2 ");
        CHECK(launcher_page_is_open());
        r.hit(0);          // the page has no pads
        CHECK(r.did == "options:fw2 ");
    }
    SECTION("an empty pad ends the countdown") {
        r.hit(9);
        r.run(20000);
        CHECK(r.did.empty());
    }
}

TEST_CASE("launcher home: pads 13-16 are the same on both views", "[launcher_home]")
{
    const LauncherView view = GENERATE(kShelf, kPads);
    Rig r(3, view);
    r.hit(12);
    r.hit(13);
    r.hit(14);
    r.hit(15);
    CHECK(r.did == "store updates wifi setup ");
    CHECK(launcher_page_is_open());
}

TEST_CASE("launcher home: on the shelf pads 1-12 only end the countdown", "[launcher_home]")
{
    Rig r(3, kShelf);
    r.hit(1);
    r.run(20000);
    CHECK(r.did.empty());
}

TEST_CASE("launcher home: the encoder's press during the countdown", "[launcher_home]")
{
    SECTION("on the shelf it starts the firmware shown") {
        Rig r(3, kShelf);
        r.run(500);
        r.press();
        CHECK(r.did == "start:fw0 ");
    }
    SECTION("on the map it ends the countdown, the next one starts") {
        Rig r(3, kPads);
        r.run(500);
        r.press();
        r.run(20000);
        CHECK(r.did.empty());
        r.press();
        CHECK(r.did == "start:fw0 ");
    }
}

TEST_CASE("launcher home: a turn ends the countdown", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view);
    r.run(500);
    r.turn(1);
    r.run(20000);
    CHECK(r.did.empty());
    r.press();
    CHECK(r.did == "start:fw1 ");
}

TEST_CASE("launcher home: the power button ends the countdown and closes nothing", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view);
    CHECK(powerBack() == BackResult::Overlay);
    r.run(20000);
    CHECK(r.did.empty());
    CHECK(launcher_home_is_open());
}

TEST_CASE("launcher home: a long press opens options, and letting go presses nothing there", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    const bool byFinger = GENERATE(true, false);
    Rig r(3, view);
    r.run(400);
    if (byFinger) r.tap(view == kPads ? 40 : 160, view == kPads ? 200 : view == kShelf ? 90 : 60, 900);
    else r.press(900);
    CHECK(r.did == "options:fw0 ");
    REQUIRE(launcher_page_is_open());
    CHECK(focused_text(r).find("Start") == 0);
    r.run(300);
    CHECK(powerBack() == BackResult::Overlay);
    r.run(50);
    CHECK_FALSE(launcher_page_is_open());
    r.press();                                     // the home has its encoder back
    CHECK(r.did == "options:fw0 start:fw0 ");
}

TEST_CASE("launcher home: a finger during the countdown", "[launcher_home]")
{
    SECTION("a tile of the map") {
        Rig r(3, kPads);
        r.run(500);
        r.tap(120, 200);
        CHECK(r.did == "start:fw1 ");
    }
    SECTION("the shelf's icon") {
        Rig r(3, kShelf);
        r.run(500);
        r.tap(160, 90);
        CHECK(r.did == "start:fw0 ");
    }
    SECTION("beside it: only ends the countdown") {
        Rig r(3, kShelf);
        r.run(500);
        r.tap(160, 222);
        r.run(20000);
        CHECK(r.did.empty());
        CHECK(shows(r.screen, "1 / 3     Press: start"));
    }
}

TEST_CASE("launcher home: held since power-up is ignored until it is let go", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    LauncherBegin b;
    b.padsHeld = 1u << 1;
    b.encoderHeld = true;
    Rig r(3, view, b);
    r.run(3000);                                   // a long press' time as well
    CHECK(r.did.empty());
    s_knob = false;
    r.padManager.handlePadRelease(1);
    r.run(100);
    CHECK(r.did.empty());
    r.run(8000);
    CHECK(r.did == "auto:fw0 ");                   // it did not end the countdown
}

TEST_CASE("launcher home: the map is all reached by the encoder alone", "[launcher_home]")
{
    Rig r(13, kPads);
    for (size_t i = 0; i < r.list.size(); ++i) snprintf(r.list[i].name, sizeof r.list[i].name, "Fw %u", static_cast<unsigned>(i));
    launcher_home_update(r.model);
    launcher_home_input();
    r.run(100);
    std::set<std::string> seen;
    for (int i = 0; i < 16; ++i) {
        seen.insert(focused_text(r));
        r.turn(1);
    }
    CHECK(seen.size() == 16);
}

TEST_CASE("launcher home: the shelf is all reached by the encoder alone, quickly too", "[launcher_home]")
{
    Rig r(60, kShelf);
    launcher_home_input();
    r.run(60);
    CHECK(shows(r.screen, "1 / 60     Press: start"));
    for (int i = 0; i < 59; ++i) r.turn(1);
    CHECK(shows(r.screen, "60 / 60     Press: start"));
    for (const char* place : {"Store", "Updates", "Wi-Fi", "Setup"}) {
        r.turn(1);
        CHECK(shows(r.screen, place));
    }
    r.turn(1);                                     // the end is the end
    CHECK(shows(r.screen, "Setup"));
    r.turn(-3);
    CHECK(shows(r.screen, "Store"));
    r.turn(-30);
    CHECK(shows(r.screen, "31 / 60     Press: start"));
    r.press();
    CHECK(r.did.find("start:") == 0);
}

TEST_CASE("launcher home: the shelf holds only the icons it shows", "[launcher_home]")
{
    Rig r(60, kShelf);
    launcher_home_input();
    r.run(300);
    CHECK(r.svc.iconsHeld == 2);                   // the first has no neighbour before it
    for (int i = 0; i < 20; ++i) r.turn(i % 2 ? 1 : 2);
    r.run(300);
    CHECK(r.svc.iconsHeld <= 13);                  // those just passed stay, for the way back
    fw_icons_trim();
    CHECK(r.svc.iconsHeld == 3);
}

/* The pictures on the screen, by their x. */
static std::map<int32_t, const lv_image_dsc_t*> pictures(lv_obj_t* o)
{
    std::map<int32_t, const lv_image_dsc_t*> out;
    if (lv_obj_check_type(o, &lv_image_class) && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        out[a.x1] = static_cast<const lv_image_dsc_t*>(lv_image_get_src(o));
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) out.merge(pictures(lv_obj_get_child(o, i)));
    return out;
}

TEST_CASE("launcher home: the middle of the shelf is drawn from a large icon, pixel for pixel", "[launcher_home]")
{
    Rig r(5, kShelf);
    launcher_home_input();
    r.run(300);
    r.turn(1);
    auto now = pictures(r.screen);
    REQUIRE(now.size() == 3);                      // at once: a neighbour's small one stands in
    r.run(300);
    now = pictures(r.screen);
    REQUIRE(now.size() == 3);
    auto it = now.begin();
    CHECK((it++)->second->header.w == 48);
    CHECK(it->second->header.w == 96);
    CHECK(it->second->data_size == 96u * 96 * 3);
    CHECK((++it)->second->header.w == 48);
    fw_icons_trim();
    CHECK(r.svc.iconsHeld == 3);                   // the stand-in was let go
}

TEST_CASE("launcher home: a finger moves the shelf", "[launcher_home]")
{
    Rig r(5, kShelf);
    r.run(300);
    r.swipe(200, 100);
    CHECK(shows(r.screen, "2 / 5     Press: start"));
    r.swipe(100, 200, 800);                        // slowly: no options on the way
    CHECK(shows(r.screen, "1 / 5     Press: start"));
    r.tap(280, 90);                                // the neighbour
    CHECK(shows(r.screen, "2 / 5     Press: start"));
    CHECK(r.did.empty());
    r.tap(160, 90);
    CHECK(r.did == "start:fw1 ");
}

TEST_CASE("launcher home: with 13 firmwares pad 12 of the map opens the list, once", "[launcher_home]")
{
    Rig r(13, kPads);
    r.hit(11);
    r.run(50);
    CHECK(launcher_home_view() == kList);
    CHECK(r.stored == kPads);
    check_layout(r.screen);
    SECTION("the power button goes back") { CHECK(powerBack() == BackResult::Overlay); }
    SECTION("the encoder goes back") {
        for (int i = 0; i < 13; ++i) {             // up to the corner, and it stays there
            s_turn = -1;
            r.run(200);
        }
        r.press();
    }
    SECTION("a finger goes back") { r.tap(12, 12); }
    r.run(50);
    CHECK(launcher_home_view() == kPads);
    CHECK(r.did.empty());
}

TEST_CASE("launcher home: the view is switched in Settings, at once, and is kept", "[launcher_home]")
{
    Rig r(3, kShelf);
    r.hit(15);
    REQUIRE(launcher_page_is_open());
    r.run(50);
    check_layout(lv_obj_get_child(r.screen, -1));
    CHECK(focused_text(r) == "Home screen|shelf|");
    r.press();
    CHECK(r.stored == kPads);
    CHECK(launcher_home_view() == kPads);
    check_layout(lv_obj_get_child(r.screen, -1));
    CHECK(focused_text(r) == "Home screen|pads|");
    CHECK(launcher_page_is_open());
    powerBack();
    r.run(50);
    CHECK(shows(r.screen, "Launcher  -  hit a pad"));
    r.press();
    CHECK(r.did == "setup start:fw0 ");
}

TEST_CASE("launcher home: switched during the countdown, the rules go on", "[launcher_home]")
{
    const LauncherView from = GENERATE(kShelf, kPads);
    const LauncherView to = from == kShelf ? kPads : kShelf;
    Rig r(3, from);
    r.run(4000);
    SECTION("the countdown") {
        launcher_home_set_view(to);
        r.run(5900);
        CHECK(r.did.empty());
        r.run(200);
        CHECK(r.did == "auto:fw0 ");
    }
    SECTION("ended before, it stays so") {
        r.hit(8);
        launcher_home_set_view(to);
        r.run(20000);
        CHECK(r.did.empty());
    }
    SECTION("the encoder's press follows the view there is now") {
        launcher_home_set_view(to);
        r.run(100);
        r.press();
        CHECK(r.did == (to == kShelf ? "start:fw0 " : ""));
    }
}

TEST_CASE("launcher home: a finger after every change of the view", "[launcher_home]")
{
    const LauncherView from = GENERATE(kList, kShelf, kPads), to = GENERATE(kList, kShelf, kPads);
    Rig r(3, from);
    r.run(100);
    launcher_home_set_view(to);
    r.run(100);
    r.swipe(260, 60);
    r.tap(160, 2, 100);
    launcher_home_set_view(from);
    r.run(100);
    r.swipe(60, 260);
    CHECK(launcher_home_is_open());
}

TEST_CASE("launcher home: at rest nothing is drawn again", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(60, view);
    const size_t which = GENERATE(2u, 6u);         // its pad blinks, its tile does not; the other's line is cut
    snprintf(r.list[which].newVersion, sizeof r.list[which].newVersion, "2.0.0");
    snprintf(r.list[0].name, sizeof r.list[0].name, "Another name as long as can be");
    launcher_home_update(r.model);
    lv_display_add_event_cb(lv_display_get_default(), count_inv, LV_EVENT_INVALIDATE_AREA, nullptr);
    launcher_home_input();
    r.run(1000);
    s_invalidated = 0;
    r.run(5000);
    CHECK(s_invalidated == 0);
    r.hit(15);
    r.run(1000);
    s_invalidated = 0;
    r.run(5000);
    CHECK(s_invalidated == 0);                     // nor under Setup
    lv_display_remove_event_cb_with_user_data(lv_display_get_default(), count_inv, nullptr);
}

TEST_CASE("launcher home: new data keeps the encoder where it is, and the countdown", "[launcher_home]")
{
    SECTION("the map") {
        Rig r(5, kPads);
        launcher_home_input();
        r.turn(3);
        REQUIRE(focused_text(r).find("Pong") != std::string::npos);
        r.list = firmwares(9);
        r.use();
        launcher_home_update(r.model);
        CHECK(focused_text(r).find("Pong") != std::string::npos);
    }
    SECTION("the shelf") {
        Rig r(5, kShelf);
        launcher_home_input();
        r.turn(2);
        REQUIRE(shows(r.screen, "Pong"));
        r.list = firmwares(6);                     // one more, before it in the order
        r.use();
        launcher_home_update(r.model);
        CHECK(shows(r.screen, "Pong"));
        CHECK(shows(r.screen, "4 / 6     Press: start"));
    }
    SECTION("the countdown") {
        Rig r(3, kShelf);
        r.run(6000);
        r.list = firmwares(20);
        r.use();
        launcher_home_update(r.model);
        r.run(3900);
        CHECK(r.did.empty());
        r.run(200);
        CHECK(r.did == "auto:fw0 ");
    }
}

TEST_CASE("launcher home: what was installed is under the encoder, one press from its start", "[launcher_home]") {
    const LauncherView view = GENERATE(LauncherView::List, LauncherView::Shelf, LauncherView::Pads);
    const size_t n = GENERATE(5, 11);
    Rig r(n, view);
    r.run(100);
    const LauncherRow row{"Beat Flow"};
    launcher_options_open(r.list[0], &row, 1);   // the page a download was started from
    r.run(60);
    launcher_pages_close();
    launcher_home_choose("fw3");
    r.run(60);
    r.list[2].newVersion[0] = '2';               // it stays there when the list changes
    r.use();
    launcher_home_update(r.model);
    launcher_home_choose("nobody");
    r.run(11000);                                // and no countdown goes on
    r.press();
    CHECK(r.did == "start:fw3 ");
}

TEST_CASE("launcher home: did not start", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view, opened(LauncherOpened::DidNotStart));
    r.run(100);
    SECTION("another is ready") {
        launcher_failed_open("fw0", LauncherCause::Crashed);
        r.run(300);
        check_layout(lv_obj_get_child(r.screen, -1));
        CHECK(shows(r.screen, "Studio did not start"));
        CHECK(shows(r.screen, "It stopped 3 times in a minute."));
        CHECK(shows(r.screen, "Start DOOM"));
        r.run(20000);
        CHECK(r.did.empty());                      // no countdown behind it
        SECTION("the first key") {
            r.press();
            CHECK(r.did == "start:fw1 ");
        }
        SECTION("again") {
            r.turn(1);
            r.press();
            CHECK(r.did == "start:fw0 ");
        }
        SECTION("reinstall") {
            r.turn(2);
            r.press();
            CHECK(r.did == "reinstall:fw0 ");
            CHECK(launcher_page_is_open());
        }
        SECTION("the power button shows the home, which waits and says it too") {
            powerBack();
            r.run(20000);
            CHECK_FALSE(launcher_page_is_open());
            CHECK(r.did.empty());
            CHECK(shows(r.screen, view == kPads ? "failed" : "1.0.0  -  did not start"));
            check_layout(r.screen);
        }
    }
    SECTION("nothing else is ready") {
        r.list[1].ready = false;
        launcher_home_update(r.model);
        launcher_failed_open("fw0", LauncherCause::Damaged);
        CHECK(shows(r.screen, "Show the home screen"));
        r.run(50);
        r.press();
        CHECK_FALSE(launcher_page_is_open());
        CHECK(r.did.empty());
    }
    SECTION("one that is not in the list") {
        launcher_failed_open("gone", LauncherCause::Crashed);
        CHECK_FALSE(launcher_page_is_open());
    }
}

TEST_CASE("launcher home: opened from a firmware it waits", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view, opened(LauncherOpened::FromFirmware));
    r.run(30000);
    CHECK(r.did.empty());
}

TEST_CASE("launcher home: the pads' light", "[launcher_home]")
{
    Rig r(3, kPads);
    r.list[0].color = 0x2EC27E;
    r.list[1].color = 0x646464;
    r.list[1].ready = false;
    launcher_home_update(r.model);
    r.run(100);
    const auto led = [&r](uint8_t pad) {
        const auto c = r.padManager.getPadColor(pad);
        return static_cast<uint32_t>(c.R << 16 | c.G << 8 | c.B);
    };
    CHECK(led(0) == 0x2EC27E);
    CHECK(led(1) == 0x262626);                     // on the card: 38 %
    CHECK(led(5) == 0);
    CHECK(led(15) == 0x8F98A3);
    launcher_home_set_view(kShelf);
    r.run(100);
    for (uint8_t i = 0; i < 12; ++i) CHECK(led(i) == 0);
    for (uint8_t i = 12; i < 15; ++i) CHECK(led(i) == 0x5AB8FF);
    CHECK(led(15) == 0x8F98A3);
    snprintf(r.list[0].newVersion, sizeof r.list[0].newVersion, "2.0.0");
    launcher_home_update(r.model);
    r.run(100);
    CHECK(led(13) == 0xFFAE42);                    // Updates has one
    CHECK(led(0) == 0);
    r.hit(15);
    r.run(100);
    CHECK(led(12) == 0);                           // behind Setup they do nothing
}

TEST_CASE("launcher home: the screen under it cleared, it is gone", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    const bool page = GENERATE(true, false);
    Rig r(3, view);
    if (page) r.hit(15);
    lv_obj_clean(r.screen);
    CHECK_FALSE(launcher_home_is_open());
    CHECK_FALSE(launcher_page_is_open());
    r.run(500);
    CHECK(knob_group(r) == r.group);
}

TEST_CASE("launcher home: opened and closed again and again, no memory is left", "[launcher_home]")
{
    Rig r(60, kShelf);
    launcher_home_close();
    r.run(50);
    fw_icons_trim();
    uint32_t before = 0;
    for (int i = 0; i < 20; ++i) {
        launcher_home_open(r.screen, r.hooks, {}, r.model);
        r.run(300);
        launcher_home_set_view(i % 3 == 0 ? kPads : i % 3 == 1 ? kShelf : kList);
        r.hit(15);
        r.run(100);
        launcher_home_close();
        r.run(50);
        if (i == 2) before = used_memory();        // LVGL's own lists have grown by then
    }
    CHECK(used_memory() <= before + 256);
}

TEST_CASE("launcher home: what the screens weigh", "[launcher_home]")
{
    const size_t n = GENERATE(0u, 1u, 3u, 12u, 13u, 23u, 60u, 120u);
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(n, view);
    launcher_home_close();
    r.run(50);
    const uint32_t before = used_memory();
    launcher_home_open(r.screen, r.hooks, {}, r.model);
    r.run(300);
    const auto objects = static_cast<uint32_t>(all(r.screen).size() - 1);
    const uint32_t bytes = used_memory() - before;
    if (std::getenv("LAUNCHER_WEIGHT"))
        printf("WEIGHT %s %2u firmwares: %u objects, %u B of LVGL's heap (64-bit), %d icons\n", view == kPads ? "pads " : view == kShelf ? "shelf" : "list ",
               static_cast<unsigned>(n), objects, bytes, r.svc.iconsHeld);
    CHECK(objects <= (view == kPads ? 110u : view == kShelf ? 30u : 60u));
}

TEST_CASE("launcher home: a swipe ends the countdown and leaves the encoder its press", "[launcher_home]")
{
    Rig r(3, kShelf);
    r.run(500);
    r.swipe(200, 100);
    r.run(20000);
    CHECK(r.did.empty());
    SECTION("a press") {
        r.press();
        CHECK(r.did == "start:fw1 ");
    }
    SECTION("a hold") {
        r.press(900);
        CHECK(r.did == "options:fw1 ");
    }
}

TEST_CASE("launcher home: new data leaves Store, Updates, Wi-Fi and Setup under the encoder", "[launcher_home]")
{
    const int place = GENERATE(0, 1, 2, 3);
    static const char* const kNames[] = {"Store", "Updates", "Wi-Fi", "Setup"};
    Rig r(3, kShelf);
    launcher_home_input();
    for (int i = 0; i < 3 + place; ++i) r.turn(1);
    REQUIRE(shows(r.screen, kNames[place]));
    r.list = firmwares(GENERATE(8u, 1u));
    r.use();
    launcher_home_update(r.model);
    r.run(60);
    CHECK(shows(r.screen, kNames[place]));
}

TEST_CASE("launcher home: a press goes on over new data", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    const bool byFinger = GENERATE(true, false);
    Rig r(3, view, opened(LauncherOpened::FromFirmware));
    r.run(400);
    const auto down = [&](bool on) {
        s_at = view == kPads ? lv_point_t{40, 200} : lv_point_t{160, view == kShelf ? 90 : 60};
        (byFinger ? s_finger : s_knob) = on;
        r.run(60);
    };
    down(true);
    SECTION("the firmware got a new version") {
        snprintf(r.list[0].newVersion, sizeof r.list[0].newVersion, "9.0.0");
        launcher_home_update(r.model);
        down(false);
        CHECK(r.did == "start:fw0 ");
        r.run(100);
        CHECK(shows(r.screen, "9.0.0"));
    }
    SECTION("more came, and it is still held: options") {
        r.list = firmwares(20);
        r.use();
        launcher_home_update(r.model);
        r.run(600);
        down(false);
        CHECK(r.did == "options:fw0 ");
    }
    SECTION("another is in its place: neither starts") {
        r.list.erase(r.list.begin());
        r.list[0].lastUsed = true;
        for (LauncherFw& f : r.list) f.pad = 0;
        launcherAssignPads(r.list.data(), r.list.size());
        r.use();
        launcher_home_update(r.model);
        down(false);
        CHECK(r.did.empty());
        r.run(100);
        CHECK(shows(r.screen, "DOOM"));
        r.press();                                 // the next one is the new one's
        CHECK(r.did == "start:fw1 ");
    }
}

TEST_CASE("launcher home: the shelf shows the firmware its countdown is for", "[launcher_home]")
{
    Rig r(3, kShelf);
    launcher_home_close();
    r.list[0].lastUsed = false;
    const size_t first = GENERATE(0u, 3u);         // nothing known yet, or not which ran last
    r.model.count = first;
    launcher_home_open(r.screen, r.hooks, {}, r.model);
    r.run(500);
    r.list[1].lastUsed = true;
    r.use();
    launcher_home_update(r.model);
    r.run(100);
    CHECK(shows(r.screen, "DOOM"));
    CHECK(shows(r.screen, "Starts in 10 s"));
    r.run(10000);
    CHECK(r.did == "auto:fw1 ");
}

TEST_CASE("launcher home: the map's short words on updates are not cut", "[launcher_home]")
{
    Rig r(3, kPads, opened(LauncherOpened::FromFirmware));
    const auto [updates, text] = GENERATE(table<LauncherUpdates, const char*>({{LauncherUpdates::Checking, "checking"},
                                                                               {LauncherUpdates::Done, "none"},
                                                                               {LauncherUpdates::NoWifi, "no Wi-Fi"}}));
    r.model.updates = updates;
    launcher_home_update(r.model);
    r.run(100);
    CHECK(shows(r.screen, text));
    check_layout(r.screen);
}

// ── The list ────────────────────────────────────────────────────────────────

namespace {

/// The texts of the chosen row, or the corner's.
std::string chosen(Rig& r) {
    std::string t = focused_text(r);               // without its icon, or the letter that stands for one
    if (t.size() > 3 && t[t.size() - 3] == '|') t.resize(t.size() - 2);
    return t;
}

/// Names of the kinds there are: with accents, in another script, twice the same, a digit first.
void use_odd_names(Rig& r) {
    const char* const names[] = {"CrossPad Studio", "\xC5\x81\xC3\xB3" "d\xC5\xBA", "\xE6\x9D\xB1\xE4\xBA\xAC", "ACID", "acid", "808 Kit",
                                 "\xC3\x89" "clair", "Zither", "E\xCC\x81" "cho", "Echo"};
    for (size_t i = 0; i < std::size(names) && i < r.list.size(); ++i) snprintf(r.list[i].name, sizeof r.list[i].name, "%s", names[i]);
    launcher_home_update(r.model);
    r.run(60);
}

int32_t list_scroll(Rig& r) {
    for (lv_obj_t* o : all(r.screen))
        if (lv_obj_get_height(o) == 184 && lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE)) return lv_obj_get_scroll_y(o);
    return -1;
}

/// The pixels LVGL was told to draw again, each once.
std::vector<bool> s_drawn(320 * 240);
void mark_drawn(lv_event_t* e) {
    const auto* a = static_cast<lv_area_t*>(lv_event_get_param(e));
    for (int32_t y = LV_MAX(a->y1, 0); y <= LV_MIN(a->y2, 239); ++y)
        for (int32_t x = LV_MAX(a->x1, 0); x <= LV_MIN(a->x2, 319); ++x) s_drawn[y * 320 + x] = true;
}
/// To the list's first row, a step at a time.
void to_first(Rig& r) {
    while (chosen(r).find("Menu") == std::string::npos) {
        s_turn = -1;
        r.run(200);
    }
    s_turn = 1;
    r.run(200);
}

size_t drawn() { return static_cast<size_t>(std::count(s_drawn.begin(), s_drawn.end(), true)); }

}  // namespace

TEST_CASE("launcher list: one list by name, the last used chosen where it is", "[launcher_home]")
{
    Rig r(GENERATE(8u, 9u), kList, opened(LauncherOpened::FromFirmware));
    r.list[2].recent = 2;
    r.list[3].recent = 3;
    launcher_home_update(r.model);
    r.run(60);
    const bool nine = r.list.size() == 9;
    CHECK_FALSE(shows(r.screen, "Recent"));
    CHECK_FALSE(shows(r.screen, "All A-Z"));
    CHECK(chosen(r) == "CrossPad Studio|1.0.0|");
    CHECK(shows(r.screen, nine ? "4 / 9" : "3 / 8"));
    r.turn(1);
    CHECK(chosen(r).find("DOOM|") == 0);
    to_first(r);
    CHECK(chosen(r).find("A name that is") == 0);
    CHECK(shows(r.screen, nine ? "1 / 9" : "1 / 8"));
    check_layout(r.screen);
}

TEST_CASE("launcher list: every row by single turns, and the corner before the first", "[launcher_home]")
{
    const size_t n = GENERATE(1u, 8u, 23u, 120u);
    Rig r(n, kList, opened(LauncherOpened::FromFirmware));
    r.run(100);
    to_first(r);
    const std::string first = chosen(r);
    std::set<std::string> seen;
    size_t steps = 0;
    for (;; ++steps) {
        const std::string now = chosen(r);
        const int32_t at = list_scroll(r);
        seen.insert(now);
        s_turn = 1;
        r.run(200);
        if (chosen(r) == now && list_scroll(r) == at) break;
        REQUIRE(steps < n + 5);
    }
    CHECK(steps == n - 1);
    CHECK(seen.size() == n);
    for (size_t i = 0; i < steps; ++i) {
        s_turn = -1;
        r.run(200);
    }
    CHECK(chosen(r) == first);
    CHECK(list_scroll(r) == 0);
    s_turn = -1;
    r.run(200);
    CHECK(chosen(r).find("Menu") != std::string::npos);
    CHECK(shows(r.screen, "Press: menu"));
    s_turn = -1;
    r.run(200);
    CHECK(chosen(r).find("Menu") != std::string::npos);   // the end is the end
    r.press();
    CHECK(shows(r.screen, "Get more apps"));
    CHECK(r.did.empty());
}

TEST_CASE("launcher list: a quick turn goes by first letters and says which", "[launcher_home]")
{
    Rig r(23, kList, opened(LauncherOpened::FromFirmware));
    use_odd_names(r);
    to_first(r);
    r.run(500);
    r.turn(3);                                     // one, two, then a letter with each
    CHECK(chosen(r).find("Community 10") == 0);
    r.turn(1);
    CHECK(chosen(r).find("Echo") == 0);
    r.turn(1);
    CHECK(chosen(r).find("fw2") == 0);
    r.turn(-1);
    CHECK(chosen(r).find("CrossPad Studio") != 0);
    r.turn(40);
    CHECK(shows(r.screen, "23 / 23"));
    CHECK(chosen(r).find("Zither") == 0);
    r.turn(-40);                                   // stops at the first, not in the corner
    CHECK(chosen(r).find("808 Kit") == 0);
    r.run(500);
    r.turn(-1);
    CHECK(chosen(r).find("Menu") != std::string::npos);
}

TEST_CASE("launcher list: names in other letters, and two the same", "[launcher_home]")
{
    Rig r(10, kList, opened(LauncherOpened::FromFirmware));
    use_odd_names(r);
    to_first(r);
    std::vector<std::string> names;
    for (int i = 0; i < 10; ++i) {
        names.push_back(chosen(r));
        s_turn = 1;
        r.run(200);
    }
    CHECK(names == std::vector<std::string>{"808 Kit|1.5.0  -  on card|", "ACID|fw3  -  1.3.0  -  on card|", "acid|fw4  -  1.4.0  -  on card|",
                                            "CrossPad Studio|1.0.0|", "Echo|1.8.0  -  on card|", "Echo|1.9.0  -  on card|",
                                            "\xC3\x89" "clair|1.6.0  -  on card|", "fw2|1.2.0  -  on card|", "\xC5\x81\xC3\xB3" "d\xC5\xBA|1.1.0|",
                                            "Zither|1.7.0  -  on card|"});
    check_layout(r.screen);
}

TEST_CASE("launcher list: pads start nothing and are dark, a hit ends the countdown", "[launcher_home]")
{
    Rig r(3, kList);
    const uint8_t pad = GENERATE(1, 11, 12, 15);
    r.run(500);
    for (uint8_t i = 0; i < 16; ++i) {
        const auto c = r.padManager.getPadColor(i);
        CHECK((c.R | c.G | c.B) == 0);
    }
    r.hit(pad);
    r.run(20000);
    CHECK(r.did.empty());
}

TEST_CASE("launcher list: the countdown is in the footer", "[launcher_home]")
{
    Rig r(23, kList);
    r.run(2500);
    CHECK(shows(r.screen, "Studio starts in 8 s"));
    CHECK(shows(r.screen, "Touch: stop"));
    check_layout(r.screen);
    SECTION("a new version beside Menu, as much of it as there is room for") {
        snprintf(r.list[0].newVersion, sizeof r.list[0].newVersion, "1.3.0");
        launcher_home_update(r.model);
        CHECK(shows(r.screen, "Update: Studio 1.3.0"));
        snprintf(r.list[0].newVersion, sizeof r.list[0].newVersion, "10.13.10-rc1");
        launcher_home_update(r.model);
        CHECK(shows(r.screen, "Updates ready: 1"));
    }
    SECTION("the encoder's press starts the chosen one at once") {
        r.press();
        CHECK(r.did == "start:fw0 ");
    }
    SECTION("so does a finger, any one it is on") {
        r.tap(160, 130);
        CHECK(r.did.find("start:") == 0);
    }
    SECTION("a turn ends it") {
        r.turn(1);
        CHECK(shows(r.screen, "Press: start    Hold: options"));
        r.run(20000);
        CHECK(r.did.empty());
    }
    SECTION("a finger beside the rows ends it") {
        r.tap(160, 230);
        r.run(20000);
        CHECK(r.did.empty());
    }
}

TEST_CASE("launcher list: a finger scrolls, and the encoder goes on from there", "[launcher_home]")
{
    Rig r(60, kList, opened(LauncherOpened::FromFirmware));
    r.run(100);
    to_first(r);
    const auto drag = [&r](int32_t from, int32_t to, uint32_t ms) {
        s_at = {160, from};
        s_finger = true;
        r.run(40);
        const int steps = static_cast<int>(ms / 10);
        for (int i = 1; i <= steps; ++i) {
            s_at.y = from + (to - from) * i / steps;
            r.run(10);
        }
        s_finger = false;
        r.run(1500);
    };
    SECTION("slowly: just that far, and nothing starts") {
        drag(200, 60, 900);
        CHECK(list_scroll(r) > 100);
        CHECK(list_scroll(r) < 400);
        CHECK(chosen(r).find("CrossPad Studio") != 0);
        const std::string at = chosen(r);
        CHECK_FALSE(at.empty());
        r.press();
        CHECK(r.did.find("start:") == 0);
    }
    SECTION("quickly: on by letters") {
        drag(200, 60, 100);
        CHECK(chosen(r).size() > 0);
        const int32_t y = list_scroll(r);
        drag(60, 200, 100);
        CHECK(list_scroll(r) < y);
    }
    CHECK(launcher_home_is_open());
}

TEST_CASE("launcher list: the same few objects and icons for any number", "[launcher_home]")
{
    Rig r(120, kList, opened(LauncherOpened::FromFirmware));
    r.run(300);
    const size_t objects = all(r.screen).size();
    const int first = r.svc.iconsHeld;
    CHECK(first <= 4);
    for (int i = 0; i < 40; ++i) {                 // quicker than the list rests
        s_turn = 1;
        r.run(30);
    }
    CHECK(r.svc.iconsHeld == first);               // none was asked for on the way
    r.run(400);
    CHECK(r.svc.iconsHeld <= 13);
    fw_icons_trim();
    CHECK(r.svc.iconsHeld <= 5);
    CHECK(all(r.screen).size() == objects);
}

TEST_CASE("launcher list: new data keeps the chosen firmware chosen, where it is on the screen", "[launcher_home]")
{
    Rig r(20, kList, opened(LauncherOpened::FromFirmware));
    for (int i = 0; i < 12; ++i) {
        s_turn = 1;
        r.run(200);
    }
    const std::string was = chosen(r);
    lv_area_t a, b;
    lv_obj_get_coords(lv_group_get_focused(knob_group(r)), &a);
    r.list = firmwares(40);
    r.use();
    launcher_home_update(r.model);
    r.run(60);
    CHECK(chosen(r) == was);
    lv_obj_get_coords(lv_group_get_focused(knob_group(r)), &b);
    CHECK(a.y1 == b.y1);
    r.list = firmwares(2);                         // it is gone: another has its place
    r.use();
    launcher_home_update(r.model);
    r.run(60);
    CHECK_FALSE(chosen(r).empty());
    CHECK(list_scroll(r) == 0);
    check_layout(r.screen);
}

TEST_CASE("launcher list: what one step of the encoder draws", "[launcher_home]")
{
    Rig r(60, kList, opened(LauncherOpened::FromFirmware));
    r.run(400);
    to_first(r);
    r.run(400);
    lv_display_add_event_cb(lv_display_get_default(), mark_drawn, LV_EVENT_INVALIDATE_AREA, &r);
    const auto step = [&r](const char* what, int by) {
        s_drawn.assign(s_drawn.size(), false);
        s_turn = by;
        r.run(60);
        const size_t px = drawn();
        s_drawn.assign(s_drawn.size(), false);
        r.run(400);
        if (std::getenv("LAUNCHER_WEIGHT"))
            printf("STEP %s: %u px of 76800, then %u for icons\n", what, static_cast<unsigned>(px), static_cast<unsigned>(drawn()));
        return px;
    };
    constexpr size_t kRow = 304 * 44, kFoot = 108 * 22, kView = 320 * 184;
    CHECK(step("on the screen", 1) <= 2 * kRow + kFoot + 100);
    CHECK(step("on the screen", 1) <= 2 * kRow + kFoot + 100);
    CHECK(step("scrolling", 1) <= kView + kFoot + 100);
    CHECK(step("scrolling", 1) <= kView + kFoot + 100);
    CHECK(step("back on the screen", -1) <= 2 * kRow + kFoot + 100);
    step("a letter on", 5);
    lv_display_remove_event_cb_with_user_data(lv_display_get_default(), mark_drawn, &r);
}

TEST_CASE("launcher menu: its rows, and the way back through them", "[launcher_home]")
{
    const bool byFinger = GENERATE(true, false);
    Rig r(3, kList, opened(LauncherOpened::FromFirmware));
    r.model.network = "Studio-Net";
    r.model.launcherNewVersion = "1.1.0";
    launcher_home_update(r.model);
    const auto corner = [&] {
        if (byFinger) return r.tap(30, 18);
        for (int i = 0; i < 5; ++i) {
            s_turn = -1;
            r.run(200);
        }
        r.press();
    };
    corner();
    REQUIRE(launcher_page_is_open());
    CHECK(chosen(r) == "Get more apps|");
    CHECK(shows(r.screen, "1 new"));
    check_layout(lv_obj_get_child(r.screen, -1));
    if (byFinger) r.tap(160, 36 + 3 * 46 + 20);
    else {
        r.turn(1);
        r.run(300);
        r.turn(1);
        r.run(300);
        r.turn(1);
        r.press();
    }
    CHECK(r.did == "setup ");
    CHECK(chosen(r) == "Home screen|list|");
    check_layout(lv_obj_get_child(r.screen, -1));
    corner();                                      // back to the menu, on the row it was opened from
    CHECK(chosen(r).find("Settings") == 0);
    corner();
    r.run(50);
    CHECK_FALSE(launcher_page_is_open());
    CHECK(chosen(r).find(byFinger ? "CrossPad Studio" : "Menu") != std::string::npos);
}

TEST_CASE("launcher pages: rows with a firmware's icon and headings over their parts", "[launcher_home]")
{
    Rig r(2, LauncherView::List, {LauncherOpened::FromFirmware});
    r.run(300);
    const int before = r.svc.iconsHeld;
    {
        std::vector<LauncherFw> store = firmwares(5);   // gone after the call: the page keeps its own
        const LauncherRow rows[] = {{"Pong", "1.2.3", nullptr, nullptr, "CrossPad  -  2.1 MB", LauncherSwitch::None, false, &store[2], "From CrossPad", "Press: download"},
                                    {"Drift", "1.0.0", nullptr, nullptr, nullptr, LauncherSwitch::None, false, &store[3]},
                                    {"Zed", "0.1.0", nullptr, nullptr, nullptr, LauncherSwitch::None, false, &store[4], "From the community"},
                                    {"No picture"}};
        launcher_options_open(r.list[0], rows, std::size(rows));
    }
    r.run(500);
    CHECK(shows(r.screen, "From CrossPad"));
    CHECK(shows(r.screen, "From the community"));
    CHECK(shows(r.screen, "Press: download"));
    r.turn(1);
    CHECK(shows(r.screen, "Press: choose"));
    CHECK(shows(r.screen, "CrossPad  -  2.1 MB"));
    CHECK(r.svc.iconsHeld == before + 3);
    launcher_page_close();   // ~Rig() sees that none is held at the end
}

TEST_CASE("launcher home: what is held while a page opens clicks nothing on it", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(3, view, opened(LauncherOpened::FromFirmware));
    r.run(100);
    s_knob = true;
    r.run(60);
    if (view == kList) r.hooks.setup(&r);
    else r.hit(15);
    r.run(60);
    s_knob = false;
    r.run(100);
    CHECK(r.did == "setup ");
    CHECK(r.stored == view);
    powerBack();
    r.run(50);
    for (LauncherFw& f : r.list) f.pad = 0;        // and the home follows new data again
    r.list[0].pad = 2;
    r.list[1].pad = 1;
    snprintf(r.list[2].name, sizeof r.list[2].name, "Renamed");
    launcher_home_update(r.model);
    r.run(100);
    if (view != kShelf) CHECK(shows(r.screen, "Renamed"));
    if (view == kPads) {
        r.tap(40, 200);
        CHECK(r.did == "setup start:fw1 ");
        CHECK(chosen(r).find("DOOM") != std::string::npos);
    }
}

TEST_CASE("launcher home: held since power-up, letting go chooses nothing on \"did not start\"", "[launcher_home]")
{
    LauncherBegin b = opened(LauncherOpened::DidNotStart);
    b.encoderHeld = true;
    Rig r(3, kList, b);
    launcher_failed_open("fw0", LauncherCause::Crashed);
    r.run(300);
    s_knob = false;
    r.run(100);
    CHECK(r.did.empty());
    r.press();
    CHECK(r.did == "start:fw1 ");
}

TEST_CASE("launcher home: an equal list at another address, and the first one is gone", "[launcher_home]")
{
    const LauncherView view = GENERATE(kList, kShelf, kPads);
    Rig r(12, view, opened(LauncherOpened::FromFirmware));
    if (view == kList) use_odd_names(r);
    r.run(300);
    {
        std::vector<LauncherFw> old = r.list;
        old.swap(r.list);                          // r.list: equal, elsewhere
        r.use();
        launcher_home_update(r.model);
        std::fill(old.begin(), old.end(), LauncherFw{});
    }
    r.run(1000);
    if (view == kList) {
        CHECK(chosen(r) == "CrossPad Studio|1.0.0|");
        to_first(r);
        r.run(500);
        r.turn(3);
        CHECK(chosen(r).find("Community 10|") == 0);   // 808 Kit, ACID, then by letters: C
        r.turn(1);
        CHECK(chosen(r).find("Echo|") == 0);
        CHECK(shows(r.screen, "7 / 12"));
        r.turn(-20);
        r.run(300);
        r.turn(1);
        CHECK(chosen(r) == "ACID|fw3  -  1.3.0  -  on card|");   // the id: two are called so
    } else {
        r.turn(1);
        r.turn(1);
        r.press(700);
        CHECK(r.did.find("options:") == 0);
        powerBack();
        r.run(50);
    }
    CHECK(launcher_home_is_open());
}
