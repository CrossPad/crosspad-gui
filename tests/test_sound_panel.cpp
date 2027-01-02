// SPDX-License-Identifier: GPL-3.0-or-later
// The drawer with a sound panel: its tabs, what goes to the computer, and a
// take onto the card that goes on with the drawer shut.
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/status_bar.h"
#include "gui_test_platform.h"
#include "lvgl_headless.h"

#include "crosspad/audio/IOutputLevels.hpp"
#include "crosspad/audio/ISoundPanel.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/sampletools/ISampleTools.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace crosspad_gui;
using crosspad::SoundSource;

namespace {

struct FakeLevels : crosspad::IOutputLevels {
    int outputs() const override { return 3; }
    const char* name(int o) const override { static const char* const n[] = {"Speakers", "Phones", "Line out"}; return n[o]; }
    const char* mixerOutput(int o) const override { return o == 2 ? "Out 3/4" : "Out 1/2"; }
    int level(int) const override { return 70; }
    bool setLevel(int, int) override { return true; }
    bool muted(int) const override { return false; }
    bool setMuted(int, bool) override { return true; }
};

struct FakePanel : crosspad::ISoundPanel {
    crosspad::SoundCard soundCard() const override { return card ? crosspad::SoundCard::On : crosspad::SoundCard::Off; }
    bool setSoundCard(bool on) override { if (!fails) card = on; return !fails; }
    bool hostConnected() const override { return card; }
    const char* hostName() const override { return "Mac / iPhone"; }
    bool hostSend(SoundSource s) const override { return send[(int)s]; }
    void setHostSend(SoundSource s, bool on) override { send[(int)s] = on; }
    float hostSendLevel() const override { return sendLevel; }
    void setHostSendLevel(float l) override { sendLevel = l; }
    float hostLevel() const override { return 0.6f; }
    void setHostLevel(float) override {}
    bool recSource(SoundSource s) const override { return rec[(int)s]; }
    void setRecSource(SoundSource s, bool on) override { rec[(int)s] = on; }
    float recLevel() const override { return 1.0f; }
    void setRecLevel(float) override {}
    bool recOnSound() const override { return onSound; }
    void setRecOnSound(bool on) override { onSound = on; }
    void listen(bool on) override { listening = on; }
    bool startTake() override { return open = rec[0] || rec[1] || rec[2] || rec[3]; }
    void stopTake() override { open = false; }
    bool takeOpen() const override { return open; }
    bool waitingForSound() const override { return false; }

    bool send[4] = {true, false, false, false}, rec[4] = {true, false, false, false};
    float sendLevel = 0.8f;
    bool card = true, fails = false;
    bool onSound = false, listening = false, open = false;
};

struct UsbGui : guitest::TestGuiPlatform {
    bool usbTransferSupported() override { return true; }
    void requestUsbTransfer() override { ++drives; }
    int drives = 0;
};

struct FakeTools : crosspad::ISampleTools {
    bool selectInput(crosspad::RecInput) override { return true; }
    crosspad::RecInput input() const override { return crosspad::RecInput::Mic; }
    void peaks(float& l, float& r) override { phase = (phase + 7) % 23; l = r = (float)phase / 23.0f; }
    bool startRecording() override { return true; }
    void stopRecording() override {}
    crosspad::RecStatus recStatus() override
    {
        crosspad::RecStatus st;
        st.frames = 44100 * 72;
        st.sampleRate = 44100;
        st.file = last;
        return st;
    }
    void releaseInput() override {}
    bool requestRecordings() override { ++lists; return true; }
    std::vector<std::string> recordings() override { return files; }
    bool requestDelete(const std::string& f) override
    {
        files.erase(std::remove(files.begin(), files.end(), f), files.end());
        return true;
    }
    bool requestOverview(const std::string&, uint32_t, uint32_t, uint16_t) override { return false; }
    crosspad::WaveOverview overview() override { return {}; }
    bool requestSaveRegion(const std::string&, uint32_t, uint32_t) override { return false; }
    bool requestExportKit(const crosspad::SliceKit&) override { return false; }
    crosspad::ToolJob job() const override { return crosspad::ToolJob::Ready; }
    std::string jobResult() override { return {}; }
    uint8_t jobProgress() const override { return 100; }
    bool preview(const std::string& f, uint32_t, uint32_t, bool) override { playing = f; return true; }
    void stopPreview() override { playing.clear(); }
    bool previewing() const override { return !playing.empty(); }
    uint32_t previewFrame() const override { return 0; }
    void setHandoff(const std::string&, uint32_t, uint32_t) override {}
    bool takeHandoff(std::string&, uint32_t&, uint32_t&) override { return false; }

    int phase = 0, lists = 0;
    std::string playing, last = "/sdcard/crosspad/recordings/beatflow_003.wav";
    std::vector<std::string> files = {"/sdcard/crosspad/recordings/acid_001.wav", "/sdcard/crosspad/recordings/beatflow_001.wav",
                                      "/sdcard/crosspad/recordings/beatflow_002.wav", last,
                                      "/sdcard/crosspad/recordings/grain_001.wav", "/sdcard/crosspad/recordings/pong_001.wav"};
};

lv_obj_t* find(lv_obj_t* o, const char* text)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return nullptr;
    if (lv_obj_check_type(o, &lv_label_class) && std::strcmp(lv_label_get_text(o), text) == 0) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i)
        if (lv_obj_t* f = find(lv_obj_get_child(o, (int32_t)i), text)) return f;
    return nullptr;
}

struct PanelFixture : guitest::GuiFixture {
    PanelFixture()
    {
        for (lv_timer_t* t = lv_timer_get_next(nullptr); t; t = lv_timer_get_next(t))
            if (!lv_timer_get_paused(t)) before.push_back(t);
        auto& ps = crosspad::getPlatformServices();
        ps.outputLevels = &levels;
        ps.soundPanel = &panel;
        ps.sampleTools = &tools;
        static lv_obj_t* s_bar = lv_obj_create(nullptr);
        bar = s_bar;
        lv_screen_load(bar);
        build(true);
        open();
    }
    ~PanelFixture()
    {
        panel.open = false;
        statusbar_close_drawer();
        settle();
        auto& ps = crosspad::getPlatformServices();
        ps.outputLevels = nullptr;
        ps.soundPanel = nullptr;
        ps.sampleTools = nullptr;
        build(false);
        for (lv_timer_t* t = lv_timer_get_next(nullptr); t; t = lv_timer_get_next(t))
            if (std::find(before.begin(), before.end(), t) == before.end()) lv_timer_pause(t);
        lv_screen_load(screen);
    }
    void build(bool drawer)
    {
        statusbar_set_drawer_enabled(drawer);
        lv_obj_clean(bar);
        lv_CreateStatusBar(bar);
        advance(50);
    }
    void settle() { for (int i = 0; i < 40; ++i) advance(30); }
    void open() { REQUIRE(statusbar_toggle_drawer()); settle(); }
    lv_obj_t* drawer() { return lv_obj_get_child(lv_layer_top(), -1); }
    bool shows(const char* t) { return find(lv_layer_top(), t) != nullptr; }
    void tap(const char* t)
    {
        lv_obj_t* l = find(drawer(), t);
        INFO(t);
        REQUIRE(l);
        while (l && !lv_obj_has_flag(l, LV_OBJ_FLAG_CLICKABLE)) l = lv_obj_get_parent(l);
        REQUIRE(l);
        lv_obj_send_event(l, LV_EVENT_CLICKED, nullptr);
        settle();
    }
    /// Nothing of the page is below the drawer, nor the drawer below the screen.
    void fits(const char* shot)
    {
        lv_obj_update_layout(drawer());
        lv_area_t a;
        lv_obj_get_coords(drawer(), &a);
        CHECK(a.y2 < lv_display_get_vertical_resolution(nullptr));
        CHECK(lv_obj_get_self_height(drawer()) <= lv_obj_get_content_height(drawer()));
        lv_obj_t* body = lv_obj_get_child(drawer(), 0);
        CHECK(lv_obj_get_self_height(body) <= lv_obj_get_height(body));
        if (const char* dir = std::getenv("CROSSPAD_SHOTS"))
            lvgl_headless_write_png((std::string(dir) + "/" + shot + ".png").c_str());
    }

    FakeLevels levels;
    FakePanel panel;
    FakeTools tools;
    lv_obj_t* bar = nullptr;
    std::vector<lv_timer_t*> before;
};

} // namespace

TEST_CASE("Sound panel: the drawer opens on the outputs, with tabs", "[soundpanel]")
{
    PanelFixture f;
    for (const char* t : {"Speakers", "Phones", "Line out", "Pads", "Screen", "SOUND", "USB", "REC"}) { INFO(t); CHECK(f.shows(t)); }
    CHECK_FALSE(f.panel.listening);
    f.fits("sound");
}

TEST_CASE("Sound panel: USB switches what the computer gets", "[soundpanel]")
{
    PanelFixture f;
    f.tap("USB");
    CHECK(f.shows("Mac / iPhone"));
    f.fits("usb");
    f.tap("Mic");
    CHECK(f.panel.send[1]);
    CHECK(f.panel.send[0]);
    f.tap("App");
    CHECK_FALSE(f.panel.send[0]);
    CHECK_FALSE(f.panel.listening);
    f.tap("SOUND");
    CHECK(f.shows("Speakers"));
}

TEST_CASE("Sound panel: the board becomes a sound card from the USB tab", "[soundpanel]")
{
    PanelFixture f;
    f.panel.card = false;
    f.tap("USB");
    CHECK(f.shows("Off"));
    f.fits("usb_off");
    f.tap("Audio");
    CHECK(f.panel.card);
    CHECK(f.shows("Mac / iPhone"));
    f.panel.fails = true;               // it says so, and shows what is
    f.tap("Serial");
    CHECK(f.panel.card);
    CHECK(f.shows("USB switches at the next start"));
    CHECK(f.shows("Mac / iPhone"));
}

TEST_CASE("Sound panel: a take goes on with the drawer shut and ends in the takes", "[soundpanel]")
{
    PanelFixture f;
    f.tap("REC");
    CHECK(f.panel.listening);
    f.fits("rec");
    // The key, not the tab: the page's own is the first of the two.
    f.tap("REC");
    REQUIRE(f.panel.open);
    CHECK(f.shows("STOP"));
    CHECK(f.shows("1:12"));
    f.fits("recording");

    statusbar_close_drawer();
    f.settle();
    CHECK(f.panel.open);
    CHECK_FALSE(f.panel.listening);
    CHECK(f.shows(LV_SYMBOL_STOP " 1:12"));
    if (const char* dir = std::getenv("CROSSPAD_SHOTS")) lvgl_headless_write_png((std::string(dir) + "/pill.png").c_str());

    f.open();                       // on the take, not on the outputs
    f.tap("STOP");
    CHECK_FALSE(f.panel.open);
    CHECK(f.shows("beatflow_003"));
    CHECK_FALSE(f.shows(LV_SYMBOL_STOP " 1:12"));
}

TEST_CASE("Sound panel: a take plays, and goes only on the second tap", "[soundpanel]")
{
    PanelFixture f;
    f.tap("REC");
    f.tap("Takes");
    f.fits("takes");
    f.tap("beatflow_003");
    CHECK(f.tools.playing == f.tools.last);
    f.tap("beatflow_003");
    CHECK(f.tools.playing.empty());
    f.tap("Delete");
    CHECK(f.tools.files.size() == 6);
    f.tap("Sure?");
    CHECK(f.tools.files.size() == 5);
    CHECK_FALSE(f.shows("beatflow_003"));
    for (int i = 0; i < 9; ++i) f.tap(LV_SYMBOL_DOWN);
    CHECK(f.shows("pong_001"));
    f.fits("takes_end");
    f.tap("Back");
    CHECK(f.shows("Start on sound"));
}

TEST_CASE("Sound panel: in a kit without a top bar it comes down from the edge", "[soundpanel]")
{
    PanelFixture f;
    statusbar_close_drawer();
    f.settle();
    lv_obj_add_flag(lv_obj_get_child(f.bar, 0), LV_OBJ_FLAG_HIDDEN);
    f.open();
    lv_area_t a;
    lv_obj_get_coords(f.drawer(), &a);
    CHECK(a.y1 == 0);
    f.tap("REC");
    f.fits("edge");
    lv_obj_remove_flag(lv_obj_get_child(f.bar, 0), LV_OBJ_FLAG_HIDDEN);
}

TEST_CASE("Sound panel: the card becomes a drive on the second tap only", "[soundpanel]")
{
    PanelFixture f;
    UsbGui gui;
    gui.encoder = f.gui.encoder;
    setGuiPlatform(&gui);
    f.tap("USB");
    f.fits("usb_modes");
    f.tap("Drive");
    CHECK(gui.drives == 0);
    f.tap("Sure?");
    CHECK(gui.drives == 1);
    setGuiPlatform(&f.gui);
}
