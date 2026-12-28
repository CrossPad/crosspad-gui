// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's page of a running download, by the encoder and by a finger.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/launcher/launcher_download.h"
#include "crosspad-gui/launcher/launcher_net.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/styles/styles.h"
#include "fw_fake_service.h"
#include "gui_test_platform.h"
#include "lvgl_headless.h"

using namespace crosspad_gui;
using Stage = LauncherDownloadStage;

namespace {

int s_turn = 0;
bool s_knob = false, s_finger = false;
lv_point_t s_at = {0, 0};
std::vector<bool> s_drawn;

void mark_drawn(lv_event_t* e) {
    const auto* a = static_cast<const lv_area_t*>(lv_event_get_param(e));
    for (int32_t y = LV_MAX(a->y1, 0); y <= LV_MIN(a->y2, 239); ++y)
        for (int32_t x = LV_MAX(a->x1, 0); x <= LV_MIN(a->x2, 319); ++x) s_drawn[static_cast<size_t>(y * 320 + x)] = true;
}

LauncherDownload at(Stage stage, int percent = 0, const char* why = nullptr) {
    LauncherDownload d;
    d.stage = stage;
    d.percent = static_cast<uint8_t>(percent);
    d.total = stage == Stage::Download && percent ? 3565158 : 0;       // 3.4 MB
    d.done = d.total / 100 * static_cast<uint32_t>(percent);
    d.why = why;
    return d;
}

struct Load : guitest::GuiFixture {
    guitest::FakeFwService svc;
    lv_indev_t* finger = nullptr;
    std::vector<LauncherFw> list = std::vector<LauncherFw>(2);
    LauncherModel model;
    LauncherDownloadHooks hooks;
    std::string did;
    bool closeInHook = false;

    Load() {
        s_turn = 0;
        s_knob = s_finger = false;
        initStyles();
        setFwViewService(&svc);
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
        snprintf(list[0].id, sizeof list[0].id, "full");
        snprintf(list[0].name, sizeof list[0].name, "CrossPad Studio");
        snprintf(list[0].version, sizeof list[0].version, "1.2.2");
        snprintf(list[0].newVersion, sizeof list[0].newVersion, "1.3.0");
        snprintf(list[1].id, sizeof list[1].id, "reps");
        snprintf(list[1].name, sizeof list[1].name, "REPS");
        list[0].ready = list[0].lastUsed = true;
        model.fw = list.data();
        model.count = list.size();
        model.updates = LauncherUpdates::Done;
        LauncherHooks h;
        h.user = this;
        h.start = [](const LauncherFw&, bool, void* u) { static_cast<Load*>(u)->say("start"); return true; };
        LauncherBegin b;
        b.how = LauncherOpened::FromFirmware;
        launcher_home_open(screen, h, b, model);
        hooks.user = this;
        hooks.cancel = [](void* u) { static_cast<Load*>(u)->say("cancel"); };
        hooks.retry = [](void* u) { static_cast<Load*>(u)->say("retry"); };
        run(50);
    }
    ~Load() {
        launcher_home_close();
        run(20);
        lv_indev_delete(finger);
        setFwViewService(nullptr);
    }
    void say(const char* what) {
        did += std::string(what) + " ";
        if (closeInHook) launcher_pages_close();
    }
    /// From the Updates page, as a person comes to it.
    void open(const LauncherDownload& d) {
        LauncherUpdatesHooks h;
        h.user = this;
        LauncherUpdateInfo info;
        info.online = true;
        launcher_updates_open(h, info);
        launcher_download_open(hooks, list[0], d);
        run(60);
    }
    void update(const LauncherDownload& d) {
        launcher_download_update(d);
        run(60);
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) advance(10);
    }
    void turn(int by) {
        s_turn = by;
        run(200);
    }
    void click(bool byFinger, int32_t x = 160, int32_t y = 120) {
        s_at = {x, y};
        (byFinger ? s_finger : s_knob) = true;
        run(60);
        (byFinger ? s_finger : s_knob) = false;
        run(60);
    }
};

void walk(lv_obj_t* o, std::vector<lv_obj_t*>& out) {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    out.push_back(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) walk(lv_obj_get_child(o, static_cast<int32_t>(i)), out);
}
/// On the page itself: the frame under it is covered.
std::vector<lv_obj_t*> page() {
    std::vector<lv_obj_t*> v;
    lv_obj_t* root = lv_obj_get_child(lv_screen_active(), -1);
    walk(lv_obj_get_child(root, -1), v);
    return v;
}
bool shows(const std::string& text) {
    for (lv_obj_t* o : page())
        if (lv_obj_check_type(o, &lv_label_class) && text == lv_label_get_text(o)) return true;
    return false;
}
bool on_updates() {
    std::vector<lv_obj_t*> v;
    if (!launcher_page_is_open()) return false;
    walk(lv_obj_get_child(lv_screen_active(), -1), v);
    for (lv_obj_t* o : v)
        if (lv_obj_check_type(o, &lv_label_class) && std::string("Check now") == lv_label_get_text(o)) return true;
    return false;
}
bool settings() {
    std::vector<lv_obj_t*> v;
    if (!launcher_page_is_open()) return false;
    walk(lv_obj_get_child(lv_screen_active(), -1), v);
    for (lv_obj_t* o : v)
        if (lv_obj_check_type(o, &lv_label_class) && std::string("Home screen") == lv_label_get_text(o)) return true;
    return false;
}
/// No two texts on one another, none past the screen.
void check_layout() {
    std::vector<lv_area_t> texts;
    for (lv_obj_t* o : page()) {
        if (!lv_obj_check_type(o, &lv_label_class) || !lv_label_get_text(o)[0]) continue;
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        INFO(lv_label_get_text(o));
        CHECK(a.x1 >= 0);
        CHECK(a.x2 < 320);
        CHECK(a.y2 < 240);
        for (const lv_area_t& b : texts) CHECK((a.x2 < b.x1 || a.x1 > b.x2 || a.y2 < b.y1 || a.y1 > b.y2));
        texts.push_back(a);
    }
}

}  // namespace

TEST_CASE("launcher download: from the first byte to the slot", "[launcher_home]")
{
    Load n;
    n.open(at(Stage::Download));
    CHECK(shows("Studio 1.3.0"));
    CHECK(shows("You have 1.2.2"));
    CHECK(shows("Connecting..."));
    CHECK(shows("Press or touch: cancel"));
    check_layout();
    n.update(at(Stage::Download, 46));
    CHECK(shows("46 %"));
    CHECK(shows("1.6 of 3.4 MB"));
    check_layout();
    n.update(at(Stage::Check));
    CHECK(shows("Checking..."));
    CHECK(shows("Do not turn it off"));
    check_layout();
    n.update(at(Stage::Save, 62));
    CHECK(shows("62 %"));
    check_layout();
    n.update(at(Stage::Done));
    CHECK(shows("Installed"));
    CHECK(shows("Press or touch: back"));
    check_layout();
    n.run(1500);
    CHECK_FALSE(on_updates());
    n.run(700);
    CHECK(on_updates());                           // by itself
    CHECK(n.did.empty());
    n.update(at(Stage::Save, 63));                 // nobody there: nothing
    CHECK(on_updates());
}

TEST_CASE("launcher download: a ring turns while there is no percent", "[launcher_home]")
{
    Load n;
    const auto ring = [] {
        std::vector<lv_obj_t*> all;
        walk(lv_screen_active(), all);
        for (lv_obj_t* o : all)
            if (lv_obj_check_type(o, &lv_arc_class) && lv_obj_is_visible(o)) return lv_arc_get_rotation(o);
        return static_cast<lv_value_precise_t>(-1);
    };
    n.open(at(Stage::Download));
    n.run(100);
    const auto was = ring();
    CHECK(was >= 0);
    n.run(200);
    CHECK(ring() != was);
    n.update(at(Stage::Download, 1));
    CHECK(ring() < 0);
    n.update(at(Stage::Check));
    CHECK(ring() >= 0);
    n.update(at(Stage::Save, 1));
    CHECK(ring() < 0);
    n.update(at(Stage::Check));
    launcher_pages_close();                        // while it turns
    n.run(60);
}

TEST_CASE("launcher download: what to know of a firmware is said on the way and at its start", "[launcher_home]")
{
    Load n;
    const auto with = [](LauncherDownload d) {
        d.note = "To return: hold pad 16 at power-on";
        return d;
    };
    n.open(with(at(Stage::Save, 20)));
    CHECK(shows("To return: hold pad 16 at power-on"));
    CHECK(shows("Do not turn it off"));
    check_layout();
    n.update(with(at(Stage::Done, 0, "Starting...")));
    CHECK(shows("Starting..."));
    CHECK(shows("To return: hold pad 16 at power-on"));
    CHECK_FALSE(shows("Press or touch: back"));
    check_layout();
    n.update(at(Stage::Failed, 0, "the SD card is full"));
    CHECK_FALSE(shows("To return: hold pad 16 at power-on"));
}

TEST_CASE("launcher download: a press, a touch and the power button cancel it", "[launcher_home]")
{
    const int way = GENERATE(0, 1, 2);
    Load n;
    const auto out = [&] {
        if (way == 2) {
            powerBack();
            n.run(60);
        } else {
            n.click(way == 1);
        }
    };
    n.open(at(Stage::Download, 10));
    n.turn(1);
    n.turn(-1);
    CHECK(n.did.empty());                          // a turn is not a press
    out();
    CHECK(n.did == "cancel ");
    CHECK(shows("Stopping..."));
    out();
    n.update(at(Stage::Download, 11));
    CHECK(shows("Stopping..."));
    CHECK(n.did == "cancel ");                     // once
    SECTION("the job ends") {
        n.update(at(Stage::Failed));
        CHECK(on_updates());
    }
    SECTION("too late: the slot is being written") {
        n.update(at(Stage::Check));
        CHECK(shows("Do not turn it off"));
        n.update(at(Stage::Save, 5));
        out();
        CHECK(shows("Do not turn it off"));
        CHECK(n.did == "cancel ");
        n.update(at(Stage::Failed, 0, "short read from the card"));
        CHECK(shows("Not installed"));             // nobody asked for this end
    }
}

TEST_CASE("launcher download: a job that cannot be stopped offers no way to", "[launcher_home]")
{
    Load n;
    n.hooks.cancel = nullptr;
    n.open(at(Stage::Download, 10));
    CHECK_FALSE(shows("Press or touch: cancel"));
    n.click(true);
    n.click(false);
    powerBack();
    n.run(60);
    CHECK(shows("10 %"));
}

TEST_CASE("launcher download: the slot is written to the end", "[launcher_home]")
{
    const Stage stage = GENERATE(Stage::Check, Stage::Save);
    Load n;
    n.open(at(stage));
    n.click(true);
    n.click(false);
    powerBack();
    n.run(60);
    CHECK(n.did.empty());
    CHECK(shows("Do not turn it off"));
}

TEST_CASE("launcher download: failed, with a reason, and once more", "[launcher_home]")
{
    const bool byFinger = GENERATE(true, false);
    Load n;
    n.open(at(Stage::Download, 46));
    n.update(at(Stage::Failed, 46, "the connection was interrupted - try again"));
    CHECK(shows("Not installed"));
    CHECK(shows("the connection was interrupted - try again"));
    CHECK_FALSE(shows("46 %"));
    check_layout();
    SECTION("Try again") {
        n.click(byFinger, 80, 208);
        CHECK(n.did == "retry ");
        CHECK(shows("Connecting..."));
        n.click(byFinger);
        CHECK(n.did == "retry cancel ");
    }
    SECTION("Back") {
        if (!byFinger) n.turn(1);
        n.click(byFinger, 240, 208);
        CHECK(n.did.empty());
        CHECK(on_updates());
    }
    SECTION("the encoder has the two keys and nothing else") {
        for (int i = 0; i < 5; ++i) n.turn(1);
        n.click(false);
        CHECK(on_updates());
    }
    SECTION("a touch beside the keys is nothing") {
        n.click(true, 160, 60);
        CHECK(shows("Not installed"));
    }
    SECTION("the power button") {
        powerBack();
        n.run(60);
        CHECK(on_updates());
    }
    SECTION("the hook closes everything") {
        n.closeInHook = true;
        n.click(byFinger, 80, 208);
        CHECK_FALSE(launcher_page_is_open());
    }
    SECTION("the hook closes everything and opens it anew") {
        n.hooks.retry = [](void* u) {
            auto* l = static_cast<Load*>(u);
            launcher_pages_close();
            launcher_download_open(l->hooks, l->list[0], at(Stage::Download));
        };
        launcher_pages_close();                    // the hooks are the page's from its opening on
        n.open(at(Stage::Failed));
        n.click(byFinger, 80, 208);
        CHECK(shows("Connecting..."));
        CHECK(n.did.empty());
    }
}

TEST_CASE("launcher download: without a retry there is one key", "[launcher_home]")
{
    Load n;
    n.hooks.retry = nullptr;
    n.open(at(Stage::Failed, 0, "no SD card"));
    CHECK_FALSE(shows("Try again"));
    n.click(false);
    CHECK(on_updates());
}

TEST_CASE("launcher download: a press is of the stage it began in", "[launcher_home]")
{
    const bool byFinger = GENERATE(true, false);
    const Stage next = GENERATE(Stage::Save, Stage::Done, Stage::Failed);
    Load n;
    n.open(at(Stage::Download, 99));
    s_at = {80, 208};                              // where "Try again" comes to be
    (byFinger ? s_finger : s_knob) = true;
    n.run(60);
    n.update(at(next, 0, "x"));
    (byFinger ? s_finger : s_knob) = false;
    n.run(60);
    CHECK(n.did.empty());
    CHECK_FALSE(on_updates());
}

TEST_CASE("launcher download: what is held while the page opens cancels nothing; hooks may close it", "[launcher_home]")
{
    const bool byFinger = GENERATE(true, false);
    Load n;
    SECTION("held") {
        s_at = {160, 200};
        (byFinger ? s_finger : s_knob) = true;
        n.run(60);
        launcher_download_open(n.hooks, n.list[0], at(Stage::Download));
        n.run(60);
        (byFinger ? s_finger : s_knob) = false;
        n.run(60);
        CHECK(n.did.empty());
        n.click(byFinger);
        CHECK(n.did == "cancel ");
    }
    SECTION("held on the page under it") {
        LauncherUpdatesHooks h;
        LauncherUpdateInfo info;
        info.online = true;
        launcher_updates_open(h, info);
        n.run(60);
        s_at = {160, 60};
        (byFinger ? s_finger : s_knob) = true;
        n.run(60);
        launcher_download_open(n.hooks, n.list[0], at(Stage::Download));
        n.run(60);
        (byFinger ? s_finger : s_knob) = false;
        n.run(60);
        CHECK(n.did.empty());
        CHECK(shows("Press or touch: cancel"));
    }
    SECTION("closed in cancel()") {
        n.closeInHook = true;
        n.open(at(Stage::Download));
        n.click(byFinger);
        CHECK(n.did == "cancel ");
        CHECK_FALSE(launcher_page_is_open());
    }
    SECTION("the home goes while Done waits") {
        n.open(at(Stage::Done));
        launcher_home_close();
        n.run(3000);
    }
}

TEST_CASE("launcher download: goes on under a page that opened over it", "[launcher_home]")
{
    Load n;
    n.open(at(Stage::Download, 10));
    const auto cover = [&n] {
        launcher_setup_open(nullptr, 0);
        n.run(60);
        CHECK(settings());
    };
    const auto back = [&n] {
        powerBack();
        n.run(60);
    };
    SECTION("how far it is") {
        cover();
        n.update(at(Stage::Download, 46));
        CHECK(settings());
        back();
        CHECK(shows("46 %"));
        check_layout();
        n.click(false);
        CHECK(n.did == "cancel ");
        CHECK(shows("Stopping..."));
    }
    SECTION("done: said once it is seen") {
        cover();
        n.update(at(Stage::Done));
        n.run(2500);
        CHECK(settings());
        back();
        CHECK(shows("Installed"));
        n.run(2200);
        CHECK(on_updates());
    }
    SECTION("covered while it says so") {
        n.update(at(Stage::Done));
        cover();
        n.run(2500);
        CHECK(settings());
        back();
        CHECK(shows("Installed"));
    }
    SECTION("failed: its keys are back") {
        const bool before = GENERATE(true, false);
        if (before) n.update(at(Stage::Failed, 0, "no SD card"));
        cover();
        if (!before) n.update(at(Stage::Failed, 0, "no SD card"));
        back();
        CHECK(shows("no SD card"));
        n.click(false);
        CHECK(n.did == "retry ");
        CHECK(shows("Connecting..."));
    }
    SECTION("stopped, and it has ended: it is not there any more") {
        n.click(false);
        cover();
        n.update(at(Stage::Failed));
        CHECK(settings());
        back();
        CHECK(on_updates());
    }
    SECTION("opened again: there is one") {
        const bool covered = GENERATE(true, false);
        if (covered) cover();
        launcher_download_open(n.hooks, n.list[0], at(Stage::Failed));
        n.run(60);
        CHECK(shows("Not installed"));
        back();
        CHECK((covered ? settings() : on_updates()));
        if (covered) back();
        CHECK(on_updates());
    }
    SECTION("opened over it by its own hook") {
        const bool byFinger = GENERATE(true, false);
        n.hooks.cancel = [](void* u) {
            static_cast<Load*>(u)->say("cancel");
            launcher_setup_open(nullptr, 0);
        };
        launcher_pages_close();
        n.open(at(Stage::Download, 10));
        n.click(byFinger);
        CHECK(settings());
        back();
        CHECK(shows("Stopping..."));
        CHECK(n.did == "cancel ");
    }
    SECTION("all of it goes") {
        cover();
        launcher_home_close();
        n.run(2500);
        n.update(at(Stage::Done));
        CHECK_FALSE(launcher_page_is_open());
    }
}

TEST_CASE("launcher download: long names, a first version, the launcher's own end", "[launcher_home]")
{
    Load n;
    snprintf(n.list[0].name, sizeof n.list[0].name, "Granular Texture Workstation");
    snprintf(n.list[0].newVersion, sizeof n.list[0].newVersion, "10.12.3-rc1");
    n.list[0].version[0] = '\0';
    n.open(at(Stage::Save, 100));
    CHECK(shows("New on this CrossPad"));
    check_layout();
    n.update(at(Stage::Failed, 0, "install: the image does not match its manifest, and the card gave back fewer bytes than it said it had"));
    check_layout();
    n.update(at(Stage::Done, 0, "Restarting..."));
    CHECK(shows("Restarting..."));
}

TEST_CASE("launcher download: draws what changed, nothing at rest, and leaves nothing behind", "[launcher_home]")
{
    Load n;
    std::vector<lv_obj_t*> all;
    const auto count = [&all] {
        all.clear();
        walk(lv_screen_active(), all);
        return all.size();
    };
    const size_t before = count();
    n.open(at(Stage::Download, 46));
    n.run(500);
    lv_display_add_event_cb(lv_display_get_default(), mark_drawn, LV_EVENT_INVALIDATE_AREA, &n);
    const auto drawn = [&](const LauncherDownload& d) {
        s_drawn.assign(320 * 240, false);
        n.update(d);
        size_t px = 0;
        for (const bool one : s_drawn) px += one;
        return px;
    };
    CHECK(drawn(at(Stage::Download, 46)) == 0);
    n.run(3000);
    CHECK(drawn(at(Stage::Download, 46)) == 0);
    const size_t step = drawn(at(Stage::Download, 47));
    if (std::getenv("LAUNCHER_WEIGHT")) printf("STEP one percent of a download: %u px of 76800\n", static_cast<unsigned>(step));
    CHECK(step > 0);
    CHECK(step < 9000);
    lv_display_remove_event_cb_with_user_data(lv_display_get_default(), mark_drawn, &n);
    launcher_pages_close();
    n.run(60);
    CHECK(count() == before);
}
