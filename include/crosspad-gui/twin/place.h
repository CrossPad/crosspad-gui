// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file place.h
 * @brief Where in an app this CrossPad is: its page, its tool, its selection.
 *
 * A computer that follows a CrossPad gets to the same screen by replaying its
 * inputs. One that comes later never saw them, and one that missed something
 * is lost from there on. So an app says where it is, with one function for both
 * directions:
 *
 *   static void place(crosspad_gui::Place& p)
 *   {
 *       int page = s_page, pad = s_pad;
 *       p.num(page, 0, kPages - 1);
 *       p.num(pad, -1, 15);
 *       if (p.arrived()) show(page, pad);
 *   }
 *   ...
 *   crosspad_gui::Place::set(place);       // its screen is built
 *   crosspad_gui::Place::clear(place);     // ... and goes
 *
 * On the CrossPad it is asked 10 times a second while a computer follows, and
 * what it says is sent when it changed. On the computer the same function says
 * where its own copy of the app is; where that differs for a moment, it is
 * called with the CrossPad's values: arrived() is true once all of them are
 * read and in range, and the app goes there. New values go at the end: a
 * missing one keeps what it had.
 *
 * Only what the screen needs and a hand decided belongs here, never anything
 * that moves by itself (a position, a meter): that would never be the same on
 * both sides. All of it is the LVGL thread's.
 */

#include "crosspad/live/LiveState.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace crosspad_gui {

class Place {
public:
    using Fn = void (*)(Place&);

    /// A whole number in @p min .. @p max.
    template <class T> void num(T& v, int32_t min, int32_t max) { v = (T)number((int32_t)v, min, max); }
    void flag(bool& v) { v = number(v ? 1 : 0, 0, 1) != 0; }
    /// A name; what is longer than @p max bytes (at most 127) is cut.
    void text(std::string& v, size_t max = 60);
    /// The same for a file or a folder of the card ("/crosspad/..."; "" none). What came from the port is
    /// another program's: a path that leads out of the card is not taken.
    void path(std::string& v, size_t max = 70);

    /// The computer's side, with everything read: go there.
#ifdef ESP_PLATFORM
    static constexpr bool arrived() { return false; }    // a board follows nobody: no code for it
#else
    bool arrived() const { return in_ && ok_; }
#endif
    /// ... but what the place is about is not here yet (a song, a kit): asked again in a while.
    void later() { ok_ = false; }

    /// The app in front has its screen up.
    static void set(Fn fn);
    /// ... and has it no more. Nothing when another has set its own since.
    static void clear(Fn fn);
    /// For a screen that is not in the launcher: how the computer opens it. @p under is the app it was
    /// opened for ("" none).
    using Opener = bool (*)(const char* under);
    static void setOpener(const char* screen, Opener open, const char* (*under)());

    /* the platform's: */
    /// Where this side is.
    static crosspad::live::Place here();
    /// Go to @p there, in the app that is in front. False when it is another app, or one that has no
    /// such place yet (a clip that is not loaded).
    static bool go(const crosspad::live::Place& there);
    /// Opens @p there's screen with its opener. False when it has none: it is an app of the launcher.
    static bool open(const crosspad::live::Place& there);

private:
    int32_t number(int32_t v, int32_t min, int32_t max);
    bool full(size_t more);

    crosspad::live::Place* out_ = nullptr;
    const crosspad::live::Place* in_ = nullptr;
    size_t at_ = 0;
    bool ok_ = true;
};

} // namespace crosspad_gui
