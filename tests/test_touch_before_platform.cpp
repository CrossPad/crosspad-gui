// SPDX-License-Identifier: GPL-3.0-or-later
// A finger on the panel before the platform exists. The firmware attaches the
// touch callbacks while the boot splash plays and installs the IGuiPlatform
// only after it (up to 6 s later); LVGL reads the panel all that time. A press
// in that window asserted in getGuiPlatform() and reset the board.
#include <catch2/catch_test_macros.hpp>

#include "gui_test_platform.h"
#include "lvgl_headless.h"

#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/touch_gesture.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/platform/touchpad_interaction.h"

namespace {

/// The panel: whatever the test last put a finger on.
struct Finger {
    bool    down = false;
    int32_t x = 0, y = 0;
} g_finger;

void panel_read(lv_indev_t*, lv_indev_data_t* data)
{
    data->point.x = g_finger.x;
    data->point.y = g_finger.y;
    data->state   = g_finger.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/// One panel for the whole binary: touch_gesture_attach() wraps a single
/// indev for the life of the process, as on the board.
lv_indev_t* panel()
{
    static lv_indev_t* indev = nullptr;
    if (!indev) {
        lvgl_headless_init();
        indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, panel_read);
        /* The order of setupLVGL(): activity callback, then the recogniser. */
        lv_indev_add_event_cb(indev, crosspad_gui::gui_touchpad_event_cb, LV_EVENT_ALL, nullptr);
        crosspad_gui::touch_gesture_attach(indev);
    }
    return indev;
}

void read(uint32_t ms)
{
    lv_tick_inc(ms);
    lv_indev_read(panel());
    lv_timer_handler();   // the recogniser acts one tick after the read
}

void tap(int32_t x, int32_t y)
{
    g_finger = {true, x, y};
    read(15);
    read(15);
    g_finger.down = false;
    read(15);
    read(15);
}

/// A straight drag in 20 px steps, 15 ms apart: about 150 ms for 200 px,
/// inside what the recogniser calls a swipe.
void swipe(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    const int steps = 10;
    g_finger = {true, x0, y0};
    read(15);
    for (int i = 1; i <= steps; i++) {
        g_finger.x = x0 + (x1 - x0) * i / steps;
        g_finger.y = y0 + (y1 - y0) * i / steps;
        read(15);
    }
    g_finger.down = false;
    read(15);
    read(15);
}

class CountingPlatform : public guitest::TestGuiPlatform {
public:
    void onUserInteraction(crosspad_gui::InteractionEvent e) override
    {
        if (e == crosspad_gui::InteractionEvent::Pressed) pressed++;
        if (e == crosspad_gui::InteractionEvent::Released) released++;
    }
    int pressed = 0, released = 0;
};

} // namespace

TEST_CASE("no platform is reported as null", "[platform][boot]")
{
    crosspad_gui::setGuiPlatform(nullptr);
    CHECK(crosspad_gui::guiPlatformOrNull() == nullptr);

    guitest::TestGuiPlatform p;
    crosspad_gui::setGuiPlatform(&p);
    CHECK(crosspad_gui::guiPlatformOrNull() == &p);
    CHECK(&crosspad_gui::getGuiPlatform() == &p);
    crosspad_gui::setGuiPlatform(nullptr);
}

TEST_CASE("a tap before the platform is set is ignored", "[platform][boot][touch]")
{
    panel();
    crosspad_gui::setGuiPlatform(nullptr);

    /* On the board this was the panic: PRESSED -> getGuiPlatform() -> assert. */
    tap(160, 120);
    tap(10, 10);

    /* The same panel, once the platform is there, reports as before. */
    CountingPlatform p;
    crosspad_gui::setGuiPlatform(&p);
    tap(160, 120);
    CHECK(p.pressed == 1);
    CHECK(p.released == 1);
    crosspad_gui::setGuiPlatform(nullptr);
}

TEST_CASE("a swipe before the platform is set does nothing", "[platform][boot][touch]")
{
    panel();
    crosspad_gui::setGuiPlatform(nullptr);
    const uint32_t before = crosspad_gui::touch_gesture_count();

    /* Each of these has an action after boot: back, forward, the drawer. */
    swipe(40, 120, 240, 120);
    swipe(240, 120, 40, 120);
    swipe(160, 5, 160, 205);
    swipe(160, 205, 160, 5);
    CHECK(crosspad_gui::touch_gesture_count() == before);

    /* A finger that went down in the splash and is still down when the
     * platform arrives: the rest of that contact is not half a swipe. */
    g_finger = {true, 40, 120};
    read(15);
    CountingPlatform p;
    crosspad_gui::setGuiPlatform(&p);
    g_finger.x = 60;
    read(15);
    g_finger.down = false;
    read(15);
    read(15);
    CHECK(crosspad_gui::touch_gesture_count() == before);
    crosspad_gui::setGuiPlatform(nullptr);
}

TEST_CASE("the power gestures with no platform find nothing to act on", "[platform][boot][power]")
{
    lvgl_headless_init();
    crosspad_gui::setGuiPlatform(nullptr);
    CHECK(crosspad_gui::powerBack() == crosspad_gui::BackResult::None);
    CHECK_FALSE(crosspad_gui::powerToggleQuickSettings());
}
