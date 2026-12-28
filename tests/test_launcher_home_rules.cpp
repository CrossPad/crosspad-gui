// SPDX-License-Identifier: GPL-3.0-or-later
// The launcher home's rules without LVGL: the countdown and what ends it, a
// hit against a hold, what is held since power-up, which firmware is where.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "crosspad-gui/launcher/LauncherHome.hpp"

using namespace crosspad_gui;

namespace {

LauncherFw fw(const char* id, const char* name, bool ready = false, bool lastUsed = false) {
    LauncherFw f{};
    snprintf(f.id, sizeof f.id, "%s", id);
    snprintf(f.name, sizeof f.name, "%s", name);
    snprintf(f.version, sizeof f.version, "1.0.0");
    f.ready = ready;
    f.lastUsed = lastUsed;
    return f;
}

/// Studio ran last and DOOM is ready too; the rest are on the card.
std::vector<LauncherFw> firmwares(size_t n) {
    std::vector<LauncherFw> v;
    for (size_t i = 0; i < n; ++i) {
        char id[16], name[32];
        snprintf(id, sizeof id, "fw%u", static_cast<unsigned>(i));
        snprintf(name, sizeof name, "Firmware %02u", static_cast<unsigned>(n - i));   // the card's order is not the names'
        v.push_back(fw(id, name));
    }
    if (n > 0) v[0] = fw("full", "CrossPad Studio", true, true);
    if (n > 1) v[1] = fw("doom", "DOOM", true);
    return v;
}

struct Rig {
    std::vector<LauncherFw> list;
    LauncherModel model;
    LauncherRules r;
    uint32_t now = 0xFFFFF000u;   // the tick wraps within the countdown

    explicit Rig(size_t n, LauncherBegin b = {}, LauncherView view = LauncherView::Pads) : list(firmwares(n)) {
        use();
        r.begin(b, view, now);
        r.setModel(model, now);
    }
    void use() {
        model.fw = list.data();
        model.count = list.size();
    }
    LauncherAction after(uint32_t ms) { return r.tick(now += ms); }
    LauncherAction hit(uint8_t pad, uint32_t heldMs = 100) {
        const LauncherAction down = r.padDown(pad, now);
        if (down.act != LauncherAct::None) return down;
        return r.padUp(pad, now += heldMs);
    }
    std::string line() {
        char text[96];
        launcherTopLine(r, model, now, text, sizeof text);
        return text;
    }
};

LauncherBegin opened(LauncherOpened how) {
    LauncherBegin b;
    b.how = how;
    return b;
}

}  // namespace

TEST_CASE("launcher rules: ten seconds, then the last used firmware by itself, once", "[launcher_home]")
{
    Rig g(3);
    REQUIRE(g.r.counting());
    CHECK(g.r.secondsLeft(g.now) == 10);
    CHECK(g.after(1).act == LauncherAct::None);
    CHECK(g.r.secondsLeft(g.now) == 10);
    CHECK(g.after(9998).act == LauncherAct::None);
    CHECK(g.r.secondsLeft(g.now) == 1);
    const LauncherAction a = g.after(1);
    CHECK(a.act == LauncherAct::Start);
    CHECK(a.fw == 0);
    CHECK(a.byItself);
    CHECK(g.after(60000).act == LauncherAct::None);
}

TEST_CASE("launcher rules: no countdown without a firmware that ran, from a firmware, or after a failure", "[launcher_home]")
{
    CHECK_FALSE(Rig(0).r.counting());
    CHECK_FALSE(Rig(3, opened(LauncherOpened::FromFirmware)).r.counting());
    CHECK_FALSE(Rig(3, opened(LauncherOpened::DidNotStart)).r.counting());
    Rig none(3);
    none.list[0].lastUsed = false;
    none.r.begin({}, LauncherView::Pads, none.now);
    none.r.setModel(none.model, none.now);
    CHECK_FALSE(none.r.counting());
    CHECK(none.after(60000).act == LauncherAct::None);
}

TEST_CASE("launcher rules: the list that comes late starts the countdown, unless a person was first", "[launcher_home]")
{
    Rig g(0);
    g.after(3000);
    g.list = firmwares(2);
    g.use();
    SECTION("nobody there") {
        g.r.setModel(g.model, g.now);
        CHECK(g.r.secondsLeft(g.now) == 10);
    }
    SECTION("a turn came first") {
        g.r.otherInput();
        g.r.setModel(g.model, g.now);
        CHECK_FALSE(g.r.counting());
    }
}

TEST_CASE("launcher rules: a firmware's pad starts it at once, during the countdown too", "[launcher_home]")
{
    Rig g(3);
    g.after(2000);
    const LauncherAction a = g.hit(1);
    CHECK(a.act == LauncherAct::Start);
    CHECK(a.fw == 1);
    CHECK_FALSE(a.byItself);
    CHECK(g.after(60000).act == LauncherAct::None);
}

TEST_CASE("launcher rules: a firmware's pad held opens its options and starts nothing", "[launcher_home]")
{
    Rig g(3);
    CHECK(g.r.padDown(2, g.now).act == LauncherAct::None);
    CHECK(g.r.padPending());
    CHECK(g.after(kLauncherHoldMs - 1).act == LauncherAct::None);
    const LauncherAction a = g.after(1);
    CHECK(a.act == LauncherAct::Options);
    CHECK(a.fw == 2);
    CHECK(g.r.padUp(2, g.now + 50).act == LauncherAct::None);
    CHECK_FALSE(g.r.counting());
    // Let go before the tick that would have seen it: still a hold.
    CHECK(g.hit(2, kLauncherHoldMs).act == LauncherAct::Options);
}

TEST_CASE("launcher rules: every other input ends the countdown for good", "[launcher_home]")
{
    Rig g(3);
    g.after(1000);
    SECTION("an empty pad") { CHECK(g.hit(7).act == LauncherAct::None); }
    SECTION("the encoder turned") { g.r.otherInput(); }
    SECTION("a touch beside the tiles") {
        g.r.press(LauncherInput::Touch);
        g.r.release(LauncherInput::Touch);
    }
    SECTION("Store") { CHECK(g.hit(12).act == LauncherAct::Store); }
    SECTION("Updates") { CHECK(g.hit(13).act == LauncherAct::Updates); }
    SECTION("Wi-Fi") { CHECK(g.hit(14).act == LauncherAct::Wifi); }
    SECTION("Setup") { CHECK(g.hit(15).act == LauncherAct::Setup); }
    SECTION("a page over it") {
        g.r.setCovered(true);
        g.r.setCovered(false);
    }
    CHECK_FALSE(g.r.counting());
    CHECK(g.r.secondsLeft(g.now) == 0);
    CHECK(g.after(60000).act == LauncherAct::None);
    g.r.setModel(g.model, g.now);   // and new data does not bring it back
    CHECK_FALSE(g.r.counting());
}

TEST_CASE("launcher rules: on the shelf the encoder's press starts what it shows, countdown or not", "[launcher_home]")
{
    Rig g(3, {}, LauncherView::Shelf);
    g.r.press(LauncherInput::Encoder);
    CHECK_FALSE(g.r.counting());
    CHECK(g.r.clickCounts(LauncherInput::Encoder));
}

TEST_CASE("launcher rules: on the map the encoder's press that ends the countdown does nothing else", "[launcher_home]")
{
    Rig g(3);
    g.r.press(LauncherInput::Encoder);
    CHECK_FALSE(g.r.counting());
    CHECK_FALSE(g.r.clickCounts(LauncherInput::Encoder));
    CHECK(g.r.holdCounts(LauncherInput::Encoder));   // held on, it is options as ever
    g.r.release(LauncherInput::Encoder);
    g.r.press(LauncherInput::Encoder);
    CHECK(g.r.clickCounts(LauncherInput::Encoder));
}

TEST_CASE("launcher rules: a tap on a tile during the countdown is a tap on it", "[launcher_home]")
{
    Rig g(3);
    g.r.press(LauncherInput::Touch);
    CHECK(g.r.clickCounts(LauncherInput::Touch));
    CHECK_FALSE(g.r.counting());
}

TEST_CASE("launcher rules: what is held since power-up is no input until it is let go", "[launcher_home]")
{
    LauncherBegin b;
    b.padsHeld = 1u << 1 | 1u << 12;
    b.encoderHeld = b.touchHeld = true;
    Rig g(3, b);
    CHECK(g.r.padDown(1, g.now).act == LauncherAct::None);    // an event that came late
    CHECK(g.r.padDown(12, g.now).act == LauncherAct::None);
    for (const LauncherInput in : {LauncherInput::Encoder, LauncherInput::Touch}) {
        g.r.press(in);
        CHECK_FALSE(g.r.clickCounts(in));
        CHECK_FALSE(g.r.holdCounts(in));
        g.r.release(in);
    }
    g.after(2000);
    CHECK(g.r.padUp(1, g.now).act == LauncherAct::None);
    REQUIRE(g.r.counting());
    CHECK(g.r.secondsLeft(g.now) == 8);
    CHECK(g.hit(1).act == LauncherAct::Start);                // the next hit is one
    g.r.press(LauncherInput::Encoder);
    CHECK(g.r.clickCounts(LauncherInput::Encoder));
}

TEST_CASE("launcher rules: held to the end of the countdown changes nothing", "[launcher_home]")
{
    LauncherBegin b;
    b.padsHeld = 1u << 1;
    Rig g(3, b);
    CHECK(g.after(kLauncherCountdownMs).act == LauncherAct::Start);
}

TEST_CASE("launcher rules: 12 firmwares have the 12 pads, the 13th makes pad 12 the way to all", "[launcher_home]")
{
    Rig twelve(12);
    CHECK_FALSE(twelve.r.isAllPad(11));
    for (uint8_t p = 0; p < 12; ++p) CHECK(twelve.r.fwOnPad(p) >= 0);
    CHECK(twelve.hit(11).act == LauncherAct::Start);

    Rig more(13);
    CHECK(more.r.isAllPad(11));
    CHECK(more.r.fwOnPad(11) == -1);
    for (uint8_t p = 0; p < 11; ++p) CHECK(more.r.fwOnPad(p) >= 0);
    CHECK(more.r.padDown(11, more.now).act == LauncherAct::OpenList);
    CHECK_FALSE(more.r.counting());
}

TEST_CASE("launcher rules: the list opened once leaves the setting alone", "[launcher_home]")
{
    Rig g(13);
    g.r.openListOnce();
    CHECK(g.r.view() == LauncherView::List);
    CHECK(g.r.chosenView() == LauncherView::Pads);
    CHECK(g.r.listOnce());
    CHECK(g.r.closeListOnce());
    CHECK(g.r.view() == LauncherView::Pads);
    CHECK_FALSE(g.r.closeListOnce());

    Rig shelf(13, {}, LauncherView::Shelf);
    shelf.r.openListOnce();
    CHECK_FALSE(shelf.r.listOnce());   // it is the setting there
}

TEST_CASE("launcher rules: on the shelf pads 1-12 only end the countdown, 13-16 work", "[launcher_home]")
{
    Rig g(3, {}, LauncherView::Shelf);
    CHECK(g.hit(0).act == LauncherAct::None);
    CHECK_FALSE(g.r.counting());
    CHECK(g.hit(15).act == LauncherAct::Setup);
    CHECK(g.hit(12).act == LauncherAct::Store);
}

TEST_CASE("launcher rules: another view neither restarts nor ends the countdown", "[launcher_home]")
{
    Rig g(3);
    g.after(4000);
    SECTION("while it runs") {
        g.r.setView(LauncherView::Shelf);
        CHECK(g.r.secondsLeft(g.now) == 6);
        CHECK(g.after(5999).act == LauncherAct::None);
        CHECK(g.after(1).act == LauncherAct::Start);
    }
    SECTION("after it was ended") {
        g.r.otherInput();
        g.r.setView(LauncherView::Shelf);
        g.r.setView(LauncherView::Pads);
        CHECK_FALSE(g.r.counting());
        CHECK(g.after(60000).act == LauncherAct::None);
    }
    SECTION("a pad held over the change starts nothing") {
        g.r.padDown(1, g.now);
        g.r.setView(LauncherView::Shelf);
        CHECK(g.r.padUp(1, g.now + 50).act == LauncherAct::None);
    }
}

TEST_CASE("launcher rules: behind a page and while a firmware starts, no input is the home's", "[launcher_home]")
{
    Rig g(3);
    const bool page = GENERATE(true, false);
    page ? g.r.setCovered(true) : g.r.setStarting(true);
    CHECK_FALSE(g.r.idle());
    CHECK(g.hit(0).act == LauncherAct::None);
    CHECK(g.hit(12).act == LauncherAct::None);
    CHECK_FALSE(g.r.clickCounts(LauncherInput::Encoder));
    page ? g.r.setCovered(false) : g.r.setStarting(false);
    CHECK(g.hit(0).act == LauncherAct::Start);
}

TEST_CASE("launcher rules: new data keeps the countdown while its firmware is there", "[launcher_home]")
{
    Rig g(3);
    g.after(4000);
    SECTION("others came") {
        g.list = firmwares(20);
        g.use();
        g.r.setModel(g.model, g.now);
        CHECK(g.r.secondsLeft(g.now) == 6);
    }
    SECTION("it is gone") {
        g.list.erase(g.list.begin());
        g.use();
        g.r.setModel(g.model, g.now);
        CHECK_FALSE(g.r.counting());
    }
    SECTION("a held pad whose firmware changed starts nothing") {
        g.r.padDown(1, g.now);
        g.list.erase(g.list.begin() + 1);
        g.use();
        g.r.setModel(g.model, g.now);
        CHECK(g.r.padUp(1, g.now + 50).act == LauncherAct::None);
    }
}

TEST_CASE("launcher rules: the shelf's order is last used, ready, then by name", "[launcher_home]")
{
    std::vector<LauncherFw> v = {fw("z", "zulu"), fw("a", "Alpha"), fw("r", "Ready one", true), fw("m", "mike"),
                                 fw("l", "Last", true, true)};
    LauncherRules r;
    r.begin({}, LauncherView::Shelf, 0);
    r.setModel({v.data(), v.size()}, 0);
    std::string order;
    for (size_t i = 0; i < v.size(); ++i) order += v[static_cast<size_t>(r.fwOnShelf(i))].id;
    CHECK(order == "lramz");
    CHECK(r.fwOnShelf(5) == -1);
}

TEST_CASE("launcher rules: a firmware keeps its pad when others come and go", "[launcher_home]")
{
    std::vector<LauncherFw> v = firmwares(3);
    CHECK(launcherAssignPads(v.data(), v.size()));
    CHECK(v[0].pad == 1);
    CHECK(v[1].pad == 2);
    CHECK(v[2].pad == 3);
    CHECK_FALSE(launcherAssignPads(v.data(), v.size()));

    v.erase(v.begin() + 1);
    CHECK_FALSE(launcherAssignPads(v.data(), v.size()));   // a gap stays one
    CHECK(v[1].pad == 3);
    v.push_back(fw("new", "New"));
    CHECK(launcherAssignPads(v.data(), v.size()));
    CHECK(v[2].pad == 2);                                  // the newcomer has the gap

    v.push_back(fw("twice", "Twice"));
    v.back().pad = 1;                                      // a second claim loses
    launcherAssignPads(v.data(), v.size());
    CHECK(v[0].pad == 1);
    CHECK(v.back().pad == 4);
}

TEST_CASE("launcher rules: with more than 12 the twelfth pad is not given away, but kept", "[launcher_home]")
{
    std::vector<LauncherFw> v = firmwares(60);
    v[40].ready = true;
    launcherAssignPads(v.data(), v.size());
    std::set<int> pads;
    for (const LauncherFw& f : v) {
        if (f.pad) CHECK(pads.insert(f.pad).second);
    }
    CHECK(pads.size() == 11);
    CHECK(pads.count(12) == 0);
    CHECK(v[40].pad == 3);          // the ready ones first

    v = firmwares(12);
    launcherAssignPads(v.data(), v.size());
    REQUIRE(v[11].pad == 12);
    v.push_back(fw("more", "More"));
    launcherAssignPads(v.data(), v.size());
    CHECK(v[11].pad == 12);
    v.pop_back();
    CHECK_FALSE(launcherAssignPads(v.data(), v.size()));
}

TEST_CASE("launcher rules: more firmwares than it can hold are left out, not read past", "[launcher_home]")
{
    Rig g(kLauncherFwMax + 20);
    CHECK(g.r.count() == kLauncherFwMax);
    CHECK(g.r.fwOnShelf(kLauncherFwMax - 1) >= 0);
    CHECK(g.r.fwOnShelf(kLauncherFwMax) == -1);
}

TEST_CASE("launcher rules: the texts on updates", "[launcher_home]")
{
    std::vector<LauncherFw> v = firmwares(3);
    LauncherModel m{v.data(), v.size()};
    const auto text = [&m] { char t[96]; launcherUpdatesText(m, t, sizeof t); return std::string(t); };
    const auto brief = [&m] { char t[32]; launcherUpdatesShort(m, t, sizeof t); return std::string(t); };
    CHECK(text().empty());
    CHECK(brief().empty());
    m.updates = LauncherUpdates::Checking;
    CHECK(text() == "Updates: checking");
    CHECK(brief() == "checking");
    m.updates = LauncherUpdates::Done;
    CHECK(text() == "Updates: all up to date");
    CHECK(brief() == "none");
    m.updates = LauncherUpdates::NoWifi;
    CHECK(text() == "Updates: no Wi-Fi");
    CHECK(brief() == "no Wi-Fi");
    snprintf(v[0].newVersion, sizeof v[0].newVersion, "1.3.0");
    CHECK(text() == "Update ready: Studio 1.3.0");
    CHECK(brief() == "1 new");
    m.launcherNewVersion = "1.1.0";
    CHECK(text() == "Updates ready: 2");
    v[0].newVersion[0] = '\0';
    CHECK(text() == "Update ready: Launcher 1.1.0");
}

TEST_CASE("launcher rules: the map's line", "[launcher_home]")
{
    Rig g(3);
    CHECK(g.line() == "Studio starts in 10 s");
    g.model.updates = LauncherUpdates::Done;
    CHECK(g.line() == "Studio starts in 10 s");
    g.after(2000);
    CHECK(g.line() == "Updates: all up to date");   // the two take turns
    g.after(2000);
    CHECK(g.line() == "Studio starts in 6 s");
    g.r.otherInput();
    CHECK(g.line() == "Updates: all up to date");
    g.model.updates = LauncherUpdates::Off;
    CHECK(g.line() == "Launcher  -  hit a pad");
    Rig none(0);
    CHECK(none.line() == "No firmware yet  -  open Store");

    Rig longName(1);
    snprintf(longName.list[0].name, sizeof longName.list[0].name, "Granular Texture Station");
    CHECK(longName.line() == "Starts in 10 s: Granular Texture Station");
}

TEST_CASE("launcher rules: what is stored as the view", "[launcher_home]")
{
    CHECK(launcherViewFromStored(0) == LauncherView::Pads);
    CHECK(launcherViewFromStored(1) == LauncherView::Shelf);
    CHECK(launcherViewFromStored(2) == LauncherView::List);
    CHECK(launcherViewFromStored(3) == LauncherView::List);
    CHECK(launcherViewFromStored(255) == LauncherView::List);
    CHECK(kLauncherViewDefault == LauncherView::List);   // nothing stored
}
