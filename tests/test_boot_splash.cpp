// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/boot_splash.h"
#include "crosspad-gui/components/kit_loader.h"
#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "gui_test_platform.h"

#include <string>
#include <vector>

namespace {

std::vector<uint8_t> s_backlight;

void record_backlight(uint8_t level)
{
    s_backlight.push_back(level);
}

/// LVGL time in frame-sized steps, so its timers run as they would on a board.
void run_for(guitest::GuiFixture& f, uint32_t ms)
{
    constexpr uint32_t kFrameMs = 10;
    for (uint32_t t = 0; t < ms; t += kFrameMs) f.advance(kFrameMs);
}

constexpr uint32_t kLongerThanTheSplashMs = 4000;
constexpr uint32_t kLongerThanAFadeMs = 1000;

} // namespace

TEST_CASE("boot splash: standalone, it plays, fades and leaves nothing behind", "[boot_splash]")
{
    guitest::GuiFixture f;
    s_backlight.clear();
    f.padLedController.setBrightness(200);

    boot_splash_start(f.screen, 80, record_backlight, true);
    CHECK(boot_splash_active());
    CHECK(lv_obj_get_child_count(f.screen) == 1);
    REQUIRE_FALSE(s_backlight.empty());
    CHECK(s_backlight.front() == 0);

    run_for(f, kLongerThanTheSplashMs);
    CHECK_FALSE(boot_splash_active());
    CHECK(lv_obj_get_child_count(f.screen) == 0);
    CHECK(s_backlight.back() == 80);
    CHECK(f.padLedController.getBrightness() == 200);
    CHECK_FALSE(f.padAnimator.isActive());
}

TEST_CASE("boot splash: the reveal leaves an animation that took the pads over", "[boot_splash]")
{
    guitest::GuiFixture f;
    boot_splash_start(f.screen, 100, nullptr, false);
    run_for(f, 100);
    const auto ota = f.padAnimator.startProgress();

    run_for(f, kLongerThanTheSplashMs);
    boot_splash_reveal();
    CHECK(f.padAnimator.owns(ota));
}

TEST_CASE("boot splash: at boot, the caller builds the next screen and reveals it", "[boot_splash]")
{
    guitest::GuiFixture f;
    s_backlight.clear();
    f.padLedController.setBrightness(150);

    boot_splash_start(f.screen, 60, record_backlight, false);
    run_for(f, kLongerThanTheSplashMs);
    CHECK_FALSE(boot_splash_active());
    CHECK(s_backlight.back() == 0);
    CHECK(lv_obj_get_child_count(f.screen) == 1);   // the caller's to replace

    lv_obj_clean(f.screen);
    boot_splash_reveal();
    run_for(f, kLongerThanAFadeMs);
    CHECK(s_backlight.back() == 60);
    CHECK(f.padLedController.getBrightness() == 150);
}

TEST_CASE("boot splash: without a backlight, and deleted early by someone else", "[boot_splash]")
{
    guitest::GuiFixture f;

    boot_splash_start(f.screen, 100, nullptr, true);
    run_for(f, 300);
    CHECK(boot_splash_active());

    lv_obj_clean(f.screen);
    CHECK_FALSE(boot_splash_active());
    run_for(f, kLongerThanTheSplashMs);
    CHECK(lv_obj_get_child_count(f.screen) == 0);

    boot_splash_start(f.screen, 100, nullptr, true);
    CHECK(boot_splash_active());
    run_for(f, kLongerThanTheSplashMs);
    CHECK_FALSE(boot_splash_active());
}

TEST_CASE("boot splash: a toast waits until the next screen is revealed", "[boot_splash]")
{
    guitest::GuiFixture f;
    lv_obj_t* layer = crosspad_gui::getOverlayParent();
    const uint32_t before = lv_obj_get_child_count(layer);
    boot_splash_start(f.screen, 100, nullptr, false);
    CHECK(boot_splash_covering());
    ui_toast_show("Rolled back", 2000, UI_TOAST_WARNING);
    ui_toast_show("A hint", 2000, UI_TOAST_INFO);      // less severe: the warning stays
    run_for(f, kLongerThanTheSplashMs);
    CHECK_FALSE(boot_splash_active());
    CHECK(boot_splash_covering());                     // the next screen is still being built
    CHECK(lv_obj_get_child_count(layer) == before);

    lv_obj_clean(f.screen);
    boot_splash_reveal();
    run_for(f, 50);
    CHECK_FALSE(boot_splash_covering());
    REQUIRE(lv_obj_get_child_count(layer) == before + 1);
    CHECK(std::string(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(layer, -1), 0))) == "Rolled back");
    ui_toast_dismiss();
}

TEST_CASE("boot splash: the kit loader's bar waits, and a finished load says nothing", "[boot_splash]")
{
    guitest::GuiFixture f;
    lv_obj_t* layer = crosspad_gui::getOverlayParent();
    const auto barUp = [&] {
        lv_obj_t* bar = lv_obj_get_child(layer, -1);
        return bar && !lv_obj_has_flag(bar, LV_OBJ_FLAG_HIDDEN);
    };
    for (const bool finished : {true, false}) {
        CAPTURE(finished);
        boot_splash_start(f.screen, 100, nullptr, false);
        crosspad_gui::kit_loader_start("KIT");
        crosspad_gui::kit_loader_set(40);
        CHECK_FALSE(barUp());
        if (finished) crosspad_gui::kit_loader_done(16, 16);
        run_for(f, kLongerThanTheSplashMs);
        CHECK_FALSE(barUp());
        lv_obj_clean(f.screen);
        boot_splash_reveal();
        run_for(f, 50);
        CHECK(barUp() == !finished);
        crosspad_gui::kit_loader_hide();
        run_for(f, 1000);
    }
}
