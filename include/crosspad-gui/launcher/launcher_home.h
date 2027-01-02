// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file launcher_home.h
 * @brief The launcher firmware's home screen: a list, a shelf or a map of the
 *        pads; "did not start"; and the pages over it, which are lists too
 *        (the menu, Settings, a firmware's options).
 *
 * The launcher says what there is (LauncherModel, launcher/LauncherHome.hpp)
 * and gets back what was chosen (LauncherHooks); the rules in between --
 * countdown, what a hit, a hold and a turn mean -- are LauncherRules'.
 * Nothing here reads flash, NVS or the network. Icons come from the
 * platform's IFwViewService, as in the other Firmware views: register one
 * before opening. The corner's Wi-Fi bars and battery follow platformStatus().
 *
 * LVGL thread only, the hooks' calls too. One home at a time.
 */

#ifdef USE_LVGL
#include "lvgl.h"
#include "crosspad-gui/launcher/LauncherHome.hpp"

namespace crosspad_gui {

/// What the person chose. Any of them may be nullptr, `start` and the view's two aside.
struct LauncherHooks {
    /// Start it: switch the slot, or copy it from the card first. `byItself`:
    /// the countdown ran out. True: the launcher has taken the screen, and the
    /// home does nothing until launcher_home_resume(). False: not now.
    bool (*start)(const LauncherFw& fw, bool byItself, void* user) = nullptr;
    void (*options)(const LauncherFw& fw, void* user) = nullptr;   ///< launcher_options_open() fits here
    void (*reinstall)(const LauncherFw& fw, void* user) = nullptr; ///< "did not start"
    void (*store)(void* user) = nullptr;
    void (*updates)(void* user) = nullptr;
    void (*wifi)(void* user) = nullptr;
    void (*setup)(void* user) = nullptr;                           ///< launcher_setup_open() fits here
    /// NVS "launcher"/"view": launcherViewFromStored() of what is there,
    /// kLauncherViewDefault when nothing is / keep it.
    LauncherView (*getView)(void* user) = nullptr;
    void (*setView)(LauncherView view, void* user) = nullptr;
    void* user = nullptr;
};

/// Builds the home on @p parent, all of its area, with the pads and the
/// encoder on it. `m.fw` is read, not copied: it stays until
/// launcher_home_close(), and a change to it is followed by launcher_home_update().
void launcher_home_open(lv_obj_t* parent, const LauncherHooks& hooks, const LauncherBegin& begin, const LauncherModel& m);
void launcher_home_close();
bool launcher_home_is_open();

/// Something of the model changed. A countdown goes on.
void launcher_home_update(const LauncherModel& m);

/// The encoder goes to this firmware, in any view: what was installed just now,
/// so that one press starts it. A countdown ends. Not one of the model's: nothing.
void launcher_home_choose(const char* id);

/// The launcher's own screen over the home has gone, or a start came to nothing.
void launcher_home_resume();

/// A person did something the home cannot see: the countdown ends.
void launcher_home_input();

/// The setting changed: applies at once, and tells hooks.setView.
void launcher_home_set_view(LauncherView view);
/// What is on the screen, a shelf opened once included.
LauncherView launcher_home_view();

/// "DOOM did not start", its cause and what to do about it, over the home,
/// which waits and says it of that firmware until it is started again. @p id
/// is one of the model's; does nothing with another.
void launcher_failed_open(const char* id, LauncherCause cause);

enum class LauncherSwitch : uint8_t { None, Off, On };

/// A row of a page. Texts are copied.
struct LauncherRow {
    const char* text = "";
    const char* value = nullptr;      ///< right, dim
    void (*pressed)(void* user) = nullptr;
    void* user = nullptr;
    const char* sub = nullptr;        ///< under the text, dim
    LauncherSwitch toggle = LauncherSwitch::None;   ///< a switch at the right, in place of the value
    bool badge = false;               ///< the value in orange: something new
    const LauncherFw* icon = nullptr; ///< whose icon is before the text (id, pkg, version)
    const char* heading = nullptr;    ///< over this row: the first of its part
    const char* hint = nullptr;       ///< what the footer says while it is chosen; nullptr: "Press: choose"
};

/// The Settings page: "Home screen" (list / shelf / pads), then the launcher's own rows.
void launcher_setup_open(const LauncherRow* rows, size_t count);

/// A firmware's page: its name, and the launcher's rows, the first chosen.
void launcher_options_open(const LauncherFw& fw, const LauncherRow* rows, size_t count);

/// A page opened while another is open goes over it: the menu's Settings leads
/// back to the menu. Closes the one on top; safe from its own rows.
void launcher_page_close();
/// Closes them all: the home is there again.
void launcher_pages_close();
bool launcher_page_is_open();
/// A value changed: row @p index of the launcher's own, on the page on top.
void launcher_page_set_value(size_t index, const char* value);
void launcher_page_set_switch(size_t index, bool on);

} // namespace crosspad_gui

#endif // USE_LVGL
