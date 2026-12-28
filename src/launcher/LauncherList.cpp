// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/launcher/LauncherList.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../fw/fw_text.h"

namespace crosspad_gui {

// ── Names ───────────────────────────────────────────────────────────────────

/// U+00C0-U+017F without their accents.
static constexpr char kLatin[] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuyty"
    "AaAaAa" "CcCcCcCc" "DdDd" "EeEeEeEeEe" "GgGgGgGg" "HhHh" "IiIiIiIiIi" "Ii" "Jj" "Kkk" "LlLlLlLlLl"
    "NnNnNnnNn" "OoOoOoOo" "RrRrRr" "SsSsSsSs" "TtTtTt" "UuUuUuUuUuUu" "Ww" "YyY" "ZzZzZz" "s";
constexpr uint32_t kLatinFirst = 0xC0, kLatinEnd = 0x180;
static_assert(sizeof kLatin - 1 == kLatinEnd - kLatinFirst);

constexpr uint32_t kNoLetter = 0xFFFD;   // a broken sequence, and what has no plain letter

/// The next letter of @p p, 0 at the end. A broken sequence is one kNoLetter for each byte.
static uint32_t next_letter(const char*& p) {
    const auto c = static_cast<unsigned char>(*p);
    if (!c) return 0;
    ++p;
    if (c < 0x80) return c < 0x20 || c == 0x7F ? ' ' : c;
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    uint32_t u = c & (0x3F >> more);
    int i = 0;
    while (i < more && (static_cast<unsigned char>(p[i]) & 0xC0) == 0x80) u = u << 6 | (static_cast<unsigned char>(p[i++]) & 0x3F);
    if (more == 0 || i < more) return kNoLetter;
    p += more;
    return u;
}

/// The ASCII letter for it; 0: none is needed (an accent written after its letter).
static uint32_t plain_letter(uint32_t u) {
    if (u < 0x80) return u;
    if (u >= 0x300 && u < 0x370) return 0;
    if (u >= kLatinFirst && u < kLatinEnd) return static_cast<unsigned char>(kLatin[u - kLatinFirst]);
    if (u == 0xA0) return ' ';
    if (u == 0x2018 || u == 0x2019) return '\'';
    if (u >= 0x201C && u <= 0x201F) return '"';
    if (u == 0x2026) return '.';
    if (u >= 0x2010 && u <= 0x2015) return '-';
    if (u < 0xC0 || (u >= 0x2020 && u < 0x2070) || (u >= 0x20A0 && u < 0x20D0)) return '*';
    return kNoLetter;
}

bool launcherShownText(const char* text, char* out, size_t n, bool (*has)(uint32_t letter)) {
    if (n == 0) return false;
    bool whole = true;
    size_t at = 0;
    for (const char* from = text; const uint32_t u = next_letter(text); from = text) {
        const size_t bytes = static_cast<size_t>(text - from);
        if (u >= 0x80 && u != kNoLetter && has && has(u)) {
            if (at + bytes >= n) break;   // never half a letter
            memcpy(out + at, from, bytes);
            at += bytes;
            continue;
        }
        const uint32_t c = plain_letter(u);
        if (!c) continue;
        if (c == kNoLetter) whole = false;
        if (at + 1 >= n) break;
        out[at++] = c == kNoLetter ? '?' : static_cast<char>(c);
    }
    out[at] = '\0';
    return whole;
}

void launcherShownName(const LauncherFw& fw, char* out, size_t n, bool (*has)(uint32_t letter)) {
    if (!launcherShownText(fw.name, out, n, has) || out[strspn(out, " ")] == '\0') fw_text::copy(out, fw.id, n);
}

static uint32_t upper(uint32_t c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

char launcherLetter(const char* name) {
    uint32_t c = ' ';
    while (c == ' ') {
        c = next_letter(name);
        if (c) c = plain_letter(c);
    }
    c = upper(c);
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c) : '#';
}

/// By letter, then as written, then by what the kit is called: two of the same
/// name keep their places whatever order the card gives them in.
static int compare(const LauncherFw& a, const LauncherFw& b) {
    char x[crosspad::kFwDisplayNameMax], y[crosspad::kFwDisplayNameMax];
    launcherShownName(a, x, sizeof x, nullptr);
    launcherShownName(b, y, sizeof y, nullptr);
    if (const int by = launcherLetter(x) - launcherLetter(y)) return by;
    if (const int by = fw_text::casecmp(x, y)) return by;
    return strcmp(a.id, b.id);
}

// ── The rows ────────────────────────────────────────────────────────────────

void LauncherList::set(const LauncherModel& m, int lastUsed) {
    count_ = std::min(m.count, kLauncherFwMax);
    recent_ = 0;
    if (lastUsed >= 0 && static_cast<size_t>(lastUsed) < count_) recentFw_[recent_++] = static_cast<uint8_t>(lastUsed);
    for (uint8_t which = 1; which <= kLauncherRecent; ++which)
        for (size_t i = 0; i < count_ && recent_ < kLauncherRecent; ++i)
            if (m.fw[i].recent == which && static_cast<int>(i) != lastUsed) {
                recentFw_[recent_++] = static_cast<uint8_t>(i);
                break;
            }

    size_t n = 0;
    for (size_t i = 0; i < count_; ++i)
        if (parts() || std::find(recentFw_, recentFw_ + recent_, i) == recentFw_ + recent_) byName_[n++] = static_cast<uint8_t>(i);
    std::sort(byName_, byName_ + n, [&m](uint8_t a, uint8_t b) { return compare(m.fw[a], m.fw[b]) < 0; });
}

int LauncherList::fwAt(size_t row) const {
    return row >= rows() ? -1 : row < recent_ ? recentFw_[row] : byName_[row - recent_];
}

bool LauncherList::sameName(const LauncherFw* fw, size_t row) const {
    const int own = fwAt(row);
    if (own < 0) return false;
    for (size_t i = 0; i < count_; ++i)
        if (static_cast<int>(i) != own && fw_text::casecmp(fw[i].name, fw[own].name) == 0) return true;
    return false;
}

char LauncherList::letterAt(const LauncherFw* fw, size_t row) const {
    if (!parts() || row < recent_ || row >= rows()) return 0;
    char name[crosspad::kFwDisplayNameMax];
    launcherShownName(fw[fwAt(row)], name, sizeof name, nullptr);
    return launcherLetter(name);
}

int LauncherList::jump(const LauncherFw* fw, int row, int dir) const {
    const int n = static_cast<int>(rows());
    for (int i = row + dir; i >= 0 && i < n; i += dir) {
        const char here = letterAt(fw, static_cast<size_t>(i));
        if (here && (i == 0 || letterAt(fw, static_cast<size_t>(i - 1)) != here)) return i;
    }
    return -1;
}

void LauncherList::position(size_t row, char* out, size_t n) const {
    const auto all = static_cast<unsigned>(count_);
    if (parts() && row < recent_) snprintf(out, n, "%u apps", all);
    else snprintf(out, n, "%u / %u", static_cast<unsigned>(parts() ? row - recent_ + 1 : row + 1), all);
}

// ── What is quick ───────────────────────────────────────────────────────────

bool LauncherTurn::step(int dir, uint32_t nowMs) {
    const bool goesOn = steps_ > 0 && dir == dir_;
    if (!goesOn) reset();
    quick_ = quick_ ? nowMs - at_[0] <= kGoesOnMs : steps_ >= 2 && nowMs - at_[1] <= kThreeMs;
    at_[1] = at_[0];
    at_[0] = nowMs;
    dir_ = dir;
    if (steps_ < 2) ++steps_;
    return quick_;
}

int launcherSwipeLetters(int32_t px, uint32_t ms) {
    constexpr int32_t kLeastPx = 24;            // less is a finger that slipped as it was lifted
    constexpr int32_t kQuick = 700, kEach = 300;   // px a second: the first letter's, and one more for each
    constexpr int kMost = 6;
    const int32_t way = px < 0 ? -px : px;
    if (way < kLeastPx || ms == 0) return 0;
    const int32_t speed = way * 1000 / static_cast<int32_t>(ms);
    return speed < kQuick ? 0 : std::min(1 + (speed - kQuick) / kEach, static_cast<int32_t>(kMost));
}

} // namespace crosspad_gui
