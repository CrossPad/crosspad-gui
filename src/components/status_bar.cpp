// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/components/status_bar.h"
#include "crosspad-gui/components/sound_panel.h"
#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/components/kit_loader.h"
#include "crosspad-gui/components/ui_wifi_bars.h"
#include "crosspad-gui/styles/styles.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/theme/crosspad_theme.h"

#include "crosspad/net/WifiTypes.hpp"
#include "crosspad/audio/IOutputLevels.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad/settings/ISettingsUI.hpp"
#include "crosspad/status/CrosspadStatus.hpp"
#include "crosspad/pad/PadLedController.hpp"
#include "crosspad/stm32/reg_map.h"
#include "crosspad/platform/IClock.hpp"

#if LV_USE_PERF_MONITOR && LV_VERSION_CHECK(9,4,0)
#include "debugging/sysmon/lv_sysmon.h"
#elif LV_USE_PERF_MONITOR
#include "others/sysmon/lv_sysmon.h" 
#else
#pragma message("Performance monitor is disabled. Enable LV_USE_PERF_MONITOR in lv_conf.h to show FPS/CPU/MEM stats in the status bar.")
#endif

#include <cstring>
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_shapes.h"

using namespace crosspad;

// Maximum drawer height = parent content height minus the row it hangs from (cap so it doesn't exceed screen)
#define LV_DRAWER_MAX_HEIGHT (int32_t)(cp_unscale(lv_obj_get_content_height(lv_obj_get_parent(drawer_anchor()))) - (anchor_shown() ? cp_unscale(lv_obj_get_height(drawer_anchor())) : 0))

using crosspad_gui::platformSettings;
using crosspad_gui::platformStatus;

/* The boot splash's wordmark (boot_splash_logo.c). */
extern "C" const lv_image_dsc_t boot_splash_logo;

static lv_obj_t * status_c = NULL; // status bar container

static bool quickSettingsPanelVisible = false;

/* The arrow used to be the drawer's open button and nothing else; with a
 * handler installed it is the bar's mode switch instead. Everything that
 * reaches the drawer -- the downward swipe from the top edge and the power
 * button's 0.5 s hold -- goes through s_drawer_enabled, which follows
 * Settings -> Display -> Quick Settings Drawer, so the arrow survives the
 * drawer being disabled instead of disappearing with it. */
static bool s_drawer_enabled = false;
/* What the arrow does instead of opening the drawer: the transport bar
 * installs transportbar_show(true) here, so the transport is one tap (or one
 * encoder click) from the icons. Nothing installed = the arrow opens the
 * drawer, as it always did. */
static void (*s_arrow_handler)() = NULL;
/* The row the drawer hangs from. The status bar itself unless a caller put
 * it in a row of its own -- the transport bar's, where the status bar is one
 * page of two and may be scrolled off screen when the drawer opens. */
static lv_obj_t * s_drawer_anchor = NULL;
static lv_obj_t * drawer_anchor() { return s_drawer_anchor ? s_drawer_anchor : status_c; }
/* A kit without a top bar keeps the status bar, hidden: the drawer then comes
 * down from the screen's own edge. */
static bool anchor_shown() { return !lv_obj_has_flag(drawer_anchor(), LV_OBJ_FLAG_HIDDEN); }

// subjects
static lv_subject_t s_loading;
static lv_subject_t s_ramUsage;
static lv_subject_t s_psRamUsage;
static bool s_ram_subjects_initialized = false;

// timers
static lv_timer_t * t_ramUpdate = NULL;
static lv_timer_t * t_check_status = NULL;
static lv_timer_t * t_voice_meter = NULL;

// objects
static lv_obj_t * openButton = NULL;
static lv_obj_t * closeButton = NULL;
static lv_obj_t * statusBarPanel = NULL;
static lv_obj_t * s_drawer_overlay = NULL; // floating quick settings overlay
static lv_obj_t * s_drawer_backdrop = NULL; // click catcher behind the overlay
static lv_group_t * s_drawer_group = NULL;       // encoder group owned by the drawer

// status icons
static lv_obj_t * status_logo;
static lv_obj_t * status_title;   // a screen's status line in the logo's place
static lv_obj_t * status_battery;
static lv_obj_t * status_charging;
/// Stands for status_battery where the platform has no cell; made on first use.
static lv_obj_t * status_mains;
static lv_obj_t * status_host;
static lv_obj_t * status_wifi;
static lv_obj_t * status_bluetooth;
static lv_obj_t * status_sd;
static lv_obj_t * status_loading_arc;
// perf stats: 3 independent vertical columns
/* Voices sounding over the ceiling that applies -- "7/16", or "9/10" on a
 * kit whose samples stream. Shown only while something sounds, so a quiet
 * board has a clean bar, and turned to the warning colour on the step where
 * the engine starts cutting tails to keep up. */
static lv_obj_t * s_voice_meter = NULL;

/* Two lines each, in the logo's place while any is on (there is no room for
 * both): FPS; CPU = both cores and the audio render; MEM = internal RAM and
 * PSRAM in kilobytes. A column near its limit inverts, as the transport bar's
 * voice counter does at the ceiling. */
static lv_obj_t * s_perf_fps_col = NULL;   // FPS
static lv_obj_t * s_perf_cpu_col = NULL;   // CPU: core 0, core 1
static lv_obj_t * s_perf_dsp_col = NULL;   // CPU: the audio render's longest pass, overruns
static lv_obj_t * s_perf_ram_col = NULL;   // MEM: internal RAM free, its low-water mark
static lv_obj_t * s_perf_ps_col  = NULL;   // MEM: PSRAM free, its largest block
static lv_timer_t * t_perf_stats = NULL;
static uint8_t s_perf_flags = 0; // bitfield: bit0=FPS, bit1=CPU, bit2=MEM
static uint32_t s_perf_overruns = UINT32_MAX;   // the count last read; MAX = none yet
static uint32_t s_perf_overrun_at = 0;          // lv_tick when it last grew

// dynamic app icon slots
struct StatusBarAppIcon {
    const char * id;
    const char * content;
    crosspad_gui::StatusIconSide side;
    lv_color_t color;
    lv_obj_t * obj;
    bool active;
    bool hidden;   ///< remembered so visibility survives a status-bar rebuild
};

static StatusBarAppIcon s_app_icons[STATUSBAR_MAX_APP_ICONS] = {};
static lv_obj_t * s_app_icon_zone_left = nullptr;
static lv_obj_t * s_app_icon_zone_right = nullptr;

// animation
static lv_anim_t   anim_drawer_template;
static lv_anim_t   anim_button_template;

// Drawer-arrow slide: 300ms, half the drawer's own 400ms — a small icon
// snapping back reads better fast than matched 1:1 to the panel it follows.
#define DRAWER_ARROW_ANIM_MS 300
// Power-button hold cancelled: fixed and short regardless of how far the
// charge got, so letting go always reads as an immediate "snap back".
#define DRAWER_ARROW_CANCEL_MS 150

// Asset path buffers (built once at creation time)
#ifdef PLATFORM_PC
#define ASSET_PATH_SIZE 256
#else
#define ASSET_PATH_SIZE 64
#endif
static char asset_logo[ASSET_PATH_SIZE];
static char asset_drawer_down[ASSET_PATH_SIZE];
static char asset_drawer_up[ASSET_PATH_SIZE];

static void build_asset_paths() {
    const char * prefix = crosspad_gui::getGuiPlatform().assetPathPrefix();
    snprintf(asset_logo, sizeof(asset_logo), "%sCrossPad_Logo_110w.png", prefix);
    snprintf(asset_drawer_down, sizeof(asset_drawer_down), "%sdrawerDownArrow.png", prefix);
    snprintf(asset_drawer_up, sizeof(asset_drawer_up), "%sdrawerUpArrow.png", prefix);
}

// ── Animation callback ──────────────────────────────────────────────────────

static void anim_y_cb(void * var, int32_t v) {
    lv_obj_set_height((lv_obj_t *)var, CP_S(v));
}

static void anim_translate_x_cb(void * var, int32_t v) {
    lv_obj_set_style_translate_x((lv_obj_t *)var, CP_S(v), 0);
}

// Forward declarations
static void drawer_open_event_cb(lv_event_t * e);
static void drawer_close_event_cb(lv_event_t * e);
static void drawer_backdrop_event_cb(lv_event_t * e);
static void drawer_open();
static void drawer_close();
static void drawer_open_end_cb(lv_anim_t * a);
static void drawer_open_button_anim_end_cb(lv_anim_t * a);
static void drawer_close_end_cb(lv_anim_t * a);
static void sound_panel_pages_gone();

static lv_obj_t * lv_CreateStatusBarTop(lv_obj_t * parent);
static void lv_CreateStatusBarQuickSettings(lv_obj_t * cont);
static void create_open_button();

// ── Loading API ─────────────────────────────────────────────────────────────

namespace crosspad_gui {

lv_obj_t * statusbar_show_title() {
    if (!status_title || !status_logo) return nullptr;
    lv_obj_add_flag(status_logo, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(status_title, LV_OBJ_FLAG_HIDDEN);
    return status_title;
}

void statusbar_hide_title() {
    if (!status_title || !status_logo) return;
    lv_label_set_text(status_title, "");
    lv_obj_add_flag(status_title, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(status_logo, LV_OBJ_FLAG_HIDDEN);
}

void statusbar_set_loading(int progress) {
    lv_subject_set_int(&s_loading, progress);
}

lv_subject_t * statusbar_get_loading_subject() {
    return &s_loading;
}

void statusbar_show_loader_message(const char * title, const char * message, bool isError) {
    lv_obj_t * mbox = lv_msgbox_create(crosspad_gui::getOverlayParent());
    lv_obj_add_style(mbox, &styleStatusBar, 0);
    lv_obj_set_style_border_width(mbox, CP_S(2), 0);
    lv_msgbox_add_title(mbox, title);
    lv_msgbox_add_text(mbox, message);
    lv_msgbox_add_close_button(mbox);
}

void statusbar_process_loader_status(uint8_t progress, bool done, bool error, const char * msg) {
    if (done) {
        statusbar_set_loading(-1);
        /* In the context row, where the load was shown -- not a box to close. */
        if (error) kit_loader_error(msg);
    } else {
        statusbar_set_loading(progress);
    }
}

// ── Dynamic App Icon API ────────────────────────────────────────────────────

static StatusBarAppIcon * find_app_icon(const char * id) {
    if (!id) return nullptr;
    for (int i = 0; i < STATUSBAR_MAX_APP_ICONS; i++) {
        if (s_app_icons[i].active && strcmp(s_app_icons[i].id, id) == 0) {
            return &s_app_icons[i];
        }
    }
    return nullptr;
}

static StatusBarAppIcon * find_free_slot() {
    for (int i = 0; i < STATUSBAR_MAX_APP_ICONS; i++) {
        if (!s_app_icons[i].active) return &s_app_icons[i];
    }
    return nullptr;
}

bool statusbar_add_icon(const char * id, const char * content,
                        lv_color_t color, StatusIconSide side) {
    if (!id || !content) return false;

    // Update existing icon
    StatusBarAppIcon * slot = find_app_icon(id);
    if (slot) {
        slot->content = content;
        slot->color = color;
        if (slot->obj) {
            lv_label_set_text(slot->obj, content);
            lv_obj_set_style_text_color(slot->obj, color, 0);
        }
        // If side changed, reparent
        if (slot->side != side && slot->obj) {
            lv_obj_t * zone = (side == StatusIconSide::Left) ? s_app_icon_zone_left : s_app_icon_zone_right;
            if (zone) {
                lv_obj_set_parent(slot->obj, zone);
                slot->side = side;
            }
        }
        return true;
    }

    // Find free slot
    slot = find_free_slot();
    if (!slot) return false;

    lv_obj_t * zone = (side == StatusIconSide::Left) ? s_app_icon_zone_left : s_app_icon_zone_right;
    if (!zone) return false;

    lv_obj_t * lbl = lv_label_create(zone);
    lv_label_set_text(lbl, content);
    lv_obj_set_style_text_color(lbl, color, 0);
    lv_obj_set_height(lbl, LV_SIZE_CONTENT);

    slot->id = id;
    slot->content = content;
    slot->side = side;
    slot->color = color;
    slot->obj = lbl;
    slot->active = true;
    return true;
}

void statusbar_remove_icon(const char * id) {
    StatusBarAppIcon * slot = find_app_icon(id);
    if (!slot) return;
    if (slot->obj) lv_obj_delete(slot->obj);
    memset(slot, 0, sizeof(*slot));
}

void statusbar_set_icon_color(const char * id, lv_color_t color) {
    StatusBarAppIcon * slot = find_app_icon(id);
    if (!slot) return;
    slot->color = color;
    if (slot->obj) lv_obj_set_style_text_color(slot->obj, color, 0);
}

void statusbar_set_icon_content(const char * id, const char * content) {
    StatusBarAppIcon * slot = find_app_icon(id);
    if (!slot || !content) return;
    slot->content = content;
    if (slot->obj) lv_label_set_text(slot->obj, content);
}

void statusbar_set_icon_font(const char * id, const lv_font_t * font) {
    StatusBarAppIcon * slot = find_app_icon(id);
    if (!slot || !slot->obj) return;
    lv_obj_set_style_text_font(slot->obj, font, 0);
}

void statusbar_set_icon_visible(const char * id, bool visible) {
    StatusBarAppIcon * slot = find_app_icon(id);
    if (!slot) return;
    slot->hidden = !visible;
    if (!slot->obj) return;
    if (visible) lv_obj_remove_flag(slot->obj, LV_OBJ_FLAG_HIDDEN);
    else         lv_obj_add_flag(slot->obj, LV_OBJ_FLAG_HIDDEN);
}

void statusbar_clear_all_icons() {
    for (int i = 0; i < STATUSBAR_MAX_APP_ICONS; i++) {
        if (s_app_icons[i].active) {
            if (s_app_icons[i].obj) lv_obj_delete(s_app_icons[i].obj);
            memset(&s_app_icons[i], 0, sizeof(s_app_icons[i]));
        }
    }
}

} // namespace crosspad_gui

// ── Battery icon helper ─────────────────────────────────────────────────────

// An empty battery stays visible (it used to vanish below 5 %, just when it
// matters); low = the STM's low-battery flag, drawn red.
static void PickCorrectBatteryIcon(uint8_t batteryPercent, bool low) {
    lv_obj_remove_flag(status_battery, LV_OBJ_FLAG_HIDDEN);
    if (low) {
        lv_obj_set_style_text_color(status_battery, lv_palette_main(LV_PALETTE_RED), 0);
    } else {
        lv_obj_remove_local_style_prop(status_battery, LV_STYLE_TEXT_COLOR, 0);
    }
    lv_image_set_src(status_battery, cp_battery_symbol(batteryPercent, low));
}

// ── Perf stats ──────────────────────────────────────────────────────────────

/* ── Voice meter ────────────────────────────────────────────────────────────
 *
 * Not a perf stat behind a developer flag: it is the one number that explains
 * why a tail just stopped. The engine never drops the hit a player made --
 * when the ceiling is reached it fades its oldest voice instead -- so this
 * says "something is being let go", which is exactly what a player needs to
 * see and cannot otherwise know.
 */
static void voice_meter_timer_cb(lv_timer_t * timer) {
    (void)timer;
    if (!s_voice_meter) return;
    const crosspad_gui::VoiceMeter m = crosspad_gui::getGuiPlatform().getVoiceMeter();
    if ((m.limit == 0 && !m.unlimited) || m.active == 0) {
        lv_obj_add_flag(s_voice_meter, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_voice_meter, LV_OBJ_FLAG_HIDDEN);
    if (m.unlimited) lv_label_update_text_fmt(s_voice_meter, "%u\nVOX", (unsigned)m.active);
    else             lv_label_update_text_fmt(s_voice_meter, "%u/%u", (unsigned)m.active, (unsigned)m.limit);
    /* At the ceiling the next hit costs an older voice, which is worth
     * saying in a colour rather than in a number nobody is reading. */
    const bool full = !m.unlimited && (m.full || m.active >= m.limit);
    lv_obj_set_style_text_color(s_voice_meter,
        full ? lv_palette_main(LV_PALETTE_AMBER)
             : lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
}

/* Where a column inverts. 85 % of a block is where the pitched engine starts
 * shedding voices (audio_task.cpp); 128 kB is the PSRAM the song rings and the
 * screen mirror leave the UI; 32 kB of internal RAM is under what BLE or the
 * WiFi radio needs to start. An overrun stays lit for 10 s, so one that
 * happened while nobody looked is still seen. */
static constexpr uint32_t kPerfCpuWarnPct = 90;
static constexpr uint32_t kPerfDspWarnPct = 85;
static constexpr uint32_t kPerfSramWarnKb = 32;
static constexpr uint32_t kPerfPsramWarnKb = 128;
static constexpr uint32_t kPerfOverrunLitMs = 10000;

static void perf_paint(lv_obj_t * col, bool warn) {
    lv_obj_set_style_bg_opa(col, warn ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(col, warn ? CROSSPAD_THEME_PRIMARY
                                          : lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
}

/// "411k", "1.2M" from a thousand up, "61M" from ten megabytes, "1.2G" and
/// "18G" above (the column is as wide as "999k"), or "--" where the platform
/// does not measure it (0).
static const char * perf_kb(char * buf, size_t n, uint32_t kb) {
    if (!kb)              { snprintf(buf, n, "--"); return buf; }
    if (kb < 1000)        { snprintf(buf, n, "%" LV_PRIu32 "k", kb); return buf; }
    char unit = 'M';
    if (kb >= 1000 * 1024) { kb /= 1024; unit = 'G'; }
    if (kb < 10 * 1024)   snprintf(buf, n, "%" LV_PRIu32 ".%" LV_PRIu32 "%c", kb / 1024, (kb % 1024) * 10 / 1024, unit);
    else                  snprintf(buf, n, "%" LV_PRIu32 "%c", kb / 1024, unit);
    return buf;
}

static crosspad_gui::PerfStats s_perf_shown = {};

const crosspad_gui::PerfStats & crosspad_gui::statusbar_perf_shown() {
    static const crosspad_gui::PerfStats off = {};
    return s_perf_flags ? s_perf_shown : off;
}

static void perf_stats_timer_cb(lv_timer_t * timer) {
    (void)timer;
    /* Hidden behind the transport bar most of the time: nothing to paint. */
    if (!status_c || lv_obj_has_flag(status_c, LV_OBJ_FLAG_HIDDEN)) return;

    const crosspad_gui::PerfStats ps = s_perf_shown = crosspad_gui::getGuiPlatform().getPerfStats();
    char a[12], b[12];

    if (s_perf_fps_col && (s_perf_flags & PERF_FLAG_FPS)) {
        lv_label_update_text_fmt(s_perf_fps_col, "FPS\n%" LV_PRIu32, ps.fps);
    }
    if (s_perf_flags & PERF_FLAG_CPU) {
        if (s_perf_cpu_col) {
            lv_label_update_text_fmt(s_perf_cpu_col, "C0 %" LV_PRIu32 "%%\nC1 %" LV_PRIu32 "%%",
                                  ps.cpu0_pct, ps.cpu1_pct);
            perf_paint(s_perf_cpu_col, ps.cpu0_pct >= kPerfCpuWarnPct || ps.cpu1_pct >= kPerfCpuWarnPct);
        }
        if (s_perf_dsp_col) {
            if (s_perf_overruns != UINT32_MAX && ps.dsp_overruns != s_perf_overruns) {
                s_perf_overrun_at = lv_tick_get() | 1;   // 0 is "never"
            }
            s_perf_overruns = ps.dsp_overruns;
            const bool fresh = s_perf_overrun_at && lv_tick_elaps(s_perf_overrun_at) < kPerfOverrunLitMs;
            lv_label_update_text_fmt(s_perf_dsp_col, "DSP %" LV_PRIu32 "%%\nXR %" LV_PRIu32,
                                  ps.dsp_pct, ps.dsp_overruns);
            perf_paint(s_perf_dsp_col, ps.dsp_pct >= kPerfDspWarnPct || fresh);
        }
    }
    if (s_perf_flags & PERF_FLAG_MEM) {
        if (s_perf_ram_col) {
            lv_label_update_text_fmt(s_perf_ram_col, "RAM %s\nMIN %s",
                                  perf_kb(a, sizeof(a), ps.sram_free_kb), perf_kb(b, sizeof(b), ps.sram_min_kb));
            perf_paint(s_perf_ram_col, ps.sram_free_kb && ps.sram_free_kb < kPerfSramWarnKb);
        }
    }
    /* PSRAM always, whatever the flags: it is what the UI and every app run
     * out of first, and the sample engine now takes it as it needs it. */
    if (s_perf_ps_col) {
        lv_label_update_text_fmt(s_perf_ps_col, "PS %s\nBLK %s",
                              perf_kb(a, sizeof(a), ps.psram_free_kb), perf_kb(b, sizeof(b), ps.psram_block_kb));
        perf_paint(s_perf_ps_col, ps.psram_block_kb && ps.psram_block_kb < kPerfPsramWarnKb);
    }
}

static void apply_perf_column_visibility() {
    struct { lv_obj_t * col; uint8_t flag; } cols[] = {
        { s_perf_fps_col, PERF_FLAG_FPS }, { s_perf_cpu_col, PERF_FLAG_CPU },
        { s_perf_dsp_col, PERF_FLAG_CPU }, { s_perf_ram_col, PERF_FLAG_MEM },
    };
    for (auto & c : cols) {
        if (c.col) lv_obj_set_hidden(c.col, !(s_perf_flags & c.flag));
    }
    if (status_logo) lv_obj_set_hidden(status_logo, s_perf_flags != 0);

    /* The PSRAM column is always up, so its timer always runs. */
    if (t_perf_stats) lv_timer_ready(t_perf_stats);

#if LV_USE_SYSMON && LV_USE_PERF_MONITOR
    lv_sysmon_hide_performance(NULL);
#endif
}

namespace crosspad_gui {

void statusbar_set_perf_level(uint8_t flags) {
    s_perf_flags = flags;
    apply_perf_column_visibility();
}

bool statusbar_drawer_is_open() {
    return quickSettingsPanelVisible || s_drawer_overlay != NULL;
}

void statusbar_close_drawer() {
    drawer_close();
}

bool statusbar_toggle_drawer() {
    if (!s_drawer_enabled) return false;
    /* Mid-animation the overlay exists but is not yet "visible"; drawer_close()
     * refuses that state, so one toggle per animation is the natural result. */
    if (quickSettingsPanelVisible) { drawer_close(); return true; }
    if (s_drawer_overlay) return false;   // opening right now
    if (!openButton) return false;        // drawer disabled
    /* The arrow has already slid out (or is finishing doing so) via
     * statusbar_arrow_hold_begin(), started back when the button was
     * pressed — drawer_open() just needs to make sure it's hidden. */
    drawer_open();
    return true;
}

void statusbar_arrow_hold_begin(uint32_t duration_ms) {
    if (!s_drawer_enabled) return;   // the hold commits to nothing, so the arrow stays put
    if (!openButton) return;
    if (quickSettingsPanelVisible || s_drawer_overlay) return;   // nothing to charge — already open/opening

    int32_t slide = cp_unscale(lv_obj_get_width(openButton));
    lv_anim_init(&anim_button_template);
    lv_anim_set_exec_cb(&anim_button_template, anim_translate_x_cb);
    lv_anim_set_var(&anim_button_template, openButton);
    lv_anim_set_values(&anim_button_template, 0, slide);
    lv_anim_set_duration(&anim_button_template, duration_ms);
    /* Ease-in: the charge builds momentum toward the commit, the mirror of
     * the ease-out settle used everywhere the arrow returns to rest
     * (statusbar_arrow_hold_cancel(), and the drawer-close re-entry). */
    lv_anim_set_path_cb(&anim_button_template, lv_anim_path_ease_in);
    lv_anim_set_completed_cb(&anim_button_template, drawer_open_button_anim_end_cb);
    lv_anim_start(&anim_button_template);
}

void statusbar_arrow_hold_cancel() {
    if (!s_drawer_enabled) return;
    if (!openButton) return;
    if (quickSettingsPanelVisible || s_drawer_overlay) return;   // not a charge in progress

    lv_anim_delete(openButton, anim_translate_x_cb);
    int32_t current = cp_unscale(lv_obj_get_style_translate_x(openButton, LV_PART_MAIN));
    if (current == 0) return;   // released before the charge ever moved it

    lv_anim_init(&anim_button_template);
    lv_anim_set_exec_cb(&anim_button_template, anim_translate_x_cb);
    lv_anim_set_var(&anim_button_template, openButton);
    lv_anim_set_values(&anim_button_template, current, 0);
    lv_anim_set_duration(&anim_button_template, DRAWER_ARROW_CANCEL_MS);
    lv_anim_set_path_cb(&anim_button_template, lv_anim_path_ease_out);
    lv_anim_start(&anim_button_template);
}

void statusbar_set_drawer_enabled(bool enabled) {
#if LV_HIDE_QUICK_SETTINGS
    enabled = false;
#endif
    s_drawer_enabled = enabled;
    /* The arrow is not the drawer's any more, so it is neither created nor
     * deleted here: it switches the bar between status and transport whatever
     * the drawer is doing. */
    if (!enabled && quickSettingsPanelVisible) drawer_close();
}

// ── Arrow handler ────────────────────────────────────────────────

void statusbar_set_arrow_handler(void (*handler)()) {
    s_arrow_handler = handler;
    if (handler && !openButton) create_open_button();
}

lv_obj_t * statusbar_get_arrow() {
    return openButton;
}

void statusbar_set_drawer_anchor(lv_obj_t * row) {
    s_drawer_anchor = row;
}

} // namespace crosspad_gui

// ── Status check timer ──────────────────────────────────────────────────────

// Cached previous values — file-scoped so they can be reset on status bar re-creation
static bool s_lastSd = false;
static bool s_lastBt = false;
static bool s_lastBtActive = false;
enum class HostSlot : uint8_t { Unknown, Hidden, Host, HostUpdate };
static HostSlot s_lastHostSlot = HostSlot::Unknown;
static int8_t s_lastCharging = -1;   // -1 = not drawn yet
// Out of range on purpose: the first tick always picks an icon, even when the
// real level is 0..2 % (inside the hysteresis of a 0 start value).
static constexpr int16_t kBatteryUnknown = -100;
static int16_t s_lastBatteryPct = kBatteryUnknown;
static bool s_lastBatteryLow = false;

static void check_status_timer_cb(lv_timer_t * timer) {
    const CrosspadStatus & status = platformStatus();
    // SD card — ESP filesystem mount state is authoritative; STM32 detect is fallback
    bool sd = status.sdCardDetected;
    if (sd != s_lastSd) {
        s_lastSd = sd;
        lv_obj_set_hidden(status_sd, !sd);
    }
    // Bluetooth: hidden when the radio is off, dimmed while it is up but
    // unconnected, solid once a peer is on the other end.
    bool bt = status.bluetoothConnected;
    bool btActive = status.bluetoothActive || bt;
    if (bt != s_lastBt || btActive != s_lastBtActive) {
        s_lastBt = bt;
        s_lastBtActive = btActive;
        lv_obj_set_hidden(status_bluetooth, !btActive);
        /* The glyph is a symbol, which LVGL draws through the text path, so
         * dimming it needs text_opa; image_opa is set too in case the source is
         * ever swapped for a real image. */
        lv_opa_t opa = bt ? LV_OPA_COVER : LV_OPA_40;
        lv_obj_set_style_image_opa(status_bluetooth, opa, 0);
        lv_obj_set_style_text_opa(status_bluetooth, opa, 0);
    }
    // WiFi: the bars draw what crosspad::wifiBarsLook() says and repaint only
    // when that changes, so the connecting sweep costs one 15x12 box per step.
    auto* wifiCfg = crosspad::CrosspadSettings::getInstance();
    crosspad_gui::ui_wifi_bars_update(status_wifi, wifiCfg && wifiCfg->wireless.enableWiFi,
                                      (crosspad::WifiLinkState)status.wifiState, status.wifiRssi,
                                      lv_tick_get());
    // The bolt while the cell takes current, and beside it the USB glyph while
    // a host companion reports in (orange when it said newer firmware exists).
    // A host is usually what charges the board, so one slot for both hid the
    // charging exactly when it happened most.
    const int8_t charging = status.stm32.chargingStatus ? 1 : 0;
    if (charging != s_lastCharging) {
        s_lastCharging = charging;
        lv_obj_set_hidden(status_charging, !charging);
    }
    const bool host = status.hostAlive(getClock().getTimeUs());
    HostSlot slot = host ? (status.fwUpdateAvailable ? HostSlot::HostUpdate : HostSlot::Host)
                         : HostSlot::Hidden;
    if (slot != s_lastHostSlot) {
        s_lastHostSlot = slot;
        lv_obj_set_hidden(status_host, slot == HostSlot::Hidden);
        if (slot == HostSlot::HostUpdate) {
            lv_obj_set_style_text_color(status_host, lv_palette_main(LV_PALETTE_ORANGE), 0);
        } else {
            lv_obj_remove_local_style_prop(status_host, LV_STYLE_TEXT_COLOR, 0);
        }
    }
    // Battery level — negative pct means the STM reports no battery fitted.
    // Blink empty/full to signal it.
    static bool s_batMissing = false;
    static uint8_t s_batBlinkPhase = 0xFF;
    if (crosspad_gui::getGuiPlatform().getPowerSource().noBattery) {
        if (!status_mains) {
            status_mains = cp_ac_battery_create(lv_obj_get_parent(status_battery),
                                                lv_obj_get_style_text_color(status_battery, LV_PART_MAIN));
            lv_obj_move_to_index(status_mains, lv_obj_get_index(status_battery));
            lv_obj_add_flag(status_battery, LV_OBJ_FLAG_HIDDEN);
        }
        s_lastBatteryPct = kBatteryUnknown;
        return;
    }
    if (status_mains) {
        lv_obj_delete(status_mains);
        status_mains = nullptr;
    }
    if (status.batteryPct < 0) {
        uint8_t phase = (lv_tick_get() / 500) & 1;
        if (!s_batMissing || phase != s_batBlinkPhase) {
            s_batMissing = true;
            s_batBlinkPhase = phase;
            lv_obj_remove_flag(status_battery, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_local_style_prop(status_battery, LV_STYLE_TEXT_COLOR, 0);
            lv_image_set_src(status_battery,
                phase ? LV_SYMBOL_BATTERY_FULL : LV_SYMBOL_BATTERY_EMPTY);
            lv_obj_invalidate(status_battery);
        }
        s_lastBatteryPct = kBatteryUnknown; // force re-pick when battery returns
    } else {
        const int bat_hist = 2;
        if (s_batMissing || s_lastBatteryLow != status.batteryLow ||
            s_lastBatteryPct > status.batteryPct + bat_hist ||
            s_lastBatteryPct < status.batteryPct - bat_hist) {
            s_batMissing = false;
            s_batBlinkPhase = 0xFF;
            s_lastBatteryPct = status.batteryPct;
            s_lastBatteryLow = status.batteryLow;
            PickCorrectBatteryIcon((uint8_t)s_lastBatteryPct, s_lastBatteryLow);
            lv_obj_invalidate(status_battery);
        }
    }
}

// ── Drawer open/close ───────────────────────────────────────────────────────

/* Both handlers fire on LV_EVENT_CLICKED, i.e. on release. Acting on press
 * swaps the focus group mid-click, and the release half lands on whatever the
 * other group had focused — closing the drawer launched an app that way. */

/* With a handler the arrow is the bar's mode switch, drawer or no drawer:
 * it is the only way back to the transport a finger can tap and the encoder
 * can click, so it cannot also be the drawer's. The drawer then opens with a
 * downward swipe from the top edge (touch_gesture) or the power button's
 * 0.5 s hold. */
static void drawer_open_event_cb(lv_event_t * e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    if (s_arrow_handler) { s_arrow_handler(); return; }
    /* Tapping the arrow opens instantly — it never charged, so there is
     * nothing for drawer_open() to find but an unhidden, unmoved button. */
    drawer_open();
}

/* Also reachable without a click: the power button's 0.5 s hold toggles the
 * drawer through crosspad_gui::powerToggleQuickSettings(). By the time that
 * fires the arrow has already slid out via statusbar_arrow_hold_begin(),
 * started on the button press — this just makes sure it's hidden. */
static void drawer_open() {
    if (quickSettingsPanelVisible) return;
    if (s_drawer_overlay) return;
    /* The open path writes through openButton below, and the drawer may be
     * off independently of the arrow now that the arrow switches modes. */
    if (!s_drawer_enabled || !openButton) return;

    lv_obj_t * anchor = drawer_anchor();
    /* On the overlay layer, not beside the bar: the home screen's MODE map
     * lives there and covered a drawer opened on the screen below it. */
    lv_obj_t * parent = crosspad_gui::getOverlayParent();

    /* Click catcher under the drawer, so a tap that misses the panel closes it
     * instead of reaching what is below. The close arrow sits in the corner,
     * where half a fingertip lands outside the panel. */
    s_drawer_backdrop = lv_obj_create(parent);
    lv_obj_remove_style_all(s_drawer_backdrop);
    lv_obj_add_flag(s_drawer_backdrop, LV_OBJ_FLAG_FLOATING);
    lv_obj_add_flag(s_drawer_backdrop, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_flag(s_drawer_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(s_drawer_backdrop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_drawer_backdrop, CP_S(cp_unscale(lv_obj_get_width(parent))), CP_S(cp_unscale(lv_obj_get_height(parent))));
    lv_obj_set_pos(s_drawer_backdrop, 0, 0);
    lv_obj_add_event_cb(s_drawer_backdrop, drawer_backdrop_event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_drawer_backdrop, drawer_backdrop_event_cb, LV_EVENT_CLICKED, NULL);

    // Create floating overlay on the overlay layer
    s_drawer_overlay = lv_obj_create(parent);
    lv_obj_add_flag(s_drawer_overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_width(s_drawer_overlay, CP_S(cp_unscale(lv_obj_get_width(anchor))));
    /* Dark under the bar, the accent along its foot: the look of the
     * Settings rows, not a second status bar. */
    lv_obj_set_style_bg_color(s_drawer_overlay, lv_color_make(20, 20, 20), 0);
    lv_obj_set_style_bg_opa(s_drawer_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(s_drawer_overlay, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(s_drawer_overlay, CP_S(2), 0);
    lv_obj_set_style_border_color(s_drawer_overlay, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_set_style_pad_hor(s_drawer_overlay, CP_S(10), 0);
    lv_obj_set_style_pad_ver(s_drawer_overlay, CP_S(6), 0);
    lv_obj_set_style_radius(s_drawer_overlay, 0, 0);
    lv_obj_remove_flag(s_drawer_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(s_drawer_overlay, LV_SCROLLBAR_MODE_OFF);

    // Populate quick settings content (before measuring height)
    lv_CreateStatusBarQuickSettings(s_drawer_overlay);

    // Measure content height, cap at available space
    lv_obj_set_height(s_drawer_overlay, LV_SIZE_CONTENT);
    lv_obj_update_layout(parent);
    int32_t content_h = cp_unscale(lv_obj_get_height(s_drawer_overlay));
    int32_t max_h = LV_DRAWER_MAX_HEIGHT;
    int32_t target_h = content_h < max_h ? content_h : max_h;

    // Set initial height to 0 for animation
    lv_obj_set_height(s_drawer_overlay, 0);

    // Position directly below the bar's row (relative alignment)
    if (anchor_shown()) lv_obj_align_to(s_drawer_overlay, anchor, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 0);
    else lv_obj_set_pos(s_drawer_overlay, 0, 0);

    // Ensure drawn on top of siblings
    lv_obj_move_to_index(s_drawer_overlay, -1);

    /* Hide open button. The power-button path already slid and hid it via
     * statusbar_arrow_hold_begin()'s completion callback — this is a no-op
     * there and the only thing that happens for a direct click. */
    lv_obj_add_flag(openButton, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_translate_x(openButton, 0, 0);

    // Animate height from 0 to content height
    lv_anim_init(&anim_drawer_template);
    lv_anim_set_exec_cb(&anim_drawer_template, anim_y_cb);
    lv_anim_set_var(&anim_drawer_template, s_drawer_overlay);
    lv_anim_set_values(&anim_drawer_template, 0, target_h);
    lv_anim_set_duration(&anim_drawer_template, 400);
    lv_anim_set_path_cb(&anim_drawer_template, lv_anim_path_ease_in_out);
    lv_anim_set_completed_cb(&anim_drawer_template, drawer_open_end_cb);
    lv_anim_start(&anim_drawer_template);
}

static void drawer_open_button_anim_end_cb(lv_anim_t * a) {
    lv_obj_t * btn = (lv_obj_t *)a->var;
    lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_translate_x(btn, 0, 0);
}

static void drawer_open_end_cb(lv_anim_t * a) {
    quickSettingsPanelVisible = true;
    if (closeButton) {
        lv_obj_remove_flag(closeButton, LV_OBJ_FLAG_HIDDEN);
    }
    if (t_ramUpdate) {
        lv_timer_resume(t_ramUpdate);
        lv_timer_ready(t_ramUpdate);
    }
}

/* The backdrop closes the drawer on a tap beside it, not on a drag: LVGL
 * sends CLICKED after any press that scrolled nothing, and a second pull from
 * the top edge -- made because the drawer was still growing -- landed on the
 * backdrop and shut the drawer it was meant to open. */
static lv_point_t s_backdrop_press;
#define DRAWER_TAP_SLOP_PX 12

static void drawer_backdrop_event_cb(lv_event_t * e) {
    if (!lv_indev_active()) return;
    const lv_point_t p = cp_touch_in(NULL);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) { s_backdrop_press = p; return; }
    if (LV_ABS(p.x - s_backdrop_press.x) > DRAWER_TAP_SLOP_PX ||
        LV_ABS(p.y - s_backdrop_press.y) > DRAWER_TAP_SLOP_PX) return;
    drawer_close();
}

static void drawer_close_event_cb(lv_event_t * e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    drawer_close();
}

static void drawer_close() {
    if (!quickSettingsPanelVisible) return;

    if (closeButton) {
        lv_obj_add_flag(closeButton, LV_OBJ_FLAG_HIDDEN);
    }
    // One close per drawer: a second tap during the animation must not restart it.
    if (s_drawer_backdrop) lv_obj_remove_flag(s_drawer_backdrop, LV_OBJ_FLAG_CLICKABLE);

    int32_t current_h = s_drawer_overlay ? cp_unscale(lv_obj_get_height(s_drawer_overlay)) : 0;

    lv_anim_init(&anim_drawer_template);
    lv_anim_set_exec_cb(&anim_drawer_template, anim_y_cb);
    lv_anim_set_var(&anim_drawer_template, s_drawer_overlay);
    lv_anim_set_values(&anim_drawer_template, current_h, 0);
    lv_anim_set_duration(&anim_drawer_template, 400);
    lv_anim_set_path_cb(&anim_drawer_template, lv_anim_path_ease_in_out);
    lv_anim_set_completed_cb(&anim_drawer_template, drawer_close_end_cb);
    lv_anim_start(&anim_drawer_template);
}

static void drawer_close_end_cb(lv_anim_t * a) {
    quickSettingsPanelVisible = false;
    sound_panel_pages_gone();
    if (t_ramUpdate) {
        lv_timer_delete(t_ramUpdate);
        t_ramUpdate = NULL;
    }
    if (s_drawer_overlay) {
        lv_obj_delete(s_drawer_overlay);
        s_drawer_overlay = NULL;
    }
    if (s_drawer_backdrop) {
        lv_obj_delete(s_drawer_backdrop);
        s_drawer_backdrop = NULL;
    }
    /* Only now, once the panel is gone: hand the encoder back any earlier and
     * the release half of the press that closed the drawer lands on whatever
     * the launcher had focused — which pressed it. */
    crosspad_gui::nav_group_close(s_drawer_group);
    closeButton = NULL;
    /* The arrow always comes back: it is the bar's mode switch, not the
     * drawer's button, and the drawer closing must not leave the bar with no
     * way to reach the transport. */
    {
        if (openButton) {
            // Reappear off to the right, then slide in — both close paths
            // (arrow tap and power-button hold) get the same re-entry.
            int32_t slide = cp_unscale(lv_obj_get_width(openButton));
            lv_obj_set_style_translate_x(openButton, CP_S(slide), 0);
            lv_obj_remove_flag(openButton, LV_OBJ_FLAG_HIDDEN);

            lv_anim_init(&anim_button_template);
            lv_anim_set_exec_cb(&anim_button_template, anim_translate_x_cb);
            lv_anim_set_var(&anim_button_template, openButton);
            lv_anim_set_values(&anim_button_template, slide, 0);
            lv_anim_set_duration(&anim_button_template, DRAWER_ARROW_ANIM_MS);
            lv_anim_set_path_cb(&anim_button_template, lv_anim_path_ease_out);
            lv_anim_start(&anim_button_template);
        }
    }
}

// ── Open button (drawer arrow) lifecycle ────────────────────────────────────

/** The drawer's chevron in @p parent. The 35 x 16 PNG at scale 1; above it a
 *  line drawn at the display's own pixels, since LVGL shows a file's image at
 *  its own size only. */
static lv_obj_t * create_drawer_chevron(lv_obj_t * parent, bool down, lv_color_t color) {
    if (cp_ui_scale() <= 1.0f) {
        lv_obj_t * img = lv_image_create(parent);
        lv_image_set_src(img, down ? asset_drawer_down : asset_drawer_up);
        return img;
    }
    /* lv_line keeps the pointer, so one set of points per direction. */
    static lv_point_precise_t s_pts[2][3];
    static const int8_t kX[3] = {3, 17, 32};
    static const int8_t kDownY[3] = {4, 12, 4};
    lv_point_precise_t * p = s_pts[down ? 0 : 1];
    for (int i = 0; i < 3; i++) {
        p[i].x = CP_S(kX[i]);
        p[i].y = CP_S(down ? kDownY[i] : 16 - kDownY[i]);
    }
    lv_obj_t * line = lv_line_create(parent);
    lv_line_set_points(line, p, 3);
    lv_obj_set_size(line, CP_S(35), CP_S(16));
    lv_obj_set_style_line_width(line, CP_S(4), 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_style_line_color(line, color, 0);
    return line;
}

static void create_open_button() {
    if (openButton || !statusBarPanel) return;
    openButton = lv_button_create(statusBarPanel);
    lv_obj_add_style(openButton, &styleStatusBar, 0);
    lv_obj_t * img_open = create_drawer_chevron(openButton, true, lv_color_black());
    lv_obj_center(img_open);
    lv_obj_set_size(openButton, CP_S(QUICK_BUTTON_SIZE * 1.5), CP_S(LV_STATUS_BAR_HEIGHT));
    lv_obj_align(openButton, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(openButton, drawer_open_event_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_ext_click_area(openButton, CP_S(8));
    /* styleStatusBar zeroes the outline, and the arrow is in the encoder's
     * rotation under the transport bar: a border shows where it is. */
    lv_obj_set_style_border_color(openButton, lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_width(openButton, CP_S(2), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_radius(openButton, CP_S(4), LV_STATE_FOCUS_KEY);
    lv_obj_add_flag(openButton, LV_OBJ_FLAG_IGNORE_LAYOUT);
    if (s_app_icon_zone_right) {
        lv_obj_set_style_pad_right(s_app_icon_zone_right, CP_S((QUICK_BUTTON_SIZE * 3 / 2) + 4), 0);
    }
}

// ── Main creation ───────────────────────────────────────────────────────────

lv_obj_t * lv_CreateStatusBar(lv_obj_t * parent) {
    build_asset_paths();

    /* The previous bar's widgets died with its tree, but the file-static
     * handles still point at them. create_open_button() returns early on a
     * non-NULL openButton, so the drawer arrow was never re-created after the
     * first rebuild, and unhiding it wrote through freed memory. */
    crosspad_gui::nav_group_close(s_drawer_group);
    openButton = NULL;
    closeButton = NULL;
    s_drawer_anchor = NULL;
    sound_panel_pages_gone();
    /* The drawer is not in that tree: it lives on the overlay layer, and an
     * open one would outlive the bar it hangs from. */
    if (s_drawer_overlay && lv_obj_is_valid(s_drawer_overlay)) lv_obj_delete(s_drawer_overlay);
    if (s_drawer_backdrop && lv_obj_is_valid(s_drawer_backdrop)) lv_obj_delete(s_drawer_backdrop);
    s_drawer_overlay = NULL;
    s_drawer_backdrop = NULL;
    quickSettingsPanelVisible = false;
    if (t_ramUpdate) {
        lv_timer_delete(t_ramUpdate);
        t_ramUpdate = NULL;
    }

    lv_obj_t * cont = lv_obj_create(parent);
    status_c = cont;
    lv_obj_set_width(cont, LV_PCT(100));
    lv_obj_set_height(cont, CP_S(LV_STATUS_BAR_HEIGHT));
    lv_obj_add_style(cont, &styleStatusBar, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(cont, 0, 0);
    lv_obj_set_style_radius(cont, 0, 0);
    lv_obj_remove_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);

    // Status bar panel (icons row)
    statusBarPanel = lv_obj_create(cont);
    lv_obj_set_width(statusBarPanel, LV_PCT(100));
    /* The container's height, not LV_STATUS_BAR_HEIGHT: as a page of the
     * transport bar's row the bar is as tall as that row, icons centred. */
    lv_obj_set_height(statusBarPanel, LV_PCT(100));
    lv_obj_add_style(statusBarPanel, &styleStatusBar, 0);
    lv_obj_set_style_pad_left(statusBarPanel, CP_S(4), 0);
    lv_obj_set_style_pad_right(statusBarPanel, CP_S(4), 0);
    lv_obj_remove_flag(statusBarPanel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(statusBarPanel, LV_SCROLLBAR_MODE_OFF);
    lv_CreateStatusBarTop(statusBarPanel);

    /* The drawer follows its setting (on unless switched off). The arrow is
     * built whenever either the drawer or the swap back to the transport bar
     * has something to do with it. */
    const crosspad::CrosspadSettings * cfg = crosspad::CrosspadSettings::getInstance();
    crosspad_gui::statusbar_set_drawer_enabled(cfg && cfg->quickSettingsEnabled);
    if (s_drawer_enabled || s_arrow_handler) create_open_button();

    // Init RAM subjects once (reused across open/close cycles)
    if (!s_ram_subjects_initialized) {
        lv_subject_init_int(&s_ramUsage, 1);
        lv_subject_init_int(&s_psRamUsage, 1);
        s_ram_subjects_initialized = true;
    }

    return cont;
}

// ── Status bar top (icons) ──────────────────────────────────────────────────
// Built in the order the row shows them: the flex layout places children in
// creation order, so the builders below are called in that order.

/** Logo and app title: both centred on the bar and outside the flex row. */
static void create_logo_and_title(lv_obj_t * cont) {
    status_logo = lv_image_create(cont);
    lv_obj_add_style(status_logo, &styleStatusBar, 0);
    if (cp_ui_scale() > 1.0f) {
        /* A file's image is shown at its own size only; the boot splash's
         * wordmark is linked in, and larger than the bar's 110 px one. */
        lv_image_set_src(status_logo, &boot_splash_logo);
        lv_obj_set_size(status_logo, CP_S(110), CP_S(17));
        lv_image_set_inner_align(status_logo, LV_IMAGE_ALIGN_CONTAIN);
        lv_obj_set_style_image_recolor(status_logo, lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
        lv_obj_set_style_image_recolor_opa(status_logo, LV_OPA_COVER, 0);
    } else {
        lv_image_set_src(status_logo, asset_logo);
    }
    lv_obj_center(status_logo);
    lv_obj_add_flag(status_logo, LV_OBJ_FLAG_IGNORE_LAYOUT);

    /* Made with the bar, hidden, so it is always this bar's: one kept across
     * a rebuild would point at a label already gone. One line of fixed
     * height -- "..." only cuts a label that cannot grow. */
    status_title = lv_label_create(cont);
    lv_obj_set_size(status_title, CP_S(200), CP_S(cp_unscale(lv_font_get_line_height(&lv_font_montserrat_10))));
    lv_obj_set_style_text_font(status_title, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(status_title, lv_color_black(), 0);
    lv_obj_set_style_text_align(status_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(status_title, LV_LABEL_LONG_DOT);
    lv_label_set_text(status_title, "");
    lv_obj_center(status_title);
    lv_obj_add_flag(status_title, (lv_obj_flag_t)(LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN));
}

/** A system glyph that stays hidden until the status timer has a reason to show it. */
static lv_obj_t * create_hidden_glyph(lv_obj_t * cont, const char * symbol) {
    lv_obj_t * glyph = lv_img_create(cont);
    lv_image_set_src(glyph, symbol);
    cp_image_scale(glyph);
    lv_obj_add_flag(glyph, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_flex_grow(glyph, 0);
    lv_obj_set_height(glyph, LV_SIZE_CONTENT);
    return glyph;
}

/** Battery, charging, host, WiFi, Bluetooth, SD card: the left end of the row. */
static void create_system_icons(lv_obj_t * cont) {
    status_mains = nullptr;
    status_battery = lv_img_create(cont);
    lv_image_set_src(status_battery, LV_SYMBOL_BATTERY_FULL);
    cp_image_scale(status_battery);
    lv_obj_set_style_pad_ver(status_battery, CP_S(2), 0);
    lv_obj_set_flex_grow(status_battery, 0);
    lv_obj_set_height(status_battery, LV_SIZE_CONTENT);

    status_charging = create_hidden_glyph(cont, LV_SYMBOL_CHARGE);
    status_host = create_hidden_glyph(cont, LV_SYMBOL_USB);

    // Four bars, hidden while WiFi is not allowed.
    status_wifi = crosspad_gui::ui_wifi_bars_create(cont);
    lv_obj_set_flex_grow(status_wifi, 0);

    status_bluetooth = create_hidden_glyph(cont, LV_SYMBOL_BLUETOOTH);
    status_sd = create_hidden_glyph(cont, LV_SYMBOL_SD_CARD);
}

/** A transparent row an app's own icons go into. */
static lv_obj_t * create_app_icon_zone(lv_obj_t * cont, lv_flex_align_t main_align, uint8_t grow) {
    lv_obj_t * zone = lv_obj_create(cont);
    lv_obj_set_height(zone, LV_PCT(100));
    lv_obj_set_width(zone, LV_SIZE_CONTENT);
    lv_obj_set_layout(zone, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(zone, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(zone, main_align, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_flex_grow(zone, grow);
    lv_obj_set_style_pad_all(zone, 0, 0);
    lv_obj_set_style_pad_column(zone, CP_S(3), 0);
    lv_obj_set_style_bg_opa(zone, LV_OPA_0, 0);
    lv_obj_set_style_border_width(zone, 0, 0);
    lv_obj_remove_flag(zone, LV_OBJ_FLAG_SCROLLABLE);
    return zone;
}

/** The left zone grows with its content; the right one takes the rest of the
 *  row and aligns its icons to the end. */
static void create_app_icon_zones(lv_obj_t * cont) {
    s_app_icon_zone_left = create_app_icon_zone(cont, LV_FLEX_ALIGN_START, 0);
    s_app_icon_zone_right = create_app_icon_zone(cont, LV_FLEX_ALIGN_END, 1);
    // Default padding assumes no drawer arrow; create_open_button() bumps it.
    lv_obj_set_style_pad_right(s_app_icon_zone_right, CP_S(4), 0);

    // Icons registered against the destroyed tree lost their labels, but their
    // slots still say what to show. Re-create them, so a long-lived icon needs
    // no re-registration and nothing writes through a dangling label.
    for (int i = 0; i < STATUSBAR_MAX_APP_ICONS; i++) {
        StatusBarAppIcon * slot = &s_app_icons[i];
        if (!slot->active || !slot->content) continue;
        lv_obj_t * zone = (slot->side == crosspad_gui::StatusIconSide::Left) ? s_app_icon_zone_left
                                                               : s_app_icon_zone_right;
        lv_obj_t * lbl = lv_label_create(zone);
        lv_label_set_text(lbl, slot->content);
        lv_obj_set_style_text_color(lbl, slot->color, 0);
        lv_obj_set_height(lbl, LV_SIZE_CONTENT);
        if (slot->hidden) lv_obj_add_flag(lbl, LV_OBJ_FLAG_HIDDEN);
        slot->obj = lbl;
    }

    // Clear all app icon slots
    memset(s_app_icons, 0, sizeof(s_app_icons));
}

/** The progress ring beside the logo, shown while s_loading is not -1. */
static void create_loading_arc(lv_obj_t * cont) {
    status_loading_arc = lv_arc_create(cont);
    lv_subject_init_int(&s_loading, -1);
    lv_obj_bind_flag_if_eq(status_loading_arc, &s_loading, LV_OBJ_FLAG_HIDDEN, -1);
    lv_arc_bind_value(status_loading_arc, &s_loading);
    lv_obj_set_size(status_loading_arc, CP_S(22), CP_S(22));
    lv_arc_set_rotation(status_loading_arc, 270);
    lv_arc_set_bg_angles(status_loading_arc, 0, 360);
    lv_obj_remove_style(status_loading_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(status_loading_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(status_loading_arc, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align_to(status_loading_arc, status_logo, LV_ALIGN_OUT_RIGHT_MID, CP_S(5), 0);
    extern lv_style_t styleLoadingArc;
    lv_obj_add_style(status_loading_arc, &styleLoadingArc, LV_PART_INDICATOR);
}

/** A two-line performance column as wide as its widest text, so a digit more
 *  or less does not shift the row. */
static lv_obj_t * create_perf_column(lv_obj_t * parent, const char * widest) {
    lv_obj_t * lbl = lv_label_create(parent);
    const lv_font_t * font = &lv_font_montserrat_10;
    lv_obj_set_style_text_font(lbl, font, 0);
    // Match status bar text color (styleStatusBar uses lv_color_bw_from_color)
    lv_obj_set_style_text_color(lbl, lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
    lv_obj_set_style_bg_color(lbl, lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
    lv_obj_set_style_radius(lbl, CP_S(2), 0);
    lv_obj_set_style_pad_hor(lbl, CP_S(1), 0);
    lv_obj_set_style_text_line_space(lbl, CP_S(-2), 0);
    lv_point_t sz;
    lv_text_get_size(&sz, widest, font, 0, CP_S(-2), LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(lbl, CP_S(cp_unscale(sz.x) + 2));
    /* A value wider than the template (100 %, five digits of overruns)
     * loses its last pixels rather than growing a third line. */
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
    lv_label_set_text(lbl, "");
    return lbl;
}

/** The voice meter and the five performance columns, in the right icon zone. */
static void create_meters() {
    /* Before the perf columns, so it keeps its place when they are toggled. */
    s_voice_meter = lv_label_create(s_app_icon_zone_right);
    lv_obj_set_style_text_font(s_voice_meter, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_voice_meter,
        lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY), 0);
    lv_obj_set_style_text_align(s_voice_meter, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_voice_meter, "");
    lv_obj_add_flag(s_voice_meter, LV_OBJ_FLAG_HIDDEN);
    if (t_voice_meter) { lv_timer_delete(t_voice_meter); t_voice_meter = NULL; }
    /* 150 ms: fast enough to see a burst, slow enough that the label is not
     * repainting the bar on every block. */
    t_voice_meter = lv_timer_create(voice_meter_timer_cb, 150, NULL);

    /* Between the system icons and the arrow there are ~230 px: the five
     * columns at these widths fill ~205 of them. */
    lv_obj_set_style_pad_column(s_app_icon_zone_right, CP_S(1), 0);   // each column pads itself by 1
    s_perf_cpu_col = create_perf_column(s_app_icon_zone_right, "C0 99%\nC1 99%");
    s_perf_dsp_col = create_perf_column(s_app_icon_zone_right, "DSP 99%\nXR 999");
    s_perf_ram_col = create_perf_column(s_app_icon_zone_right, "RAM 999k\nMIN 999k");
    s_perf_ps_col  = create_perf_column(s_app_icon_zone_right, "PS 999k\nBLK 999k");
    s_perf_fps_col = create_perf_column(s_app_icon_zone_right, "FPS\n99");
    s_perf_overruns = UINT32_MAX;
    s_perf_overrun_at = 0;

    // Perf stats timer (500ms update)
    if (t_perf_stats) {
        lv_timer_delete(t_perf_stats);
        t_perf_stats = NULL;
    }
    t_perf_stats = lv_timer_create(perf_stats_timer_cb, 500, NULL);

    // Apply initial flags from settings
    uint8_t perf_flags = platformSettings().perfStatsFlags;
    crosspad_gui::statusbar_set_perf_level(perf_flags);
}

/** Starts the timer that keeps the system icons current, with every cached
 *  value set so the first tick refreshes all of them. */
static void start_status_timer() {
    // Delete previous if status bar is being re-created
    if (t_check_status) {
        lv_timer_delete(t_check_status);
        t_check_status = NULL;
    }
    const CrosspadStatus & status = platformStatus();
    s_lastSd = !status.stm32.sdDetected;
    s_lastBt = !status.bluetoothConnected;
    s_lastBtActive = !(status.bluetoothActive || status.bluetoothConnected);
    s_lastHostSlot = HostSlot::Unknown;
    s_lastCharging = -1;
    s_lastBatteryPct = kBatteryUnknown;
    s_lastBatteryLow = false;
    t_check_status = lv_timer_create(check_status_timer_cb, LV_DEF_REFR_PERIOD, NULL);
}

static lv_obj_t * lv_CreateStatusBarTop(lv_obj_t * cont) {
    lv_obj_set_layout(cont, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_logo_and_title(cont);
    create_system_icons(cont);
    create_app_icon_zones(cont);
    create_loading_arc(cont);
    create_meters();
    start_status_timer();
    return cont;
}

// ── Quick settings panel ────────────────────────────────────────────────────

// Drawer slider context — holds setting pointer plus optional hardware-apply hook.
struct DrawerSliderCtx {
    uint8_t * setting;
    lv_event_cb_t hw_apply_cb; // optional
    lv_obj_t * value;          // the percentage beside the slider
    int max;
};

static void show_percent(DrawerSliderCtx * ctx, int value) {
    if (ctx->value) lv_label_set_text_fmt(ctx->value, "%d%%", ctx->max ? value * 100 / ctx->max : 0);
}

static void drawer_slider_event_cb(lv_event_t * e) {
    auto * ctx = (DrawerSliderCtx *)lv_event_get_user_data(e);
    if (!ctx || !ctx->setting) return;
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_VALUE_CHANGED) {
        int value = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
        *(ctx->setting) = (uint8_t)value;
        show_percent(ctx, value);
        // Live hardware apply on every drag tick — keep slider feeling responsive.
        if (ctx->hw_apply_cb) ctx->hw_apply_cb(e);
    } else if (code == LV_EVENT_RELEASED) {
        // Persist only after the user lets go: NVS writes are slow.
        auto * ui = crosspad::getSettingsUI();
        if (ui) ui->saveSettings();
    }
}

static void drawer_slider_delete_cb(lv_event_t * e) {
    delete (DrawerSliderCtx *)lv_event_get_user_data(e);
}

static void check_ram_timer_cb(lv_timer_t * timer) {
    crosspad_gui::HeapStats heap = crosspad_gui::getGuiPlatform().getHeapStats();
    uint8_t ram = heap.sram_total ? (uint8_t)((heap.sram_total - heap.sram_free) * 100 / heap.sram_total) : 0;
    uint8_t psRam = heap.psram_total ? (uint8_t)((heap.psram_total - heap.psram_free) * 100 / heap.psram_total) : 0;
    lv_subject_set_int(&s_ramUsage, ram);
    lv_subject_set_int(&s_psRamUsage, psRam);
}

static lv_style_t style_track;
static lv_style_t style_indicator;
static lv_style_t style_knob;
static lv_style_t style_knob_edited;    // being turned: the knob takes the accent

static const lv_color_t kDrawerDim = lv_color_hex(0x9AA0A8);

/* A drawer row's height: 34 px, less when a board's outputs add rows and the
 * drawer would run past the screen (lv_CreateStatusBarQuickSettings). */
static int32_t s_drawer_row_h = 34;

/* A row as the Settings rows: the icon in the accent, the name, then the
 * slider, and what it is set to. */
static lv_obj_t * lv_create_my_slider(lv_obj_t * parent, const char * icon, const char * txt,
                                        int min, int max, uint8_t * setting, lv_event_cb_t hw_apply_cb)
{
    lv_obj_t * row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), CP_S(s_drawer_row_h));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, CP_S(8), 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the knob's ring and hit area

    lv_obj_t * glyph = lv_label_create(row);
    lv_obj_set_width(glyph, CP_S(20));
    lv_obj_set_style_text_font(glyph, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(glyph, CROSSPAD_THEME_PRIMARY, 0);
    lv_label_set_text(glyph, icon);

    lv_obj_t * label = lv_label_create(row);
    lv_obj_set_width(label, CP_S(70));   // "Speakers", "Line out" on one line
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, txt);

    lv_obj_t * slider = lv_slider_create(row);
    lv_obj_remove_style_all(slider);
    lv_obj_set_height(slider, CP_S(8));
    lv_obj_set_flex_grow(slider, 1);
    lv_slider_set_range(slider, min, max);

    lv_obj_t * value = lv_label_create(row);
    lv_obj_set_width(value, CP_S(40));
    lv_obj_set_style_text_font(value, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(value, kDrawerDim, 0);
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);

    if (setting != NULL) {
        lv_slider_set_value(slider, *setting, LV_ANIM_OFF);
        auto * ctx = new DrawerSliderCtx{setting, hw_apply_cb, value, max};
        show_percent(ctx, *setting);
        lv_obj_add_event_cb(slider, drawer_slider_event_cb, LV_EVENT_VALUE_CHANGED, ctx);
        lv_obj_add_event_cb(slider, drawer_slider_event_cb, LV_EVENT_RELEASED, ctx);
        lv_obj_add_event_cb(slider, drawer_slider_delete_cb, LV_EVENT_DELETE, ctx);
    } else {
        lv_slider_set_value(slider, 50, LV_ANIM_OFF);
        lv_obj_set_state(slider, LV_STATE_DISABLED, 0);
        lv_label_set_text(value, "-");
    }
    /* ADV_HITTEST makes the knob the only grabbable part of a slider, and the
     * knob is ~16 px on a 320 px screen. Grow the hit area, not the graphic. */
    lv_obj_add_flag(slider, LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_set_ext_click_area(slider, CP_S(14));

    lv_obj_add_style(slider, &style_track, LV_PART_MAIN);
    lv_obj_add_style(slider, &style_indicator, LV_PART_INDICATOR);
    lv_obj_add_style(slider, &style_knob, LV_PART_KNOB);
    crosspad_gui::nav_focus_ring(slider);
    lv_obj_add_style(slider, &style_knob_edited,
                     (lv_style_selector_t)LV_PART_KNOB | LV_STATE_EDITED);
    lv_obj_add_style(slider, &style_knob_edited,
                     (lv_style_selector_t)LV_PART_KNOB | LV_STATE_PRESSED);

    if (s_drawer_group && setting != NULL) lv_group_add_obj(s_drawer_group, slider);
    return row;
}

/* The speaker amp's gate, as a drawer row.
 *
 * The speakers' level is a slider above where the platform names its outputs;
 * this is the STM's amp enable, the same field Settings -> Audio writes. ON only *permits* Stm32Manager's SpeakerAmpGate to raise
 * REG_CTL_AUDIO_EN while the bus carries signal; OFF drops the amp at once,
 * because waiting for the 100 ms maintenance poll is audible. */
struct DrawerSwitchCtx { bool * setting; };

static void drawer_switch_event_cb(lv_event_t * e)
{
    auto * ctx = static_cast<DrawerSwitchCtx *>(lv_event_get_user_data(e));
    auto * sw = static_cast<lv_obj_t *>(lv_event_get_target(e));
    if (!ctx || !ctx->setting) return;

    const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    *ctx->setting = on;
    platformSettings().stm.audioEn = on ? 1 : 0;
    if (on) {
        crosspad_gui::getGuiPlatform().setSpeakerVolume(platformSettings().masterFX.outVolumeCodec[0][0]);
    } else {
        crosspad_gui::getGuiPlatform().writeStmConfig8(REG_CTL_AUDIO_EN, 0);
    }
}

static void drawer_switch_delete_cb(lv_event_t * e)
{
    delete static_cast<DrawerSwitchCtx *>(lv_event_get_user_data(e));
}

static lv_obj_t * lv_create_my_switch(lv_obj_t * parent, const char * icon, const char * txt,
                                      bool * setting)
{
    lv_obj_t * row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), CP_S(s_drawer_row_h));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, CP_S(8), 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    lv_obj_t * glyph = lv_label_create(row);
    lv_obj_set_width(glyph, CP_S(20));
    lv_obj_set_style_text_font(glyph, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(glyph, CROSSPAD_THEME_PRIMARY, 0);
    lv_label_set_text(glyph, icon);

    lv_obj_t * label = lv_label_create(row);
    lv_obj_set_width(label, CP_S(70));   // "Speakers", "Line out" on one line
    lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, txt);

    lv_obj_t * spacer = lv_obj_create(row);
    lv_obj_remove_style_all(spacer);
    lv_obj_set_height(spacer, CP_S(1));
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_remove_flag(spacer, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * sw = lv_switch_create(row);
    lv_obj_set_size(sw, CP_S(40), CP_S(20));
    if (setting != NULL) {
        if (*setting) lv_obj_add_state(sw, LV_STATE_CHECKED);
        auto * ctx = new DrawerSwitchCtx{setting};
        lv_obj_add_event_cb(sw, drawer_switch_event_cb, LV_EVENT_VALUE_CHANGED, ctx);
        lv_obj_add_event_cb(sw, drawer_switch_delete_cb, LV_EVENT_DELETE, ctx);
        if (s_drawer_group) lv_group_add_obj(s_drawer_group, sw);
    } else {
        lv_obj_set_state(sw, LV_STATE_DISABLED, 0);
    }
    lv_obj_set_ext_click_area(sw, CP_S(10));
    return row;
}

static void initSliderStyle() {
    // Once: the drawer overlay is rebuilt on every open, and lv_style_init()
    // on an initialised style orphans its property array.
    static bool s_ready = false;
    if (s_ready) return;
    s_ready = true;

    lv_style_init(&style_track);
    lv_style_set_bg_opa(&style_track, LV_OPA_COVER);
    lv_style_set_bg_color(&style_track, lv_color_make(45, 45, 45));
    lv_style_set_radius(&style_track, LV_RADIUS_CIRCLE);

    lv_style_init(&style_indicator);
    lv_style_set_bg_opa(&style_indicator, LV_OPA_COVER);
    lv_style_set_bg_color(&style_indicator, CROSSPAD_THEME_PRIMARY);
    lv_style_set_radius(&style_indicator, LV_RADIUS_CIRCLE);

    lv_style_init(&style_knob);
    lv_style_set_bg_opa(&style_knob, LV_OPA_COVER);
    lv_style_set_bg_color(&style_knob, lv_color_white());
    lv_style_set_radius(&style_knob, LV_RADIUS_CIRCLE);
    lv_style_set_pad_all(&style_knob, CP_S(5));

    lv_style_init(&style_knob_edited);
    lv_style_set_bg_color(&style_knob_edited, CROSSPAD_THEME_PRIMARY);
}

/* The drawer's output levels, by IOutputLevels index. */
static constexpr int kDrawerMaxOutputs = 4;
static uint8_t s_drawer_levels[kDrawerMaxOutputs];

/* With a sound panel (ISoundPanel) the drawer has three pages between its edge
 * and its footer, and the footer has their tabs where the memory figures were. */
static constexpr int32_t kTabsH = 34;
static lv_obj_t * s_page_body = NULL;
static lv_obj_t * s_tabs[3] = {};
static crosspad_gui::PanelTab s_tab = crosspad_gui::PanelTab::Sound;
static lv_timer_t * t_rec_tab = NULL;

static void build_sound_rows(lv_obj_t * cont, int32_t room);
static void show_tab(crosspad_gui::PanelTab tab);

static void sound_panel_pages_gone() {
    crosspad_gui::sound_panel_close_page();
    if (t_rec_tab) { lv_timer_delete(t_rec_tab); t_rec_tab = NULL; }
    s_page_body = NULL;
    for (auto & t : s_tabs) t = NULL;
}

static void paint_tabs() {
    for (int i = 0; i < 3; i++) {
        const bool on = i == (int)s_tab;
        lv_obj_set_style_bg_color(s_tabs[i], on ? CROSSPAD_THEME_PRIMARY : lv_color_make(45, 45, 45), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(s_tabs[i], 0), on ? lv_color_bw_from_color(CROSSPAD_THEME_PRIMARY)
                                    : i == 2 ? lv_color_hex(0xFF8080) : lv_color_white(), 0);
    }
}

static void rec_tab_timer_cb(lv_timer_t *) {
    char t[24];
    crosspad_gui::sound_panel_rec_text(t, sizeof(t));
    lv_obj_t * l = lv_obj_get_child(s_tabs[2], 0);
    if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

static int32_t page_height() { return LV_DRAWER_MAX_HEIGHT - kTabsH - 2 * 4 - 2; }

static void show_tab(crosspad_gui::PanelTab tab) {
    crosspad_gui::sound_panel_close_page();
    s_tab = tab;
    if (s_drawer_group) lv_group_remove_all_objs(s_drawer_group);
    lv_obj_clean(s_page_body);
    if (tab == crosspad_gui::PanelTab::Sound) build_sound_rows(s_page_body, page_height());
    else crosspad_gui::sound_panel_open_page(s_page_body, s_drawer_group, tab, page_height());
    if (s_drawer_group) {
        for (lv_obj_t * t : s_tabs) lv_group_add_obj(s_drawer_group, t);
        lv_group_add_obj(s_drawer_group, closeButton);
    }
    paint_tabs();
}

static void tab_event_cb(lv_event_t * e) {
    const auto tab = (crosspad_gui::PanelTab)(uintptr_t)lv_event_get_user_data(e);
    if (tab != s_tab) show_tab(tab);
    if (s_drawer_group) lv_group_focus_obj(s_tabs[(int)tab]);
}

static void create_tabs(lv_obj_t * footer) {
    static const char * const kNames[] = {"SOUND", "USB", "REC"};
    for (int i = 0; i < 3; i++) {
        lv_obj_t * t = lv_button_create(footer);
        lv_obj_remove_style_all(t);
        lv_obj_set_size(t, CP_S(10), CP_S(kTabsH - 4));
        lv_obj_set_flex_grow(t, 1);
        lv_obj_set_style_radius(t, CP_S(8), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_t * l = lv_label_create(t);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_label_set_text(l, kNames[i]);
        lv_obj_center(l);
        lv_obj_add_event_cb(t, tab_event_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        crosspad_gui::nav_focus_ring(t);
        s_tabs[i] = t;
    }
    t_rec_tab = lv_timer_create(rec_tab_timer_cb, 250, NULL);
    rec_tab_timer_cb(NULL);
}

static void lv_CreateStatusBarQuickSettings(lv_obj_t * cont) {
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(cont, 0, 0);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);

    initSliderStyle();

    /* The drawer takes the navigation encoder while it is open: the sliders and
     * the close arrow are all small targets, and the encoder is the way to hit
     * them without aiming. */
    s_drawer_group = crosspad_gui::nav_group_open();

    const bool tabs = crosspad_gui::sound_panel_available();
    if (tabs) {
        /* On the outputs, as ever; on the take while one is being made. */
        s_tab = crosspad_gui::sound_panel_recording() ? crosspad_gui::PanelTab::Rec : crosspad_gui::PanelTab::Sound;
        lv_obj_set_style_pad_ver(cont, CP_S(4), 0);
        s_page_body = lv_obj_create(cont);
        lv_obj_remove_style_all(s_page_body);
        lv_obj_set_size(s_page_body, LV_PCT(100), CP_S(page_height()));
        lv_obj_set_flex_flow(s_page_body, LV_FLEX_FLOW_COLUMN);
        lv_obj_remove_flag(s_page_body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_page_body, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    } else {
        build_sound_rows(cont, LV_DRAWER_MAX_HEIGHT - 30 - 2 * 6 - 2);
    }
    /* The tabs, or memory small and dim, and the way back up. */
    lv_obj_t * footer = lv_obj_create(cont);
    lv_obj_remove_style_all(footer);
    lv_obj_set_size(footer, LV_PCT(100), CP_S(tabs ? kTabsH : 30));
    lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(footer, CP_S(tabs ? 6 : 14), 0);
    lv_obj_remove_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(footer, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the close button's ring

    if (tabs) {
        create_tabs(footer);
    } else {
        lv_obj_t * ram = lv_label_create(footer);
        lv_obj_t * psRam = lv_label_create(footer);
        for (lv_obj_t * l : {ram, psRam}) {
            lv_obj_set_style_text_font(l, &lv_font_montserrat_10, 0);
            lv_obj_set_style_text_color(l, kDrawerDim, 0);
        }
        lv_label_bind_text(ram, &s_ramUsage, "RAM %d%%");
        lv_label_bind_text(psRam, &s_psRamUsage, "PSRAM %d%%");
        lv_obj_set_flex_grow(psRam, 1);

        t_ramUpdate = lv_timer_create(check_ram_timer_cb, 1000, NULL);
    }

    closeButton = lv_button_create(footer);
    lv_obj_remove_style_all(closeButton);
    lv_obj_set_size(closeButton, CP_S(44), CP_S(tabs ? kTabsH - 4 : 24));
    lv_obj_set_style_radius(closeButton, CP_S(8), 0);
    lv_obj_set_style_bg_color(closeButton, lv_color_make(45, 45, 45), 0);
    lv_obj_set_style_bg_opa(closeButton, LV_OPA_COVER, 0);
    lv_obj_t * img_close = create_drawer_chevron(closeButton, false, CROSSPAD_THEME_PRIMARY);
    lv_obj_set_style_image_recolor(img_close, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_set_style_image_recolor_opa(img_close, LV_OPA_COVER, 0);
    lv_obj_center(img_close);
    lv_obj_add_event_cb(closeButton, drawer_close_event_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(closeButton, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_ext_click_area(closeButton, CP_S(20));
    lv_obj_set_style_outline_color(closeButton, lv_color_white(), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(closeButton, CP_S(2), LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(closeButton, CP_S(2), LV_STATE_FOCUSED);

    if (tabs) show_tab(s_tab);
    if (s_drawer_group) {
        if (!tabs) lv_group_add_obj(s_drawer_group, closeButton);
        lv_group_focus_obj(lv_group_get_obj_by_index(s_drawer_group, 0));
    }
}

static void build_sound_rows(lv_obj_t * cont, const int32_t room) {
    /* The outputs, by the names the board gives them (IOutputLevels) --
     * "Speakers", "Phones", "Line out", the names Settings and the Mixer show
     * -- one slider each. The labels used to be "Out 1" and "Out 2" over
     * outVolumeCodec[1][0] and [0][0]: on PCB 2.0 those are Line out (the
     * jack marked Out 3/4) and the speakers alone, and the phones (Out 1/2)
     * had no slider at all.
     *
     * The speakers' switch below stays: it is their amp gate on the STM
     * (REG_CTL_AUDIO_EN), not a level. */
    crosspad::IOutputLevels * ol = crosspad::getPlatformServices().outputLevels;
    const int outputs = ol ? (ol->outputs() < kDrawerMaxOutputs ? ol->outputs() : kDrawerMaxOutputs) : 2;

    /* Rows, outputs + the speakers' switch + Pads + Screen, and what is left
     * of the screen under the bar for them beside the footer and the panel's
     * padding and border (@p room). */
    const int32_t rows = outputs + 3;
    s_drawer_row_h = room / rows < 34 ? room / rows : 34;
    if (s_drawer_row_h < 24) s_drawer_row_h = 24;

    auto rgb_apply = [](lv_event_t * e) {
        (void)e;
        crosspad::getPadLedController().setBrightness(platformSettings().RGBbrightness);
    };
    auto lcd_apply = [](lv_event_t * e) {
        (void)e;
        crosspad_gui::getGuiPlatform().setLcdBrightness(platformSettings().LCDbrightness);
    };

    // Codec volume range is 0..100 — a 0..127 slider wasted its top third on a clamp.
    if (ol) {
        /* The row helper writes a uint8_t, so each output has a shadow here
         * and the apply hands on the one that moved -- as Settings does. */
        auto level_apply = [](lv_event_t * e) {
            (void)e;
            crosspad::IOutputLevels * ol = crosspad::getPlatformServices().outputLevels;
            if (!ol) return;
            for (int i = 0; i < ol->outputs() && i < kDrawerMaxOutputs; ++i) {
                if (s_drawer_levels[i] != ol->level(i)) ol->setLevel(i, s_drawer_levels[i]);
            }
        };
        for (int i = 0; i < outputs; ++i) {
            s_drawer_levels[i] = (uint8_t)ol->level(i);
            lv_create_my_slider(cont, LV_SYMBOL_AUDIO, ol->name(i), 0, 100,
                                &s_drawer_levels[i], level_apply);
        }
    } else {
        /* No names from the platform: the two codecs' levels, under the
         * names Settings gives them on such a platform. */
        auto phones_apply = [](lv_event_t * e) {
            (void)e;
            crosspad_gui::getGuiPlatform().setSpeakerVolume(platformSettings().masterFX.outVolumeCodec[0][0]);
        };
        auto line_apply = [](lv_event_t * e) {
            (void)e;
            crosspad_gui::getGuiPlatform().setHeadphoneVolume(platformSettings().masterFX.outVolumeCodec[1][0]);
        };
        lv_create_my_slider(cont, LV_SYMBOL_AUDIO, "Phones", 0, 100,
                            &(platformSettings().masterFX.outVolumeCodec[0][0]), phones_apply);
        lv_create_my_slider(cont, LV_SYMBOL_UPLOAD, "Line out", 0, 100,
                            &(platformSettings().masterFX.outVolumeCodec[1][0]), line_apply);
    }
    lv_create_my_switch(cont, LV_SYMBOL_VOLUME_MID, "Speaker",
                        &(platformSettings().masterFX.speakersEnabled));
    lv_create_my_slider(cont, LV_SYMBOL_KEYBOARD, "Pads", 0, 255, &(platformSettings().RGBbrightness), rgb_apply);
    lv_create_my_slider(cont, LV_SYMBOL_EYE_OPEN, "Screen", crosspad::kLcdBrightnessMinPct, crosspad::kLcdBrightnessMaxPct,
                        &(platformSettings().LCDbrightness), lcd_apply);
}
