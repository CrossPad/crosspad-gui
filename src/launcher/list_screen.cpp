// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "list_screen.h"

#include <algorithm>
#include <cstring>

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/design/cp_style.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"

namespace crosspad_gui::launcher {

namespace {

constexpr int32_t kRowX = 4, kRowRight = 12, kBoxH = 44;
constexpr int32_t kIcon = 34, kIconX = 7, kIconY = 5;
constexpr int32_t kTextX = 12, kTextIconX = 50;
constexpr int32_t kRightPad = 8, kBadgePad = 9, kGap = 6;
constexpr int32_t kRightMax = 150;
constexpr int32_t kTrackW = 38, kTrackH = 22, kKnob = 16;
constexpr int32_t kRingLine = 3;
constexpr uint32_t kRingTurnMs = 1000;
constexpr int32_t kCornerW = 58;                  // Wi-Fi and battery
constexpr int32_t kThumbW = 3;
const lv_font_t* const kName = &lv_font_montserrat_16;
const lv_font_t* const kSmall = &lv_font_montserrat_14;

int32_t text_width(const char* text, const lv_font_t* font) {
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return cp_unscale(size.x + CP_S(1) - 1);
}

int32_t line_height(const lv_font_t* font) { return cp_unscale(lv_font_get_line_height(font)); }

lv_obj_t* plain(lv_obj_t* parent, int32_t x, int32_t y, int32_t w, int32_t h, lv_color_t color) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(x), CP_S(y));
    lv_obj_set_size(o, CP_S(w), CP_S(h));
    lv_obj_set_style_bg_color(o, color, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    return o;
}

} // namespace

void chosen_look(lv_obj_t* obj) {
    lv_obj_set_style_radius(obj, CP_S(7), 0);
    lv_obj_set_style_bg_color(obj, kChosenBg, 0);
    for (lv_state_t state : {LV_STATE_PRESSED, LV_STATE_FOCUSED}) lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, state);
    lv_obj_set_style_outline_color(obj, lv_color_white(), 0);
    lv_obj_set_style_outline_pad(obj, CP_S(-2), 0);
    lv_obj_set_style_outline_width(obj, CP_S(2), LV_STATE_FOCUSED);
}

// ── Frame ───────────────────────────────────────────────────────────────────

void Frame::create(lv_obj_t* root, int32_t width, int32_t height) {
    w = width;
    h = height;
    head = lv_button_create(root);
    lv_obj_remove_style_all(head);
    lv_obj_set_pos(head, CP_S(kRowX), CP_S(3));
    lv_obj_set_height(head, CP_S(30));
    lv_obj_remove_flag(head, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_CLICK_FOCUSABLE));
    chosen_look(head);
    symbol = text_line(head, kSmall, CROSSPAD_THEME_PRIMARY, 8, 7, 14, LV_TEXT_ALIGN_LEFT);
    title = text_line(head, kSmall, kText, 28, 7, 10, LV_TEXT_ALIGN_LEFT);
    note = text_line(root, kSmall, kSub, 0, 10, 10, LV_TEXT_ALIGN_LEFT);
    corner.create(root, w, 6);

    plain(root, 0, h - kFoot, w, kFoot, lv_color_hex(0x16181B));
    left = text_line(root, kSmall, kSub, 10, h - kFoot + 2, w - 20, LV_TEXT_ALIGN_LEFT);
    right = text_line(root, kSmall, kSub, w - 110, h - kFoot + 2, 100, LV_TEXT_ALIGN_RIGHT);
    barBack = plain(root, 0, h - kFoot - 3, w, 3, kLine);
    bar = plain(root, 0, h - kFoot - 3, w, 3, CROSSPAD_THEME_PRIMARY);
    set_count(0, 1);
}

void Frame::set_head(const char* sym, const char* text) {
    line_text(symbol, sym);
    line_text(title, text);
    const int32_t textW = std::min(text_width(text, kSmall) + 1, w - kCornerW - kRowX - 28 - 10);
    lv_obj_set_width(title, CP_S(textW));
    lv_obj_set_width(head, CP_S(28 + textW + 10));
    const int32_t x = kRowX + 28 + textW + 10 + kGap;
    lv_obj_set_x(note, CP_S(x));
    lv_obj_set_width(note, CP_S(std::max<int32_t>(w - kCornerW - 4 - x, 1)));
}

int32_t Frame::note_width() const { return cp_unscale(lv_obj_get_style_width(note, LV_PART_MAIN)); }

void Frame::set_note(const char* text, lv_color_t color) {
    line_text(note, text);
    cp_style_color(note, LV_STYLE_TEXT_COLOR, color);
}

void Frame::set_foot(const char* l, lv_color_t color, const char* r) {
    line_text(left, l);
    cp_style_color(left, LV_STYLE_TEXT_COLOR, color);
    line_text(right, r);
}

void Frame::set_count(uint32_t leftOver, uint32_t of) {
    if (lv_obj_has_flag(bar, LV_OBJ_FLAG_HIDDEN) != (leftOver == 0)) {
        lv_obj_set_hidden(bar, leftOver == 0);
        lv_obj_set_hidden(barBack, leftOver == 0);
    }
    if (leftOver) cp_style_num(bar, LV_STYLE_WIDTH, CP_S(w * static_cast<int32_t>(leftOver) / static_cast<int32_t>(of)));
}

// ── The rows' objects ───────────────────────────────────────────────────────

void RowList::create(lv_obj_t* parent, lv_group_t* group, lv_obj_t* head, int32_t y, int32_t w, int32_t h) {
    group_ = group;
    head_ = head;
    w_ = w;
    h_ = h;
    view_ = lv_obj_create(parent);
    lv_obj_remove_style_all(view_);
    lv_obj_set_pos(view_, 0, CP_S(y));
    lv_obj_set_size(view_, CP_S(w), CP_S(h));
    lv_obj_set_scroll_dir(view_, LV_DIR_VER);
    lv_obj_remove_flag(view_, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLL_ELASTIC | LV_OBJ_FLAG_SCROLL_ON_FOCUS |
                                                         LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_SCROLL_CHAIN));
    lv_obj_set_scrollbar_mode(view_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(view_, CP_S(kThumbW), LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(view_, CP_S(2), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(view_, lv_color_hex(0x7B828B), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(view_, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(view_, CP_S(4), LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_ver(view_, CP_S(2), LV_PART_SCROLLBAR);
    /* It has the focus only for the moment in which a finger took the chosen
     * row away: no ring round all of it then. */
    lv_obj_set_style_bg_opa(view_, LV_OPA_TRANSP, LV_STATE_FOCUSED);
    tail_ = plain(view_, 0, 0, 1, 1, kListBg);   // the end of the content: what gives it its height
    lv_obj_set_style_bg_opa(tail_, LV_OPA_TRANSP, 0);

    used_ = std::min<int>((h + kRowH - 1) / kRowH + 1, kPool);
    Quiet quiet;
    lv_group_add_obj(group_, head_);
    for (int i = 0; i < used_; ++i) make_line(lines_[i]);
    lv_group_add_obj(group_, view_);
    for (lv_obj_t* o : {head_, view_}) {
        watch_input(o);
        lv_obj_add_event_cb(o, event_cb, LV_EVENT_FOCUSED, this);
    }
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_CLICKED}) lv_obj_add_event_cb(head_, event_cb, code, this);
    for (lv_event_code_t code : {LV_EVENT_SCROLL, LV_EVENT_SCROLL_END, LV_EVENT_SCROLL_THROW_BEGIN})
        lv_obj_add_event_cb(view_, event_cb, code, this);
}

void RowList::make_line(Line& l) {
    l.box = lv_obj_create(view_);
    lv_obj_remove_style_all(l.box);
    lv_obj_set_size(l.box, CP_S(w_ - kRowX - kRowRight), CP_S(kBoxH));
    lv_obj_set_x(l.box, CP_S(kRowX));
    chosen_look(l.box);
    lv_obj_add_flag(l.box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN));
    lv_obj_remove_flag(l.box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS | LV_OBJ_FLAG_CLICK_FOCUSABLE));
    l.text = text_line(l.box, kName, kText, 0, 0, 10, LV_TEXT_ALIGN_LEFT);
    l.sub = text_line(l.box, kSmall, kSub, 0, 0, 10, LV_TEXT_ALIGN_LEFT);
    l.right = text_line(l.box, kSmall, kSub, 0, 0, 10, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_radius(l.right, CP_S(10), 0);
    lv_obj_set_style_bg_color(l.right, kNew, 0);
    lv_obj_add_flag(l.right, LV_OBJ_FLAG_HIDDEN);
    for (lv_event_code_t code : {LV_EVENT_FOCUSED, LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_CLICKED,
                                 LV_EVENT_LONG_PRESSED})
        lv_obj_add_event_cb(l.box, event_cb, code, this);
    lv_group_add_obj(group_, l.box);
}

void RowList::make_switch(Line& l) {
    l.track = plain(l.box, w_ - kRowX - kRowRight - kRightPad - kTrackW, (kBoxH - kTrackH) / 2, kTrackW, kTrackH, kLine);
    lv_obj_set_style_radius(l.track, CP_S(kTrackH / 2), 0);
    l.knob = plain(l.track, 3, 3, kKnob, kKnob, kText);
    lv_obj_set_style_radius(l.knob, CP_S(kKnob / 2), 0);
}

namespace {
void turn_ring(void* ring, int32_t deg) { lv_arc_set_rotation(static_cast<lv_obj_t*>(ring), deg); }
} // namespace

lv_obj_t* ring_make(lv_obj_t* parent, int32_t x, int32_t y) {
    lv_obj_t* ring = lv_arc_create(parent);
    lv_obj_remove_style_all(ring);
    lv_obj_set_pos(ring, CP_S(x), CP_S(y));
    lv_obj_set_size(ring, CP_S(kWaitRing), CP_S(kWaitRing));
    lv_obj_remove_flag(ring, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_arc_set_bg_angles(ring, 0, 360);
    lv_arc_set_angles(ring, 0, 90);
    for (lv_part_t part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_arc_width(ring, CP_S(kRingLine), part);
        lv_obj_set_style_arc_opa(ring, LV_OPA_COVER, part);
        lv_obj_set_style_arc_color(ring, part == LV_PART_MAIN ? lv_color_hex(0x4A525C) : CROSSPAD_THEME_PRIMARY, part);
    }
    return ring;
}

void ring_turn(lv_obj_t* ring, bool on) {
    lv_obj_set_hidden(ring, !on);
    lv_anim_delete(ring, turn_ring);
    if (!on) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, ring);
    lv_anim_set_exec_cb(&a, turn_ring);
    lv_anim_set_values(&a, 0, 359);
    lv_anim_set_duration(&a, kRingTurnMs);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

void RowList::fill(Line& l, int row) {
    using Right = RowLook::Right;
    RowLook look;
    source_->look(static_cast<size_t>(row), look);
    l.row = row;

    if (look.icon) {
        if (!l.icon.img) {
            l.icon.create(l.box, kIconX, kIconY, kIcon, kName);
            lv_obj_set_style_bg_color(l.icon.letter, lv_color_hex(0x39414B), 0);
            lv_obj_set_style_text_color(l.icon.letter, kText, 0);
        }
        l.icon.show(*look.icon, look.text, true);
    } else {
        l.icon.clear();
    }

    int32_t rightW = 0;
    const bool words = look.rightIs == Right::Text || look.rightIs == Right::Badge;
    const bool toggle = look.rightIs == Right::On || look.rightIs == Right::Off;
    if (look.rightIs != l.rightIs) {
        l.rightIs = look.rightIs;
        lv_obj_set_hidden(l.right, !words);
        const bool badge = look.rightIs == Right::Badge;
        lv_obj_set_style_bg_opa(l.right, badge ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(l.right, badge ? lv_color_hex(0x1C1200) : kSub, 0);
        lv_obj_set_style_pad_top(l.right, badge ? CP_S(2) : 0, 0);
        const int32_t h = badge ? 20 : line_height(kSmall);
        lv_obj_set_height(l.right, CP_S(h));
        lv_obj_set_y(l.right, CP_S((kBoxH - h) / 2));
        const bool busy = look.rightIs == Right::Busy;
        if (busy && !l.ring) l.ring = ring_make(l.box, w_ - kRowX - kRowRight - kRightPad - kWaitRing, (kBoxH - kWaitRing) / 2);
        if (l.ring) ring_turn(l.ring, busy);
        if (toggle && !l.track) make_switch(l);
        if (l.track) lv_obj_set_hidden(l.track, !toggle);
        if (toggle) {
            const bool on = look.rightIs == Right::On;
            lv_obj_set_style_bg_color(l.track, on ? CROSSPAD_THEME_PRIMARY : lv_color_hex(0x4A525C), 0);
            lv_obj_set_style_bg_color(l.knob, on ? kKeyDark : kText, 0);
            lv_obj_set_x(l.knob, CP_S(on ? kTrackW - kKnob - 3 : 3));
        }
    }
    if (words) {
        rightW = std::min(text_width(look.right, kSmall) + 1 + (look.rightIs == Right::Badge ? 2 * kBadgePad : 0), kRightMax);
        line_text(l.right, look.right);
        cp_style_num(l.right, LV_STYLE_WIDTH, CP_S(rightW));
        cp_style_num(l.right, LV_STYLE_X, CP_S(w_ - kRowX - kRowRight - kRightPad - rightW));
    } else if (toggle) {
        rightW = kTrackW;
    } else if (look.rightIs == Right::Busy) {
        rightW = kWaitRing;
    }

    line_text(l.text, look.text);
    line_text(l.sub, look.sub);
    cp_style_color(l.sub, LV_STYLE_TEXT_COLOR, look.subColor);
    const int32_t x = look.icon ? kTextIconX : kTextX;
    const int32_t textW = w_ - kRowX - kRowRight - x - (rightW ? rightW + kGap : 0) - kRightPad;
    const bool single = !look.sub[0];
    if (x != l.x || textW != l.textW || single != l.single) {
        l.x = x;
        l.textW = textW;
        l.single = single;
        for (lv_obj_t* o : {l.text, l.sub}) {
            lv_obj_set_x(o, CP_S(x));
            lv_obj_set_width(o, CP_S(textW));
        }
        const int32_t name = line_height(kName), both = name + line_height(kSmall) + 1;
        lv_obj_set_y(l.text, CP_S((kBoxH - (single ? name : both)) / 2));
        lv_obj_set_y(l.sub, CP_S((kBoxH - both) / 2 + name + 1));
    }
}

// ── Where the rows are ──────────────────────────────────────────────────────

int32_t RowList::row_y(int row) const {
    int32_t y = row * kRowH;
    for (const Heading& h : headings_) y += h.row >= 0 && h.row <= row ? kHeadingH : 0;
    return y;
}

int32_t RowList::row_top(int row) const {
    for (const Heading& h : headings_)
        if (h.row == row) return row_y(row) - kHeadingH;
    return row_y(row);
}

int32_t RowList::scrolled() const { return cp_unscale(lv_obj_get_scroll_y(view_)); }

int RowList::first_whole() const {
    const int32_t t = scrolled();
    int row = 0;
    while (row < count() - 1 && row_y(row) < t) ++row;
    return count() ? row : -1;
}

bool RowList::in_view(int row) const {
    const int32_t y = row_y(row) - scrolled();
    return y > -kRowH / 2 && y + kRowH / 2 < h_;
}

int RowList::line_of(const lv_obj_t* box) const {
    for (int i = 0; i < used_; ++i)
        if (lines_[i].box == box) return i;
    return -1;
}

/// The headings and the content's height.
void RowList::measure() {
    int found = 0;
    for (Heading& h : headings_) h.row = -1;
    for (int i = 0; i < count() && found < kHeadings; ++i) {
        const char* text = source_->heading(static_cast<size_t>(i));
        if (!text) continue;
        Heading& h = headings_[found++];
        if (!h.label) h.label = text_line(view_, kSmall, CROSSPAD_THEME_PRIMARY, 12, 0, w_ - 24, LV_TEXT_ALIGN_LEFT);
        h.row = i;
        line_text(h.label, text);
        lv_obj_set_y(h.label, CP_S(row_top(i) + 1));
    }
    for (Heading& h : headings_)
        if (h.label) lv_obj_set_hidden(h.label, h.row < 0);
    lv_obj_set_y(tail_, CP_S(count() ? row_y(count() - 1) + kRowH - 1 : 0));
}

/// The lines to the rows that are in view. @p all: their looks may have changed.
void RowList::place(bool all) {
    const int32_t t = scrolled();
    const int n = count();
    int first = 0;
    while (first < n - 1 && row_y(first) + kRowH <= t) ++first;
    top_ = first;
    for (int i = 0; i < used_; ++i) {
        Line& l = lines_[i];
        const int row = first + i;
        const bool shown = row < n && row_y(row) < t + h_;
        if (!shown) {
            if (l.row >= 0) {
                l.row = -1;
                l.icon.clear();
                Quiet quiet;   // the group moves on from a hidden one; focus() is next
                lv_obj_add_flag(l.box, LV_OBJ_FLAG_HIDDEN);
            }
            continue;
        }
        cp_style_num(l.box, LV_STYLE_Y, CP_S(row_y(row) + 1));
        if (all || l.row != row) fill(l, row);
        if (lv_obj_has_flag(l.box, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(l.box, LV_OBJ_FLAG_HIDDEN);
    }
}

/// The group's focus to the chosen row's line; with none in view, to the view.
void RowList::focus() {
    lv_obj_t* o = head_;
    at_ = kAtHead;
    if (sel_ >= 0) {
        at_ = sel_ - top_;
        if (moved_ && used_) at_ = std::clamp(at_, 0, used_ - 1);   // on its way there
        while (moved_ && at_ > 0 && lines_[at_].row < 0) --at_;
        if (at_ < 0 || at_ >= used_ || lines_[at_].row < 0) at_ = kAtView;
        o = at_ == kAtView ? view_ : lines_[at_].box;
    }
    if (lv_group_get_focused(group_) == o) return;
    Quiet quiet;
    lv_group_focus_obj(o);
}

// ── Choosing ────────────────────────────────────────────────────────────────

void RowList::show(ListSource& source, int row) {
    source_ = &source;
    turn_.reset();
    down_ = false;
    sel_ = -1;
    selKey_ = 0;
    measure();
    lv_obj_update_layout(view_);
    own_ = true;
    lv_obj_scroll_to_y(view_, 0, LV_ANIM_OFF);
    own_ = false;
    sel_ = std::min(row, count() - 1);
    {
        Quiet quiet;
        for (int i = 0; i < used_; ++i) {
            lines_[i].row = -1;
            lv_obj_add_flag(lines_[i].box, LV_OBJ_FLAG_HIDDEN);
        }
    }
    moved_ = true;
    apply();
}

void RowList::update(bool toFirst) {
    if (!source_) return;
    const int32_t offset = sel_ >= 0 && sel_ < count() + 1 ? row_y(sel_) - scrolled() : 0;
    int row = sel_;
    if (toFirst) {
        row = count() ? 0 : -1;
    } else if (sel_ >= 0) {
        row = std::min(sel_, count() - 1);   // it is gone: its neighbour
        for (int i = 0; i < count(); ++i)
            if (source_->key(static_cast<size_t>(i)) == selKey_) {
                row = i;
                break;
            }
    }
    measure();
    lv_obj_update_layout(view_);
    sel_ = row;
    if (row >= 0 && !toFirst) {
        const int32_t end = std::max<int32_t>(row_y(count() - 1) + kRowH - h_, 0);
        own_ = true;
        lv_obj_scroll_to_y(view_, CP_S(std::clamp<int32_t>(row_y(row) - offset, 0, end)), LV_ANIM_OFF);
        own_ = false;
    }
    place(true);
    moved_ = true;
    apply();
}

void RowList::refresh() {
    if (!source_) return;
    for (int i = 0; i < used_; ++i)
        if (lines_[i].row >= 0) fill(lines_[i], lines_[i].row);
}

void RowList::choose(int row, bool jumped) {
    sel_ = std::clamp(row, -1, count() - 1);
    jumped_ = jumped && sel_ >= 0;
    if (!moved_) {
        moved_ = true;
        lv_async_call(apply_cb, this);   // a quick turn is many steps of one read: only where it ends is drawn
    }
    focus();
}

void RowList::apply_cb(void* self) {
    auto* l = static_cast<RowList*>(self);
    if (l->moved_) l->apply();
}

void RowList::apply() {
    moved_ = false;
    movedAt_ = lv_tick_get();
    selKey_ = sel_ >= 0 ? source_->key(static_cast<size_t>(sel_)) : 0;
    const int32_t t = scrolled();
    int32_t to = t;
    if (sel_ <= 0) to = 0;
    else if (jumped_ || row_top(sel_) < t) to = row_top(sel_);
    else if (row_y(sel_) + kRowH > t + h_) to = row_y(sel_) + kRowH - h_;
    if (count()) to = std::min(to, std::max<int32_t>(row_y(count() - 1) + kRowH - h_, 0));
    if (to != t) {
        own_ = true;
        lv_obj_scroll_to_y(view_, CP_S(to), LV_ANIM_OFF);
        own_ = false;
    }
    place(false);
    focus();
    source_->chose();
    if (jumped_) source_->jumped(static_cast<size_t>(sel_));
    jumped_ = false;
}

void RowList::step(int dir) {
    const int n = count();
    if (dir == 0 || (sel_ >= 0 && !moved_ && !in_view(sel_))) {   // a finger took the chosen one away
        turn_.reset();
        return choose(first_whole());
    }
    if (!turn_.step(dir, lv_tick_get())) return choose(sel_ + dir);
    if (!source_->letters()) return choose(sel_ + 3 * dir);
    if (sel_ < 0 && dir < 0) return focus();
    const int to = source_->jump(sel_, dir);
    if (to >= 0) choose(to, true);
    else choose(dir > 0 ? n - 1 : 0);
}

// ── Input ───────────────────────────────────────────────────────────────────

/// The walk's one step says only which object is next; what it means is ours.
/// The group is the corner, the lines from the top, the view.
void RowList::on_focused(lv_obj_t* o) {
    if (!turned()) return;
    const int line = line_of(o);
    int dir = 0;
    if (o == head_) dir = at_ == kAtView ? 0 : -1;
    else if (o == view_) dir = at_ == kAtHead ? -1 : 1;
    else if (at_ == kAtHead) dir = 1;
    else if (at_ != kAtView) dir = line > at_ ? 1 : -1;
    step(dir);
}

void RowList::on_pressed(lv_event_t* e) {
    lv_obj_t* o = lv_event_get_target_obj(e);
    const int line = line_of(o);
    down_ = true;
    downOn_ = o == head_ ? -1 : line >= 0 ? lines_[line].row : -1;
    downKey_ = downOn_ >= 0 ? source_->key(static_cast<size_t>(downOn_)) : 0;
    lv_obj_add_flag(view_, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    sampled_ = 0;
    sample();
}

void RowList::on_clicked(lv_obj_t* o) {
    // A press that began on what was here before, or on another item, is not this one's.
    const bool ours = down_ && source_->click_counts();
    down_ = false;
    if (!ours) return;
    if (o == head_) {
        if (downOn_ < 0) source_->corner();
        return;
    }
    const int line = line_of(o);
    const int row = line >= 0 ? lines_[line].row : -1;
    if (row < 0 || downOn_ < 0 || source_->key(static_cast<size_t>(row)) != downKey_) return;
    if (row != sel_) {
        sel_ = row;
        jumped_ = false;
        moved_ = true;
        apply();
    }
    source_->pressed(static_cast<size_t>(row));
}

void RowList::on_held(lv_event_t* e) {
    const int line = line_of(lv_event_get_target_obj(e));
    const int row = line >= 0 ? lines_[line].row : -1;
    if (!down_ || row < 0 || source_->key(static_cast<size_t>(row)) != downKey_) return;
    down_ = false;   // before it: what it opens may close all of this
    if (!source_->held(static_cast<size_t>(row), e)) down_ = true;
}

void RowList::sample() {
    lv_indev_t* in = lv_indev_active();
    if (!in || lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    if (sampled_ == kSamples) memmove(samples_, samples_ + 1, sizeof samples_ - sizeof *samples_);
    else ++sampled_;
    samples_[sampled_ - 1] = {lv_tick_get(), cp_unscale(p.y)};
}

void RowList::on_scroll() {
    if (own_ || !source_) return;
    movedAt_ = lv_tick_get();
    if (lv_indev_t* in = lv_indev_active(); in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) sample();
    place(false);
    focus();
}

void RowList::on_scroll_end() {
    lv_obj_add_flag(view_, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    if (own_ || !source_ || moved_ || count() == 0) return;
    if (sel_ < 0 || !in_view(sel_)) choose(first_whole());
}

/// The finger lifted off a list that moves: a quick one goes on by letters.
void RowList::on_throw() {
    if (!source_->letters() || sampled_ == 0) return;
    const uint32_t now = lv_tick_get();
    size_t from = 0;
    while (from + 1 < sampled_ && now - samples_[from].at > kThrowMs) ++from;
    const int32_t px = samples_[sampled_ - 1].y - samples_[from].y;
    const int dir = px < 0 ? 1 : -1;
    int row = -1;
    for (int letters = launcherSwipeLetters(px, now - samples_[from].at), at = first_whole(); letters > 0; --letters) {
        at = source_->jump(at, dir);
        if (at < 0) break;
        row = at;
    }
    if (row < 0) return;
    lv_obj_remove_flag(view_, LV_OBJ_FLAG_SCROLL_MOMENTUM);   // no gliding on from there
    sel_ = row;
    jumped_ = true;
    moved_ = true;
    apply();
}

void RowList::event_cb(lv_event_t* e) {
    auto* self = static_cast<RowList*>(lv_event_get_user_data(e));
    lv_obj_t* o = lv_event_get_current_target_obj(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if (self->hidden_ && code == LV_EVENT_FOCUSED) return;   // the corner is then all that is left of the list
    /* A line's go to who watches the screen past the view: LVGL gives every
     * object an event bubbles through the same state, and a view that becomes
     * "focused" with each step is drawn again, all of it. */
    lv_obj_t* const watcher = self->line_of(o) >= 0 ? lv_obj_get_parent(self->view_) : nullptr;
    switch (code) {
        case LV_EVENT_FOCUSED:
        case LV_EVENT_PRESSED:
            code == LV_EVENT_FOCUSED ? self->on_focused(o) : self->on_pressed(e);
            [[fallthrough]];
        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST:
            if (watcher) lv_obj_send_event(watcher, code, lv_event_get_param(e));
            return;
        case LV_EVENT_CLICKED:            return self->on_clicked(o);
        case LV_EVENT_LONG_PRESSED:       return self->on_held(e);
        case LV_EVENT_SCROLL:             return self->on_scroll();
        case LV_EVENT_SCROLL_END:         return self->on_scroll_end();
        case LV_EVENT_SCROLL_THROW_BEGIN: return self->on_throw();
        default:                          return;
    }
}

// ── Life ────────────────────────────────────────────────────────────────────

bool RowList::icons_retry() {
    bool waiting = false;
    const bool rests = lv_tick_elaps(movedAt_) >= kRestMs;
    for (int i = 0; i < used_; ++i) {
        if (rests) lines_[i].icon.retry();
        waiting |= lines_[i].icon.waiting();
    }
    return waiting;
}

void RowList::set_hidden(bool hidden) {
    Quiet quiet;
    hidden_ = hidden;
    lv_obj_set_hidden(view_, hidden);
}

void RowList::destroy() {
    if (!view_) return;
    lv_async_call_cancel(apply_cb, this);
    for (int i = 0; i < used_; ++i) {
        lines_[i].icon.clear();
        lv_obj_remove_event_cb_with_user_data(lines_[i].box, event_cb, this);   // the objects may outlive this
    }
    for (lv_obj_t* o : {head_, view_}) lv_obj_remove_event_cb_with_user_data(o, event_cb, this);
    source_ = nullptr;
    view_ = nullptr;
}

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
