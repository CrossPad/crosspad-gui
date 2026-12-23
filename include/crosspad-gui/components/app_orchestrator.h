// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file app_orchestrator.h
 * @brief Shared app lifecycle orchestration for LVGL platforms.
 *
 * Eliminates duplicated on_app_selected / on_popup_close / AddApps /
 * LoadMainScreen logic that was previously copy-pasted across every
 * platform's gui.cpp.
 *
 * Platforms provide hooks for platform-specific behavior (icon path
 * resolution, pre-launch interception like kit-selector overlays).
 */

#ifdef USE_LVGL

#include "crosspad-gui/app/ILvglApp.h"
#include "crosspad-gui/components/main_screen.h"
#include "crosspad/app/AppEntry.hpp"
#include <memory>
#include <vector>

namespace crosspad_gui {

// ── Hook types ───────────────────────────────────────────────────────────────

/// Called before an app is launched.  Return true to proceed normally,
/// false to cancel (e.g. platform intercepted with a kit-selector overlay).
using PreLaunchHook = bool (*)(ILvglApp* app, lv_obj_t* app_container);

/// Transform an icon path before App creation (e.g. prepend asset prefix).
/// Return the resolved path.  May return the original pointer unchanged.
using IconResolverFn = const char* (*)(size_t index, const char* icon);

/// Factory that creates a platform-specific App (which inherits ILvglApp)
/// from an AppEntry.  Called once per registered LVGL app during populateApps().
///
/// Returns a std::shared_ptr, and should hand the app a weak reference to it
/// (ILvglApp::setSelfRef()) so destroyAppAsync() can keep the app alive
/// across the deferred close. Use crosspad_gui::defaultAppFactory<App>.
using AppFactoryFn = std::shared_ptr<ILvglApp> (*)(lv_obj_t* container,
                                    const char* name,
                                    const char* icon,
                                    lv_obj_t* (*createLVGL)(lv_obj_t*, App*),
                                    void (*destroyLVGL)(lv_obj_t*));

// ── Configuration ────────────────────────────────────────────────────────────

struct OrchestratorConfig {
    PreLaunchHook  pre_launch    = nullptr;  ///< Optional pre-launch hook
    IconResolverFn icon_resolver = nullptr;  ///< Optional icon path transformer
    AppFactoryFn   app_factory   = nullptr;  ///< Required: creates platform App
    /// Optional: false for an app the home screens leave out, though it is
    /// there to be started by its name.
    bool         (*in_launcher)(const char* name) = nullptr;
};

// ── AppOrchestrator ──────────────────────────────────────────────────────────

class AppOrchestrator {
public:
    static AppOrchestrator& getInstance();

    /// Configure the orchestrator.  Call once before populateApps().
    void init(const OrchestratorConfig& config);

    /// Iterate AppRegistry, create App objects via factory, populate launcher
    /// info list.  Replaces the platform's AddApps() function.
    void populateApps(lv_obj_t* container);

    /// Standard on_app_selected callback for MainScreenConfig / LauncherConfig.
    /// Casts void* to ILvglApp*, handles destroy-previous + start + resume.
    static void onAppSelected(void* app_ptr, lv_obj_t* app_container);

    /// Standard on_popup_close callback.  Destroys the app.
    static void onPopupClose(void* app_ptr);

    /// Build the main screen using the shared launcher.
    /// Destroys the currently running app first.
    /// Replaces the platform's LoadMainScreen() function.
    MainScreenResult loadMainScreen(lv_obj_t* parent,
                                    const MainScreenConfig& config);

    // ── Accessors ────────────────────────────────────────────────────────

    ILvglApp* getRunningApp() const { return runningApp_; }
    void setRunningApp(ILvglApp* app) { runningApp_ = app; }

    /// The app that actually owns the screen right now — the most recently
    /// started one that is still up, which is not always runningApp_: an app
    /// launched from the pre-launch hook (the sampler's kit-selector gate) is
    /// hand-built and never handed to setRunningApp(). Falls back to
    /// runningApp_, and returns nullptr in the bare launcher.
    ILvglApp* getForegroundApp() const;

    /// Called by AppBase::start() / destroyApp(); platforms do not call these.
    void noteAppStarted(ILvglApp* app);
    void noteAppStopped(ILvglApp* app);

    /// The way back: the registered apps opened since the last one opened from
    /// home, oldest first. Every start of a registered app goes on top, and a
    /// start of one already in it drops what was opened after it -- so an app
    /// handing the screen back (the Recorder to Arrange) is a step back, not a
    /// step forward. Home (the launcher, mode_overlay_go_home(), a rebuilt
    /// main screen) starts it again.
    void clearHistory() { history_.clear(); }

    /// The newest app of the way back: the one the screen came from while a
    /// launch is being decided (OrchestratorConfig::pre_launch); nullptr from home.
    ILvglApp* historyTop() const { return history_.empty() ? nullptr : history_.back(); }

    /// One step back from @p current, which owns the screen: it leaves the
    /// history and the app under it is returned, or nullptr when the next step
    /// back is home (or @p current is not the history's top -- a hand-built
    /// overlay -- and the history is left alone). powerBack() opens what this
    /// returns; a screen with its own way out (the kit browser) does the same.
    ILvglApp* historyBack(ILvglApp* current);

    /// Told every time an app starts or stops, from inside start() or
    /// destroyApp() -- so it must not start or destroy apps itself; defer.
    /// The MODE map uses it to come up as home when nothing is left on screen.
    void setForegroundChangedHandler(void (*fn)()) { onForegroundChanged_ = fn; }

    /// Told by onAppSelected() before it does anything else, however the app
    /// was asked for (the launcher, a MODE map cell, CDC APP_START, the
    /// simulator's app_start, one app handing over to another). A screen that
    /// holds the pads above every app -- the MODE map -- closes there, so the
    /// previous app's teardown and the next one's start find their own entry
    /// on top of the pad-logic stack.
    void setBeforeLaunchHandler(void (*fn)()) { onBeforeLaunch_ = fn; }

    const std::vector<std::shared_ptr<ILvglApp>>& getApps() const { return apps_; }
    const std::vector<LauncherAppInfo>& getAppInfos() const { return infos_; }

    /// Whether the home screens offer the app of this name (OrchestratorConfig::in_launcher).
    bool inLauncher(const char* name) const { return !config_.in_launcher || config_.in_launcher(name); }

private:
    AppOrchestrator() = default;

    OrchestratorConfig config_{};
    ILvglApp* runningApp_ = nullptr;
    std::vector<ILvglApp*> history_;               ///< see clearHistory()
    bool isRegistered(const ILvglApp* app) const;
    void (*onForegroundChanged_)() = nullptr;
    void (*onBeforeLaunch_)() = nullptr;

    std::vector<ILvglApp*> started_;               ///< Start order, newest last
    std::vector<std::shared_ptr<ILvglApp>> apps_;   ///< Owned App objects
    std::vector<LauncherAppInfo>           infos_;  ///< Parallel launcher descriptors
    std::vector<LauncherAppInfo>           shown_;  ///< Those of them the launcher offers
};

} // namespace crosspad_gui

#endif // USE_LVGL
