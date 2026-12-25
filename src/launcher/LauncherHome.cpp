// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/launcher/LauncherHome.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../fw/fw_text.h"

namespace crosspad_gui {

static_assert(kLauncherFwMax <= UINT8_MAX + 1, "the shelf's order holds bytes");

const char* launcherCauseText(LauncherCause cause) {
    switch (cause) {
        case LauncherCause::Crashed:  return "It stopped 3 times in a minute.";
        case LauncherCause::Hung:     return "It stopped answering.";
        case LauncherCause::LowPower: return "The power was too low to start it.";
        case LauncherCause::Damaged:  return "Its copy in the memory is damaged.";
    }
    return "";
}

/// Which firmware each of the 12 pads has: its own, else, for those without
/// one, the free pads in turn, the ready ones first.
static void place(const LauncherFw* fw, size_t count, int16_t (&padFw)[kLauncherFwPads]) {
    std::fill(std::begin(padFw), std::end(padFw), static_cast<int16_t>(-1));
    const auto own = [&](size_t i) -> int16_t* {
        return fw[i].pad >= 1 && fw[i].pad <= kLauncherFwPads ? &padFw[fw[i].pad - 1] : nullptr;
    };
    for (size_t i = 0; i < count; ++i)
        if (int16_t* p = own(i); p && *p < 0) *p = static_cast<int16_t>(i);
    const uint8_t usable = count > kLauncherFwPads ? kLauncherFwPads - 1 : kLauncherFwPads;
    uint8_t next = 0;
    for (const bool ready : {true, false}) {
        for (size_t i = 0; i < count; ++i) {
            if (fw[i].ready != ready || std::find(std::begin(padFw), std::end(padFw), static_cast<int16_t>(i)) != std::end(padFw)) continue;
            while (next < usable && padFw[next] >= 0) ++next;
            if (next == usable) return;
            padFw[next] = static_cast<int16_t>(i);
        }
    }
}

bool launcherAssignPads(LauncherFw* fw, size_t count) {
    count = std::min(count, kLauncherFwMax);
    int16_t padFw[kLauncherFwPads];
    place(fw, count, padFw);
    uint8_t pads[kLauncherFwMax] = {};
    for (uint8_t p = 0; p < kLauncherFwPads; ++p)
        if (padFw[p] >= 0) pads[padFw[p]] = static_cast<uint8_t>(p + 1);
    bool changed = false;
    for (size_t i = 0; i < count; ++i) {
        changed |= fw[i].pad != pads[i];
        fw[i].pad = pads[i];
    }
    return changed;
}

const char* launcherShortName(const char* name) {
    static constexpr char kBrand[] = "CrossPad ";
    constexpr size_t n = sizeof kBrand - 1;
    return strncmp(name, kBrand, n) == 0 && name[n] ? name + n : name;
}

static bool has_new(const LauncherModel& m) { return m.launcherNewVersion && m.launcherNewVersion[0]; }

size_t launcherNewCount(const LauncherModel& m) {
    size_t n = has_new(m) ? 1 : 0;
    for (size_t i = 0; i < m.count; ++i) n += m.fw[i].newVersion[0] != '\0';
    return n;
}

void launcherUpdatesText(const LauncherModel& m, char* out, size_t n) {
    if (n == 0) return;
    out[0] = '\0';
    // A version found before stays said while a new check runs, or cannot.
    const size_t found = launcherNewCount(m);
    if (found > 1) {
        snprintf(out, n, "Updates ready: %u", static_cast<unsigned>(found));
        return;
    }
    if (found == 1) {
        const char* name = "Launcher";
        const char* version = m.launcherNewVersion;
        for (size_t i = 0; i < m.count; ++i) {
            if (!m.fw[i].newVersion[0]) continue;
            name = launcherShortName(m.fw[i].name);
            version = m.fw[i].newVersion;
        }
        snprintf(out, n, "Update ready: %s %s", name, version);
        return;
    }
    switch (m.updates) {
        case LauncherUpdates::Off:      break;
        case LauncherUpdates::Checking: snprintf(out, n, "Updates: checking"); break;
        case LauncherUpdates::Done:     snprintf(out, n, "Updates: all up to date"); break;
        case LauncherUpdates::NoWifi:   snprintf(out, n, "Updates: no Wi-Fi"); break;
    }
}

void launcherUpdatesShort(const LauncherModel& m, char* out, size_t n) {
    const size_t found = launcherNewCount(m);
    if (found) {
        snprintf(out, n, "%u new", static_cast<unsigned>(found));
        return;
    }
    const char* text = "";
    switch (m.updates) {
        case LauncherUpdates::Off:      break;
        case LauncherUpdates::Checking: text = "checking"; break;
        case LauncherUpdates::Done:     text = "none"; break;
        case LauncherUpdates::NoWifi:   text = "no Wi-Fi"; break;
    }
    fw_text::copy(out, text, n);
}

// ── The rules ───────────────────────────────────────────────────────────────

void LauncherRules::begin(const LauncherBegin& b, LauncherView view, uint32_t nowMs) {
    *this = LauncherRules{};
    std::fill(std::begin(padFw_), std::end(padFw_), static_cast<int16_t>(-1));
    view_ = view;
    armed_ = b.how == LauncherOpened::PowerUp;
    since_ = nowMs;
    ignored_ = b.padsHeld;
    press_[static_cast<size_t>(LauncherInput::Encoder)].ignored = b.encoderHeld;
    press_[static_cast<size_t>(LauncherInput::Touch)].ignored = b.touchHeld;
}

void LauncherRules::startCounting(uint32_t nowMs) {
    armed_ = false;
    counting_ = true;
    since_ = nowMs;
    fw_text::copy(lastId_, fw_[last_].id, sizeof lastId_);
}

void LauncherRules::setModel(const LauncherModel& m, uint32_t nowMs) {
    // Of the old list nothing is read: it may be the same memory, changed.
    fw_ = m.fw;
    count_ = std::min(m.count, kLauncherFwMax);
    last_ = -1;
    for (size_t i = 0; i < count_ && last_ < 0; ++i)
        if (fw_[i].lastUsed) last_ = static_cast<int16_t>(i);

    place(fw_, count_, padFw_);
    if (count_ > kLauncherFwPads) padFw_[kLauncherFwPads - 1] = -1;   // "All (n)"

    for (size_t i = 0; i < count_; ++i) order_[i] = static_cast<uint8_t>(i);
    const auto rank = [this](uint8_t i) { return i == last_ ? 0 : fw_[i].ready ? 1 : 2; };
    std::sort(order_, order_ + count_, [&](uint8_t a, uint8_t b) {
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        const int by = fw_text::casecmp(fw_[a].name, fw_[b].name);
        return by != 0 ? by < 0 : a < b;
    });

    if (pending_ != kNone) {   // a pad held over the change: its firmware may be another one now
        const int now = fwOnPad(pending_);
        if (now < 0 || strcmp(fw_[now].id, pendingId_) != 0) pending_ = kNone;
    }
    if (counting_ && (last_ < 0 || strcmp(fw_[last_].id, lastId_) != 0)) counting_ = false;
    if (armed_ && last_ >= 0 && idle()) startCounting(nowMs);
}

LauncherAction LauncherRules::padDown(uint8_t padIdx, uint32_t nowMs) {
    if (padIdx >= kLauncherPads) return {};
    const uint16_t bit = static_cast<uint16_t>(1u << padIdx);
    if ((ignored_ & bit) || (down_ & bit)) return {};
    down_ |= bit;
    otherInput();
    pending_ = kNone;
    if (!idle() || view() == LauncherView::List) return {};
    switch (padIdx) {
        case 12: return {LauncherAct::Store};
        case 13: return {LauncherAct::Updates};
        case 14: return {LauncherAct::Wifi};
        case 15: return {LauncherAct::Setup};
        default: break;
    }
    if (view() != LauncherView::Pads) return {};   // nothing starts that is not on the screen
    if (isAllPad(padIdx)) return {LauncherAct::OpenList};
    if (padFw_[padIdx] >= 0) {
        pending_ = padIdx;
        pendingSince_ = nowMs;
        fw_text::copy(pendingId_, fw_[padFw_[padIdx]].id, sizeof pendingId_);
    }
    return {};
}

LauncherAction LauncherRules::padUp(uint8_t padIdx, uint32_t nowMs) {
    if (padIdx >= kLauncherPads) return {};
    const uint16_t bit = static_cast<uint16_t>(1u << padIdx);
    ignored_ &= static_cast<uint16_t>(~bit);
    down_ &= static_cast<uint16_t>(~bit);
    if (pending_ != padIdx) return {};
    if (nowMs - pendingSince_ >= kLauncherHoldMs) return tick(nowMs);   // let go before the tick that would have seen it
    pending_ = kNone;
    return idle() ? LauncherAction{LauncherAct::Start, padFw_[padIdx]} : LauncherAction{};
}

void LauncherRules::press(LauncherInput input) {
    Press& p = press_[static_cast<size_t>(input)];
    if (p.ignored) return;
    p.onlyStopped = counting_ && input == LauncherInput::Encoder && view() == LauncherView::Pads;
    otherInput();
}

bool LauncherRules::clickCounts(LauncherInput input) const {
    const Press& p = press_[static_cast<size_t>(input)];
    return !p.ignored && !p.onlyStopped && idle();
}

bool LauncherRules::holdCounts(LauncherInput input) const {
    return !press_[static_cast<size_t>(input)].ignored && idle();
}

void LauncherRules::release(LauncherInput input) { press_[static_cast<size_t>(input)] = Press{}; }

LauncherAction LauncherRules::tick(uint32_t nowMs) {
    if (!idle()) return {};
    if (pending_ != kNone && nowMs - pendingSince_ >= kLauncherHoldMs) {
        const int16_t fw = padFw_[pending_];
        pending_ = kNone;
        return {LauncherAct::Options, fw};
    }
    if (counting_ && nowMs - since_ >= kLauncherCountdownMs) {
        counting_ = false;
        return {LauncherAct::Start, last_, true};
    }
    return {};
}

uint32_t LauncherRules::secondsLeft(uint32_t nowMs) const {
    if (!counting_) return 0;
    const uint32_t gone = nowMs - since_;
    return gone >= kLauncherCountdownMs ? 1 : (kLauncherCountdownMs - gone + 999) / 1000;
}

void LauncherRules::setCovered(bool covered) {
    covered_ = covered;
    if (covered) otherInput();
    pending_ = kNone;
}

void LauncherRules::setStarting(bool starting) {
    starting_ = starting;
    if (starting) otherInput();
    pending_ = kNone;
}

// ── The map's line ──────────────────────────────────────────────────────────

/// The updates' turns while the countdown runs. The last seconds are its own.
static bool updates_turn(uint32_t secondsLeft) {
    return secondsLeft == 8 || secondsLeft == 7 || secondsLeft == 5 || secondsLeft == 4;
}

LauncherTone launcherTopLine(const LauncherRules& r, const LauncherModel& m, uint32_t nowMs, char* out, size_t n) {
    /// A longer name goes last, where the label can cut it.
    static constexpr size_t kNameFirstMax = 17;
    char updates[96];
    launcherUpdatesText(m, updates, sizeof updates);
    const LauncherTone tone = launcherNewCount(m) ? LauncherTone::New : LauncherTone::Normal;
    if (r.counting()) {
        const uint32_t s = r.secondsLeft(nowMs);
        if (updates[0] && updates_turn(s)) {
            fw_text::copy(out, updates, n);
            return tone;
        }
        const char* name = launcherShortName(m.fw[r.countdownFw()].name);
        if (strlen(name) <= kNameFirstMax) snprintf(out, n, "%s starts in %u s", name, static_cast<unsigned>(s));
        else snprintf(out, n, "Starts in %u s: %s", static_cast<unsigned>(s), name);
        return LauncherTone::Primary;
    }
    if (m.count == 0) fw_text::copy(out, "No firmware yet  -  open Store", n);
    else if (updates[0]) {
        fw_text::copy(out, updates, n);
        return tone;
    } else fw_text::copy(out, "Launcher  -  hit a pad", n);
    return LauncherTone::Normal;
}

} // namespace crosspad_gui
