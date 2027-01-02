// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/sound_panel.h"

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/status_bar.h"
#include "crosspad-gui/components/ui_text_prompt.h"
#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad-gui/design/cp_scale.h"

#include "crosspad/audio/ISoundPanel.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/sampletools/ISampleTools.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace crosspad_gui {
namespace {

using crosspad::ISampleTools;
using crosspad::ISoundPanel;
using crosspad::SoundCard;
using crosspad::SoundSource;
using crosspad::ToolJob;

const lv_color_t kKey  = lv_color_hex(0x2D2D2D);
const lv_color_t kDim  = lv_color_hex(0xB4BAC2);
const lv_color_t kRed  = lv_color_hex(0xFF4D57);
const lv_color_t kPink = lv_color_hex(0xFF8080);

constexpr int kBars = 24;
constexpr int kTakeRows = 4;
constexpr uint32_t kTickMs = 50;
constexpr uint32_t kSureMs = 3000;      // how long a second tap confirms

/* What the page shows; gone with it. The takes list is the folder's, read
 * when the list is opened and after every change to it. */
struct Page {
    lv_obj_t*   body = nullptr;
    lv_group_t* group = nullptr;
    PanelTab    tab = PanelTab::Sound;
    int32_t     height = 0, rowH = 31;
    bool        takes = false;          // REC: the list instead of the recorder
    lv_timer_t* timer = nullptr;
    lv_obj_t *  recKey = nullptr, *recMark = nullptr, *recText = nullptr, *clock = nullptr, *wave = nullptr;
    lv_obj_t *  takesText = nullptr, *hostText = nullptr;
    uint8_t     bars[kBars] = {};
    bool        wasOpen = false, wasPlaying = false;
    enum class Wait : uint8_t { None, List, Change } wait = Wait::None;
    std::vector<std::string> files;
    size_t      sel = 0;
    bool        listed = false;
    std::string note;                   // why the last request failed
    lv_obj_t*   sure = nullptr;         // the key a second tap confirms
    uint32_t    sureAt = 0;
};
Page s;
lv_obj_t* s_pill = nullptr;
lv_timer_t* s_pillTimer = nullptr;

ISoundPanel*  panel() { return crosspad::getPlatformServices().soundPanel; }
ISampleTools* tools() { return crosspad::getPlatformServices().sampleTools; }

void rebuild();

void clock_text(char* buf, size_t n)
{
    const auto st = tools() ? tools()->recStatus() : crosspad::RecStatus{};
    const uint32_t sec = st.sampleRate ? st.frames / st.sampleRate : 0;
    std::snprintf(buf, n, "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
}

/* ── The clock over the app, while a take goes on with the drawer shut ── */

void pill_tick(lv_timer_t*)
{
    if (!panel() || !panel()->takeOpen()) {
        if (s_pill) lv_obj_delete(s_pill);
        s_pill = nullptr;
        lv_timer_delete(s_pillTimer);
        s_pillTimer = nullptr;
        return;
    }
    if (statusbar_drawer_is_open()) {   // the drawer says it itself
        if (s_pill) lv_obj_add_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!s_pill) {
        s_pill = lv_label_create(lv_layer_top());
        lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_font(s_pill, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(s_pill, lv_color_white(), 0);
        lv_obj_set_style_bg_color(s_pill, lv_color_hex(0xB3141E), 0);
        lv_obj_set_style_bg_opa(s_pill, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(s_pill, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_hor(s_pill, CP_S(8), 0);
        lv_obj_set_style_pad_ver(s_pill, CP_S(2), 0);
        lv_obj_align(s_pill, LV_ALIGN_TOP_RIGHT, CP_S(-2), CP_S(2));
        lv_obj_add_event_cb(s_pill, [](lv_event_t*) { s_pill = nullptr; }, LV_EVENT_DELETE, nullptr);
    }
    lv_obj_remove_flag(s_pill, LV_OBJ_FLAG_HIDDEN);
    char t[24];
    sound_panel_rec_text(t, sizeof t);
    if (std::strcmp(lv_label_get_text(s_pill), t) != 0) lv_label_set_text(s_pill, t);
}

/* ── Rows ───────────────────────────────────────────────────────────── */

lv_obj_t* plain(lv_obj_t* parent, int32_t w, int32_t h)
{
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return o;
}

lv_obj_t* text(lv_obj_t* parent, const char* t, const lv_font_t* font, lv_color_t color)
{
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, t);
    return l;
}

lv_obj_t* row(const char* icon, const char* name, int32_t nameW = 70)
{
    lv_obj_t* r = plain(s.body, LV_PCT(100), CP_S(s.rowH));
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, CP_S(8), 0);
    lv_obj_set_width(text(r, icon, &lv_font_montserrat_16, CROSSPAD_THEME_PRIMARY), CP_S(20));
    lv_obj_t* l = text(r, name, &lv_font_montserrat_14, lv_color_white());
    lv_obj_set_width(l, CP_S(nameW));
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_height(l, lv_font_get_line_height(&lv_font_montserrat_14));
    return r;
}

lv_obj_t* value(lv_obj_t* r, const char* t)
{
    lv_obj_t* l = text(r, t, &lv_font_montserrat_14, kDim);
    lv_obj_set_flex_grow(l, 1);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    return l;
}

void reach(lv_obj_t* o)
{
    nav_focus_ring(o);
    if (s.group) lv_group_add_obj(s.group, o);
}

lv_obj_t* key(lv_obj_t* parent, const char* t, lv_event_cb_t cb, void* user)
{
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_style_radius(b, CP_S(8), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, kKey, 0);
    lv_obj_center(text(b, t, &lv_font_montserrat_14, lv_color_white()));
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    reach(b);
    return b;
}

void light(lv_obj_t* k, bool on)
{
    lv_obj_set_style_bg_color(k, on ? CROSSPAD_THEME_PRIMARY : kKey, 0);
    lv_obj_set_style_text_color(lv_obj_get_child(k, 0), on ? lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY) : lv_color_white(), 0);
}

lv_obj_t* toggle(lv_obj_t* r, bool on)
{
    lv_obj_t* sw = lv_switch_create(r);
    lv_obj_set_size(sw, CP_S(40), CP_S(20));
    lv_obj_set_ext_click_area(sw, CP_S(10));
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    if (s.group) lv_group_add_obj(s.group, sw);
    return sw;
}

/// Keys that switch sources, any number of them on at once.
void sources(const char* icon, const char* name, bool rec)
{
    static const char* const kNames[] = {"App", "Mic", "Line", "PC"};
    lv_obj_t* r = row(icon, name);
    const int n = rec ? (int)SoundSource::Count : (int)SoundSource::Host;
    for (int i = 0; i < n; ++i) {
        const auto src = (SoundSource)i;
        lv_obj_t* k = key(r, kNames[i], [](lv_event_t* e) {
            const auto code = (uintptr_t)lv_event_get_user_data(e);
            const auto src = (SoundSource)(code & 0xF);
            bool on;
            if (code & 0x10) {
                on = !panel()->recSource(src);
                panel()->setRecSource(src, on);
            } else {
                on = !panel()->hostSend(src);
                panel()->setHostSend(src, on);
            }
            light(lv_event_get_target_obj(e), on);
        }, (void*)(uintptr_t)(i | (rec ? 0x10 : 0)));
        lv_obj_set_flex_grow(k, 1);
        lv_obj_set_height(k, CP_S(s.rowH - 5));
        light(k, rec ? panel()->recSource(src) : panel()->hostSend(src));
    }
}

struct Level {
    float (ISoundPanel::*get)() const;
    void (ISoundPanel::*set)(float);
};
constexpr Level kSend{&ISoundPanel::hostSendLevel, &ISoundPanel::setHostSendLevel};
constexpr Level kHost{&ISoundPanel::hostLevel, &ISoundPanel::setHostLevel};
constexpr Level kRec{&ISoundPanel::recLevel, &ISoundPanel::setRecLevel};

void level(const char* icon, const char* name, const Level& which)
{
    lv_obj_t* r = row(icon, name);
    lv_obj_t* sl = lv_slider_create(r);
    lv_obj_remove_style_all(sl);
    lv_obj_set_height(sl, CP_S(8));
    lv_obj_set_flex_grow(sl, 1);
    lv_slider_set_range(sl, 0, 100);
    const int v = (int)((panel()->*which.get)() * 100.0f + 0.5f);
    lv_slider_set_value(sl, v, LV_ANIM_OFF);
    for (auto part : {LV_PART_MAIN, LV_PART_INDICATOR, LV_PART_KNOB}) {
        lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, part);
        lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, part);
    }
    lv_obj_set_style_bg_color(sl, kKey, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, CROSSPAD_THEME_PRIMARY, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, CP_S(5), LV_PART_KNOB);
    for (auto st : {LV_STATE_EDITED, LV_STATE_PRESSED})
        lv_obj_set_style_bg_color(sl, CROSSPAD_THEME_PRIMARY, (lv_style_selector_t)LV_PART_KNOB | (lv_style_selector_t)st);
    lv_obj_add_flag(sl, LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_set_ext_click_area(sl, CP_S(14));
    lv_obj_t* l = text(r, "", &lv_font_montserrat_14, kDim);
    lv_obj_set_width(l, CP_S(40));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text_fmt(l, "%d%%", v);
    lv_obj_add_event_cb(sl, [](lv_event_t* e) {
        lv_obj_t* sl = lv_event_get_target_obj(e);
        const auto* which = static_cast<const Level*>(lv_event_get_user_data(e));
        const int v = (int)lv_slider_get_value(sl);
        (panel()->*which->set)((float)v / 100.0f);
        lv_label_set_text_fmt(lv_obj_get_sibling(sl, 1), "%d%%", v);
    }, LV_EVENT_VALUE_CHANGED, const_cast<Level*>(&which));
    reach(sl);
}

/// A row that is one key: @p name, and what it leads to on the right.
lv_obj_t* link(const char* icon, const char* name, const char* right, lv_event_cb_t cb, void* user = nullptr)
{
    lv_obj_t* r = row(icon, name, 150);
    value(r, right);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(r, CP_S(6), 0);
    lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, user);
    reach(r);
    return r;
}
lv_obj_t* right_of(lv_obj_t* r) { return lv_obj_get_child(r, 2); }

/// True on the second tap of @p k within kSureMs; the first one asks.
bool sure(lv_obj_t* k, lv_obj_t* label, const char* ask)
{
    if (s.sure == k && lv_tick_elaps(s.sureAt) < kSureMs) return true;
    s.sure = k;
    s.sureAt = lv_tick_get();
    lv_label_set_text(label, ask);
    return false;
}

/* ── USB ────────────────────────────────────────────────────────────── */

const char* host_text()
{
    switch (panel()->soundCard()) {
        case SoundCard::Unavailable: return "Not in this app";
        case SoundCard::Off:         return "Off";
        case SoundCard::On:          break;
    }
    if (!panel()->hostConnected()) return "No computer";
    const char* n = panel()->hostName();
    return n && *n ? n : "Connected";
}

/// Audio or serial: live, the board off USB for a moment.
void mode_clicked(lv_event_t* e)
{
    static bool s_card;
    s_card = lv_event_get_user_data(e) != nullptr;
    if (s_card == (panel()->soundCard() == SoundCard::On)) return;
    lv_label_set_text(s.hostText, "Switching");
    /* After a frame that shows it. */
    lv_timer_t* t = lv_timer_create([](lv_timer_t*) {
        if (!panel()->setSoundCard(s_card)) ui_toast_show("USB switches at the next start", 3000, UI_TOAST_INFO);
        if (s.body && s.tab == PanelTab::Usb) rebuild();
    }, 80, nullptr);
    lv_timer_set_repeat_count(t, 1);
}

/// The USB profiles as Settings has them, and the card as a drive.
void build_modes()
{
    const SoundCard card = panel()->soundCard();
    lv_obj_t* r = row(LV_SYMBOL_USB, "USB mode", 80);
    auto add = [&](const char* name, lv_event_cb_t cb, void* user, bool on) {
        lv_obj_t* k = key(r, name, cb, user);
        lv_obj_set_flex_grow(k, 1);
        lv_obj_set_height(k, CP_S(s.rowH - 5));
        light(k, on);
    };
    if (card != SoundCard::Unavailable) add("Audio", mode_clicked, (void*)1, card == SoundCard::On);
    add("Serial", mode_clicked, nullptr, card != SoundCard::On);
    if (getGuiPlatform().usbTransferSupported()) {
        add("Drive", [](lv_event_t* e) {
            lv_obj_t* k = lv_event_get_target_obj(e);
            if (sure(k, lv_obj_get_child(k, 0), "Sure?")) getGuiPlatform().requestUsbTransfer();
        }, nullptr, false);
    }
}

void build_usb()
{
    s.rowH = std::min<int32_t>(34, s.height / 5);
    build_modes();
    s.hostText = value(row(LV_SYMBOL_AUDIO, "Sound card", 90), host_text());
    const uint32_t from = lv_obj_get_child_count(s.body);
    sources(LV_SYMBOL_UPLOAD, "Send", false);
    level(LV_SYMBOL_VOLUME_MID, "Level", kSend);
    level(LV_SYMBOL_DOWNLOAD, "From PC", kHost);
    if (panel()->soundCard() == SoundCard::On) return;
    for (uint32_t i = from; i < lv_obj_get_child_count(s.body); ++i)     // set, but nothing hears it now
        lv_obj_set_style_opa(lv_obj_get_child(s.body, (int32_t)i), LV_OPA_40, 0);
}

/* ── REC ────────────────────────────────────────────────────────────── */

void wave_draw(lv_event_t* e)
{
    lv_obj_t* o = lv_event_get_target_obj(e);
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = CP_S(1);
    d.bg_color = panel()->takeOpen() && !panel()->waitingForSound() ? kRed : lv_color_hex(0x5A5A5A);
    const int32_t w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    for (int i = 0; i < kBars; ++i) {
        const int32_t x = a.x1 + w * i / kBars;
        const int32_t bar = std::max<int32_t>(CP_S(3), h * s.bars[i] / 255);
        const lv_area_t b = {x, a.y1 + (h - bar) / 2, x + w / kBars - CP_S(3), a.y1 + (h - bar) / 2 + bar - 1};
        lv_draw_rect(layer, &d, &b);
    }
}

void paint_rec()
{
    const bool open = panel()->takeOpen();
    lv_obj_set_style_bg_color(s.recKey, open ? lv_color_white() : kRed, 0);
    lv_obj_set_style_radius(s.recMark, open ? CP_S(2) : LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s.recMark, open ? lv_color_hex(0xD42A2A) : lv_color_hex(0x1A0305), 0);
    lv_label_set_text(s.recText, open ? "STOP" : "REC");
    lv_obj_set_style_text_color(s.clock, open ? kPink : kDim, 0);
}

void rec_clicked(lv_event_t*)
{
    if (panel()->takeOpen()) {
        panel()->stopTake();
        return;
    }
    if (!panel()->startTake()) {
        lv_label_set_text(s.takesText, "Nothing to record");
        return;
    }
    s.note.clear();
    s.wasOpen = true;
    paint_rec();
    if (!s_pillTimer) s_pillTimer = lv_timer_create(pill_tick, 250, nullptr);
}

void build_recorder()
{
    constexpr int32_t kKeyH = 40;
    s.rowH = std::min<int32_t>(30, (s.height - kKeyH - 4) / 4);
    lv_obj_t* r = plain(s.body, LV_PCT(100), CP_S(kKeyH + 4));
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, CP_S(10), 0);

    s.recKey = lv_button_create(r);
    lv_obj_remove_style_all(s.recKey);
    lv_obj_set_size(s.recKey, CP_S(96), CP_S(kKeyH - 4));
    lv_obj_set_style_radius(s.recKey, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s.recKey, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(s.recKey, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s.recKey, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s.recKey, CP_S(7), 0);
    s.recMark = plain(s.recKey, CP_S(12), CP_S(12));
    lv_obj_remove_flag(s.recMark, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(s.recMark, LV_OPA_COVER, 0);
    s.recText = text(s.recKey, "", &lv_font_montserrat_16, lv_color_hex(0x1A0305));
    lv_obj_add_event_cb(s.recKey, rec_clicked, LV_EVENT_CLICKED, nullptr);
    reach(s.recKey);

    s.wave = plain(r, CP_S(10), CP_S(30));
    lv_obj_set_flex_grow(s.wave, 1);
    lv_obj_add_event_cb(s.wave, wave_draw, LV_EVENT_DRAW_MAIN, nullptr);
    char t[16];
    clock_text(t, sizeof t);
    s.clock = text(r, panel()->takeOpen() ? t : "0:00", &lv_font_montserrat_14, kDim);
    lv_obj_set_width(s.clock, CP_S(44));
    lv_obj_set_style_text_align(s.clock, LV_TEXT_ALIGN_RIGHT, 0);

    sources(LV_SYMBOL_AUDIO, "Record", true);
    level(LV_SYMBOL_VOLUME_MID, "Level", kRec);

    lv_obj_t* o = row(LV_SYMBOL_BELL, "Start on sound", 150);
    value(o, "");
    lv_obj_t* sw = toggle(o, panel()->recOnSound());
    lv_obj_add_event_cb(sw, [](lv_event_t* e) {
        panel()->setRecOnSound(lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED));
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    s.takesText = right_of(link(LV_SYMBOL_LIST, "Takes", s.note.empty() ? LV_SYMBOL_RIGHT : s.note.c_str(), [](lv_event_t*) {
        if (panel()->takeOpen()) { lv_label_set_text(s.takesText, "Stop first"); return; }
        s.takes = true;
        s.sel = 0;
        s.listed = false;
        lv_async_call([](void*) { if (s.body) rebuild(); }, nullptr);
    }));
    s.wasOpen = panel()->takeOpen();
    paint_rec();
}

/* ── The takes ──────────────────────────────────────────────────────── */

std::string leaf(const std::string& path)
{
    const size_t a = path.find_last_of('/') + 1;
    return path.substr(a, path.size() - a - (path.size() - a > 4 ? 4 : 0));
}

void rebuild_soon() { lv_async_call([](void*) { if (s.body) rebuild(); }, nullptr); }

void take_play(size_t i)
{
    ISampleTools* t = tools();
    const bool same = i == s.sel && t->previewing();
    s.sel = i;
    t->stopPreview();
    if (!same) t->preview(s.files[i], 0, 0, false);
    rebuild_soon();
}

void take_key(lv_event_t* e)
{
    const auto what = (uintptr_t)lv_event_get_user_data(e);
    lv_obj_t* k = lv_event_get_target_obj(e);
    ISampleTools* t = tools();
    if (what == 0 || what == 1) {
        if (what == 0 && s.sel > 0) --s.sel;
        if (what == 1 && s.sel + 1 < s.files.size()) ++s.sel;
        t->stopPreview();
        rebuild_soon();
        return;
    }
    if (s.wait != Page::Wait::None || s.sel >= s.files.size()) return;
    if (what == 2) {
        t->stopPreview();
        /* The drawer may be shut under the keyboard: the name is then given,
         * and the list read again when it is next opened. */
        static std::string file;
        file = s.files[s.sel];
        ui_text_prompt("Name of the take", leaf(file).c_str(), UI_TEXT_REQUIRED, 32, [](bool ok, const char* name, void*) {
            if (ok && tools()->requestRename(file, name) && s.body) s.wait = Page::Wait::Change;
        }, nullptr);
        return;
    }
    if (!sure(k, lv_obj_get_child(k, 0), "Sure?")) return;
    t->stopPreview();
    if (t->requestDelete(s.files[s.sel])) s.wait = Page::Wait::Change;
}

void build_takes()
{
    s.rowH = s.height / (kTakeRows + 2);
    link(LV_SYMBOL_LEFT, "Back", s.note.c_str(), [](lv_event_t*) {
        tools()->stopPreview();
        s.takes = false;
        s.note.clear();
        rebuild_soon();
    });
    if (s.files.empty()) {
        row(" ", s.listed ? "No takes yet" : "Reading the card", 200);
        return;
    }
    if (s.sel >= s.files.size()) s.sel = s.files.size() - 1;
    /* The selected take stays second from the top where there is one over it. */
    size_t first = s.sel ? s.sel - 1 : 0;
    if (first + kTakeRows > s.files.size()) first = s.files.size() > kTakeRows ? s.files.size() - kTakeRows : 0;
    const bool playing = tools()->previewing();
    for (size_t i = first; i < s.files.size() && i < first + kTakeRows; ++i) {
        const bool here = i == s.sel;
        lv_obj_t* r = link(here && playing ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY, leaf(s.files[i]).c_str(), "",
                           [](lv_event_t* e) { take_play((size_t)(uintptr_t)lv_event_get_user_data(e)); }, (void*)(uintptr_t)i);
        lv_obj_set_width(lv_obj_get_child(r, 1), CP_S(250));
        lv_obj_add_flag(right_of(r), LV_OBJ_FLAG_HIDDEN);
        if (!here) continue;
        lv_obj_set_style_text_color(lv_obj_get_child(r, 1), CROSSPAD_THEME_PRIMARY, 0);
        lv_obj_t* k = plain(s.body, LV_PCT(100), CP_S(s.rowH));
        lv_obj_set_flex_flow(k, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(k, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(k, CP_S(5), 0);
        static const char* const kKeys[] = {LV_SYMBOL_UP, LV_SYMBOL_DOWN, "Rename", "Delete"};
        for (int b = 0; b < 4; ++b) {
            lv_obj_t* o = key(k, kKeys[b], take_key, (void*)(uintptr_t)b);
            lv_obj_set_flex_grow(o, b < 2 ? 2 : 3);
            lv_obj_set_height(o, CP_S(s.rowH - 3));
            if (b == 3) lv_obj_set_style_text_color(lv_obj_get_child(o, 0), kPink, 0);
        }
    }
    s.wasPlaying = playing;
}

/// The list as the card has it: the last take first, then by name.
void list_arrived()
{
    s.files = tools()->recordings();
    const std::string last = tools()->recStatus().file;
    const auto it = std::find(s.files.begin(), s.files.end(), last);
    if (it != s.files.end()) std::rotate(s.files.begin(), it, it + 1);
    s.listed = true;
}

/* ── The page ───────────────────────────────────────────────────────── */

void tick(lv_timer_t*)
{
    ISampleTools* t = tools();
    if (s.tab == PanelTab::Usb) {
        if (std::strcmp(lv_label_get_text(s.hostText), host_text()) != 0) lv_label_set_text(s.hostText, host_text());
        return;
    }
    if (!t) return;
    if (s.takes) {
        if (s.wait == Page::Wait::None && !s.listed && t->job() != ToolJob::Busy && t->requestRecordings())
            s.wait = Page::Wait::List;
        else if (s.wait != Page::Wait::None && t->job() != ToolJob::Busy) {
            const bool ok = t->job() == ToolJob::Ready;
            if (s.wait == Page::Wait::Change) {
                s.note = ok ? "" : t->jobResult();
                s.listed = false;
            } else {
                list_arrived();
            }
            s.wait = Page::Wait::None;
            if (s.listed) rebuild();
        } else if (s.wasPlaying != t->previewing()) {
            rebuild();
        }
        return;
    }
    float l = 0.0f, r = 0.0f;
    t->peaks(l, r);
    std::memmove(s.bars, s.bars + 1, kBars - 1);
    s.bars[kBars - 1] = (uint8_t)(std::min(1.0f, std::max(l, r)) * 255.0f);
    lv_obj_invalidate(s.wave);
    const bool open = panel()->takeOpen();
    if (open) {
        char c[16];
        clock_text(c, sizeof c);
        const char* show = panel()->waitingForSound() ? "wait" : c;
        if (std::strcmp(lv_label_get_text(s.clock), show) != 0) lv_label_set_text(s.clock, show);
    }
    if (open == s.wasOpen) return;
    s.wasOpen = open;
    paint_rec();
    if (open) return;
    const auto st = t->recStatus();             // it ended: what came of it
    s.note = !st.error.empty() ? st.error : st.file.empty() ? "Nothing recorded" : "";
    if (!s.note.empty()) { lv_label_set_text(s.takesText, s.note.c_str()); return; }
    s.takes = true;
    s.sel = 0;
    s.listed = false;
    rebuild();
}

void rebuild()
{
    /* The focus goes to the same place of the new rows, and to the first when
     * they are fewer. The tabs and the close key stay in the group: the rows
     * are put before them. */
    std::vector<lv_obj_t*> rest;
    uint32_t at = 0;
    if (s.group) {
        const uint32_t n = lv_group_get_obj_count(s.group);
        lv_obj_t* focused = lv_group_get_focused(s.group);
        for (uint32_t i = 0; i < n; ++i) {
            lv_obj_t* o = lv_group_get_obj_by_index(s.group, i);
            if (o == focused) at = i;
            lv_obj_t* p = o;
            while (p && p != s.body) p = lv_obj_get_parent(p);
            if (!p) rest.push_back(o);
        }
        lv_group_remove_all_objs(s.group);
    }
    s.sure = nullptr;
    s.recKey = s.recMark = s.recText = s.clock = s.wave = s.takesText = s.hostText = nullptr;
    lv_obj_clean(s.body);
    if (s.tab == PanelTab::Usb) build_usb();
    else if (s.takes)           build_takes();
    else                        build_recorder();
    if (!s.group) return;
    for (lv_obj_t* o : rest) lv_group_add_obj(s.group, o);
    const uint32_t n = lv_group_get_obj_count(s.group);
    if (n) lv_group_focus_obj(lv_group_get_obj_by_index(s.group, at < n ? at : 0));
}

} // namespace

bool sound_panel_available() { return panel() != nullptr && tools() != nullptr; }

bool sound_panel_recording() { return panel() != nullptr && panel()->takeOpen(); }

void sound_panel_open_page(lv_obj_t* body, lv_group_t* group, PanelTab tab, int32_t height)
{
    sound_panel_close_page();
    s.body = body;
    s.group = group;
    s.tab = tab;
    s.height = height;
    if (tab == PanelTab::Rec) panel()->listen(true);
    rebuild();
    s.timer = lv_timer_create(tick, tab == PanelTab::Rec ? kTickMs : 500, nullptr);
}

void sound_panel_close_page()
{
    if (!s.body) return;
    if (s.timer) lv_timer_delete(s.timer);
    if (s.tab == PanelTab::Rec) {
        if (s.takes) tools()->stopPreview();
        panel()->listen(false);
    }
    s = Page{};
}

void sound_panel_rec_text(char* buf, size_t n)
{
    if (!panel() || !panel()->takeOpen()) { std::snprintf(buf, n, "REC"); return; }
    char c[16];
    clock_text(c, sizeof c);
    std::snprintf(buf, n, "%s %s", LV_SYMBOL_STOP, panel()->waitingForSound() ? "wait" : c);
}

} // namespace crosspad_gui

#endif // USE_LVGL
