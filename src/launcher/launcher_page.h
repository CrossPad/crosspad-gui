// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* The page over a home (launcher_pages.cpp): one screen, whose list is that of
 * whichever page was opened last. The corner and the power click go back. */

#ifdef USE_LVGL
#include "list_screen.h"

namespace crosspad_gui::launcher {

/// A page that is a list.
struct ListPage : ListSource {
    enum class Kind : uint8_t { Other, Rows, Wifi, Net, Keys, Updates, Download };

    int wasOn = 0;                  ///< the row to come back to, and which item it was: it may be another row by then
    uint32_t wasKey = 0;

    virtual Kind kind() const { return Kind::Other; }
    /// false: it is no list; what it shows it makes in on_screen() and takes away in off_screen().
    virtual bool has_rows() const { return true; }

    virtual const char* title() const = 0;
    /// Nothing calls into the page after this: its own rows may do it.
    void corner() override;
    bool click_counts() override;
    void chose() override;          ///< the footer, from hint()
    /// The power button.
    virtual void go_back() { corner(); }
    virtual bool icons_retry() { return false; }   ///< true: one is still to come
    /// It comes onto the screen, and goes from it: to be deleted, or under
    /// another one, from which it comes back. What it knows it keeps, and is
    /// told what is new all the while.
    virtual void on_screen(lv_obj_t* /*root*/, lv_group_t* /*group*/, Frame&) {}
    virtual void off_screen(bool /*rootGoes*/) {}
    virtual const char* hint(int row) const { return row < 0 ? "Press: back" : "Press: choose"; }
};

/// @p page over the home, or over the page that is open; it is deleted when it
/// is closed, which a hook may have done by the time this returns. With no room
/// left the oldest page goes that nothing waits for; if there is none, all do.
void page_push(ListPage* page);
/// It goes, on top or not.
void page_drop(ListPage* page);
/// The one @p i under the top, nullptr: there are not that many.
ListPage* page_at(size_t i);
/// The page on top, nullptr when it is none of this list's kind.
ListPage* page_top();
/// The topmost of @p kind, nullptr: none is open.
ListPage* page_find(ListPage::Kind kind);
/// The top page's rows changed / their looks did.
void page_update();
void page_refresh();
Frame& page_frame();

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
