// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file launcher_net.h
 * @brief Two pages over the launcher's home (launcher_home.h), for all of its
 *        views: Wi-Fi, with a password's keyboard and the connected network's
 *        page, and Updates.
 *
 * They know no Wi-Fi and no update code: the launcher says what there is, is
 * told what was chosen, and says again when something changed. LVGL thread
 * only, the hooks' calls too; a hook may close pages or the home. Under a page
 * that opened over them they stay, and are told what is new.
 */

#ifdef USE_LVGL
#include "crosspad-gui/launcher/launcher_home.h"

namespace crosspad_gui {

// ── Wi-Fi ───────────────────────────────────────────────────────────────────

constexpr size_t kLauncherSsidMax = 32;      ///< bytes, as 802.11 has it
constexpr size_t kLauncherPasswordMin = 8;   ///< a WPA passphrase: 8 to 63 characters, ASCII
constexpr size_t kLauncherPasswordMax = 63;

enum class LauncherNetState : uint8_t {
    New,             ///< never joined
    Saved,           ///< its password is kept
    Connecting,
    Connected,
    WrongPassword,   ///< the last try's answer
    Failed,          ///< another one: `why`
};

struct LauncherNet {
    char ssid[kLauncherSsidMax + 1] = {};
    LauncherNetState state = LauncherNetState::New;
    bool open = false;               ///< joined without a password
    bool kept = false;               ///< its password is, so one that Failed is tried again with it, else asked for
    char why[28] = {};               ///< of Failed: "network not found"
};

struct LauncherWifi {
    bool on = false;
    bool scanning = false;
    const LauncherNet* nets = nullptr;   ///< each name once, the strongest first; the one being joined among them until its answer
    size_t count = 0;
};

/// Any of them may be nullptr.
struct LauncherWifiHooks {
    void (*allow)(bool on, void* user) = nullptr;
    void (*scan)(void* user) = nullptr;
    /// Join it. @p password: as typed, 8 to 63 characters, and only for the
    /// length of the call, even when that closes the page; nullptr: the one that is kept, or none is needed.
    /// From this call on the network is Connecting until there is an answer.
    void (*join)(const char* ssid, const char* password, void* user) = nullptr;
    void (*disconnect)(const char* ssid, void* user) = nullptr;   ///< its password is kept
    void (*forget)(const char* ssid, void* user) = nullptr;       ///< and leave it
    void (*closed)(void* user) = nullptr;                         ///< the page has gone; opens nothing, may close others or the home
    void* user = nullptr;
};

/// The networks are copied. A password that was wrong stays in its field, on
/// the page it was typed on, which waits there for the answer; it is wiped
/// when that page closes.
void launcher_wifi_open(const LauncherWifiHooks& hooks, const LauncherWifi& wifi);
/// Something changed; does nothing without the page.
void launcher_wifi_update(const LauncherWifi& wifi);

// ── Updates ─────────────────────────────────────────────────────────────────

/// What the home's model does not say. New versions and whether a check runs
/// are the model's: launcher_home_update() is this page's too.
struct LauncherUpdateInfo {
    bool online = false;                    ///< else the first row leads to Wi-Fi
    bool automatic = true;
    bool beta = false;
    const char* checked = nullptr;          ///< "2 min ago", nullptr: never yet
    const char* note = nullptr;             ///< in place of it: "no answer from the store"
    const char* launcherVersion = nullptr;  ///< the one that runs
};

struct LauncherUpdatesHooks {
    /// @p fw: nullptr for the launcher itself.
    void (*update)(const LauncherFw* fw, void* user) = nullptr;
    void (*check)(void* user) = nullptr;
    void (*automatic)(bool on, void* user) = nullptr;
    void (*beta)(bool on, void* user) = nullptr;
    void* user = nullptr;
};

/// The info's texts are copied.
void launcher_updates_open(const LauncherUpdatesHooks& hooks, const LauncherUpdateInfo& info);
void launcher_updates_update(const LauncherUpdateInfo& info);

} // namespace crosspad_gui

#endif // USE_LVGL
