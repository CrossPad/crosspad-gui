// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file LauncherList.hpp
 * @brief The home as a list, without LVGL: which firmware each row is, how a
 *        name is ordered and written, and what is quick enough for a jump.
 *
 * One list by name, each firmware once. With more than 8 a quick turn or swipe
 * goes from first letter to first letter.
 */

#include "crosspad-gui/launcher/LauncherHome.hpp"

namespace crosspad_gui {

constexpr size_t kLauncherShortList = 8;   ///< up to here no jumps by letter

/// @p text as it can be drawn: a letter past ASCII that the font @p has stays,
/// another loses its accent ("Łódź" -> "Lodz"; nullptr: all of them do). False
/// when one is left without a letter for it (another script): @p out has a "?" there.
bool launcherShownText(const char* text, char* out, size_t n, bool (*has)(uint32_t letter));

/// A firmware's name likewise, or the kit's id when letters are missing.
void launcherShownName(const LauncherFw& fw, char* out, size_t n, bool (*has)(uint32_t letter));

/// Where a name is in the alphabet: 'A'-'Z', or '#' (a digit, a sign, another
/// script), which comes first.
char launcherLetter(const char* name);

/// Only where each firmware is in the list; the firmwares are read from the
/// model of the moment, as `fw`: set()'s, or an equal copy anywhere else.
class LauncherList {
public:
    void set(const LauncherModel& m);

    size_t rows() const { return count_; }
    bool letters() const { return count_ > kLauncherShortList; }
    int fwAt(size_t row) const { return row < count_ ? byName_[row] : -1; }
    /// The row of model().fw[@p fw], 0 when it has none.
    size_t rowOf(int fw) const;
    /// That firmware's name is another one's too.
    bool sameName(const LauncherFw* fw, size_t row) const;

    /// The letter @p row is under, 0 where there are none (a short list).
    char letterAt(const LauncherFw* fw, size_t row) const;
    /// From @p row to the next first letter's first row, or the one before;
    /// -1: there is none that way. @p dir: 1 or -1.
    int jump(const LauncherFw* fw, int row, int dir) const;

    /// "13 / 23"
    void position(size_t row, char* out, size_t n) const;

private:
    size_t count_ = 0;
    uint8_t byName_[kLauncherFwMax] = {};
};

/// Tells a quick turn of the encoder from single steps.
class LauncherTurn {
public:
    /// One step (@p dir 1 or -1). True: the hand turns quickly.
    bool step(int dir, uint32_t nowMs);
    void reset() { steps_ = 0; quick_ = false; }

    static constexpr uint32_t kThreeMs = 160;   ///< three steps in this: 12 a second and more
    static constexpr uint32_t kGoesOnMs = 140;  ///< then each within this

private:
    uint32_t at_[2] = {};   ///< the last step and the one before
    int dir_ = 0;
    uint8_t steps_ = 0;
    bool quick_ = false;
};

/// How many first letters a finger's throw goes on by: 0 for an ordinary one,
/// which only scrolls. @p px: the finger's way in its last @p ms.
int launcherSwipeLetters(int32_t px, uint32_t ms);

} // namespace crosspad_gui
