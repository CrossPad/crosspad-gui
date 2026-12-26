// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file LauncherHome.hpp
 * @brief The launcher's home screen without LVGL: the firmwares it offers, and
 *        the rules its three views (list, shelf, pad map) follow.
 *
 * - 10 s after a power-up the firmware that ran last starts by itself.
 * - A hit on a firmware's pad, or a tap on its tile, starts it at once; the
 *   pad held for 0.5 s opens its options instead, so the hit counts when the
 *   pad is let go.
 * - Every other touch, pad, turn or press stops the countdown for good.
 * - The encoder's press starts the firmware shown on the shelf, or the list's
 *   chosen one, countdown or not. On the map the press that stopped the countdown does nothing else.
 * - What has been held since power-up is ignored until it is let go.
 * - No countdown after "did not start", nor when a firmware opened the launcher.
 * - In the list no pad does anything but stop the countdown.
 * - More than 12 firmwares: pad 12 of the map is "All (n)", which opens the
 *   list once, without changing the setting.
 *
 * No clock, no flash, no network in here: the caller says what time it is.
 */

#include <cstddef>
#include <cstdint>

#include "crosspad/fw/FwKit.hpp"
#include "crosspad/fw/FwPackage.hpp"
#include "crosspad/fw/FwStore.hpp"

namespace crosspad_gui {

constexpr uint8_t  kLauncherPads = 16;
constexpr uint8_t  kLauncherFwPads = 12;          ///< pads 1-12; 13-16 are Store, Updates, Wi-Fi, Setup
constexpr size_t   kLauncherFwMax = 128;          ///< more are left out
constexpr uint32_t kLauncherCountdownMs = 10000;
constexpr uint32_t kLauncherHoldMs = 500;         ///< a pad held this long opens options

/// The home screen, as stored: NVS namespace "launcher", key "view" (u8).
enum class LauncherView : uint8_t { Pads = 0, Shelf = 1, List = 2 };
/// Nothing stored, or anything not known.
constexpr LauncherView kLauncherViewDefault = LauncherView::List;
constexpr LauncherView launcherViewFromStored(uint8_t v) {
    return v <= static_cast<uint8_t>(LauncherView::List) ? static_cast<LauncherView>(v) : kLauncherViewDefault;
}

struct LauncherFw {
    char id[crosspad::kFwKitMax];                  ///< the kit
    char name[crosspad::kFwDisplayNameMax];
    char version[crosspad::kFwPkgVersionMax];
    char pkg[crosspad::kFwPackageNameMax];         ///< its package on the card, "" when only in a slot: the icon's key
    char newVersion[crosspad::kFwPkgVersionMax];   ///< "" when it is up to date
    uint32_t color;                                ///< its pad, 0xRRGGBB; 0: taken from the icon
    uint8_t pad;                                   ///< 1-12, 0: none (launcherAssignPads())
    bool ready;                                    ///< in a slot; else on the card, copied before it starts
    bool lastUsed;                                 ///< the countdown's
    uint8_t recent;                                ///< 1-3: how lately it was used, 1 the last (NVS "recent"); 0: not among them
};

enum class LauncherUpdates : uint8_t { Off, Checking, Done, NoWifi };

/// What the launcher tells the screen. `fw` is read, not copied: change the
/// list on the LVGL thread and give it again at once; it may be the same memory.
struct LauncherModel {
    const LauncherFw* fw = nullptr;
    size_t count = 0;
    LauncherUpdates updates = LauncherUpdates::Off;   ///< Done: newVersion says what was found
    const char* launcherNewVersion = nullptr;         ///< of the launcher itself; nullptr or "": none
    const char* network = nullptr;                    ///< the Wi-Fi it is connected to; nullptr or "": none
};

enum class LauncherOpened : uint8_t {
    PowerUp,        ///< counts down
    FromFirmware,   ///< pad 15 of a firmware: waits
    DidNotStart,    ///< the firmware failed: says so, waits
};

/// Why a firmware did not start.
enum class LauncherCause : uint8_t { Crashed, Hung, LowPower, Damaged };
const char* launcherCauseText(LauncherCause cause);

struct LauncherBegin {
    LauncherOpened how = LauncherOpened::PowerUp;
    uint16_t padsHeld = 0;      ///< bit 0 = pad 1: held since power-up
    bool encoderHeld = false;
    bool touchHeld = false;
};

/// Gives every firmware without a pad a free one, the ready ones first; with
/// more than 12, pad 12 is not given away (one that has it keeps it, for when
/// there are fewer again). A second claim to a pad loses it. True when
/// something changed: the caller keeps the pads, so that a firmware stays on
/// its pad when others come and go.
bool launcherAssignPads(LauncherFw* fw, size_t count);

/// "CrossPad Studio" -> "Studio": the name where there is little room.
const char* launcherShortName(const char* name);

/// How many new versions there are, the launcher's own included.
size_t launcherNewCount(const LauncherModel& m);

/// "Updates: checking", "Update ready: Studio 1.3.0"...; "" with the check off.
void launcherUpdatesText(const LauncherModel& m, char* out, size_t n);

/// The same for a tile of the map: "1 new", "checking", "no Wi-Fi", "none" or "".
void launcherUpdatesShort(const LauncherModel& m, char* out, size_t n);

enum class LauncherAct : uint8_t { None, Start, Options, OpenList, Store, Updates, Wifi, Setup };

struct LauncherAction {
    LauncherAct act = LauncherAct::None;
    int16_t fw = -1;             ///< Start, Options: the firmware's index in the model
    bool byItself = false;       ///< Start: the countdown ran out
};

enum class LauncherInput : uint8_t { Encoder, Touch };

class LauncherRules {
public:
    /// The screen opens. Views, pads and the shelf's order follow setModel().
    void begin(const LauncherBegin& b, LauncherView view, uint32_t nowMs);
    /// New firmwares; a countdown goes on while its firmware is still there.
    void setModel(const LauncherModel& m, uint32_t nowMs);

    // ── Input ────────────────────────────────────────────────────────────
    LauncherAction padDown(uint8_t padIdx, uint32_t nowMs);   ///< 0-15
    LauncherAction padUp(uint8_t padIdx, uint32_t nowMs);
    void press(LauncherInput input);
    /// Letting go now is a click of the screen's. False: it was held since
    /// power-up, or it only stopped the map's countdown.
    bool clickCounts(LauncherInput input) const;
    /// The same for a long press; one that stopped the countdown opens options.
    bool holdCounts(LauncherInput input) const;
    void release(LauncherInput input);
    /// Held since power-up: until it is let go it says nothing, on a page neither.
    bool ignored(LauncherInput input) const { return press_[static_cast<size_t>(input)].ignored; }
    /// The encoder turned, the power button, anything else a person does.
    void otherInput() { counting_ = armed_ = false; }

    LauncherAction tick(uint32_t nowMs);

    // ── The screen's state ───────────────────────────────────────────────
    bool counting() const { return counting_; }
    uint32_t secondsLeft(uint32_t nowMs) const;               ///< 10..1 while counting, else 0
    int countdownFw() const { return counting_ ? last_ : -1; }

    LauncherView view() const { return once_ ? LauncherView::List : view_; }
    LauncherView chosenView() const { return view_; }         ///< the setting
    bool listOnce() const { return once_; }
    void setView(LauncherView v) { view_ = v; once_ = false; pending_ = kNone; }
    void openListOnce() { once_ = view_ == LauncherView::Pads; pending_ = kNone; }
    bool closeListOnce() { const bool was = once_; once_ = false; return was; }

    /// A page is over the home, or a firmware is starting: no input is the
    /// home's, and a countdown does not go on behind it.
    void setCovered(bool covered);
    void setStarting(bool starting);
    bool covered() const { return covered_; }
    bool idle() const { return !covered_ && !starting_; }
    /// A held pad waits for its time: tick() is needed.
    bool padPending() const { return pending_ != kNone; }

    // ── What is where ────────────────────────────────────────────────────
    size_t count() const { return count_; }
    int lastUsed() const { return last_; }
    int fwOnPad(uint8_t padIdx) const { return padIdx < kLauncherFwPads ? padFw_[padIdx] : -1; }
    bool isAllPad(uint8_t padIdx) const { return padIdx == kLauncherFwPads - 1 && count_ > kLauncherFwPads; }
    /// The shelf's firmwares: last used, the other ready ones, then by name.
    int fwOnShelf(size_t place) const { return place < count_ ? order_[place] : -1; }

private:
    static constexpr uint8_t kNone = 0xFF;

    void startCounting(uint32_t nowMs);

    const LauncherFw* fw_ = nullptr;
    size_t count_ = 0;
    int16_t last_ = -1;
    char lastId_[crosspad::kFwKitMax] = {};
    int16_t padFw_[kLauncherFwPads] = {};
    uint8_t order_[kLauncherFwMax] = {};

    LauncherView view_ = kLauncherViewDefault;
    bool once_ = false;
    bool armed_ = false;      ///< a countdown is due once the last used firmware is known
    bool counting_ = false;
    uint32_t since_ = 0;
    bool covered_ = false;
    bool starting_ = false;

    uint16_t ignored_ = 0;    ///< pads held since power-up
    uint16_t down_ = 0;
    uint8_t pending_ = kNone; ///< a firmware's pad is down: a hit or a hold
    uint32_t pendingSince_ = 0;
    char pendingId_[crosspad::kFwKitMax] = {};

    struct Press { bool ignored = false; bool onlyStopped = false; };
    Press press_[2];
};

/// What a line of text is: how it is coloured.
enum class LauncherTone : uint8_t { Normal, Primary, New };

/// The map's one line: the countdown and what is known of updates in turn,
/// then, once the map waits, the updates or how to choose.
LauncherTone launcherTopLine(const LauncherRules& r, const LauncherModel& m, uint32_t nowMs, char* out, size_t n);

} // namespace crosspad_gui
