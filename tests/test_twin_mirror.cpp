// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file test_twin_mirror.cpp
 * @brief What a computer that shows this CrossPad gets: the inputs and an
 *        app's own state (twin/twin_mirror.h, twin/app_feed.h).
 */
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "crosspad-gui/twin/app_feed.h"
#include "crosspad-gui/twin/twin_mirror.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;

namespace {

using Frame = std::vector<uint8_t>;
std::vector<Frame> s_sent;
void take(const uint8_t* f, size_t n) { s_sent.emplace_back(f, f + n); }

/// Pumps till nothing but clock frames is left; the frames of @p kind.
std::vector<Frame> frames(uint8_t kind)
{
    s_sent.clear();
    for (int i = 0; i < 100; ++i) twin_mirror_pump(take);
    std::vector<Frame> of;
    for (const Frame& f : s_sent) {
        REQUIRE(f.front() == 0xF0);
        REQUIRE(f.back() == 0xF7);
        for (size_t i = 1; i + 1 < f.size(); ++i) REQUIRE(f[i] < 0x80);
        if (f[3] == 0x09 && f[4] == kind) of.push_back(f);
    }
    return of;
}

/// The bytes of a feed's pieces, put together again.
std::string feedOf(const std::vector<Frame>& pieces)
{
    std::string all;
    for (size_t p = 0; p < pieces.size(); ++p) {
        const Frame& f = pieces[p];
        REQUIRE(f[9] == pieces.size() - 1 - p);   // still to come
        for (size_t i = 10; i + 1 < f.size();) {
            const uint8_t hi = f[i++];
            for (int k = 0; k < 7 && i + 1 < f.size(); ++k) all += (char)(f[i++] | (((hi >> k) & 1) << 7));
        }
    }
    return all;
}

} // namespace

TEST_CASE("before the platform is there nobody follows", "[twin]")
{
    REQUIRE_FALSE(twin_mirror_active());
}

TEST_CASE("the mirror sends nothing until a computer asks", "[twin]")
{
    guitest::GuiFixture f;
    twin_mirror_enable(false);
    twin_mirror_pad(3, 100);
    REQUIRE_FALSE(app_feed::wanted());
    REQUIRE_FALSE(app_feed::send("Reps", "x", 1));
    s_sent.clear();
    twin_mirror_pump(take);
    REQUIRE(s_sent.empty());
    REQUIRE(app_feed::hostPresent());
    twin_mirror_pump(nullptr);
    REQUIRE_FALSE(app_feed::hostPresent());
}

TEST_CASE("an app's state arrives whole, in order with the inputs", "[twin]")
{
    guitest::GuiFixture f;
    twin_mirror_pump(take);
    const uint32_t before = app_feed::session();
    twin_mirror_enable(true);
    REQUIRE(app_feed::wanted());
    REQUIRE(app_feed::session() == before + 1);
    twin_mirror_enable(true);   // a keepalive is no new computer
    REQUIRE(app_feed::session() == before + 1);

    for (size_t n : {size_t(0), size_t(1), size_t(235), size_t(236), size_t(1000), size_t(5000)}) {
        std::string data;
        for (size_t i = 0; i < n; ++i) data += (char)(i * 37);
        REQUIRE(app_feed::send("Reps", data.data(), data.size()));
        REQUIRE(feedOf(frames(9)) == std::string("Reps\0", 5) + data);
    }

    twin_mirror_pad(3, 100);
    const auto pad = frames(2);
    REQUIRE(pad.size() == 1);
    REQUIRE(pad[0][9] == 3);
    REQUIRE(pad[0][10] == 100);
    twin_mirror_enable(false);
    twin_mirror_pump(take);
}

TEST_CASE("a state too big for the queue is refused whole", "[twin]")
{
    guitest::GuiFixture f;
    twin_mirror_pump(take);
    twin_mirror_enable(true);
    const std::string big(6000, 'x');
    REQUIRE(app_feed::send("Reps", big.data(), big.size()));
    REQUIRE_FALSE(app_feed::send("Reps", big.data(), big.size()));
    REQUIRE(feedOf(frames(9)).size() == big.size() + 5);
    REQUIRE(app_feed::send("Reps", big.data(), big.size()));   // room again
    twin_mirror_enable(false);
    twin_mirror_pump(take);
}

TEST_CASE("asking the computer to show this CrossPad goes out once", "[twin]")
{
    guitest::GuiFixture f;
    app_feed::showOnComputer();
    s_sent.clear();
    twin_mirror_pump(take);
    twin_mirror_pump(take);
    REQUIRE(s_sent == std::vector<Frame>{{0xF0, 0x7D, 0x1F, 0x0B, 0x01, 0xF7}});
}
