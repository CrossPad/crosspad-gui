// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/nav_group.h"

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/widgets/gui_helpers.h"

namespace crosspad_gui {

namespace {

/// The group @p group gives the encoder back to: kept in its user data,
/// so the open groups are a chain with the one the encoder is on at its head.
lv_group_t * under(const lv_group_t * group)
{
    auto * g = static_cast<lv_group_t *>(lv_group_get_user_data(group));
    return lv_group_is_alive(g) ? g : nullptr;
}

} // namespace

lv_indev_t * nav_encoder()
{
    IGuiPlatform * p = guiPlatformOrNull();
    return p ? p->getNavigationEncoder() : nullptr;
}

lv_group_t * nav_group()
{
    lv_indev_t * enc = nav_encoder();
    return enc ? lv_indev_get_group(enc) : nullptr;
}

void nav_set_group(lv_group_t * group)
{
    if (group) lv_indev_set_group(nav_encoder(), group);
}

lv_group_t * nav_group_open(lv_group_t * back)
{
    lv_group_t * group = lv_group_create();
    lv_group_set_user_data(group, lv_group_is_alive(back) ? back : nav_group());
    nav_set_group(group);
    return group;
}

void nav_group_close(lv_group_t *& group)
{
    lv_group_t * g = group;
    group = nullptr;
    if (!lv_group_is_alive(g)) return;

    lv_group_t * below = under(g);
    const uint32_t count = lv_group_get_count();
    for (uint32_t i = 0; i < count; i++) {
        lv_group_t * other = lv_group_by_index(i);
        if (lv_group_get_user_data(other) == g) lv_group_set_user_data(other, below);
    }
    if (nav_group() == g) lv_indev_set_group(nav_encoder(), below);

    /* Emptied now, so that the widgets going one by one do not each take the
     * focus; freed once the input read that closed it is over. */
    lv_group_set_focus_cb(g, nullptr);
    lv_group_remove_all_objs(g);
    lv_group_delete_deferred(g);
}

bool nav_group_is_over(const lv_group_t * below)
{
    for (lv_group_t * g = nav_group(); g; g = under(g)) {
        if (under(g) == below) return below != nullptr;
    }
    return false;
}

static void scroll_area_focused(lv_event_t * e)
{
    lv_obj_t * area = lv_event_get_target_obj(e);
    lv_group_t * g = lv_obj_get_group(area);
    if (g && lv_group_get_focused(g) == area) lv_group_set_editing(g, true);
}

static void scroll_area_key(lv_event_t * e)
{
    lv_obj_t * area = lv_event_get_target_obj(e);
    const uint32_t key = lv_event_get_key(e);
    const bool on = key == LV_KEY_RIGHT || key == LV_KEY_DOWN;
    if (!on && key != LV_KEY_LEFT && key != LV_KEY_UP) return;
    if ((on ? lv_obj_get_scroll_bottom(area) : lv_obj_get_scroll_top(area)) > 0) return;   // LVGL scrolls it

    lv_event_stop_processing(e);
    lv_group_t * g = lv_obj_get_group(area);
    if (on) lv_group_focus_next(g);
    else    lv_group_focus_prev(g);
    if (lv_group_get_focused(g) != area) lv_group_set_editing(g, false);
}

void nav_add_scroll_area(lv_group_t * group, lv_obj_t * area)
{
    lv_obj_add_event_cb(area, scroll_area_focused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(area, scroll_area_key, static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS),
                        nullptr);
    nav_focus_ring(area);
    lv_group_add_obj(group, area);
}

void nav_focus_ring(lv_obj_t * obj, lv_color_t color)
{
    lv_obj_set_style_outline_color(obj, color, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(obj, CP_S(2), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(obj, CP_S(-2), LV_STATE_FOCUS_KEY);
}

} // namespace crosspad_gui

#endif // USE_LVGL
