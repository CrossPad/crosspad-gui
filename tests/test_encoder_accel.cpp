// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/encoder_accel.h"
#include "crosspad/settings/CrosspadSettings.hpp"
#include "gui_test_platform.h"

using crosspad::EncoderAccel;
using crosspad_gui::EncoderSpeedUp;

namespace {

/// @p windows read windows 33 ms apart (the indev's read period), @p detents
/// in each; the multiplier of the last one.
int turn(EncoderSpeedUp& s, uint32_t& now, int windows, int detents, uint32_t stepMs = 33) {
    int m = 1;
    for (int i = 0; i < windows; ++i) {
        now += stepMs;
        m = s.multiplier(now, detents);
    }
    return m;
}

} // namespace

TEST_CASE("encoder speed-up: a slow turn is one unit a detent", "[encoder_accel]") {
    EncoderSpeedUp s;
    uint32_t now = 1000;
    for (int i = 0; i < 40; ++i) {
        now += 400;                               // 2.5 detents a second
        CHECK(s.multiplier(now, 1) == 1);
    }
}

TEST_CASE("encoder speed-up: a faster turn steps x2, x4, x8", "[encoder_accel]") {
    EncoderSpeedUp s;
    uint32_t now = 1000;
    CHECK(turn(s, now, 30, 1, 125) == 2);         // 8/s
    CHECK(turn(s, now, 40, 1) == 4);              // ~30/s
    CHECK(turn(s, now, 40, 2) == 8);              // ~60/s
    CHECK(turn(s, now, 20, 20) == 8);             // never past the cap
}

TEST_CASE("encoder speed-up: a reversal or a pause is one unit again", "[encoder_accel]") {
    EncoderSpeedUp s;
    uint32_t now = 1000;
    REQUIRE(turn(s, now, 40, 2) == 8);
    now += 33;
    CHECK(s.multiplier(now, -2) == 1);            // the correction is exact
    CHECK(turn(s, now, 1, -1) <= 2);

    REQUIRE(turn(s, now, 40, -2) == 8);
    turn(s, now, 20, 0);                          // ~0.66 s of quiet
    now += 33;
    CHECK(s.multiplier(now, -1) == 1);
}

TEST_CASE("encoder speed-up: a hand at a boundary does not flicker", "[encoder_accel]") {
    EncoderSpeedUp s;
    uint32_t now = 1000;
    REQUIRE(turn(s, now, 30, 1) == 4);            // ~30/s
    for (int i = 0; i < 60; ++i) {                // ~15/s: under x4's rate, over 3/4 of it
        now += 33;
        CHECK(s.multiplier(now, i % 2) == (i % 2 ? 4 : 1));
    }
    CHECK(turn(s, now, 40, 1, 125) == 2);         // really slower: down a tier
}

namespace {

/// A slider and a control that steps its own way, in the encoder's group.
struct Screen {
    guitest::GuiFixture f;
    lv_obj_t* slider = nullptr;
    lv_obj_t* own = nullptr;
    uint32_t now = 1000;

    Screen() {
        slider = lv_slider_create(f.screen);
        own = lv_button_create(f.screen);
        lv_obj_add_flag(own, crosspad_gui::kOwnEncoderSteps);
        lv_group_add_obj(f.group, slider);
        lv_group_add_obj(f.group, own);
        crosspad_gui::encoder_accel_reset();
    }

    /// What a fast turn's last window reports with @p focused focused.
    int fast(lv_obj_t* focused, bool editing) {
        lv_group_focus_obj(focused);
        lv_group_set_editing(f.group, editing);
        int out = 0;
        for (int i = 0; i < 40; ++i) {
            now += 33;
            out = crosspad_gui::encoder_accel_steps(f.gui.encoder, now, 2);
        }
        return out;
    }
};

} // namespace

TEST_CASE("encoder speed-up: where the setting allows it", "[encoder_accel]") {
    Screen s;
    auto* cfg = crosspad::CrosspadSettings::getInstance();

    cfg->encoderAccel = EncoderAccel::Off;
    CHECK(s.fast(s.slider, true) == 2);
    CHECK(s.fast(s.slider, false) == 2);

    cfg->encoderAccel = EncoderAccel::Edit;
    CHECK(s.fast(s.slider, true) == 16);
    CHECK(s.fast(s.slider, false) == 2);          // the focus walk stays one object a detent

    cfg->encoderAccel = EncoderAccel::Everywhere;
    CHECK(s.fast(s.slider, true) == 16);
    CHECK(s.fast(s.slider, false) == 16);

    cfg->encoderAccel = EncoderAccel::Edit;
}

TEST_CASE("encoder speed-up: never on a control that steps its own way", "[encoder_accel]") {
    Screen s;
    auto* cfg = crosspad::CrosspadSettings::getInstance();

    cfg->encoderAccel = EncoderAccel::Everywhere;
    CHECK(s.fast(s.own, true) == 2);              // its own FINE / FAST, not doubled
    CHECK(s.fast(s.own, false) == 16);            // walking past it is the focus walk

    cfg->encoderAccel = EncoderAccel::Edit;
    CHECK(s.fast(s.own, true) == 2);
}
