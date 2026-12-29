// SPDX-License-Identifier: GPL-3.0-or-later
// The list without LVGL: its order, its letters, what is quick.
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <string>
#include <vector>

#include "crosspad-gui/launcher/LauncherList.hpp"

using namespace crosspad_gui;

namespace {

LauncherFw fw(const char* id, const char* name) {
    LauncherFw f{};
    snprintf(f.id, sizeof f.id, "%s", id);
    snprintf(f.name, sizeof f.name, "%s", name);
    return f;
}

std::string plain(const char* name, size_t n = 32) {
    std::vector<char> out(n);
    launcherShownText(name, out.data(), n, nullptr);
    return out.data();
}

struct Of {
    std::vector<LauncherFw> fws;
    LauncherList list;
    explicit Of(std::vector<LauncherFw> v, int last = -1) : fws(std::move(v)) {
        LauncherModel m;
        m.fw = fws.data();
        m.count = fws.size();
        list.set(m, last);
    }
    bool sameName(size_t row) const { return list.sameName(fws.data(), row); }
    char letterAt(size_t row) const { return list.letterAt(fws.data(), row); }
    int jump(int row, int dir) const { return list.jump(fws.data(), row, dir); }
    std::string ids() const {
        std::string all;
        for (size_t i = 0; i < list.rows(); ++i) all += std::string(fws[list.fwAt(i)].id) + " ";
        return all;
    }
};

std::vector<LauncherFw> many(size_t n) {
    std::vector<LauncherFw> v;
    for (size_t i = 0; i < n; ++i) {
        char id[16], name[32];
        snprintf(id, sizeof id, "k%u", static_cast<unsigned>(i));
        snprintf(name, sizeof name, "%c%u", static_cast<char>('A' + i % 26), static_cast<unsigned>(100 + i));
        v.push_back(fw(id, name));
    }
    return v;
}

}  // namespace

TEST_CASE("launcher list: names in the letters the fonts have", "[launcher_home]")
{
    CHECK(plain("\xC5\x81\xC3\xB3" "d\xC5\xBA") == "Lodz");
    CHECK(plain("\xC3\x89" "clair \xC3\x9F") == "Eclair s");
    CHECK(plain("Z\xC5\xBC\xC5\xBE\xC4\x99") == "Zzze");
    CHECK(plain("E\xCC\x81" "a") == "Ea");
    CHECK(plain("Rock\xE2\x80\x99n") == "Rock'n");
    CHECK(plain("abc", 3) == "ab");
    CHECK(plain("5 \xE2\x82\xAC\xE2\x80\xA6") == "5 *.");
    char out[32];
    CHECK_FALSE(launcherShownText("\xE6\x9D\xB1", out, sizeof out, nullptr));
    CHECK_FALSE(launcherShownText("cut \xE6\x9D", out, sizeof out, nullptr));   // a name cut inside a letter
    CHECK_FALSE(launcherShownText("\xFF\x80x", out, sizeof out, nullptr));
    launcherShownName(fw("tokyo", "\xE6\x9D\xB1\xE4\xBA\xAC"), out, sizeof out, nullptr);
    CHECK(std::string(out) == "tokyo");
    launcherShownName(fw("kit", ""), out, sizeof out, nullptr);
    CHECK(std::string(out) == "kit");
    const auto all = [](uint32_t u) { return u < 0x180; };
    CHECK(launcherShownText("\xC5\x81\xC3\xB3" "d\xC5\xBA", out, sizeof out, all));
    CHECK(std::string(out) == "\xC5\x81\xC3\xB3" "d\xC5\xBA");
    CHECK(launcherShownText("\xC5\x81\xC3\xB3" "d\xC5\xBA", out, 5, all));
    CHECK(std::string(out) == "\xC5\x81\xC3\xB3");      // never half a letter
    CHECK(launcherLetter("\xC5\x81" "x") == 'L');
    CHECK(launcherLetter("  zither") == 'Z');
    CHECK(launcherLetter("808") == '#');
    CHECK(launcherLetter("") == '#');
}

TEST_CASE("launcher list: the order of a short and of a long list", "[launcher_home]")
{
    auto v = many(8);
    v[5].recent = 2;
    v[7].recent = 3;
    CHECK(Of(v, 6).ids() == "k6 k5 k7 k0 k1 k2 k3 k4 ");
    CHECK(Of(v).ids() == "k5 k7 k0 k1 k2 k3 k4 k6 ");
    v.push_back(fw("last", "A0"));
    v[8].recent = 1;
    const Of nine(v, 6);                           // the countdown's comes first whatever else is said
    CHECK(nine.ids() == "k6 last k5 last k0 k1 k2 k3 k4 k5 k6 k7 ");
    CHECK(nine.list.recent() == 3);
    char text[24];
    nine.list.position(1, text, sizeof text);
    CHECK(std::string(text) == "9 apps");
    nine.list.position(3, text, sizeof text);
    CHECK(std::string(text) == "1 / 9");
    CHECK(Of({}).list.rows() == 0);
    CHECK(Of(many(9)).list.rows() == 9);           // none is known to be recent
    CHECK(Of(many(200), 0).list.rows() == kLauncherFwMax + 1);
}

TEST_CASE("launcher list: two of one name keep their places", "[launcher_home]")
{
    CHECK(Of({fw("b", "Same"), fw("a", "same"), fw("c", "Other")}).ids() == "c a b ");
    CHECK(Of({fw("a", "same"), fw("c", "Other"), fw("b", "Same")}).ids() == "c a b ");
    CHECK(Of({fw("a", "same"), fw("c", "Other"), fw("b", "Same")}).sameName(1));
    CHECK_FALSE(Of({fw("a", "same"), fw("c", "Other")}).sameName(0));
}

TEST_CASE("launcher list: from first letter to first letter", "[launcher_home]")
{
    auto v = many(52);                             // two of each
    v[0].recent = 1;
    const Of o(v, 0);
    CHECK(o.letterAt(0) == 0);
    CHECK(o.letterAt(1) == 'A');
    CHECK(o.jump(0, 1) == 1);
    CHECK(o.jump(1, 1) == 3);
    CHECK(o.jump(4, -1) == 3);                // to its own letter's first, then to the one before
    CHECK(o.jump(3, -1) == 1);
    CHECK(o.jump(1, -1) == -1);
    CHECK(o.jump(51, 1) == -1);
    CHECK(o.jump(52, 1) == -1);
    CHECK(Of(many(8)).jump(0, 1) == -1);
}

TEST_CASE("launcher list: three steps make a quick turn, a pause or a turn back ends it", "[launcher_home]")
{
    LauncherTurn t;
    uint32_t now = 0xFFFFFFF0u;                    // the clock wraps
    CHECK_FALSE(t.step(1, now));
    CHECK_FALSE(t.step(1, now += 60));
    CHECK(t.step(1, now += 60));
    CHECK(t.step(1, now += 130));                  // it goes on a little slower
    CHECK_FALSE(t.step(1, now += 200));
    CHECK_FALSE(t.step(-1, now += 10));
    CHECK_FALSE(t.step(-1, now += 10));
    CHECK(t.step(-1, now += 10));
    t.reset();
    CHECK_FALSE(t.step(-1, now += 10));
    LauncherTurn slow;
    for (int i = 0; i < 20; ++i) CHECK_FALSE(slow.step(1, now += 100));   // ten a second: row by row
}

TEST_CASE("launcher list: how far a throw goes", "[launcher_home]")
{
    CHECK(launcherSwipeLetters(-40, 100) == 0);    // 400 px/s scrolls
    CHECK(launcherSwipeLetters(-80, 100) == 1);
    CHECK(launcherSwipeLetters(140, 100) == 3);
    CHECK(launcherSwipeLetters(-20, 5) == 0);      // a slip as it lifted
    CHECK(launcherSwipeLetters(-200, 20) == 6);
    CHECK(launcherSwipeLetters(-200, 0) == 0);
}
