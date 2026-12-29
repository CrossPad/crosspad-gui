// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher's Wi-Fi, password and Updates pages, by the encoder and by a finger.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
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

namespace {

int s_turn = 0;
bool s_knob = false, s_finger = false;
lv_point_t s_at = {0, 0};

LauncherNet net(const char* ssid, LauncherNetState state, bool open = false, const char* why = "") {
    LauncherNet n;
    snprintf(n.ssid, sizeof n.ssid, "%s", ssid);
    snprintf(n.why, sizeof n.why, "%s", why);
    n.state = state;
    n.open = open;
    return n;
}

struct Net : guitest::GuiFixture {
    guitest::FakeFwService svc;
    lv_indev_t* finger = nullptr;
    std::vector<LauncherFw> list = std::vector<LauncherFw>(2);
    LauncherModel model;
    std::vector<LauncherNet> nets = {net("Phone hotspot", LauncherNetState::New), net("Studio-Net", LauncherNetState::Connected),
                                     net("Rehearsal room", LauncherNetState::New), net("Cafe", LauncherNetState::New, true),
                                     net("Home", LauncherNetState::Saved)};
    LauncherWifi wifi;
    LauncherUpdateInfo info;
    std::string did;
    bool closeInHook = false, pageInHook = false;
    std::function<void()> onClosed, onView;

    Net() {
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
        snprintf(list[1].id, sizeof list[1].id, "reps");
        snprintf(list[1].name, sizeof list[1].name, "REPS");
        list[0].ready = list[0].lastUsed = true;
        model.fw = list.data();
        model.count = list.size();
        model.updates = LauncherUpdates::Done;
        LauncherHooks h;
        h.user = this;
        h.start = [](const LauncherFw&, bool, void*) { return true; };
        h.wifi = [](void* u) { static_cast<Net*>(u)->openWifi(); };
        h.setView = [](LauncherView, void* u) {
            if (auto& then = static_cast<Net*>(u)->onView) then();
        };
        LauncherBegin b;
        b.how = LauncherOpened::FromFirmware;
        launcher_home_open(screen, h, b, model);
        run(50);
    }
    ~Net() {
        launcher_home_close();
        run(20);
        lv_indev_delete(finger);
        setFwViewService(nullptr);
    }
    void say(const std::string& what) {
        did += what + " ";
        if (closeInHook) launcher_pages_close();
        if (pageInHook) launcher_setup_open(nullptr, 0);
    }
    LauncherWifiHooks hooks() {
        LauncherWifiHooks h;
        h.user = this;
        h.allow = [](bool on, void* u) { static_cast<Net*>(u)->say(on ? "on" : "off"); };
        h.scan = [](void* u) { static_cast<Net*>(u)->say("scan"); };
        h.join = [](const char* ssid, const char* password, void* u) {
            static_cast<Net*>(u)->say(std::string("join:") + ssid + ":" + (password ? password : "-"));
        };
        h.disconnect = [](const char* ssid, void* u) { static_cast<Net*>(u)->say(std::string("leave:") + ssid); };
        h.forget = [](const char* ssid, void* u) { static_cast<Net*>(u)->say(std::string("forget:") + ssid); };
        h.closed = [](void* u) {
            auto* n = static_cast<Net*>(u);
            n->did += "closed ";
            if (n->onClosed) n->onClosed();
        };
        return h;
    }
    void use() {
        wifi.on = true;
        wifi.nets = nets.data();
        wifi.count = nets.size();
    }
    void openWifi() {
        use();
        launcher_wifi_open(hooks(), wifi);
    }
    void update() {
        use();
        launcher_wifi_update(wifi);
        run(60);
    }
    void openUpdates() {
        LauncherUpdatesHooks h;
        h.user = this;
        h.update = [](const LauncherFw* fw, void* u) { static_cast<Net*>(u)->say(std::string("update:") + (fw ? fw->id : "launcher")); };
        h.check = [](void* u) { static_cast<Net*>(u)->say("check"); };
        h.automatic = [](bool on, void* u) { static_cast<Net*>(u)->say(on ? "auto" : "by-hand"); };
        h.beta = [](bool on, void* u) { static_cast<Net*>(u)->say(on ? "beta" : "stable"); };
        launcher_updates_open(h, info);
        run(60);
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) advance(10);
    }
    void step(int by) {                            // one by one, not a quick turn
        for (int i = 0; i < abs(by); ++i) {
            s_turn = by > 0 ? 1 : -1;
            run(200);
        }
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
    void row(int i) { tap(160, 36 + i * 46 + 20); }                    // of a list without headings
    void key(int r, int c) { tap(20 + c * 31, 69 + r * 30 + 12); }     // of ten to a row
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
/// On the page when one is open, else on the home.
bool shows(const std::string& text) {
    std::vector<lv_obj_t*> v;
    walk(launcher_page_is_open() ? lv_obj_get_child(lv_screen_active(), -1) : lv_screen_active(), v);
    for (lv_obj_t* o : v)
        if (lv_obj_check_type(o, &lv_label_class) && visible(o) && text == lv_label_get_text(o)) return true;
    return false;
}
size_t objects() {
    std::vector<lv_obj_t*> v;
    walk(lv_screen_active(), v);
    return v.size();
}
std::string focused(Net& n) {
    std::string text;
    std::vector<lv_obj_t*> v;
    if (lv_obj_t* f = lv_group_get_focused(lv_indev_get_group(n.gui.encoder))) walk(f, v);
    for (lv_obj_t* o : v)
        if (lv_obj_check_type(o, &lv_label_class) && visible(o) && lv_label_get_text(o)[0]) text += std::string(lv_label_get_text(o)) + "|";
    return text;
}
/// Is @p text anywhere in the bytes of LVGL's labels.
bool kept(const std::string& text) {
    std::vector<lv_obj_t*> v;
    walk(lv_screen_active(), v);
    for (lv_obj_t* o : v)
        if (lv_obj_check_type(o, &lv_label_class) && std::string(lv_label_get_text(o)).find(text) != std::string::npos) return true;
    return false;
}
int s_inv = 0;

}  // namespace

TEST_CASE("launcher Wi-Fi: every row says what it is, the connected one first", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    CHECK(focused(n) == "Wi-Fi|");
    CHECK(shows("Networks"));
    std::vector<std::string> rows;
    for (int i = 0; i < 6; ++i) {
        n.step(1);
        rows.push_back(focused(n));
    }
    CHECK(rows == std::vector<std::string>{"Studio-Net|connected|", "Phone hotspot|password|", "Rehearsal room|password|", "Cafe|open|",
                                           "Home|saved|", "Scan again|"});
    n.press();
    CHECK(n.did == "scan ");
    CHECK(focused(n) == "Scan again|looking for networks...|");
    n.press();
    CHECK(n.did == "scan ");                       // one at a time
    n.step(-1);
    n.press();
    CHECK(n.did == "scan join:Home:- ");
    n.nets[4].state = LauncherNetState::Connecting;
    n.nets[1].state = LauncherNetState::Saved;
    n.update();
    CHECK(focused(n) == "Home|connecting...|");    // it went to the top, and the encoder with it
    n.press();
    CHECK(n.did == "scan join:Home:- ");
    n.nets[4] = net("Home", LauncherNetState::Failed, false, "network not found");
    n.update();
    CHECK(focused(n) == "Home|network not found|");
    n.nets.clear();
    n.update();
    CHECK(shows("no network found"));
}

TEST_CASE("launcher Wi-Fi: the switch", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    n.press();
    CHECK(n.did == "off ");
    CHECK_FALSE(shows("Studio-Net"));
    n.step(1);
    CHECK(focused(n) == "Wi-Fi|");                 // all there is
    n.press();
    CHECK(n.did == "off on ");
    CHECK(shows("Studio-Net"));
    powerBack();
    n.run(50);
    CHECK(n.did == "off on closed ");
}

TEST_CASE("launcher Wi-Fi: the connected network's page", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    CHECK(shows("Studio-Net"));
    CHECK(focused(n) == "Disconnect|");
    SECTION("disconnect") {
        n.press();
        CHECK(n.did == "leave:Studio-Net ");
        CHECK(shows("Networks"));
    }
    SECTION("forget") {
        n.step(1);
        CHECK(focused(n) == "Forget password|");
        n.press();
        CHECK(n.did == "forget:Studio-Net ");
        CHECK(shows("Networks"));
    }
    SECTION("the network went by itself") {
        n.nets[1].state = LauncherNetState::Saved;
        n.update();
        CHECK(shows("Networks"));
    }
    SECTION("back") {
        n.step(-1);
        CHECK(shows("Press: back"));
        n.press();
        CHECK(shows("Networks"));
        CHECK(focused(n) == "Studio-Net|connected|");
        CHECK(n.did.empty());
    }
}

TEST_CASE("launcher password: typed with a finger, wrong, put right", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    n.tap(160, 36 + 46 + 18 + 2 * 46 + 20);        // Rehearsal room
    REQUIRE(shows("Rehearsal room"));
    CHECK(shows("8+ characters"));
    CHECK(shows("Press: type    Hold: delete"));
    for (int c : {4, 3, 8, 8}) n.key(1, c);        // t r o o
    n.key(0, 0);
    n.key(0, 9);
    CHECK(shows("troo10"));
    n.tap(240, 69 + 4 * 30 + 12);                  // Connect: too short
    CHECK(n.did.empty());
    CHECK(shows("8+ characters"));
    n.key(1, 0);
    n.tap(80, 69 + 4 * 30 + 12);                   // Space
    CHECK(shows("troo10q "));
    CHECK_FALSE(shows("8+ characters"));
    n.tap(240, 69 + 4 * 30 + 12);
    CHECK(n.did == "join:Rehearsal room:troo10q  ");
    CHECK(shows("Connecting..."));
    n.tap(240, 69 + 4 * 30 + 12);
    CHECK(n.did == "join:Rehearsal room:troo10q  ");
    n.nets[2].state = LauncherNetState::Connecting;
    n.update();
    CHECK(shows("Connecting..."));
    n.nets[2].state = LauncherNetState::WrongPassword;
    n.update();
    CHECK(shows("Wrong password"));
    CHECK(shows("troo10q "));                      // to be put right
    n.tap(300, 69 + 3 * 30 + 12);                  // Del
    CHECK(shows("troo10q"));
    CHECK(shows("8+ characters"));
    n.key(1, 1);
    n.tap(240, 69 + 4 * 30 + 12);
    CHECK(n.did.find("join:Rehearsal room:troo10qw ") != std::string::npos);
    n.nets[2].state = LauncherNetState::Connecting;
    n.update();
    n.nets[2].state = LauncherNetState::Connected;
    n.nets[1].state = LauncherNetState::Saved;
    n.update();
    CHECK(shows("Networks"));                      // back in the list, on it
    CHECK(focused(n) == "Rehearsal room|connected|");
    CHECK_FALSE(kept("troo10"));
}

TEST_CASE("launcher password: with the encoder alone, every sign there is", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    REQUIRE(shows("Phone hotspot"));
    std::set<char> typed;
    const char* const kSigns[] = {"1234567890qwertyuiopasdfghjkl", "zxcvbnm", "1234567890QWERTYUIOPASDFGHJKL", "ZXCVBNM",
                                  "!@#$%^&*()-_=+[]{}<>.,:;?/|~`", "\\\"'"};
    const auto type = [&](char want) {
        n.press();
        if (shows(std::string(1, want))) typed.insert(want);
        n.press(600);                              // a hold deletes, and types nothing
        CHECK_FALSE(shows(std::string(1, want)));
    };
    for (int set = 0; set < 3; ++set) {
        const std::string before = kSigns[2 * set], after = kSigns[2 * set + 1];
        INFO(set);
        for (char c : before) {
            type(c);
            n.step(1);
        }
        n.step(1);                                 // past the key with the next signs
        for (char c : after) {
            type(c);
            n.step(1);
        }
        n.step(1);                                 // past Del
        type(' ');
        n.step(-static_cast<int>(after.size()) - 2);
        n.press();                                 // the next signs
        n.step(-29);
    }
    CHECK(typed.size() == 95);                     // all of printable ASCII
    n.step(-1);
    CHECK(shows("Press: back"));
    n.press();
    CHECK(shows("Networks"));
    CHECK(n.did.empty());
}

TEST_CASE("launcher password: a quick turn goes by rows", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    const auto quick = [&n](int by) {
        s_turn = by;
        n.run(300);
    };
    quick(4);                                      // 1, 2, 3, then "q", then "a"
    n.press();
    CHECK(shows("a"));
    quick(20);
    n.press(700);
    n.press();                                     // Connect with nothing typed
    CHECK(n.did.empty());
    quick(-3);                                     // Connect, Space, Del, and "ABC", its row's first
    n.press();
    quick(-20);
    CHECK(shows("Press: back"));
    quick(3);
    n.press();
    CHECK(shows("Q"));
}

TEST_CASE("launcher password: 63 signs are the most, the end is what one sees", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    for (int i = 0; i < 70; ++i) n.key(0, i % 10);
    n.tap(240, 69 + 4 * 30 + 12);
    std::string want;
    for (int i = 0; i < 63; ++i) want += static_cast<char>('0' + (i + 1) % 10);
    CHECK(n.did == "join:Phone hotspot:" + want + " ");
    std::vector<lv_obj_t*> v;
    walk(lv_screen_active(), v);
    bool seen = false;
    for (lv_obj_t* o : v) {
        if (!lv_obj_check_type(o, &lv_label_class) || !visible(o)) continue;
        const std::string t = lv_label_get_text(o);
        if (t.size() < 8 || want.rfind(t) != want.size() - t.size()) continue;
        seen = true;
        lv_area_t a;
        lv_obj_get_coords(o, &a);
        CHECK(a.x2 < 316 - 100);                   // clear of "Connecting..."
    }
    CHECK(seen);
    s_at = {300, 69 + 3 * 30 + 12};                // a finger that stays on Del goes on
    s_finger = true;
    n.run(1500);
    s_finger = false;
    n.run(60);
    n.tap(240, 69 + 4 * 30 + 12);
    const std::string last = n.did.substr(n.did.rfind("join:"));
    CHECK(last.size() < strlen("join:Phone hotspot: ") + want.size() - 5);
    powerBack();
    n.run(50);
    CHECK_FALSE(kept("1234"));
}

TEST_CASE("launcher password: a press from before the page types nothing; hooks may close it", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    n.openWifi();
    n.run(60);
    n.step(1);
    SECTION("held over") {
        s_knob = true;
        n.run(60);
        launcher_wifi_update(n.wifi);
        launcher_pages_close();
        n.openWifi();
        n.run(60);
        s_knob = false;
        n.run(100);
        CHECK(shows("Networks"));
        CHECK(n.did == "closed ");
    }
    SECTION("closed from join") {
        n.press();
        n.closeInHook = true;
        for (int i = 0; i < 8; ++i) n.key(0, i);
        n.tap(240, 69 + 4 * 30 + 12);
        n.run(60);
        CHECK_FALSE(launcher_page_is_open());
        CHECK(n.did == "join:Phone hotspot:12345678 closed ");
    }
    SECTION("closed from the switch") {
        n.closeInHook = true;
        n.step(-1);
        n.press();
        CHECK_FALSE(launcher_page_is_open());
    }
    SECTION("the home goes with the password open") {
        n.press();
        n.key(0, 1);
        launcher_home_close();
        n.run(60);
        CHECK(n.did == "closed ");
    }
    SECTION("the screen under it is cleared") {
        n.press();
        n.key(0, 1);
        lv_obj_clean(n.screen);
        n.run(60);
        CHECK_FALSE(launcher_home_is_open());
    }
}

TEST_CASE("launcher updates: new versions first, then the check and its switches", "[launcher_home]")
{
    Net n;
    snprintf(n.list[0].newVersion, sizeof n.list[0].newVersion, "1.3.0");
    n.model.launcherNewVersion = "1.1.0";
    launcher_home_update(n.model);
    n.info.online = true;
    n.info.checked = "2 min ago";
    n.info.launcherVersion = "1.0.0";
    n.openUpdates();
    std::vector<std::string> rows = {focused(n)};
    for (int i = 0; i < 4; ++i) {
        n.step(1);
        rows.push_back(focused(n));
    }
    CHECK(rows == std::vector<std::string>{"CrossPad Studio|1.2.2 to 1.3.0|Update|", "Launcher|1.0.0 to 1.1.0|Update|",
                                           "Check now|2 new versions  -  2 min ago|", "Check automatically|", "Beta versions|"});
    n.press();
    n.step(-1);
    n.press();
    n.step(-1);
    n.press();
    n.step(-1);
    n.press();
    n.step(-1);
    n.press();
    CHECK(n.did == "beta by-hand check update:launcher update:full ");
    n.list[0].newVersion[0] = '\0';                // both were brought
    n.model.launcherNewVersion = nullptr;
    launcher_home_update(n.model);
    n.info.checked = "just now";
    launcher_updates_update(n.info);
    n.run(60);
    CHECK(shows("all up to date  -  just now"));
    n.model.updates = LauncherUpdates::Checking;
    launcher_home_update(n.model);
    n.run(60);
    CHECK(shows("checking..."));
}

TEST_CASE("launcher updates: a check that runs turns a ring, its end is said", "[launcher_home]")
{
    Net n;
    n.info.online = true;
    n.info.checked = "2 min ago";
    n.openUpdates();
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t*) { ++s_inv; }, LV_EVENT_INVALIDATE_AREA, &n);
    const auto drawn = [&n] {                      // in a second, once the page has settled
        n.run(500);
        s_inv = 0;
        n.run(1000);
        return s_inv;
    };
    const auto turns = [] {
        std::vector<lv_obj_t*> v;
        walk(lv_screen_active(), v);
        for (lv_obj_t* o : v)
            if (lv_obj_check_type(o, &lv_arc_class) && visible(o)) return true;
        return false;
    };
    CHECK_FALSE(turns());
    CHECK(drawn() == 0);
    n.model.updates = LauncherUpdates::Checking;
    launcher_home_update(n.model);
    n.run(60);
    CHECK(focused(n) == "Check now|checking...|");
    CHECK(turns());
    CHECK(drawn() > 10);
    n.press();
    CHECK(n.did.empty());                          // one at a time
    snprintf(n.list[0].newVersion, sizeof n.list[0].newVersion, "1.3.0");
    n.model.updates = LauncherUpdates::Done;
    launcher_home_update(n.model);
    n.info.checked = "just now";
    launcher_updates_update(n.info);
    CHECK(drawn() == 0);
    CHECK_FALSE(turns());
    CHECK(shows("1.2.2 to 1.3.0"));
    CHECK(focused(n) == "Check now|1 new version  -  just now|");
    n.info.note = "crosspad.app did not answer";
    launcher_updates_update(n.info);
    n.run(60);
    CHECK(focused(n) == "Check now|crosspad.app did not answer|");
    lv_display_remove_event_cb_with_user_data(lv_display_get_default(), nullptr, &n);
}

TEST_CASE("launcher updates: without Wi-Fi the first row leads there, and back", "[launcher_home]")
{
    Net n;
    n.info.online = false;
    n.info.checked = "2 days ago";
    n.openUpdates();
    CHECK(focused(n) == "Connect to Wi-Fi|needed to download|");
    CHECK(shows("checked 2 days ago"));
    n.press();
    CHECK(shows("Networks"));
    n.info.online = true;
    launcher_updates_update(n.info);               // while the Wi-Fi page is over it
    powerBack();
    n.run(60);
    CHECK_FALSE(shows("Connect to Wi-Fi"));
    CHECK(shows("Check now"));
}

TEST_CASE("launcher network pages: nothing is drawn at rest, nothing is left behind", "[launcher_home]")
{
    Net n;
    const size_t home = objects();
    lv_display_add_event_cb(lv_display_get_default(), [](lv_event_t*) { ++s_inv; }, LV_EVENT_INVALIDATE_AREA, &n);
    const auto rests = [&n] {
        n.run(1000);
        s_inv = 0;
        n.run(3000);
        return s_inv == 0;
    };
    n.openWifi();
    CHECK(rests());
    const size_t wifi = objects();
    n.tap(160, 36 + 46 + 18 + 46 + 20);            // Phone hotspot
    CHECK(shows("Press: type    Hold: delete"));
    n.key(1, 1);
    CHECK(rests());
    CHECK(objects() <= wifi + 6);                  // the keys are one
    powerBack();
    n.run(60);
    CHECK(objects() == wifi);
    powerBack();
    n.run(60);
    CHECK(objects() == home);
    n.openUpdates();
    CHECK(rests());
    lv_display_remove_event_cb_with_user_data(lv_display_get_default(), nullptr, &n);
}

TEST_CASE("launcher network pages: what each of them weighs", "[launcher_home]")
{
    Net n;
    const auto used = [] {
        lv_mem_monitor_t m;
        lv_mem_monitor(&m);
        return static_cast<uint32_t>(m.total_size - m.free_size);
    };
    const uint32_t bytes = used();
    const size_t home = objects();
    const auto weigh = [&](const char* what) {
        n.run(300);
        if (std::getenv("LAUNCHER_WEIGHT"))
            printf("WEIGHT %s: %u objects, %u B of LVGL's heap (64-bit) over the home's\n", what, static_cast<unsigned>(objects() - home), used() - bytes);
        CHECK(objects() - home <= 65);
    };
    n.nets = {};
    for (int i = 0; i < 4; ++i) n.nets.push_back(net(("Net " + std::to_string(i)).c_str(), i ? LauncherNetState::New : LauncherNetState::Connected));
    n.openWifi();
    weigh("Wi-Fi, 4 networks");
    for (int i = 4; i < 40; ++i) n.nets.push_back(net(("Net " + std::to_string(i)).c_str(), LauncherNetState::New));
    n.update();
    weigh("Wi-Fi, 40 networks");
    n.tap(160, 36 + 46 + 18 + 46 + 20);
    REQUIRE(shows("Press: type    Hold: delete"));
    weigh("a password over it");
    powerBack();
    n.tap(160, 36 + 46 + 18 + 20);
    REQUIRE(shows("Disconnect"));
    weigh("the connected network over it");
    launcher_pages_close();
    n.run(60);
    CHECK(objects() == home);
    n.openUpdates();
    weigh("Updates");
    LauncherDownload d;
    launcher_download_open({}, n.list[0], d);
    weigh("a download over it");
}

namespace {
/// "Rehearsal room" chosen in the list, its password typed and tried: a finger's work.
void tryPassword(Net& n) {
    n.tap(160, 36 + 46 + 18 + 2 * 46 + 20);
    REQUIRE(shows("Press: type    Hold: delete"));
    for (int i = 0; i < 8; ++i) n.key(0, i);
    n.tap(240, 69 + 4 * 30 + 12);
}
}  // namespace

TEST_CASE("launcher password: join() may close the page and read on", "[launcher_home]")
{
    Net n;
    n.use();
    LauncherWifiHooks h = n.hooks();
    h.join = [](const char* ssid, const char* password, void* u) {
        launcher_pages_close();
        static_cast<Net*>(u)->did = std::string(ssid) + ":" + password;
    };
    launcher_wifi_open(h, n.wifi);
    n.run(60);
    tryPassword(n);
    CHECK(n.did == "Rehearsal room:12345678");
}

TEST_CASE("launcher Wi-Fi: back from a page, the network one came from is chosen wherever it is now", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    tryPassword(n);
    n.nets[1].state = LauncherNetState::Saved;
    n.nets[2].state = LauncherNetState::Connecting;            // now the first
    n.update();
    SECTION("by the power button") { powerBack(); }
    SECTION("as it is connected") {
        n.nets[2].state = LauncherNetState::Connected;
        n.update();
    }
    SECTION("as it has gone from the list") {
        n.nets.erase(n.nets.begin() + 2);
        n.update();
        CHECK(shows("Network not found"));
        powerBack();
        n.run(60);
        CHECK(focused(n) == "Cafe|open|");                     // in its place
        return;
    }
    n.run(60);
    CHECK(focused(n).rfind("Rehearsal room|connect", 0) == 0);
}

TEST_CASE("launcher Wi-Fi: one that failed asks for its password unless there is one", "[launcher_home]")
{
    const bool kept = GENERATE(true, false);
    Net n;
    n.nets = {net("Phone hotspot", LauncherNetState::Failed, false, "no answer")};
    n.nets[0].kept = kept;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    CHECK(shows("Press: type    Hold: delete") == !kept);
    CHECK(n.did == (kept ? "join:Phone hotspot:- " : ""));
}

TEST_CASE("launcher password: the encoder stays in the corner", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    n.step(2);
    n.press();
    n.step(-1);
    CHECK(shows("Press: back"));
    n.step(-3);
    CHECK(shows("Press: back"));
    n.step(1);
    CHECK(shows("Press: type    Hold: delete"));
}

TEST_CASE("launcher pages: one held through the change of a page clicks nothing", "[launcher_home]")
{
    const bool byFinger = GENERATE(true, false);
    Net n;
    n.openWifi();
    n.run(60);
    tryPassword(n);
    s_at = {160, 190};
    (byFinger ? s_finger : s_knob) = true;
    n.run(60);
    n.did.clear();
    n.nets[2].state = LauncherNetState::Connected;             // the password's page goes
    n.nets[1].state = LauncherNetState::Saved;
    n.update();
    (byFinger ? s_finger : s_knob) = false;
    n.run(60);
    CHECK(n.did.empty());
    CHECK(shows("Networks"));
}

TEST_CASE("launcher Wi-Fi: closed() may close a page, all of them or the home", "[launcher_home]")
{
    const int what = GENERATE(0, 1, 2);
    const int way = GENERATE(0, 1, 2, 3, 4, 5, 6, 7);
    CAPTURE(what, way);
    Net n;
    n.info.online = true;
    n.onClosed = [what] { what == 0 ? launcher_page_close() : what == 1 ? launcher_pages_close() : launcher_home_close(); };
    if (way != 2) launcher_setup_open(nullptr, 0);
    n.openUpdates();
    n.openWifi();
    n.run(60);
    switch (way) {
        case 0: powerBack(); break;
        case 1: n.tap(12, 12); break;                          // the corner
        case 2: launcher_page_close(); break;
        case 3: launcher_pages_close(); break;
        case 4: launcher_home_close(); break;
        case 5: lv_obj_clean(n.screen); break;
        case 6: launcher_failed_open("reps", LauncherCause::Hung); break;
        case 7:                                                // the connected network's page over it
            n.step(1);
            n.press();
            launcher_home_close();
            break;
    }
    n.run(100);
    CHECK(n.did == "closed ");
    const bool homeWent = what == 2 || way == 4 || way == 5 || way == 7;
    CHECK(launcher_home_is_open() == !homeWent);
    if (homeWent || what == 1 || way == 3) CHECK_FALSE(launcher_page_is_open());
    if (what == 0 && way < 2) CHECK(shows("Home screen"));
}

TEST_CASE("launcher home: setView() may close it", "[launcher_home]")
{
    const bool byRow = GENERATE(true, false);
    Net n;
    n.onView = [] { launcher_home_close(); };
    if (byRow) {
        launcher_setup_open(nullptr, 0);
        n.run(60);
        n.press();
    } else {
        launcher_home_set_view(LauncherView::Pads);
    }
    n.run(60);
    CHECK_FALSE(launcher_home_is_open());
    CHECK_FALSE(launcher_page_is_open());
}

TEST_CASE("launcher password: one that something opened over is there again, with what was typed", "[launcher_home]")
{
    Net n;
    n.info.online = true;
    n.nets[1].state = LauncherNetState::Saved;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    const int over = GENERATE(0, 1, 2);
    CAPTURE(over);
    const auto cover = [&] {
        if (over == 0) n.openUpdates();
        else if (over == 1) launcher_setup_open(nullptr, 0);
        else launcher_download_open({}, n.list[0], {});
        n.run(60);
        CHECK_FALSE(shows("Phone hotspot"));
    };
    const auto back = [&] {
        if (over == 2) launcher_page_close();                  // a download without a cancel
        else powerBack();
        n.run(60);
    };
    SECTION("the text") {
        for (int i = 0; i < 3; ++i) n.key(0, i);
        cover();
        CHECK_FALSE(kept("123"));
        for (int i = 0; i < 4; ++i) n.step(1);                 // nothing of the keyboard is left to go to
        back();
        CHECK(shows("Phone hotspot"));
        CHECK(shows("123"));
        for (int i = 3; i < 8; ++i) n.key(0, i);
        n.tap(240, 69 + 4 * 30 + 12);
        CHECK(n.did == "join:Phone hotspot:12345678 ");
    }
    SECTION("the answer, meanwhile") {
        for (int i = 0; i < 8; ++i) n.key(0, i);
        n.tap(240, 69 + 4 * 30 + 12);
        CHECK(shows("Connecting..."));
        cover();
        SECTION("wrong") {
            n.nets[0].state = LauncherNetState::WrongPassword;
            n.update();
            back();
            CHECK(shows("Wrong password"));
            CHECK(shows("12345678"));
        }
        SECTION("connected: there is nothing left to ask for") {
            n.nets[0].state = LauncherNetState::Connected;
            n.update();
            CHECK_FALSE(shows("Phone hotspot"));               // what is over it stays
            back();
            CHECK(shows("Networks"));
            CHECK_FALSE(shows("12345678"));
        }
    }
    SECTION("opened over it by join()") {
        n.pageInHook = true;
        for (int i = 0; i < 8; ++i) n.key(0, i);
        n.tap(240, 69 + 4 * 30 + 12);
        CHECK(shows("Home screen"));
        powerBack();
        n.run(60);
        CHECK(shows("Connecting..."));
        CHECK(n.did == "join:Phone hotspot:12345678 ");
    }
    SECTION("all of it goes") {
        n.key(0, 0);
        cover();
        launcher_home_close();
        n.run(60);
        CHECK(n.did == "closed ");
    }
}

TEST_CASE("launcher Wi-Fi: a network's page that lost its network under another is gone", "[launcher_home]")
{
    Net n;
    n.openWifi();
    n.run(60);
    n.step(1);
    n.press();
    REQUIRE(shows("Disconnect"));
    n.openUpdates();
    n.nets[1].state = LauncherNetState::Saved;
    n.update();
    CHECK(shows("Check now"));
    powerBack();
    n.run(60);
    CHECK(shows("Networks"));
}

TEST_CASE("launcher pages: the same one twice, both are told", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    n.openUpdates();
    n.openWifi();
    n.openUpdates();
    n.openWifi();
    n.nets[0] = net("Barn", LauncherNetState::New);
    n.update();
    n.info.online = true;
    n.info.note = "no answer from the store";
    launcher_updates_update(n.info);
    for (int i = 0; i < 2; ++i) {
        CHECK(shows("Barn"));
        powerBack();
        n.run(60);
        CHECK(shows("no answer from the store"));
        CHECK_FALSE(shows("Connect to Wi-Fi"));
        powerBack();
        n.run(60);
    }
}

TEST_CASE("launcher pages: a page more than there is room for takes the oldest that may go", "[launcher_home]")
{
    Net n;
    n.nets[1].state = LauncherNetState::Saved;
    SECTION("a list") {
        for (int i = 0; i < 3; ++i) n.openUpdates();
        n.openWifi();
        n.run(60);
        n.step(1);
        n.press();
        n.key(0, 0);
        n.openUpdates();                                       // the sixth
        CHECK(shows("Check now"));
        CHECK(n.did.empty());
        powerBack();
        n.run(60);
        CHECK(shows("1"));
        for (int i = 0; i < 4; ++i) {
            CHECK(launcher_page_is_open());
            powerBack();
            n.run(60);
        }
        CHECK_FALSE(launcher_page_is_open());
        CHECK(n.did == "closed ");
    }
    SECTION("none may: all go") {
        for (int i = 0; i < 6; ++i) n.openWifi();
        n.run(60);
        CHECK(n.did == "closed closed closed closed closed ");
        CHECK(shows("Networks"));
        powerBack();
        n.run(60);
        CHECK_FALSE(launcher_page_is_open());
    }
    SECTION("none may, and closed() closes what comes") {
        for (int i = 0; i < 5; ++i) n.openWifi();
        n.onClosed = [] { launcher_home_close(); };
        n.openWifi();
        n.run(60);
        CHECK_FALSE(launcher_home_is_open());
    }
}
