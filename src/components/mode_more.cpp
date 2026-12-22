// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/mode_more.h"
#include "crosspad-gui/components/app_launcher.h"
#include "crosspad-gui/fw/fw_sd_kits.h"
#include "crosspad-gui/design/cp_scale.h"

namespace crosspad_gui {

namespace {

const lv_color_t kRow  = lv_color_hex(0x20242A);
const lv_color_t kText = lv_color_hex(0xE8EAED);
const lv_color_t kDim  = lv_color_hex(0x7B828B);
constexpr int32_t kChipH = 30;
constexpr int32_t kChipGap = 4;
constexpr int32_t kChipPadH = 10;
constexpr int32_t kRadius = 5;
constexpr int32_t kFocusRing = 2;
constexpr int32_t kPressedLighten = 40;

/// Same rule as mode_overlay.cpp's same_name(): ASCII case-insensitive, no
/// <strings.h> (MSVC builds crosspad-pc).
bool same_name(const char* a, const char* b)
{
    if (!a || !b) return false;
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return *a == *b;
}

bool on_map(const ModeEntry* map, size_t count, const char* name)
{
    for (size_t i = 0; i < count; ++i) {
        if (map[i].app && same_name(map[i].app, name)) return true;
    }
    return false;
}

/// Launcher-only entries never appear in More: one encoder click on a row
/// would run them (Power OFF powers the board off; the power button offers
/// it), and More holds the SD card's firmware itself.
bool launcher_only(const char* name)
{
    return same_name(name, kPowerOffAppName) || same_name(name, FW_SD_APP_NAME);
}

void on_row_clicked(lv_event_t* e)
{
    auto pick = reinterpret_cast<ModeMorePickFn>(lv_event_get_user_data(e));
    lv_obj_t* row = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    const char* name = static_cast<const char*>(lv_obj_get_user_data(row));
    if (pick && name) pick(name);
}

} // namespace

std::vector<const char*> mode_more_apps(const ModeEntry* map, size_t count,
                                        const std::vector<const char*>& registered)
{
    std::vector<const char*> out;
    for (const char* name : registered) {
        if (name && !launcher_only(name) && !on_map(map, count, name)) out.push_back(name);
    }
    return out;
}

lv_obj_t* mode_more_build(lv_obj_t* parent, const std::vector<const char*>& names,
                          ModeMorePickFn onPick, lv_group_t* group)
{
    if (names.empty()) return nullptr;

    lv_obj_t* head = lv_label_create(parent);
    lv_obj_set_style_text_font(head, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(head, kDim, 0);
    lv_obj_set_style_pad_left(head, CP_S(kChipGap), 0);
    lv_label_set_text(head, "APPS");

    // Two keys a row, as the kit tiles below; more than two rows scroll.
    lv_obj_t* chips = lv_obj_create(parent);
    lv_obj_remove_style_all(chips);
    lv_obj_set_size(chips, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(chips, CP_S(2 * kChipH + kChipGap), 0);
    lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(chips, CP_S(kChipGap), 0);
    lv_obj_set_style_pad_column(chips, CP_S(kChipGap), 0);
    lv_obj_set_scroll_dir(chips, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(chips, LV_SCROLLBAR_MODE_OFF);
    lv_obj_update_layout(chips);
    const int32_t chipW = (cp_unscale(lv_obj_get_content_width(chips)) - kChipGap) / 2;

    for (const char* name : names) {
        lv_obj_t* chip = lv_button_create(chips);
        // LVGL's own scroll to the focus is animated: the list drawn again for every frame of it
        lv_obj_remove_flag(chip, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_add_event_cb(chip, [](lv_event_t* e) {
            lv_obj_scroll_to_view_recursive(lv_event_get_target_obj(e), LV_ANIM_OFF);
        }, LV_EVENT_FOCUSED, nullptr);
        lv_obj_remove_style_all(chip);
        lv_obj_set_size(chip, CP_S(chipW), CP_S(kChipH));
        lv_obj_set_style_radius(chip, CP_S(kRadius), 0);
        lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(chip, kRow, 0);
        lv_obj_set_style_bg_color(chip, lv_color_lighten(kRow, kPressedLighten), LV_STATE_PRESSED);
        // An outline inside the key: a border would move the label when it thickens.
        lv_obj_set_style_outline_color(chip, kText, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_width(chip, CP_S(kFocusRing), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_pad(chip, CP_S(-kFocusRing), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_pad_hor(chip, CP_S(kChipPadH), 0);
        lv_obj_set_user_data(chip, const_cast<char*>(name));
        lv_obj_add_event_cb(chip, on_row_clicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(onPick));

        lv_obj_t* l = lv_label_create(chip);
        lv_obj_set_style_text_color(l, kText, 0);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_text(l, name);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);

        if (group) lv_group_add_obj(group, chip);
    }
    if (group) lv_group_focus_obj(lv_obj_get_child(chips, 0));
    return chips;
}

} // namespace crosspad_gui

#endif // USE_LVGL
