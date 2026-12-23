// SPDX-License-Identifier: GPL-3.0-or-later
/**
 * @file test_remote_input.cpp
 * @brief The computer that shows this CrossPad operates it (twin/remote_input.h):
 *        what reaches LVGL and the pads, and what may not.
 */
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/twin/remote_input.h"
#include "crosspad-gui/twin/twin_mirror.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;
namespace live = crosspad::live;
using live::InputKind;
using live::InputRefusal;
using crosspad::control::PadInput;

namespace {

bool s_guarded = false;
std::string s_pads, s_power;
std::vector<uint8_t> s_told;
bool s_finger = false;               // the panel under the hand
lv_point_t s_fingerAt = {0, 0};
int s_clicks = 0, s_pressed = 0, s_lost = 0, s_long = 0;

void send(InputKind kind, int a = 0, int b = 0, int c = 0)
{
    uint8_t f[live::kInputFrame];
    live::inputFrame(f, {kind, (uint8_t)a, (uint16_t)b, (uint16_t)c});
    remote_input::receive(f, sizeof f);
}
void tell(const uint8_t* f, size_t n)
{
    live::Input in;
    REQUIRE(live::parseInput(f, n, in));
    REQUIRE(in.kind == InputKind::Refused);
    s_told.push_back(in.a);
}

/// A screen with one big button, a panel and an encoder; a computer follows.
struct Rig {
    guitest::GuiFixture f;
    lv_indev_t* panel;
    lv_indev_t* knob;
    lv_obj_t* button;

    Rig()
    {
        s_guarded = false; s_finger = false;
        s_pads.clear(); s_power.clear(); s_told.clear();
        s_clicks = s_pressed = s_lost = s_long = 0;
        crosspad::CrosspadSettings::getInstance()->computerControl = true;
        panel = lv_indev_create();
        lv_indev_set_type(panel, LV_INDEV_TYPE_POINTER);
        lv_indev_set_mode(panel, LV_INDEV_MODE_EVENT);
        lv_indev_set_read_cb(panel, [](lv_indev_t*, lv_indev_data_t* d) {
            d->state = s_finger ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
            d->point = s_fingerAt;
        });
        knob = lv_indev_create();
        lv_indev_set_type(knob, LV_INDEV_TYPE_ENCODER);
        lv_indev_set_read_cb(knob, [](lv_indev_t*, lv_indev_data_t* d) { d->state = LV_INDEV_STATE_RELEASED; });
        lv_indev_set_group(knob, f.group);
        remote_input::attach(panel);
        remote_input::attach(knob);
        remote_input::Source source;
        source.onDeviceOnly = [] { return s_guarded; };
        source.pad = [](PadInput k, uint8_t pad, uint8_t v) {
            s_pads += (k == PadInput::Press ? "+" : k == PadInput::Release ? "-" : "~") + std::to_string(pad) +
                      (k == PadInput::Release ? "" : ":" + std::to_string(v)) + " ";
        };
        source.power = [](bool hold) { s_power += hold ? "hold " : "click "; };
        remote_input::start(source);
        button = lv_button_create(f.screen);
        lv_obj_set_pos(button, 20, 20);
        lv_obj_set_size(button, 100, 60);
        lv_group_add_obj(f.group, button);
        lv_obj_add_event_cb(button, [](lv_event_t* e) {
            switch (lv_event_get_code(e)) {
                case LV_EVENT_CLICKED:      ++s_clicks; break;
                case LV_EVENT_PRESSED:      ++s_pressed; break;
                case LV_EVENT_PRESS_LOST:   ++s_lost; break;
                case LV_EVENT_LONG_PRESSED: ++s_long; break;
                default: break;
            }
        }, LV_EVENT_ALL, nullptr);
        lv_obj_update_layout(f.screen);
        twin_mirror_pump([](const uint8_t*, size_t) {});
        twin_mirror_enable(true);
        run(300);
    }
    ~Rig()
    {
        twin_mirror_enable(false);
        run(300);
        lv_indev_delete(panel);
        lv_indev_delete(knob);
    }
    void run(int ms) { for (int t = 0; t < ms; t += 10) f.advance(10); }
};

} // namespace

TEST_CASE("a click from the computer is a click", "[remote]")
{
    Rig r;
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pointer, 0, 40, 40);      // both before the next look
    r.run(20);
    CHECK(s_clicks == 1);
    send(InputKind::Pointer, 1, 200, 200);
    send(InputKind::Pointer, 0, 200, 200);
    r.run(20);
    CHECK(s_clicks == 1);
}

TEST_CASE("held still it becomes a long press, as long as the computer is there", "[remote]")
{
    Rig r;
    send(InputKind::Pointer, 1, 40, 40);
    for (int i = 0; i < 6; ++i) { r.run(100); send(InputKind::Alive); }
    CHECK(s_long == 1);
    CHECK(s_lost == 0);
}

TEST_CASE("a computer that falls silent holds nothing", "[remote]")
{
    Rig r;
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pad, 3, 100);
    send(InputKind::Pad, 4, 90);
    send(InputKind::Pad, 4, 0);
    r.run(400);
    CHECK(s_pads == "+3:100 +4:90 -4 ");
    r.run(200);
    CHECK(s_pads == "+3:100 +4:90 -4 -3 ");
    CHECK(s_lost == 1);
    CHECK(s_clicks == 0);
    send(InputKind::Pad, 3, 0);               // late: it was let go
    send(InputKind::Pointer, 2, 41, 41);
    send(InputKind::Pointer, 0, 41, 41);
    r.run(20);
    CHECK(s_pads == "+3:100 +4:90 -4 -3 ");
    CHECK(s_clicks == 0);
}

TEST_CASE("the mirror's end lets go too", "[remote]")
{
    Rig r;
    send(InputKind::Pad, 1, 100);
    twin_mirror_enable(false);
    r.run(20);
    CHECK(s_pads == "+1:100 -1 ");
    send(InputKind::Pad, 2, 100);
    CHECK(s_pads == "+1:100 -1 ");
}

TEST_CASE("a hand on the panel wins", "[remote]")
{
    Rig r;
    send(InputKind::Pointer, 1, 40, 40);
    r.run(20);
    CHECK(s_pressed == 1);
    s_finger = true;
    s_fingerAt = {60, 60};
    lv_indev_read(r.panel);                   // the panel's interrupt
    CHECK(s_lost == 1);
    lv_indev_read(r.panel);
    CHECK(s_pressed == 2);                    // the finger's own
    send(InputKind::Pointer, 2, 200, 200);
    r.run(20);
    s_finger = false;
    lv_indev_read(r.panel);
    CHECK(s_clicks == 1);                     // the finger's click, where it was
}

TEST_CASE("the encoder turns and pushes", "[remote]")
{
    Rig r;
    lv_obj_t* second = lv_button_create(r.f.screen);
    lv_group_add_obj(r.f.group, second);
    lv_group_focus_obj(r.button);
    send(InputKind::Turn, 64 + 1);
    r.run(50);
    CHECK(lv_group_get_focused(r.f.group) == second);
    send(InputKind::Turn, 64 + 3);
    send(InputKind::Turn, 64 - 2);
    r.run(50);
    CHECK(lv_group_get_focused(r.f.group) == r.button);
    send(InputKind::Push, 1);
    send(InputKind::Push, 0);
    r.run(50);
    CHECK(s_clicks == 1);
    send(InputKind::Power, 0);
    send(InputKind::Power, 1);
    r.run(20);
    CHECK(s_power == "click hold ");
}

TEST_CASE("a question for a hand is not answered from the computer", "[remote]")
{
    Rig r;
    lv_group_focus_obj(r.button);
    send(InputKind::Push, 1);
    send(InputKind::Pad, 7, 100);
    r.run(20);
    s_guarded = true;                         // it comes up under what is held
    r.run(20);
    CHECK(s_clicks == 0);
    CHECK(s_pads == "+7:100 -7 ");
    send(InputKind::Push, 0);
    send(InputKind::Push, 1);
    send(InputKind::Push, 0);
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pointer, 0, 40, 40);
    send(InputKind::Pad, 2, 100);
    send(InputKind::Power, 0);
    r.run(700);
    CHECK(s_clicks == 0);
    CHECK(s_power.empty());
    CHECK(s_pads == "+7:100 -7 ");
    remote_input::pump(tell);
    REQUIRE(s_told == std::vector<uint8_t>{(uint8_t)InputRefusal::OnDevice});
    s_guarded = false;
    r.run(20);
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pointer, 0, 40, 40);
    r.run(20);
    CHECK(s_clicks == 1);
}

TEST_CASE("the computer hears that a hand is waited for, asked or not", "[remote]")
{
    Rig r;
    remote_input::pump(tell);
    CHECK(s_told.empty());
    s_guarded = true;
    for (int i = 0; i < 25; ++i) { r.run(100); remote_input::pump(tell); }
    CHECK(s_told.size() == 3);
    s_guarded = false;
    s_told.clear();
    for (int i = 0; i < 25; ++i) { r.run(100); remote_input::pump(tell); }
    CHECK(s_told.empty());
}

TEST_CASE("what one input opens the next one does not answer", "[remote]")
{
    Rig r;
    lv_obj_add_event_cb(r.button, [](lv_event_t*) { s_guarded = true; }, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < 3; ++i) {
        send(InputKind::Pointer, 1, 40, 40);
        send(InputKind::Pointer, 0, 40, 40);
    }
    r.run(50);
    CHECK(s_clicks == 1);
}

TEST_CASE("nothing is typed from the computer", "[remote]")
{
    Rig r;
    lv_obj_t* prompt = lv_obj_create(getOverlayParent());
    lv_keyboard_create(prompt);
    REQUIRE(twin_mirror_text_entry_open());
    r.run(20);
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pointer, 0, 40, 40);
    r.run(20);
    CHECK(s_clicks == 0);
    lv_obj_delete(prompt);
}

TEST_CASE("switched off in the settings it only shows", "[remote]")
{
    Rig r;
    crosspad::CrosspadSettings::getInstance()->computerControl = false;
    r.run(700);
    send(InputKind::Pad, 2, 100);
    send(InputKind::Pointer, 1, 40, 40);
    send(InputKind::Pointer, 0, 40, 40);
    r.run(20);
    CHECK(s_clicks == 0);
    CHECK(s_pads.empty());
    remote_input::pump(tell);
    CHECK(s_told == std::vector<uint8_t>{(uint8_t)InputRefusal::SwitchedOff});
    crosspad::CrosspadSettings::getInstance()->computerControl = true;
}

TEST_CASE("more than there is room for leaves nothing held", "[remote]")
{
    Rig r;
    for (int i = 0; i < 100; ++i) {           // the screen stands still meanwhile
        send(InputKind::Pointer, 1, 40, 40);
        send(InputKind::Push, 1);
    }
    r.run(20);
    CHECK(s_clicks == 0);
    CHECK_FALSE(lv_obj_has_state(r.button, LV_STATE_PRESSED));
}
