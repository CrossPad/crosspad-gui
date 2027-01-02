// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "launcher_internal.h"
#include "crosspad-gui/launcher/LauncherList.hpp"

#include <algorithm>
#include <cstring>
#include <memory>

#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/ui_wifi_bars.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/fw/fw_icons.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad/pad/IPadLogicHandler.hpp"
#include "crosspad/pad/PadManager.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad/status/CrosspadStatus.hpp"
#include "../fw/fw_text.h"

namespace crosspad_gui {

namespace launcher {

const Place kPlace[kPlaces] = {
    {"Store", LV_SYMBOL_DOWNLOAD, LauncherAct::Store},
    {"Updates", LV_SYMBOL_REFRESH, LauncherAct::Updates},
    {"Wi-Fi", LV_SYMBOL_WIFI, LauncherAct::Wifi},
    {"Setup", LV_SYMBOL_SETTINGS, LauncherAct::Setup},
};

namespace {

constexpr char kPadLogicName[] = "LauncherHome";
constexpr uint32_t kTickMs = 50;
constexpr uint32_t kRefreshMs = 250;            // the line, the corner, the card's answers
constexpr uint32_t kBlinkMs = 500;
constexpr uint32_t kIndevSettleMs = 300;        // after this an input that reads as let go is let go
constexpr uint32_t kNoColor = UINT32_MAX;
constexpr uint32_t kDimPercent = 38;            // a firmware on the card, against one that is ready

struct Home {
    LauncherHooks hooks;
    LauncherModel model;
    LauncherRules rules;
    uint32_t shown = 0;                         // what the view was built from
    lv_obj_t* root = nullptr;
    lv_group_t* group = nullptr;
    lv_timer_t* timer = nullptr;
    uint32_t backToken = 0;
    uint32_t openedAt = 0;
    uint32_t refreshedAt = 0;
    LauncherView built = kLauncherViewDefault;
    char failed[crosspad::kFwKitMax] = {};      // did not start
    bool iconsWaiting = true;
    int quiet = 0;
    bool down = false;                          // a press this view saw
    bool clickOk = false;
    bool held = false;                          // this press was a long press already
    bool rebuildAsked = false;
    bool rebuildDue = false;                    // once the press that is on ends
    bool touched = false;
    char pressed[crosspad::kFwKitMax] = {};     // the firmware under it when it began, "": none
    bool settled = false;
    uint32_t leds[kLauncherPads];
};
Home* s;

void refresh_view();

// ── Pads ────────────────────────────────────────────────────────────────────

/// Runs on the LVGL thread; one call for each press and release, in order.
void pad_event(void* p) {
    const auto v = reinterpret_cast<uintptr_t>(p);
    if (!s) return;
    cover_changed();
    const auto pad = static_cast<uint8_t>(v & 0xF);
    const uint32_t now = lv_tick_get();
    act((v & 0x10) ? s->rules.padDown(pad, now) : s->rules.padUp(pad, now));
    if (s) refresh_view();
}

class HomePadLogic final : public crosspad::IPadLogicHandler {
public:
    void onActivate(crosspad::PadManager&) override {}
    void onDeactivate(crosspad::PadManager& pm) override {
        for (uint8_t i = 0; i < kLauncherPads; ++i) pm.clearPadColor(i);
    }
    bool buttonsOnly() const override { return true; }
    void onPadPress(crosspad::PadManager&, uint8_t pad, uint8_t) override { post(pad, true); }
    void onPadRelease(crosspad::PadManager&, uint8_t pad) override { post(pad, false); }
    void onPadPressure(crosspad::PadManager&, uint8_t, uint8_t) override {}

private:
    static void post(uint8_t pad, bool down) {   // pad task -> LVGL task
        getGuiPlatform().postToGui(pad_event, reinterpret_cast<void*>(static_cast<uintptr_t>((pad & 0xF) | (down ? 0x10 : 0))));
    }
};

uint32_t dimmed(uint32_t c, uint32_t percent) {
    const auto part = [&](int shift) { return ((c >> shift & 0xFF) * percent / 100) << shift; };
    return part(16) | part(8) | part(0);
}

uint32_t rgb(lv_color_t c) { return lv_color_to_u32(c) & 0xFFFFFF; }

uint32_t led_of(uint8_t pad) {
    if (!s->rules.idle() || s->rules.view() == LauncherView::List) return 0;
    if (pad >= kPlacePad) {
        if (pad == kPlacePad + 3) return 0x8F98A3;
        return pad == kPlacePad + 1 && launcherNewCount(s->model) ? rgb(kNew) : kPlaceColor;
    }
    if (s->rules.view() != LauncherView::Pads) return 0;
    if (s->rules.isAllPad(pad)) return rgb(CROSSPAD_THEME_PRIMARY);
    const int i = s->rules.fwOnPad(pad);
    if (i < 0) return 0;
    const LauncherFw& fw = s->model.fw[i];
    uint32_t c = fw.color;
    if (!c) {
        const Icon* icon = pads_icon(pad);
        c = icon && icon->dsc ? icon->color : rgb(CROSSPAD_THEME_PRIMARY);
    }
    if (!fw.ready) c = dimmed(c, kDimPercent);
    if (fw.newVersion[0] && (lv_tick_get() / kBlinkMs) % 2 == 0) c = rgb(kNew);
    return c;
}

void leds_refresh() {
    auto& pm = crosspad::getPadManager();
    if (pm.getActivePadLogic() != kPadLogicName) {   // someone else's now: all again when they come back
        std::fill(std::begin(s->leds), std::end(s->leds), kNoColor);
        return;
    }
    for (uint8_t i = 0; i < kLauncherPads; ++i) {
        const uint32_t c = led_of(i);
        if (c == s->leds[i]) continue;
        s->leds[i] = c;
        pm.setPadColor(i, static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c));
    }
}

// ── The view ────────────────────────────────────────────────────────────────

/// Of everything a view draws once: a change builds it again.
uint32_t shown_hash() {
    uint32_t h = 2166136261u;
    const auto add = [&h](const void* p, size_t n) {
        for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 16777619u;
    };
    const auto text = [&add](const char* t) { add(t, strlen(t) + 1); };
    for (size_t i = 0; i < s->rules.count(); ++i) {
        const LauncherFw& f = s->model.fw[i];
        text(f.id);
        text(f.name);
        text(f.version);
        text(f.pkg);
        text(f.newVersion);
        const uint8_t rest[] = {f.pad, f.ready, f.lastUsed, f.recent};
        add(rest, sizeof rest);
    }
    text(s->failed);
    return h;
}

void refresh_view() {
    if (s->built == LauncherView::Pads) pads_refresh();
    else if (s->built == LauncherView::Shelf) shelf_refresh();
    else list_refresh();
}

void view_destroy() {
    Quiet quiet;
    pads_destroy();
    shelf_destroy();
    list_destroy();
    lv_obj_clean(s->root);
}

void view_build() {
    const bool same = s->built == s->rules.view() && s->shown != 0;   // others came or went: the encoder stays where it is
    const int focused = same && s->built == LauncherView::Pads ? pads_focused() : -1;
    view_destroy();
    s->built = s->rules.view();
    s->shown = shown_hash();
    s->down = false;
    s->rebuildDue = false;
    const int32_t w = cp_unscale(lv_obj_get_content_width(s->root)), h = cp_unscale(lv_obj_get_content_height(s->root));
    if (s->built == LauncherView::List) list_build(s->root, w, h);
    else if (s->built == LauncherView::Shelf) shelf_build(s->root, w, same);
    else pads_build(s->root, w, h, focused);
    leds_refresh();
}

void rebuild_cb(void*) {
    if (!s) return;
    s->rebuildAsked = false;
    view_build();
}

/// Next in the LVGL loop: it is asked for from the events of what goes.
void rebuild() {
    if (s->rebuildAsked) return;
    s->rebuildAsked = true;
    lv_async_call(rebuild_cb, nullptr);
}

void on_root_event(lv_event_t* e) {
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) {
        if (!turned()) return;
        s->touched = true;
        s->rules.otherInput();
    } else {
        const LauncherInput in = input_of(lv_event_get_indev(e));
        if (code == LV_EVENT_PRESSED) {
            cover_changed();
            s->down = s->touched = true;
            s->held = false;
            lv_obj_t* o = lv_event_get_target_obj(e);
            const int fw = s->built == LauncherView::Shelf ? shelf_fw_at(o) : pads_fw_at(o);   // the list looks itself
            fw_text::copy(s->pressed, fw >= 0 ? s->model.fw[fw].id : "", sizeof s->pressed);
            s->rules.press(in);
        } else {   // released, or lost: the click, when there is one, comes after this
            s->clickOk = code == LV_EVENT_RELEASED && s->down && !s->held && s->rules.clickCounts(in);
            s->down = false;
            s->rules.release(in);
        }
    }
    refresh_view();
}

/// A press that ended before LVGL had read it never is one here: what is let
/// go a moment after the screen came is not "held since power-up" any more.
void settle_inputs(uint32_t now) {
    if (s->settled || now - s->openedAt < kIndevSettleMs) return;
    s->settled = true;
    for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
        if (lv_indev_get_state(i) == LV_INDEV_STATE_RELEASED) s->rules.release(input_of(i));
}

void tick_cb(lv_timer_t*) {
    const uint32_t now = lv_tick_get();
    cover_changed();
    settle_inputs(now);
    if (s->rebuildDue && !s->down) view_build();
    act(s->rules.tick(now));
    if (!s) return;   // the launcher closed the home from its hook
    leds_refresh();
    list_tick();
    const bool due = now - s->refreshedAt >= kRefreshMs;
    if (due || s->iconsWaiting) {   // an icon is shown as soon as the card has given it
        fw_views_poll();
        const bool pads = pads_icons_retry(), shelf = shelf_icons_retry(), list = list_icons_retry(), page = pages_icons_retry();
        s->iconsWaiting = pads || shelf || list || page;
    }
    if (!due) return;
    s->refreshedAt = now;
    refresh_view();
    pages_refresh();
}

bool on_back(void*) {
    if (!s) return false;
    s->rules.otherInput();
    if (s->rules.listOnce()) leave_list_once();
    refresh_view();
    return true;   // there is nothing behind the launcher
}

} // namespace

// ── For the views ───────────────────────────────────────────────────────────

const LauncherModel& model() { return s->model; }
LauncherRules& rules() { return s->rules; }
const LauncherHooks& hooks() { return s->hooks; }
lv_group_t* home_group() { return s->group; }
lv_obj_t* home_root() { return s->root; }
bool failed(const LauncherFw& fw) { return s->failed[0] && strcmp(s->failed, fw.id) == 0; }
void set_failed(const LauncherFw& fw) {
    fw_text::copy(s->failed, fw.id, sizeof s->failed);
    view_build();
}

Quiet::Quiet() { ++s->quiet; }
Quiet::~Quiet() { --s->quiet; }

void watch_input(lv_obj_t* obj) { lv_obj_add_flag(obj, LV_OBJ_FLAG_EVENT_BUBBLE); }

LauncherInput input_of(lv_indev_t* in) {
    return in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER ? LauncherInput::Touch : LauncherInput::Encoder;
}

bool click_ok() { return s && s->clickOk; }

bool hold_ok(lv_event_t* e) {
    lv_indev_t* in = lv_event_get_indev(e);
    if (!s->rules.holdCounts(input_of(in))) return false;
    s->held = true;
    s->down = false;   // no RELEASED comes after this
    s->rules.release(input_of(in));
    if (in) lv_indev_wait_release(in);
    lv_obj_remove_state(lv_event_get_current_target_obj(e), LV_STATE_PRESSED);
    return true;
}

bool was_pressed(int fw) { return strcmp(s->pressed, fw >= 0 ? s->model.fw[fw].id : "") == 0; }

bool touched() { return s->touched; }

bool turned() {
    lv_indev_t* in = lv_indev_active();
    return s && s->quiet == 0 && in && lv_indev_get_type(in) == LV_INDEV_TYPE_ENCODER;
}

void cover_changed() {
    const bool covered = launcher_page_is_open() || (nav_group() && nav_group() != s->group);
    if (covered == s->rules.covered()) return;
    s->rules.setCovered(covered);
    s->down = false;   // the end of a press that is on goes to what is over the home
}

void leave_list_once() {
    if (s->rules.closeListOnce()) rebuild();
}

void act(const LauncherAction& a) {
    const LauncherHooks& h = s->hooks;
    const LauncherFw* fw = a.fw >= 0 && static_cast<size_t>(a.fw) < s->model.count ? &s->model.fw[a.fw] : nullptr;
    const auto call = [&h](void (*f)(void*)) { if (f) f(h.user); };
    switch (a.act) {
        case LauncherAct::None: return;
        case LauncherAct::Start:
            if (!fw || !h.start) return;
            s->rules.setStarting(true);
            if (!h.start(*fw, a.byItself, h.user) && s) s->rules.setStarting(false);
            break;
        case LauncherAct::Options:
            if (fw && h.options) h.options(*fw, h.user);
            break;
        case LauncherAct::OpenList:
            s->rules.openListOnce();
            rebuild();
            break;
        case LauncherAct::Store:   call(h.store); break;
        case LauncherAct::Updates: call(h.updates); break;
        case LauncherAct::Wifi:    call(h.wifi); break;
        case LauncherAct::Setup:   call(h.setup); break;
    }
    if (s) refresh_view();
}

lv_color_t tone_color(LauncherTone tone) {
    return tone == LauncherTone::Primary ? CROSSPAD_THEME_PRIMARY : tone == LauncherTone::New ? kNew : kText;
}

static bool wifi_allowed() {
    const auto* cfg = crosspad::CrosspadSettings::getInstance();
    return cfg && cfg->wireless.enableWiFi;
}

void place_sub(uint8_t place, char* out, size_t n) {
    out[0] = '\0';
    if (place == 1) launcherUpdatesShort(s->model, out, n);
    if (place != 2) return;
    const auto state = static_cast<crosspad::WifiLinkState>(platformStatus().wifiState);
    fw_text::copy(out, !wifi_allowed() ? "off" : state == crosspad::WifiLinkState::Up ? "on" : "", n);
}

void Corner::create(lv_obj_t* parent, int32_t w, int32_t down) {
    wifi = ui_wifi_bars_create(parent);
    lv_obj_set_pos(wifi, CP_S(w - 54), CP_S(6 + down));
    battery = lv_label_create(parent);
    lv_obj_set_style_text_font(battery, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(battery, kText, 0);
    lv_obj_set_pos(battery, CP_S(w - 30), CP_S(4 + down));
    lv_label_set_text(battery, "");
    update();
}

void Corner::update() {
    const auto& status = platformStatus();
    ui_wifi_bars_update(wifi, wifi_allowed(), static_cast<crosspad::WifiLinkState>(status.wifiState),
                        status.wifiRssi, lv_tick_get());
    const int8_t pct = status.batteryPct;
    const bool none = pct < 0 || getGuiPlatform().getPowerSource().noBattery;
    cp_label_text(battery, none ? "" : cp_battery_symbol(static_cast<uint8_t>(pct), status.batteryLow));
    cp_style_color(battery, LV_STYLE_TEXT_COLOR, status.batteryLow ? lv_palette_main(LV_PALETTE_RED) : kText);
}

lv_obj_t* text_line(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, int32_t x, int32_t y, int32_t w,
                    lv_text_align_t align) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, align, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(l, CP_S(x), CP_S(y));
    lv_obj_set_size(l, CP_S(w), lv_font_get_line_height(font));
    lv_label_set_text(l, "");
    return l;
}

void line_text(lv_obj_t* line, const char* text) {
    uintptr_t h = 2166136261u;
    for (const char* t = text; *t; ++t) h = (h ^ static_cast<uint8_t>(*t)) * 16777619u;
    if (reinterpret_cast<uintptr_t>(lv_obj_get_user_data(line)) == h) return;
    lv_obj_set_user_data(line, reinterpret_cast<void*>(h));
    lv_label_set_text(line, text);
}

/// Every size of ours has the same letters.
static bool has_letter(uint32_t letter) {
    lv_font_glyph_dsc_t g;
    return lv_font_get_glyph_dsc(&lv_font_montserrat_14, &g, letter, 0) && !g.is_placeholder;
}

bool shown_text(const char* text, char* out, size_t n) { return launcherShownText(text, out, n, has_letter); }
void shown_name(const LauncherFw& fw, char* out, size_t n) { launcherShownName(fw, out, n, has_letter); }

const lv_font_t* font_for(const char* text, int32_t w, const lv_font_t* big, const lv_font_t* small) {
    lv_point_t size;
    lv_text_get_size(&size, text, big, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x <= CP_S(w) ? big : small;
}

// ── Icons ───────────────────────────────────────────────────────────────────

void Icon::create(lv_obj_t* parent, int32_t x, int32_t y, int32_t side, const lv_font_t* font) {
    large = side > static_cast<int32_t>(crosspad::kFwIconSide);
    img = lv_image_create(parent);
    letter = lv_label_create(parent);
    for (lv_obj_t* o : {img, letter}) {
        lv_obj_set_pos(o, CP_S(x), CP_S(y));
        lv_obj_set_size(o, CP_S(side), CP_S(side));
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_set_style_radius(letter, CP_S(side / 8), 0);
    lv_obj_set_style_bg_color(letter, kLine, 0);
    lv_obj_set_style_bg_opa(letter, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(letter, font, 0);
    lv_obj_set_style_text_color(letter, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_set_style_text_align(letter, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(letter, LV_MAX((CP_S(side) - lv_font_get_line_height(font)) / 2, 0), 0);
    lv_label_set_text(letter, "");
}

/// A pad's colour out of an icon: its average, the colourful pixels counting most.
static uint32_t icon_color(const lv_image_dsc_t* dsc) {
    const uint32_t w = dsc->header.w, h = dsc->header.h;
    const uint32_t stride = dsc->header.stride ? dsc->header.stride : 2 * w;
    uint64_t sum[3] = {}, weight = 0;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = dsc->data + y * stride;
        const uint8_t* alpha = dsc->data + h * stride + y * stride / 2;
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t p = row[2 * x] | row[2 * x + 1] << 8;
            const uint32_t c[3] = {(p >> 11) << 3, (p >> 5 & 0x3F) << 2, (p & 0x1F) << 3};
            const uint32_t most = std::max({c[0], c[1], c[2]}), least = std::min({c[0], c[1], c[2]});
            const uint64_t k = static_cast<uint64_t>(most - least) * (most - least) * alpha[x];
            for (int i = 0; i < 3; ++i) sum[i] += c[i] * k;
            weight += k;
        }
    }
    if (!weight) return 0xE8EAED;   // no colour in it
    uint32_t c[3], most = 1;
    for (int i = 0; i < 3; ++i) most = std::max(most, c[i] = static_cast<uint32_t>(sum[i] / weight));
    for (uint32_t& v : c) v = v * 255 / most;   // a pad says dim with less light, not with a darker colour
    return c[0] << 16 | c[1] << 8 | c[2];
}

static void icon_done(const lv_image_dsc_t* dsc, void* user) {
    auto* i = static_cast<Icon*>(user);
    i->ticket = 0;
    i->missing = dsc == nullptr;
    const lv_image_dsc_t* before = i->standIn ? i->dsc : nullptr;
    i->standIn = false;
    if (!dsc) return;   // a stand-in stays
    i->dsc = dsc;
    i->color = icon_color(dsc);
    lv_image_set_src(i->img, dsc);
    lv_obj_remove_flag(i->img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(i->letter, LV_OBJ_FLAG_HIDDEN);
    if (before) fw_icons_release(before);
}

void Icon::show(const LauncherFw& fw, const char* name, bool later) {
    if (strcmp(id, fw.id) == 0 && strcmp(pkg, fw.pkg) == 0 && strcmp(version, fw.version) == 0) return;
    clear();
    fw_text::copy(id, fw.id, sizeof id);
    fw_text::copy(pkg, fw.pkg, sizeof pkg);
    fw_text::copy(version, fw.version, sizeof version);
    char text[8];
    fw_letter_of(name ? name : launcherShortName(fw.name), text, sizeof text);
    lv_label_set_text(letter, text);
    lv_obj_remove_flag(letter, LV_OBJ_FLAG_HIDDEN);
    s->iconsWaiting = true;
    const lv_image_dsc_t* there = fw_icons_acquire(pkg, id, version, large);
    const bool whole = there != nullptr;
    if (!there && large) there = fw_icons_acquire(pkg, id, version);   // a neighbour's: no letter flashes by
    if (there) {
        icon_done(there, this);
        standIn = !whole;
    }
    if (!later) retry();
}

void Icon::retry() {
    if (!waiting() || ticket) return;
    if (const lv_image_dsc_t* there = fw_icons_acquire(pkg, id, version, large)) icon_done(there, this);
    else ticket = fw_icons_request(pkg, id, version, icon_done, this, large);
}

void Icon::clear() {
    if (ticket) fw_icons_cancel(ticket);
    ticket = 0;
    if (dsc) {
        lv_image_set_src(img, nullptr);   // detached before the buffer can go
        fw_icons_release(dsc);
        dsc = nullptr;
    }
    missing = standIn = false;
    id[0] = '\0';
    if (!img) return;
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(letter, LV_OBJ_FLAG_HIDDEN);
}

} // namespace launcher

// ── The launcher's calls ────────────────────────────────────────────────────

using namespace launcher;

static void close_home(bool rootGoes);

void launcher_home_open(lv_obj_t* parent, const LauncherHooks& h, const LauncherBegin& begin, const LauncherModel& m) {
    launcher_home_close();
    s = new Home{};
    s->hooks = h;
    s->model = m;
    std::fill(std::begin(s->leds), std::end(s->leds), kNoColor);
    const uint32_t now = lv_tick_get();
    s->openedAt = s->refreshedAt = now;
    fw_views_acquire();

    auto& pm = crosspad::getPadManager();
    LauncherBegin b = begin;
    for (uint8_t i = 0; i < kLauncherPads; ++i)
        if (pm.isPadPressed(i)) b.padsHeld |= static_cast<uint16_t>(1u << i);
    for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
        if (lv_indev_get_state(i) == LV_INDEV_STATE_PRESSED) (input_of(i) == LauncherInput::Touch ? b.touchHeld : b.encoderHeld) = true;

    s->root = lv_obj_create(parent);
    lv_obj_remove_style_all(s->root);
    lv_obj_set_size(s->root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(s->root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s->root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s->root, LV_OBJ_FLAG_CLICKABLE);   // a tap between the cells is a touch too
    lv_obj_remove_flag(s->root, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_FOCUSED})
        lv_obj_add_event_cb(s->root, on_root_event, code, nullptr);
    lv_obj_add_event_cb(s->root, [](lv_event_t* e) {
        if (s && lv_event_get_target_obj(e) == s->root) close_home(true);
    }, LV_EVENT_DELETE, nullptr);
    lv_obj_update_layout(s->root);

    s->group = nav_group_open();
    nav_watch_start();
    s->backToken = ui_back_push(on_back, nullptr);
    s->rules.begin(b, h.getView ? h.getView(h.user) : kLauncherViewDefault, now);
    s->rules.setModel(m, now);

    if (!pm.getPadLogic(kPadLogicName)) pm.registerPadLogic(kPadLogicName, std::make_shared<HomePadLogic>());
    pm.pushPadLogic(kPadLogicName);
    view_build();
    s->timer = lv_timer_create(tick_cb, kTickMs, nullptr);
}

/// @p rootGoes: the root is being deleted, with what is on it.
static void close_home(bool rootGoes) {
    const std::shared_ptr<void> pages = pages_take();   // to the end: they may tell the launcher that they went
    lv_async_call_cancel(rebuild_cb, nullptr);
    lv_timer_delete(s->timer);
    ui_back_remove(s->backToken);
    auto& pm = crosspad::getPadManager();
    if (pm.getActivePadLogic() == kPadLogicName) pm.popPadLogic();
    pads_destroy();
    shelf_destroy();
    list_destroy();
    lv_obj_t* root = s->root;
    nav_group_close(s->group);
    delete s;
    s = nullptr;
    fw_views_release();
    if (rootGoes) return;
    lv_obj_remove_event_cb_with_user_data(root, nullptr, nullptr);   // all of ours
    lv_obj_delete_async(root);   // a hook may have closed us from an event of the root's
}

void launcher_home_close() {
    if (s) close_home(false);
}

bool launcher_home_is_open() { return s != nullptr; }

void launcher_home_update(const LauncherModel& m) {
    if (!s) return;
    s->model = m;
    s->rules.setModel(m, lv_tick_get());
    page_update();
    // No view takes a press away that is on: the shelf's and the list's objects stay, the map waits for its end.
    const uint32_t hash = shown_hash();
    if (hash == s->shown) return refresh_view();
    if (s->built != LauncherView::Pads) {
        s->shown = hash;
        return s->built == LauncherView::Shelf ? shelf_update() : list_update();
    }
    if (!s->down) return view_build();
    s->rebuildDue = true;
    refresh_view();
}

void launcher_home_choose(const char* id) {
    if (!s) return;
    for (size_t i = 0; i < s->rules.count(); ++i) {
        if (strcmp(s->model.fw[i].id, id) != 0) continue;
        s->touched = true;   // it stays there when the list changes
        s->rules.otherInput();
        const int fw = static_cast<int>(i);
        if (s->built == LauncherView::List) list_choose(fw);
        else if (s->built == LauncherView::Shelf) shelf_choose(fw);
        else pads_choose(fw);
        return refresh_view();
    }
}

void launcher_home_resume() {
    if (!s) return;
    s->rules.setStarting(false);
    cover_changed();
    refresh_view();
}

void launcher_home_input() {
    if (!s) return;
    s->rules.otherInput();
    refresh_view();
}

void launcher_home_set_view(LauncherView view) {
    if (!s) return;
    if (s->hooks.setView) s->hooks.setView(view, s->hooks.user);
    if (!s) return;   // the launcher closed the home from its hook
    const bool same = !s->rules.listOnce() && s->rules.view() == view;
    s->rules.setView(view);
    if (!same) rebuild();
}

LauncherView launcher_home_view() { return s ? s->rules.view() : kLauncherViewDefault; }

} // namespace crosspad_gui

#endif // USE_LVGL
