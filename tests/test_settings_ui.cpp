// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings: rows that did nothing are not offered, Factory Reset asks first, and
// Info carries the licence and the no-warranty notice.

#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/main_screen.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/settings_ui.h"
#include "crosspad-gui/components/ui_toast.h"
#include "gui_test_platform.h"

#include "crosspad/platform/IVibration.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad/stm32/reg_map.h"

#include <cstring>
#include <string>
#include <vector>

using namespace crosspad_gui;

namespace {

/// A platform whose STM config registers are live, so System shows its STM rows.
class StmGuiPlatform : public guitest::TestGuiPlatform {
public:
    bool hasStmConfigWrite() override { return true; }
};

/// A platform whose factory reset erases everything and restarts.
class ErasingGuiPlatform : public guitest::TestGuiPlatform {
public:
    bool factoryResetErasesAll() override { return true; }
    bool eraseAllAndRestart() override { ++erases; return starts; }
    void onFactoryReset() override { ++defaults; }
    int erases = 0;
    int defaults = 0;
    bool starts = true;
};

/// Haptics that came online, as on a board whose driver calibrated.
class OnlineHaptics : public crosspad::IVibration {
public:
    bool isAvailable() const override { return true; }
    void vibrate(crosspad::VibrationPreset) override {}
    void stop() override {}
    void startAudioToVibe() override {}
    void stopAudioToVibe() override {}
    void applySettings(const crosspad::VibrationSettings&) override {}
};

/// The first label under @p root whose text is @p text, or nullptr.
lv_obj_t* find_label(lv_obj_t* root, const char* text)
{
    if (!root) return nullptr;
    if (lv_obj_check_type(root, &lv_label_class) &&
        std::strcmp(lv_label_get_text(root), text) == 0) {
        return root;
    }
    const uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; ++i) {
        if (lv_obj_t* hit = find_label(lv_obj_get_child(root, (int32_t)i), text)) return hit;
    }
    return nullptr;
}

/// Settings opened on @p category inside a fresh content area.
lv_obj_t* open_settings(guitest::GuiFixture& f, const char* category)
{
    lv_obj_t* content = lv_obj_create(f.screen);
    settings_ui_open_next(category);
    settings_ui_create(content, f.group);
    return content;
}

void click_focused(lv_indev_t* encoder)
{
    lv_obj_t* focused = lv_group_get_focused(lv_indev_get_group(encoder));
    REQUIRE(focused != nullptr);
    lv_obj_send_event(focused, LV_EVENT_CLICKED, nullptr);
}

/// Press the Factory Reset button on the System page.
void press_factory_reset(lv_obj_t* content)
{
    lv_obj_t* label = find_label(content, "Factory Reset");
    REQUIRE(label != nullptr);
    lv_obj_send_event(lv_obj_get_parent(label), LV_EVENT_CLICKED, nullptr);
}

/// A few values a reset puts back, moved away from their defaults.
void dirty_settings(crosspad::CrosspadSettings* s)
{
    s->LCDbrightness = 37;
    s->RGBbrightness = 12;
    s->keypad.send2BLE = false;
}

bool is_dirty(const crosspad::CrosspadSettings* s)
{
    return s->LCDbrightness == 37 && s->RGBbrightness == 12 && !s->keypad.send2BLE;
}

bool is_reset(const crosspad::CrosspadSettings* s)
{
    return s->LCDbrightness == 100 && s->RGBbrightness == 100 && s->keypad.send2BLE;
}

} // namespace

TEST_CASE("Settings: Factory Reset asks first; Cancel changes nothing", "[settings]")
{
    guitest::GuiFixture f;
    auto* s = crosspad::CrosspadSettings::getInstance();
    dirty_settings(s);

    lv_obj_t* content = open_settings(f, "System");
    press_factory_reset(content);

    // A question, not a reset.
    CHECK(is_dirty(s));
    CHECK(ui_back_has_overlay());
    CHECK(find_label(lv_layer_top(), "Factory reset?") != nullptr);
    CHECK(find_label(lv_layer_top(), "Reset") != nullptr);

    // The encoder starts on Cancel.
    lv_obj_t* focused = lv_group_get_focused(lv_indev_get_group(f.gui.encoder));
    REQUIRE(focused != nullptr);
    CHECK(find_label(focused, "Cancel") != nullptr);
    click_focused(f.gui.encoder);

    CHECK(is_dirty(s));
    CHECK_FALSE(ui_back_has_overlay());
    CHECK(lv_indev_get_group(f.gui.encoder) == f.group);

    settings_ui_destroy();
}

TEST_CASE("Settings: the power button's back on the question changes nothing", "[settings]")
{
    guitest::GuiFixture f;
    auto* s = crosspad::CrosspadSettings::getInstance();
    dirty_settings(s);

    lv_obj_t* content = open_settings(f, "System");
    press_factory_reset(content);
    CHECK(powerBack() == BackResult::Overlay);

    CHECK(is_dirty(s));
    CHECK_FALSE(ui_back_has_overlay());

    settings_ui_destroy();
}

TEST_CASE("Settings: Reset on the question resets as before", "[settings]")
{
    guitest::GuiFixture f;
    // The reset re-applies the haptics; crosspad_platform_reset() of an
    // earlier test case left no vibration service, so give it the null one.
    crosspad::getPlatformServices().setVibration(nullptr);
    auto* s = crosspad::CrosspadSettings::getInstance();
    dirty_settings(s);

    lv_obj_t* content = open_settings(f, "System");
    press_factory_reset(content);
    lv_group_focus_next(lv_indev_get_group(f.gui.encoder));
    click_focused(f.gui.encoder);

    CHECK(is_reset(s));
    CHECK_FALSE(ui_back_has_overlay());
    // The page is rebuilt and still offers the reset.
    CHECK(find_label(content, "Factory Reset") != nullptr);

    settings_ui_destroy();
    ui_toast_dismiss();   // "Settings reset to defaults" and its timer
}

TEST_CASE("Settings: a platform that erases everything is asked to, once, on Reset", "[settings]")
{
    guitest::GuiFixture f;
    ErasingGuiPlatform plat;
    plat.encoder = f.gui.encoder;
    setGuiPlatform(&plat);
    auto* s = crosspad::CrosspadSettings::getInstance();
    dirty_settings(s);
    const char* toast = "Erasing, then restarting...";
    SECTION("it starts") {}
    SECTION("it cannot start") {
        plat.starts = false;
        toast = "Not reset: low on memory. Restart and try again.";
    }

    lv_obj_t* content = open_settings(f, "System");
    press_factory_reset(content);
    // The question says what goes.
    CHECK(find_label(lv_layer_top(),
                     "Erases all settings, saved WiFi networks and the crosspad.app "
                     "link, then restarts. The SD card is kept.") != nullptr);
    CHECK(plat.erases == 0);
    lv_group_focus_next(lv_indev_get_group(f.gui.encoder));
    click_focused(f.gui.encoder);

    CHECK(plat.erases == 1);
    // Nothing is saved on the way: the platform erases it all.
    CHECK(plat.defaults == 0);
    CHECK(is_dirty(s));
    CHECK(find_label(lv_layer_top(), toast) != nullptr);

    settings_ui_destroy();
    ui_toast_dismiss();
}

TEST_CASE("Settings: leaving Settings with the question open answers Cancel", "[settings]")
{
    guitest::GuiFixture f;
    auto* s = crosspad::CrosspadSettings::getInstance();
    dirty_settings(s);

    lv_obj_t* content = open_settings(f, "System");
    press_factory_reset(content);
    settings_ui_destroy();

    CHECK(is_dirty(s));
    CHECK_FALSE(ui_back_has_overlay());
    CHECK(lv_obj_get_child_count(lv_layer_top()) == 0);
}

TEST_CASE("Settings: rows that did nothing are not offered", "[settings]")
{
    guitest::GuiFixture f;
    StmGuiPlatform stm;
    stm.encoder = f.gui.encoder;
    setGuiPlatform(&stm);
    OnlineHaptics haptics;        // the Vibration rows are offered only with haptics online
    crosspad::getPlatformServices().setVibration(&haptics);
    auto* s = crosspad::CrosspadSettings::getInstance();
    s->vibration.enable = true;   // On Error sat in the rows Vibration Enable hides

    struct Case { const char* category; const char* kept; const char* gone[12]; };
    const Case cases[] = {
        {"Audio", "Sample Rate", {"Audio Engine"}},
        {"Pads & LEDs", "Pad MIDI Output", {"Note Off on Release", "Upper Row Functions"}},
        {"Vibration", "On Touch", {"On Error"}},
        {"MIDI", "MIDI -> BLE",
         {"Send to STM", "BLE -> MIDI", "Routing Enabled", "MIDI -> ESP",
          "USB -> Thru", "USB -> ESP", "ESP -> USB", "ESP -> Thru",
          "Buttons -> MIDI", "Config Btns as MIDI"}},
        {"System", "Auto Sleep", {"Wake Brightness"}},
    };
    for (const Case& c : cases) {
        INFO(c.category);
        lv_obj_t* content = open_settings(f, c.category);
        CHECK(find_label(content, c.kept) != nullptr);
        for (const char* gone : c.gone) {
            if (!gone) break;
            INFO(gone);
            CHECK(find_label(content, gone) == nullptr);
        }
        settings_ui_destroy();
        lv_obj_delete(content);
    }

    // The MIDI rows that do something are all still there.
    lv_obj_t* content = open_settings(f, "MIDI");
    for (const char* kept : {"Send to BLE", "Send to USB", "MIDI -> Thru", "MIDI -> USB",
                             "USB -> MIDI", "ESP -> MIDI",   // into the TRS MIDI OUT jack
                             "STM MIDI Channel", "Note Offset"}) {
        INFO(kept);
        CHECK(find_label(content, kept) != nullptr);
    }
    settings_ui_destroy();

    setGuiPlatform(&f.gui);
    crosspad::getPlatformServices().setVibration(nullptr);
}

// The haptic driver starts only when its chip is found and calibrates. Without
// it the page offered nine rows that changed nothing.
TEST_CASE("Settings: Vibration offers its rows only with haptics online", "[settings]")
{
    guitest::GuiFixture f;
    auto* s = crosspad::CrosspadSettings::getInstance();
    s->vibration.enable = true;

    crosspad::getPlatformServices().setVibration(nullptr);
    lv_obj_t* content = open_settings(f, "Vibration");
    CHECK(find_label(content, "Not available") != nullptr);
    for (const char* row : {"Vibration Enable", "On Touch", "Audio to Vibe", "Debug Mode"}) {
        INFO(row);
        CHECK(find_label(content, row) == nullptr);
    }
    settings_ui_destroy();
    lv_obj_delete(content);

    OnlineHaptics haptics;
    crosspad::getPlatformServices().setVibration(&haptics);
    content = open_settings(f, "Vibration");
    CHECK(find_label(content, "Not available") == nullptr);
    for (const char* row : {"Vibration Enable", "On Touch", "Audio to Vibe", "Debug Mode"}) {
        INFO(row);
        CHECK(find_label(content, row) != nullptr);
    }
    settings_ui_destroy();
    lv_obj_delete(content);

    crosspad::getPlatformServices().setVibration(nullptr);
}

TEST_CASE("Settings: Sample Rate lists only the rates the platform can run", "[settings]")
{
    // The board's I2S and USB audio stop at 48 kHz; with 96000 offered and
    // picked, kits played an octave down after the restart.
    struct CappedPlatform : guitest::TestGuiPlatform {
        uint32_t cap = 0;
        uint32_t maxAudioSampleRate() override { return cap; }
    };
    auto rate_options = [](lv_obj_t* content) -> std::string {
        lv_obj_t* label = find_label(content, "Sample Rate");
        REQUIRE(label != nullptr);
        lv_obj_t* row = lv_obj_get_parent(label);
        for (uint32_t i = 0; i < lv_obj_get_child_count(row); ++i) {
            lv_obj_t* child = lv_obj_get_child(row, (int32_t)i);
            if (lv_obj_check_type(child, &lv_dropdown_class)) {
                char sel[16] = "";
                lv_dropdown_get_selected_str(child, sel, sizeof(sel));
                return std::string(lv_dropdown_get_options(child)) + " [" + sel + "]";
            }
        }
        return "no dropdown";
    };
    guitest::GuiFixture f;
    CappedPlatform plat;
    plat.encoder = f.gui.encoder;
    setGuiPlatform(&plat);
    auto* s = crosspad::CrosspadSettings::getInstance();
    const uint32_t saved = s->audioEngine.sampleRate;

    struct Case { uint32_t cap; uint32_t stored; const char* shown; };
    const Case cases[] = {
        {0,     96000, "44100\n48000\n96000 [96000]"},   // no cap: every core rate
        {48000, 44100, "44100\n48000 [44100]"},
        {48000, 96000, "44100\n48000 [48000]"},          // a rate off the list reads as 48000
        {44100, 48000, "44100 [44100]"},
    };
    for (const Case& c : cases) {
        INFO(c.cap << " / " << c.stored);
        plat.cap = c.cap;
        s->audioEngine.sampleRate = c.stored;
        lv_obj_t* content = open_settings(f, "Audio");
        CHECK(rate_options(content) == c.shown);
        settings_ui_destroy();
        lv_obj_delete(content);
    }

    s->audioEngine.sampleRate = saved;
    setGuiPlatform(&f.gui);
}

TEST_CASE("Settings: a power-off hold that is not a preset is shown as the nearest one and written back", "[settings]")
{
    // A v1.1.1 backup carries the old 4000 ms default; the STM runs it as 3.7 s.
    // The dropdown fell back to "2.4s" and nothing wrote that back.
    struct RecordingStm : StmGuiPlatform {
        uint16_t longPressReg = 0;
        void writeStmConfig16(uint16_t hiReg, uint16_t val) override {
            if (hiReg == REG_CTL_LONG_PRESS_HI) longPressReg = val;
        }
    };
    guitest::GuiFixture f;
    RecordingStm stm;
    stm.encoder = f.gui.encoder;
    setGuiPlatform(&stm);
    auto* s = crosspad::CrosspadSettings::getInstance();
    const uint16_t before = s->stm.longPressMs;

    s->stm.longPressMs = 4000;
    lv_obj_t* content = open_settings(f, "System");
    lv_obj_t* label = find_label(content, "Power Long-Press");
    REQUIRE(label != nullptr);
    char shown[16] = {};
    lv_dropdown_get_selected_str(lv_obj_get_child(lv_obj_get_parent(label), 1), shown, sizeof(shown));
    CHECK(std::strcmp(shown, "3s") == 0);
    CHECK(s->stm.longPressMs == 3000);
    CHECK(stm.longPressReg == 3000);
    settings_ui_destroy();
    lv_obj_delete(content);

    // A preset is left as it is and not pushed again.
    stm.longPressReg = 0;
    s->stm.longPressMs = 1500;
    content = open_settings(f, "System");
    CHECK(s->stm.longPressMs == 1500);
    CHECK(stm.longPressReg == 0);
    settings_ui_destroy();
    lv_obj_delete(content);

    s->stm.longPressMs = before;
    setGuiPlatform(&f.gui);
}

TEST_CASE("Settings: Home screen offers the grid, the list and the pad map", "[settings]")
{
    guitest::GuiFixture f;
    lv_obj_t* content = open_settings(f, "Display");
    CHECK(find_label(content, "Theme Color") != nullptr);
    CHECK(find_label(content, "Home screen") != nullptr);
    CHECK(find_label(content, "Launcher") == nullptr);
    settings_ui_destroy();
    lv_indev_set_group(f.gui.encoder, f.group);
}

TEST_CASE("Settings: Info shows the licence and the no-warranty notice", "[settings]")
{
    guitest::GuiFixture f;
    lv_obj_t* content = open_settings(f, "Info");
    CHECK(find_label(content, "Legal") != nullptr);
    CHECK(find_label(content, "GPL-3.0-or-later") != nullptr);
    CHECK(find_label(content, "\xC2\xA9 CrossPad contributors") != nullptr);

    lv_obj_t* read = find_label(content, "Read");
    REQUIRE(read != nullptr);
    lv_obj_send_event(lv_obj_get_parent(read), LV_EVENT_CLICKED, nullptr);
    CHECK(find_label(lv_layer_top(), "No warranty") != nullptr);
    CHECK(ui_back_has_overlay());

    // OK closes it and gives the encoder back to the page.
    click_focused(f.gui.encoder);
    CHECK_FALSE(ui_back_has_overlay());
    CHECK(lv_indev_get_group(f.gui.encoder) == f.group);

    settings_ui_destroy();
}

TEST_CASE("Settings: leaving Settings with the notice open closes it", "[settings]")
{
    guitest::GuiFixture f;
    lv_obj_t* content = open_settings(f, "Info");
    lv_obj_t* read = find_label(content, "Read");
    REQUIRE(read != nullptr);
    lv_obj_send_event(lv_obj_get_parent(read), LV_EVENT_CLICKED, nullptr);
    settings_ui_destroy();

    CHECK_FALSE(ui_back_has_overlay());
    CHECK(lv_obj_get_child_count(lv_layer_top()) == 0);
}

namespace {

/// @p label lies wholly inside its parent: nothing of the line is clipped.
void check_label_not_clipped(lv_obj_t* label)
{
    REQUIRE(label != nullptr);
    lv_obj_update_layout(label);
    lv_area_t l, p;
    lv_obj_get_coords(label, &l);
    lv_obj_get_coords(lv_obj_get_parent(label), &p);
    CHECK(l.y1 >= p.y1);
    CHECK(l.y2 <= p.y2);
}

/// The first label under @p root whose text ends with @p tail, or nullptr.
lv_obj_t* find_label_ending(lv_obj_t* root, const char* tail)
{
    if (!root) return nullptr;
    if (lv_obj_check_type(root, &lv_label_class)) {
        const char* t = lv_label_get_text(root);
        const size_t n = std::strlen(t), m = std::strlen(tail);
        if (n >= m && std::strcmp(t + n - m, tail) == 0) return root;
    }
    const uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; ++i) {
        if (lv_obj_t* hit = find_label_ending(lv_obj_get_child(root, (int32_t)i), tail)) return hit;
    }
    return nullptr;
}

} // namespace

// The theme's 8 px vertical button padding left the header row 16 px for a
// 17 px line: "Exit Settinas", "Displav".
TEST_CASE("Settings: the header button's text keeps its g/y/p tails", "[settings]")
{
    guitest::GuiFixture f;
    lv_obj_t* content = open_settings(f, "");
    check_label_not_clipped(find_label(content, "Exit Settings"));
    settings_ui_destroy();

    lv_obj_delete(content);

    for (const char* page : {"Display", "Audio", "Pads & LEDs", "Vibration", "MIDI",
                             "Backup (SD)", "Programming", "Info", "System"}) {
        INFO(page);
        content = open_settings(f, page);
        check_label_not_clipped(find_label_ending(content, page));
        settings_ui_destroy();
        lv_obj_delete(content);
    }
    lv_indev_set_group(f.gui.encoder, f.group);
}

// ---- Lists: every option readable, the open list on the screen ----

namespace {

/// A board that offers every page with lists on it.
class FullGuiPlatform : public guitest::TestGuiPlatform {
public:
    bool hasStmConfigWrite() override { return true; }
    bool usbAudioSupported() override { return true; }
    bool audioRouteSupported() override { return true; }
    bool getAudioRoute(AudioRouteState& out) override { out = {}; return true; }
};

void collect_dropdowns(lv_obj_t* root, std::vector<lv_obj_t*>& out)
{
    if (lv_obj_check_type(root, &lv_dropdown_class)) out.push_back(root);
    const uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; ++i) collect_dropdowns(lv_obj_get_child(root, (int32_t)i), out);
}

int32_t text_width(const char* text, const lv_font_t* font)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/// Where the arrow starts inside @p dd, as LVGL draws it: right-aligned
/// inside the padding and the border.
int32_t arrow_x1(lv_obj_t* dd)
{
    const int32_t right = lv_obj_get_style_pad_right(dd, LV_PART_MAIN) +
                          lv_obj_get_style_border_width(dd, LV_PART_MAIN);
    lv_area_t a;
    lv_obj_get_coords(dd, &a);
    return a.x2 - right - text_width(lv_dropdown_get_symbol(dd),
                                     lv_obj_get_style_text_font(dd, LV_PART_INDICATOR)) + 1;
}

/// The widest option of @p dd, in pixels.
int32_t widest_option(lv_obj_t* dd)
{
    return text_width(lv_dropdown_get_options(dd), lv_obj_get_style_text_font(dd, LV_PART_MAIN));
}

/// A page as wide as the panel, as the app area gives Settings.
lv_obj_t* open_settings_page(guitest::GuiFixture& f, const char* category)
{
    lv_obj_t* content = lv_obj_create(f.screen);
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, 320, 200);
    settings_ui_open_next(category);
    settings_ui_create(content, f.group);
    lv_obj_update_layout(f.screen);
    return content;
}

/// Every list under @p content shows its options clear of the arrow, leaves
/// its row's label whole, and opens inside the screen.
void check_lists(lv_obj_t* content, size_t at_least)
{
    std::vector<lv_obj_t*> lists;
    collect_dropdowns(content, lists);
    CHECK(lists.size() >= at_least);

    for (lv_obj_t* dd : lists) {
        lv_obj_t* label = lv_obj_get_child(lv_obj_get_parent(dd), 0);
        INFO(lv_label_get_text(label) << ": " << lv_dropdown_get_options(dd));
        lv_area_t box;
        lv_obj_get_coords(dd, &box);
        const int32_t text_x1 = box.x1 + lv_obj_get_style_pad_left(dd, LV_PART_MAIN) +
                                lv_obj_get_style_border_width(dd, LV_PART_MAIN);

        CHECK(text_x1 + widest_option(dd) <= arrow_x1(dd));
        CHECK(box.x2 < 320);

        lv_area_t name;
        lv_obj_get_coords(label, &name);
        CHECK(name.x2 < box.x1);
        CHECK(lv_area_get_width(&name) >=
              text_width(lv_label_get_text(label), lv_obj_get_style_text_font(label, LV_PART_MAIN)));

        lv_obj_scroll_to_view_recursive(dd, LV_ANIM_OFF);
        lv_dropdown_open(dd);
        lv_area_t open;
        lv_obj_get_coords(lv_dropdown_get_list(dd), &open);
        lv_obj_get_coords(dd, &box);
        CHECK(open.x1 >= 0);
        CHECK(open.x2 < 320);
        CHECK(open.x1 == box.x1);
        CHECK(open.x2 == box.x2);
        lv_dropdown_close(dd);
    }
}

} // namespace

TEST_CASE("Settings: every list shows its options whole and opens on the screen", "[settings]")
{
    // Every list was 90 px: "Mixer ROUTE", "LINE1 (loop)" and "Neon Green" ran
    // under the arrow, and Recording Source opened 46 px past the glass.
    guitest::GuiFixture f;
    FullGuiPlatform full;
    full.encoder = f.gui.encoder;
    setGuiPlatform(&full);
    struct Case { const char* category; size_t lists; };
    const Case cases[] = {
        {"Display", 4},
        {"Audio", 1},
        {"USB", 7},
        {"MIDI", 3},
        {"Analog / Velocity", 2},
        {"System", 3},
    };
    for (const Case& c : cases) {
        INFO(c.category);
        lv_obj_t* content = open_settings_page(f, c.category);
        check_lists(content, c.lists);

        settings_ui_destroy();
        lv_obj_delete(content);
    }
    setGuiPlatform(&f.gui);
}

TEST_CASE("Settings: a list gives way to a long row label, and its open list stays with it", "[settings]")
{
    guitest::GuiFixture f;
    lv_obj_t* page = lv_obj_create(f.screen);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, 320, 200);
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    static uint8_t value = 0;

    // The lists the board adds outside this library, as the walk read them.
    settings_row_dropdown(page, f.group, "Role", "Host (connect to)\nServer (advertise)", &value);
    settings_row_dropdown(page, f.group, "Tilt",
                          "Off\nControl change\nPitch bend\nTilt front/back", &value);
    lv_obj_update_layout(f.screen);
    check_lists(page, 2);
    lv_obj_clean(page);

    // No room for both: the label stays whole, the list keeps what is left
    // and opens no wider than its button.
    lv_obj_t* row = settings_row_dropdown(page, f.group, "A label over half the row",
                                          "An option far too long to fit beside it\nShort", &value);
    lv_obj_update_layout(f.screen);
    lv_obj_t* label = lv_obj_get_child(row, 0);
    lv_obj_t* dd = lv_obj_get_child(row, 1);
    lv_area_t name, box, open;
    lv_obj_get_coords(label, &name);
    lv_obj_get_coords(dd, &box);
    CHECK(lv_area_get_width(&name) >=
          text_width(lv_label_get_text(label), lv_obj_get_style_text_font(label, LV_PART_MAIN)));
    CHECK(name.x2 < box.x1);
    CHECK(box.x2 < 320);
    lv_dropdown_open(dd);
    lv_obj_get_coords(lv_dropdown_get_list(dd), &open);
    CHECK(open.x1 == box.x1);
    CHECK(open.x2 == box.x2);
    lv_dropdown_close(dd);
}
