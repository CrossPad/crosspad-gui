// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* A keyboard to type a password on, with a finger or with the encoder alone.
 * It is one object: its 42 keys are drawn, not created. The encoder goes from
 * the corner through the keys, turned quickly from row to row; a press types,
 * held it deletes. A finger types where it lifts, and holds Del to go on. */

#ifdef USE_LVGL
#include "launcher_internal.h"
#include "crosspad-gui/launcher/LauncherList.hpp"

namespace crosspad_gui::launcher {

class KeyPad {
public:
    struct User {
        virtual ~User() = default;
        virtual void typed(char c) = 0;
        virtual void deleted() = 0;
        virtual void entered() = 0;
        /// A click or a hold here is one: the press began on this page.
        virtual bool counts() = 0;
        /// Another key, or the corner (chosen() < 0).
        virtual void moved() = 0;
    };

    /// @p y..: as wide as the screen, five rows of 30 px. @p head: the corner, in the group before it.
    void create(lv_obj_t* parent, lv_group_t* group, lv_obj_t* head, User& user, int32_t y, int32_t w);
    /// Its objects go too, unless their parent is going.
    void destroy(bool parentGoes);
    /// The last key in the primary colour: there is enough to enter.
    void set_ready(bool ready);
    int chosen() const { return sel_; }

    static constexpr int32_t kRowH = 30, kRows = 5;

private:
    enum class Act : uint8_t { Char, Next, Del, Space, Enter };
    struct Key {
        int16_t x, w;
        uint8_t row;
        char c;
        Act act;
    };
    static constexpr int kKeys = 43;

    void layout();
    void choose(int key);
    void step(int dir);
    void press(int key);
    int key_at(const lv_point_t& p) const;
    int finger_on(lv_event_t* e) const;
    lv_area_t area_of(int key) const;
    void redraw(int key);
    void draw(lv_event_t* e) const;
    void focus();
    static void event_cb(lv_event_t* e);

    User* user_ = nullptr;
    lv_group_t* group_ = nullptr;
    lv_obj_t* head_ = nullptr;
    lv_obj_t* obj_ = nullptr;
    lv_obj_t* tail_ = nullptr;   ///< what a turn on from the keys goes to: it says only that
    Key keys_[kKeys] = {};
    int count_ = 0;
    int32_t w_ = 0;
    uint8_t set_ = 0;
    int sel_ = 0;
    bool ready_ = false;
    bool held_ = false;          ///< this press was a hold
    LauncherTurn turn_;
};

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
