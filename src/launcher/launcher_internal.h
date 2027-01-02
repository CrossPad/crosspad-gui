// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* What the launcher's screens share (launcher_home.cpp, _list, _pads, _shelf, _pages). */

#ifdef USE_LVGL
#include <memory>

#include "lvgl.h"
#include "crosspad-gui/launcher/launcher_home.h"

namespace crosspad_gui::launcher {

inline const lv_color_t kText  = LV_COLOR_MAKE(0xE8, 0xEA, 0xED);
inline const lv_color_t kSub   = LV_COLOR_MAKE(0x9A, 0xA1, 0xAA);
inline const lv_color_t kLine  = LV_COLOR_MAKE(0x2C, 0x31, 0x38);
inline const lv_color_t kNew   = LV_COLOR_MAKE(0xFF, 0xAE, 0x42);   ///< a new version
inline const lv_color_t kError = LV_COLOR_MAKE(0xFF, 0x7A, 0x7A);
constexpr uint32_t kPlaceColor = 0x5AB8FF;                           ///< Store, Updates, Wi-Fi

lv_color_t tone_color(LauncherTone tone);

/// The four that are not firmware, in the order of their pads 13-16.
constexpr uint8_t kPlaces = 4;
constexpr uint8_t kPlacePad = kLauncherFwPads;   ///< their first pad's index
struct Place {
    const char* name;
    const char* symbol;
    LauncherAct act;
};
extern const Place kPlace[kPlaces];
/// The text under one: "1 new", "on"; "" for none.
void place_sub(uint8_t place, char* out, size_t n);

/// A firmware's icon in a square, or its letter while there is none. Read
/// from the card when it is shown, let go when it is not.
struct Icon {
    lv_obj_t* img = nullptr;
    lv_obj_t* letter = nullptr;
    const lv_image_dsc_t* dsc = nullptr;
    uint32_t ticket = 0;
    bool missing = false;
    bool large = false;   ///< wider than the usual icon: the package's large one
    bool standIn = false; ///< shows the usual one until the large one is read
    uint32_t color = 0;   ///< for its pad, from the icon that is shown
    char pkg[crosspad::kFwPackageNameMax] = {};
    char id[crosspad::kFwKitMax] = {};
    char version[crosspad::kFwPkgVersionMax] = {};

    void create(lv_obj_t* parent, int32_t x, int32_t y, int32_t side, const lv_font_t* letterFont);
    /// @p name: whose first letter it is, nullptr: the firmware's short name.
    /// @p later: only an icon that is held already; the next is retry()'s.
    void show(const LauncherFw& fw, const char* name = nullptr, bool later = false);
    void clear();         ///< nothing in it; before its objects go, too
    void retry();         ///< a request the full queue refused
    bool waiting() const { return id[0] && (!dsc || standIn) && !missing; }
};

/// Wi-Fi bars and battery, top right of @p parent; corner_update() on a timer.
struct Corner {
    lv_obj_t* wifi = nullptr;
    lv_obj_t* battery = nullptr;
    void create(lv_obj_t* parent, int32_t w, int32_t down = 0);
    void update();
};

/// A label of one line and a fixed width, ending in dots when it has to.
lv_obj_t* text_line(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, int32_t x, int32_t y, int32_t w,
                    lv_text_align_t align);
/// Its text, set only when it is another one: LVGL gives a cut one back with
/// its dots, so cp_label_text() would set it, and draw it, every time.
void line_text(lv_obj_t* line, const char* text);
/// What a person or another program wrote, in letters the fonts have; false: not all of it.
bool shown_text(const char* text, char* out, size_t n);
/// A firmware's name, or its id when the fonts cannot write it.
void shown_name(const LauncherFw& fw, char* out, size_t n);
/// The first of the fonts @p text fits in, @p w wide; the last one when none.
const lv_font_t* font_for(const char* text, int32_t w, const lv_font_t* big, const lv_font_t* small);

// ── launcher_home.cpp, for the views and pages ──────────────────────────────

const LauncherModel& model();
LauncherRules& rules();
const LauncherHooks& hooks();
lv_group_t* home_group();
lv_obj_t* home_root();
/// It did not start (launcher_failed_open()).
bool failed(const LauncherFw& fw);
void set_failed(const LauncherFw& fw);
/// Does what the rules said.
void act(const LauncherAction& a);
/// @p obj's presses and focus come to the home's rules: on everything a
/// finger or the encoder can choose on a view.
void watch_input(lv_obj_t* obj);
LauncherInput input_of(lv_indev_t* in);
/// In a CLICKED handler: false when this click is not one of the screen's.
bool click_ok();
/// In a LONG_PRESSED handler: false likewise; true ends the press here, so
/// that letting go clicks nothing on the page the long press opened.
bool hold_ok(lv_event_t* e);
/// The firmware @p fw (an index, -1: none) is what was under the press when it
/// began. New data may have put another one there meanwhile: that one was not chosen.
bool was_pressed(int fw);
/// A person has turned or pressed something here.
bool touched();
/// In a FOCUSED handler: the focus came by a turn, not by our own calls or a finger.
bool turned();
/// Our own focus calls: FOCUSED is not a turn while one lives.
struct Quiet {
    Quiet();
    ~Quiet();
};
/// A page opened or closed: whose the pads are.
void cover_changed();
/// From a list opened once back to the map.
void leave_list_once();

// ── The three views ─────────────────────────────────────────────────────────

/// @p focusPad: the pad (0-15) the encoder goes to; < 0: the last used firmware's.
void pads_build(lv_obj_t* root, int32_t w, int32_t h, int focusPad);
int pads_focused();         ///< -1: none
int pads_fw_at(lv_obj_t* cell);   ///< the firmware of a cell, -1: none
void pads_choose(int fw);   ///< the encoder goes to it; so in the other two
void pads_refresh();        ///< texts of the moment; cheap when nothing changed
void pads_destroy();        ///< icons let go; the objects are the root's to delete
bool pads_icons_retry();    ///< true: one is still to come
const Icon* pads_icon(uint8_t padIdx);

void list_build(lv_obj_t* root, int32_t w, int32_t h);
void list_update();         ///< as shelf_update()
void list_choose(int fw);
void list_refresh();
void list_tick();
void list_destroy();
bool list_icons_retry();

void shelf_build(lv_obj_t* root, int32_t w, bool keepPlace);
void shelf_update();        ///< the list changed: the same objects show it, a press on them goes on
void shelf_choose(int fw);
int shelf_fw_at(lv_obj_t* tile);
void shelf_refresh();
void shelf_destroy();
bool shelf_icons_retry();

/// The list's corner: Store, Updates, Wi-Fi, Settings.
void launcher_menu_open();

/// The model changed: rows of the page may come of it.
void page_update();
void pages_refresh();
bool pages_icons_retry();
/// All of them off the screen; they are deleted, and say so, when what it returns goes.
std::shared_ptr<void> pages_take();

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
