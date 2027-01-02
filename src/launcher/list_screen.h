// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* The launcher's one way to show a list: a corner that leads away from it, the
 * rows, a footer. The home as a list and every page over a home are this.
 *
 * As many rows have objects as the screen shows, whatever the list's length;
 * scrolling shows other items in them. The encoder goes from the corner down
 * the rows, one more step at a time or, turned quickly, by first letters. */

#ifdef USE_LVGL
#include "launcher_internal.h"
#include "crosspad-gui/launcher/LauncherList.hpp"

namespace crosspad_gui::launcher {

inline const lv_color_t kListBg   = LV_COLOR_MAKE(0x0C, 0x0D, 0x0F);
inline const lv_color_t kChosenBg = LV_COLOR_MAKE(0x2A, 0x30, 0x38);
inline const lv_color_t kKeyDark  = LV_COLOR_MAKE(0x06, 0x12, 0x0C);   ///< on the primary colour

/// The outline of what is chosen, inside the object's edge; a style of its
/// own, not a border: that would push the content aside.
void chosen_look(lv_obj_t* obj);

/// Something runs and cannot say how far it is: a ring that turns.
inline constexpr int32_t kWaitRing = 22;
lv_obj_t* ring_make(lv_obj_t* parent, int32_t x, int32_t y);
void ring_turn(lv_obj_t* ring, bool on);   ///< off: hidden

struct RowLook {
    enum class Right : uint8_t { None, Text, Badge, On, Off, Busy };   ///< Busy: something runs, a ring turns
    char text[64] = {};
    char sub[72] = {};               ///< "": the text stands in the row's middle
    lv_color_t subColor = kSub;
    char right[40] = {};             ///< of Text and Badge
    Right rightIs = Right::None;
    const LauncherFw* icon = nullptr;
};

/// What a list is of.
struct ListSource {
    virtual ~ListSource() = default;
    virtual size_t rows() const = 0;
    virtual void look(size_t row, RowLook& out) const = 0;
    /// The title over @p row, nullptr: none.
    virtual const char* heading(size_t) const { return nullptr; }
    /// Says which item it is, wherever it is in the list.
    virtual uint32_t key(size_t row) const { return static_cast<uint32_t>(row); }

    virtual void pressed(size_t row) = 0;
    /// Held: true when that was something, and the press ends here.
    virtual bool held(size_t, lv_event_t*) { return false; }
    virtual void corner() = 0;
    /// Another row, or the corner, was chosen: the footer's words.
    virtual void chose() {}
    /// In a click: it is this list's.
    virtual bool click_counts() { return true; }

    virtual bool letters() const { return false; }
    virtual int jump(int, int) const { return -1; }
    /// A quick turn or swipe came to @p row.
    virtual void jumped(size_t) {}
};

/// The corner, the status at the right, the footer; what is between is a RowList's.
struct Frame {
    lv_obj_t* head = nullptr;
    lv_obj_t* symbol = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* note = nullptr;
    Corner corner;
    lv_obj_t* left = nullptr;
    lv_obj_t* right = nullptr;
    lv_obj_t* barBack = nullptr;
    lv_obj_t* bar = nullptr;
    int32_t w = 0, h = 0;

    static constexpr int32_t kTop = 36, kFoot = 20;

    void create(lv_obj_t* root, int32_t width, int32_t height);
    int32_t body() const { return h - kTop - kFoot; }
    void set_head(const char* sym, const char* text);
    /// Beside the corner; how wide it may be is note_width().
    void set_note(const char* text, lv_color_t color);
    int32_t note_width() const;
    void set_foot(const char* l, lv_color_t color, const char* r);
    /// The countdown over the footer; 0: none.
    void set_count(uint32_t left, uint32_t of);
};

class RowList {
public:
    void create(lv_obj_t* parent, lv_group_t* group, lv_obj_t* head, int32_t y, int32_t w, int32_t h);
    /// Another list, @p row chosen (-1: the corner).
    void show(ListSource& source, int row);
    /// The same list, changed: what was chosen still is, wherever it is now.
    void update(bool toFirst = false);
    /// The looks of the rows on the screen again: cheap when nothing changed.
    void refresh();
    void destroy();   ///< icons let go; the objects are the parent's to delete

    int chosen() const { return sel_; }
    void choose(int row, bool jumped = false);
    bool icons_retry();   ///< true: one is still to come
    void set_hidden(bool hidden);   ///< only the corner is left of it

private:
    static constexpr int32_t kRowH = 46, kHeadingH = 18;
    static constexpr int kPool = 10, kHeadings = 3, kSamples = 8;
    static constexpr int kAtHead = -1, kAtView = kPool;
    static constexpr uint32_t kRestMs = 100;       ///< icons are asked for once the list rests
    static constexpr uint32_t kThrowMs = 100;      ///< of a finger's way before it lifted

    struct Line {
        lv_obj_t* box = nullptr;
        lv_obj_t* text = nullptr;
        lv_obj_t* sub = nullptr;
        lv_obj_t* right = nullptr;
        lv_obj_t* track = nullptr;   ///< a switch, made when a row has one
        lv_obj_t* knob = nullptr;
        lv_obj_t* ring = nullptr;    ///< likewise, of Busy
        Icon icon;                   ///< likewise
        int row = -1;                ///< what it shows
        RowLook::Right rightIs = RowLook::Right::None;
        int32_t x = -1, textW = -1;
        bool single = false;
    };
    struct Heading {
        int row = -1;
        lv_obj_t* label = nullptr;
    };
    struct Sample {
        uint32_t at;
        int32_t y;
    };

    void make_line(Line& l);
    void fill(Line& l, int row);
    void make_switch(Line& l);
    void measure();
    void place(bool all);
    void apply();
    void focus();
    void step(int dir);
    int32_t row_y(int row) const;
    int32_t row_top(int row) const;       ///< with the heading over it
    int32_t scrolled() const;
    int first_whole() const;
    bool in_view(int row) const;          ///< more than half of it
    int line_of(const lv_obj_t* box) const;
    int count() const { return source_ ? static_cast<int>(source_->rows()) : 0; }

    void on_focused(lv_obj_t* o);
    void on_pressed(lv_event_t* e);
    void on_clicked(lv_obj_t* o);
    void on_held(lv_event_t* e);
    void on_scroll();
    void on_scroll_end();
    void on_throw();
    void sample();
    static void event_cb(lv_event_t* e);
    static void apply_cb(void* self);

    ListSource* source_ = nullptr;
    lv_group_t* group_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* view_ = nullptr;
    lv_obj_t* tail_ = nullptr;
    Line lines_[kPool];
    int used_ = 0;                        ///< of lines_
    Heading headings_[kHeadings];
    int32_t w_ = 0, h_ = 0;

    int sel_ = -1;
    uint32_t selKey_ = 0;
    int top_ = 0;                         ///< the first line's row
    int at_ = kAtHead;                    ///< where the group's focus is: a line, the corner, the view
    bool moved_ = false;                  ///< apply() is due
    bool jumped_ = false;
    bool hidden_ = false;
    bool own_ = false;                    ///< this scroll is ours
    bool down_ = false;                   ///< a press began here
    int downOn_ = -1;
    uint32_t downKey_ = 0;
    uint32_t movedAt_ = 0;
    LauncherTurn turn_;
    Sample samples_[kSamples] = {};
    uint8_t sampled_ = 0;
};

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
