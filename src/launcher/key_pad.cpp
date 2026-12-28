// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "key_pad.h"

#include <algorithm>
#include <cstring>

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "list_screen.h"

namespace crosspad_gui::launcher {

namespace {

constexpr int32_t kX = 4, kTopGap = 2, kGap = 2, kKeyH = 28;
constexpr const char* kSets[][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
    {"!@#$%^&*()", "-_=+[]{}<>", ".,:;?/|~`", "\\\"'"},   // all of ASCII's: a WPA passphrase has no other
};
constexpr const char* kNextSet[] = {"ABC", "#+=", "abc"};
constexpr uint8_t kSetCount = sizeof kSets / sizeof *kSets;

} // namespace

void KeyPad::create(lv_obj_t* parent, lv_group_t* group, lv_obj_t* head, User& user, int32_t y, int32_t w) {
    user_ = &user;
    group_ = group;
    head_ = head;
    w_ = w;
    layout();
    const auto plain = [&](int32_t h) {
        lv_obj_t* o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_pos(o, 0, CP_S(y));
        lv_obj_set_size(o, CP_S(w), CP_S(h));
        lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS));
        lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, LV_STATE_FOCUSED);   // the chosen key has the ring, not all of it
        return o;
    };
    obj_ = plain(kRowH * kRows);
    tail_ = plain(1);
    lv_obj_remove_flag(tail_, LV_OBJ_FLAG_CLICKABLE);
    watch_input(obj_);
    Quiet quiet;
    for (lv_obj_t* o : {obj_, tail_}) lv_group_add_obj(group_, o);
    for (lv_obj_t* o : {head_, obj_, tail_}) lv_obj_add_event_cb(o, event_cb, LV_EVENT_FOCUSED, this);
    for (lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_CLICKED, LV_EVENT_LONG_PRESSED, LV_EVENT_LONG_PRESSED_REPEAT,
                                 LV_EVENT_DRAW_MAIN})
        lv_obj_add_event_cb(obj_, event_cb, code, this);
    focus();
}

void KeyPad::destroy(bool parentGoes) {
    if (!obj_) return;
    for (lv_obj_t* o : {head_, obj_, tail_}) lv_obj_remove_event_cb_with_user_data(o, event_cb, this);
    if (!parentGoes) {
        Quiet quiet;
        for (lv_obj_t* o : {obj_, tail_}) {
            lv_group_remove_obj(o);
            lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
            lv_obj_delete_async(o);   // it may be in an event of its own
        }
    }
    obj_ = nullptr;
}

void KeyPad::layout() {
    count_ = 0;
    const auto put = [this](uint8_t row, int32_t& at, int32_t weight, int32_t weights, int32_t room, char c, Act act) {
        const int32_t w = room * (at + weight) / weights - room * at / weights;
        at += weight;
        const Key* before = count_ && keys_[count_ - 1].row == row ? &keys_[count_ - 1] : nullptr;
        keys_[count_++] = {static_cast<int16_t>(before ? before->x + before->w + kGap : kX), static_cast<int16_t>(w), row, c, act};
    };
    for (uint8_t row = 0; row < 4; ++row) {
        const char* chars = kSets[set_][row];
        const int32_t n = static_cast<int32_t>(strlen(chars));
        const bool last = row == 3;
        const int32_t weights = n * 5 + (last ? 16 : 0), room = w_ - 2 * kX - kGap * (n + (last ? 2 : 0) - 1);
        int32_t at = 0;
        if (last) put(row, at, 8, weights, room, 0, Act::Next);
        for (const char* c = chars; *c; ++c) put(row, at, 5, weights, room, *c, Act::Char);
        if (last) put(row, at, 8, weights, room, 0, Act::Del);
    }
    int32_t at = 0;
    put(4, at, 1, 2, w_ - 2 * kX - kGap, ' ', Act::Space);
    put(4, at, 1, 2, w_ - 2 * kX - kGap, 0, Act::Enter);
}

// ── Choosing ────────────────────────────────────────────────────────────────

lv_area_t KeyPad::area_of(int key) const {
    const Key& k = keys_[key];
    lv_area_t box;
    lv_obj_get_coords(obj_, &box);
    const int32_t x = box.x1 + CP_S(k.x), y = box.y1 + CP_S(kTopGap + k.row * kRowH);
    return {x, y, x + CP_S(k.w) - 1, y + CP_S(kKeyH) - 1};
}

void KeyPad::redraw(int key) {
    if (key < 0) return;
    const lv_area_t a = area_of(key);
    lv_obj_invalidate_area(obj_, &a);
}

/// The group's focus back to where it says what the next turn is.
void KeyPad::focus() {
    lv_obj_t* o = sel_ < 0 ? head_ : obj_;
    if (lv_group_get_focused(group_) == o) return;
    Quiet quiet;
    lv_group_focus_obj(o);
}

void KeyPad::choose(int key) {
    key = std::clamp(key, -1, count_ - 1);
    if (key != sel_) {
        redraw(sel_);
        sel_ = key;
        redraw(sel_);
        user_->moved();
    }
    focus();
}

void KeyPad::step(int dir) {
    if (!turn_.step(dir, lv_tick_get())) return choose(sel_ + dir);
    int to = sel_ + dir;
    while (to > 0 && to < count_ && keys_[to].row == keys_[to - 1].row) to += dir;   // to a row's first key
    choose(to);
}

void KeyPad::set_ready(bool ready) {
    if (ready == ready_) return;
    ready_ = ready;
    redraw(count_ - 1);
}

void KeyPad::press(int key) {
    if (key < 0) return;
    const Key k = keys_[key];
    switch (k.act) {
        case Act::Char:
        case Act::Space: return user_->typed(k.c);
        case Act::Del:   return user_->deleted();
        case Act::Enter: return user_->entered();
        case Act::Next:
            set_ = static_cast<uint8_t>((set_ + 1) % kSetCount);
            layout();
            for (int i = 0; i < count_ && sel_ >= 0; ++i)
                if (keys_[i].act == Act::Next) sel_ = i;
            lv_obj_invalidate(obj_);
            return;
    }
}

/// Between two keys it is the one before; -1: past the rows.
int KeyPad::key_at(const lv_point_t& p) const {
    lv_area_t box;
    lv_obj_get_coords(obj_, &box);
    const int32_t x = cp_unscale(p.x - box.x1), y = cp_unscale(p.y - box.y1);
    if (y < 0 || y >= kRowH * kRows || x < 0 || x >= w_) return -1;
    int key = -1;
    for (int i = 0; i < count_; ++i)
        if (keys_[i].row == y / kRowH && (key < 0 || keys_[i].x <= x)) key = i;
    return key;
}

int KeyPad::finger_on(lv_event_t* e) const {
    lv_indev_t* in = lv_event_get_indev(e);
    if (input_of(in) != LauncherInput::Touch) return -2;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    return key_at(p);
}

// ── Input and drawing ───────────────────────────────────────────────────────

void KeyPad::event_cb(lv_event_t* e) {
    auto* self = static_cast<KeyPad*>(lv_event_get_user_data(e));
    lv_obj_t* o = lv_event_get_current_target_obj(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_DRAW_MAIN) return self->draw(e);
    if (code == LV_EVENT_FOCUSED) {
        // Back from the corner is round the group's end, to the tail.
        if (turned()) self->step(o == self->head_ || o == (self->sel_ < 0 ? self->tail_ : self->obj_) ? -1 : 1);
        return;
    }
    const int finger = self->finger_on(e);   // -2: the encoder's press
    switch (code) {
        case LV_EVENT_PRESSED:
            self->held_ = false;
            [[fallthrough]];
        case LV_EVENT_PRESSING:
            if (finger >= 0) self->choose(finger);
            return;
        case LV_EVENT_LONG_PRESSED:
        case LV_EVENT_LONG_PRESSED_REPEAT:
            if (!self->user_->counts()) return;
            if (finger != -2 && (finger < 0 || self->keys_[finger].act != Act::Del)) return;
            self->held_ = true;
            return self->user_->deleted();
        case LV_EVENT_CLICKED:
            if (self->held_ || !self->user_->counts()) return;
            return self->press(finger == -2 ? self->sel_ : finger);
        default:
            return;
    }
}

void KeyPad::draw(lv_event_t* e) const {
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.radius = CP_S(5);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.font = &lv_font_montserrat_14;
    label.align = LV_TEXT_ALIGN_CENTER;
    label.text_local = 1;
    for (int i = 0; i < count_; ++i) {
        const Key& k = keys_[i];
        lv_area_t a = area_of(i);
        const lv_area_t& clip = layer->_clip_area;
        if (a.x2 < clip.x1 || a.x1 > clip.x2 || a.y2 < clip.y1 || a.y1 > clip.y2) continue;
        const bool go = k.act == Act::Enter && ready_;
        rect.bg_color = go ? CROSSPAD_THEME_PRIMARY : k.act == Act::Char ? kChosenBg : lv_color_hex(0x3A424C);
        rect.border_width = i == sel_ ? CP_S(2) : 0;
        rect.border_color = lv_color_white();
        lv_draw_rect(layer, &rect, &a);
        const char one[] = {k.c, '\0'};
        label.text = k.act == Act::Char ? one : k.act == Act::Next ? kNextSet[set_] : k.act == Act::Del ? "Del" : k.act == Act::Space ? "Space" : "Connect";
        label.color = go ? kKeyDark : k.act == Act::Enter ? lv_color_hex(0xAAB1B9) : kText;
        const int32_t h = lv_font_get_line_height(label.font);
        a.y1 += (lv_area_get_height(&a) - h) / 2;
        a.y2 = a.y1 + h - 1;
        lv_draw_label(layer, &label, &a);
    }
}

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
