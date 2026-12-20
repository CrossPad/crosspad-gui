// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include <string>

#include "crosspad-gui/components/text_keys.h"
#include "crosspad-gui/components/ui_text_prompt.h"
#include "gui_test_platform.h"

using namespace crosspad_gui;

namespace {

struct Answer {
    int calls = 0;
    bool ok = false;
    std::string text;
};

void on_done(bool ok, const char* text, void* user)
{
    auto* a = static_cast<Answer*>(user);
    a->calls++;
    a->ok = ok;
    a->text = text;
}

lv_obj_t* find(lv_obj_t* root, const lv_obj_class_t* cls)
{
    if (lv_obj_check_type(root, cls)) return root;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (lv_obj_t* hit = find(lv_obj_get_child(root, (int32_t)i), cls)) return hit;
    return nullptr;
}

/// An open password prompt and the parts a test looks at.
struct Prompt {
    Answer answer;
    lv_group_t* group = nullptr;
    lv_obj_t* kb = nullptr;
    lv_obj_t* field = nullptr;
    lv_obj_t* eye = nullptr;

    explicit Prompt(guitest::GuiFixture& f, uint32_t flags = UI_TEXT_PASSWORD)
    {
        ui_text_prompt("Password", "", flags, 64, on_done, &answer);
        group = lv_indev_get_group(f.gui.encoder);
        kb = find(lv_layer_top(), &lv_keyboard_class);
        field = find(lv_layer_top(), &lv_textarea_class);
        eye = find(lv_layer_top(), &lv_button_class);
        REQUIRE(kb != nullptr);
        REQUIRE(field != nullptr);
        f.advance(20);   // laid out: the touch below aims at real coordinates
    }

    std::string text() const { return lv_textarea_get_text(field); }
};

void type(lv_group_t* group, const char* s)
{
    for (; *s; ++s) REQUIRE(text_key_type(group, (uint32_t)(unsigned char)*s));
}

/// The first key is highlighted on open; one turn back from it reaches the eye.
void turn_back_to_eye(Prompt& p)
{
    lv_group_send_data(p.group, LV_KEY_LEFT);
    REQUIRE(lv_group_get_focused(p.group) == p.eye);
}

struct Finger {
    bool down = false;
    lv_point_t at{0, 0};
};
Finger g_finger;

void finger_read(lv_indev_t*, lv_indev_data_t* data)
{
    data->state = g_finger.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point = g_finger.at;
}

/// A touch panel for one test case.
struct Touch {
    lv_indev_t* indev = lv_indev_create();

    Touch()
    {
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, finger_read);
    }
    ~Touch() { lv_indev_delete(indev); }

    void tap(lv_obj_t* obj)
    {
        lv_area_t a;
        lv_obj_get_coords(obj, &a);
        g_finger = {true, {(a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2}};
        for (int i = 0; i < 2; ++i) {
            lv_tick_inc(15);
            lv_indev_read(indev);
        }
        g_finger.down = false;
        for (int i = 0; i < 2; ++i) {
            lv_tick_inc(15);
            lv_indev_read(indev);
        }
    }
};

} // namespace

TEST_CASE("text keys: with the keyboard focused, keys type and Enter is OK", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f);
    CHECK(text_key_target(p.group) == p.field);

    type(p.group, "pasx");
    CHECK(text_key_type(p.group, LV_KEY_BACKSPACE));
    type(p.group, "s");
    CHECK(text_key_type(p.group, LV_KEY_HOME));
    CHECK(text_key_type(p.group, LV_KEY_DEL));
    CHECK(text_key_type(p.group, LV_KEY_END));
    CHECK(text_key_type(p.group, LV_KEY_LEFT));
    type(p.group, "5");
    CHECK(p.text() == "as5s");

    // Up, Down and Tab stay the encoder's.
    CHECK_FALSE(text_key_type(p.group, LV_KEY_UP));
    CHECK_FALSE(text_key_type(p.group, LV_KEY_DOWN));
    CHECK_FALSE(text_key_type(p.group, LV_KEY_NEXT));
    CHECK_FALSE(text_key_type(p.group, LV_KEY_PREV));
    CHECK(p.text() == "as5s");

    CHECK(text_key_type(p.group, LV_KEY_ENTER));
    CHECK(p.answer.calls == 1);
    CHECK(p.answer.ok);
    CHECK(p.answer.text == "as5s");
}

TEST_CASE("text keys: a tap on the eye shows the password and typing goes on", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f);
    REQUIRE(p.eye != nullptr);
    type(p.group, "ab");
    REQUIRE(lv_textarea_get_password_mode(p.field));

    Touch touch;
    touch.tap(p.eye);
    CHECK_FALSE(lv_textarea_get_password_mode(p.field));
    // The keyboard keeps the focus: the encoder is still on the keys, and a
    // platform asking "is a text field open" still hears yes.
    CHECK(lv_group_get_focused(p.group) == p.kb);
    CHECK(lv_group_get_editing(p.group));
    CHECK(text_key_target(p.group) == p.field);

    type(p.group, "c");
    CHECK(p.text() == "abc");
    CHECK(text_key_type(p.group, LV_KEY_ENTER));
    CHECK(p.answer.calls == 1);
    CHECK(p.answer.text == "abc");
}

TEST_CASE("text keys: with the eye focused the prompt is still a text field", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f);
    REQUIRE(p.eye != nullptr);
    type(p.group, "ab");
    turn_back_to_eye(p);

    lv_obj_t* kb = nullptr;
    CHECK(text_key_target(p.group, &kb) == p.field);
    CHECK(kb == p.kb);

    // Enter presses what the focus ring is on: the caller's to deliver.
    CHECK_FALSE(text_key_type(p.group, LV_KEY_ENTER));
    CHECK(p.answer.calls == 0);
    CHECK(lv_group_get_focused(p.group) == p.eye);
    CHECK_FALSE(text_key_type(p.group, LV_KEY_DOWN));

    // A typed key lands in the field and takes the focus back to the keys, so
    // the Enter after the last letter is OK.
    type(p.group, "c");
    CHECK(p.text() == "abc");
    CHECK(lv_group_get_focused(p.group) == p.kb);
    CHECK(lv_group_get_editing(p.group));
    CHECK(text_key_type(p.group, LV_KEY_ENTER));
    CHECK(p.answer.calls == 1);
    CHECK(p.answer.text == "abc");
}

TEST_CASE("text keys: the encoder still reaches the eye, presses it and turns back", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f);
    turn_back_to_eye(p);
    lv_obj_send_event(p.eye, LV_EVENT_CLICKED, nullptr);   // the encoder's press
    CHECK_FALSE(lv_textarea_get_password_mode(p.field));
    CHECK(lv_group_get_focused(p.group) == p.eye);

    lv_group_focus_next(p.group);
    CHECK(lv_group_get_focused(p.group) == p.kb);
    CHECK(lv_group_get_editing(p.group));
}

TEST_CASE("text keys: Backspace from the eye edits the field too", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f);
    type(p.group, "abc");
    turn_back_to_eye(p);

    CHECK(text_key_type(p.group, LV_KEY_BACKSPACE));
    CHECK(p.text() == "ab");
    CHECK(lv_group_get_focused(p.group) == p.kb);
}

TEST_CASE("text keys: a prompt without the eye types as before", "[text_keys]")
{
    guitest::GuiFixture f;
    Prompt p(f, 0);
    CHECK(p.eye == nullptr);
    type(p.group, "Kit 1");
    CHECK(p.text() == "Kit 1");
}

TEST_CASE("text keys: no text field, no typing", "[text_keys]")
{
    guitest::GuiFixture f;
    CHECK(text_key_target(nullptr) == nullptr);
    CHECK_FALSE(text_key_type(nullptr, 'a'));
    CHECK(text_key_target(f.group) == nullptr);   // empty group

    lv_obj_t* button = lv_button_create(f.screen);
    lv_group_add_obj(f.group, button);
    lv_obj_t* kb = nullptr;
    CHECK(text_key_target(f.group, &kb) == nullptr);
    CHECK(kb == nullptr);
    CHECK_FALSE(text_key_type(f.group, 'a'));
    CHECK_FALSE(text_key_type(f.group, LV_KEY_ENTER));
}

TEST_CASE("text keys: a focused text area is typed into directly", "[text_keys]")
{
    guitest::GuiFixture f;
    lv_obj_t* ta = lv_textarea_create(f.screen);
    lv_group_add_obj(f.group, ta);
    lv_obj_t* kb = f.screen;
    CHECK(text_key_target(f.group, &kb) == ta);
    CHECK(kb == nullptr);
    type(f.group, "hi");
    CHECK(std::string(lv_textarea_get_text(ta)) == "hi");
}

TEST_CASE("text keys: a hidden keyboard in the group is not a text field", "[text_keys]")
{
    guitest::GuiFixture f;
    lv_obj_t* button = lv_button_create(f.screen);
    lv_obj_t* panel = lv_obj_create(f.screen);
    lv_obj_t* ta = lv_textarea_create(panel);
    lv_obj_t* kb = lv_keyboard_create(panel);
    lv_keyboard_set_textarea(kb, ta);
    lv_group_add_obj(f.group, button);
    lv_group_add_obj(f.group, kb);
    lv_group_focus_obj(button);
    CHECK(text_key_target(f.group) == ta);

    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
    CHECK(text_key_target(f.group) == nullptr);
    CHECK_FALSE(text_key_type(f.group, 'a'));
    CHECK(std::string(lv_textarea_get_text(ta)).empty());
}
