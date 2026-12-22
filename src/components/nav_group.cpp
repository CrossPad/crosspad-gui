// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/nav_group.h"

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/components/transport_bar.h"
#include "crosspad-gui/widgets/gui_helpers.h"

#include "src/core/lv_group_private.h"   // user_data: no accessor in the board's LVGL 9.3
#include "src/misc/lv_event_private.h"

#include <vector>

namespace crosspad_gui {

namespace {

/// The group @p group gives the encoder back to: kept in its user data,
/// so the open groups are a chain with the one the encoder is on at its head.
lv_group_t * under(const lv_group_t * group)
{
    auto * g = static_cast<lv_group_t *>(group->user_data);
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
    /* The window has the one focus on the screen now, not what opened it too. */
    if (lv_obj_t * under = lv_group_get_focused(nav_group())) {
        lv_obj_remove_state(under, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
    }
    lv_group_t * group = lv_group_create();
    group->user_data = lv_group_is_alive(back) ? back : nav_group();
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
        if (other->user_data == g) other->user_data = below;
    }
    if (nav_group() == g) {
        lv_indev_set_group(nav_encoder(), below);
        if (lv_obj_t * back = lv_group_get_focused(below)) lv_obj_add_state(back, LV_STATE_FOCUSED);   // the watch adds the ring
    }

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

/// However it lost the focus: in one read a quick turn goes over the text, and
/// left on, the mode would hold the encoder on what comes after it. Not with
/// lv_group_set_editing(): that would send FOCUSED to the text again.
static void scroll_area_left(lv_event_t * e)
{
    if (lv_group_t * g = lv_obj_get_group(lv_event_get_target_obj(e))) g->editing = 0;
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
}

void nav_add_scroll_area(lv_group_t * group, lv_obj_t * area)
{
    lv_obj_remove_event_cb(area, scroll_area_focused);   // put in again by a refill: once
    lv_obj_remove_event_cb(area, scroll_area_left);
    lv_obj_remove_event_cb(area, scroll_area_key);
    lv_obj_add_event_cb(area, scroll_area_focused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(area, scroll_area_left, LV_EVENT_DEFOCUSED, nullptr);
    lv_obj_add_event_cb(area, scroll_area_key, static_cast<lv_event_code_t>(LV_EVENT_KEY | LV_EVENT_PREPROCESS),
                        nullptr);
    nav_focus_ring(area);
    lv_group_add_obj(group, area);
}

/// A handler of its own for a press, a click, a gesture or a value.
static bool handles_input(lv_obj_t * o)
{
    const uint32_t n = lv_obj_get_event_count(o);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t code = lv_obj_get_event_dsc(o, i)->filter & ~static_cast<uint32_t>(LV_EVENT_PREPROCESS);
        if (code == LV_EVENT_ALL || code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_GESTURE ||
            (code >= LV_EVENT_PRESSED && code <= LV_EVENT_RELEASED)) return true;
    }
    return false;
}

bool nav_acts(lv_obj_t * obj)
{
    if (!lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE)) return false;
    for (lv_obj_t * o = obj; o; o = lv_obj_get_parent(o)) {
        if (handles_input(o)) return true;
        if (!lv_obj_has_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE)) return false;
    }
    return false;
}

namespace {

constexpr uint32_t kWatchMs = 100;

lv_timer_t * s_watch = nullptr;
int32_t      s_wasX, s_wasY;      ///< the focused object's place at the last look
const lv_obj_t * s_scrolled = nullptr;   ///< the focused object while a finger last scrolled: it may be out of view

/// A finger is on the screen, or a list it threw still glides.
bool finger_moves()
{
    for (lv_indev_t * i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) {
        if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER &&
            (lv_indev_get_state(i) == LV_INDEV_STATE_PRESSED || lv_indev_get_scroll_obj(i))) return true;
    }
    return false;
}

/// As LVGL's own walk judges it.
bool can_have_focus(const lv_obj_t * o)
{
    if (lv_obj_has_state(o, LV_STATE_DISABLED)) return false;
    for (; o; o = lv_obj_get_parent(o)) {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    }
    return true;
}

/// The next of the screen's own objects that can have the focus, or the last
/// one before @p from; nullptr when there is none.
lv_obj_t * neighbour(lv_group_t * g, const lv_obj_t * from)
{
    lv_obj_t * before = nullptr;
    bool past = from == nullptr;
    const uint32_t n = lv_group_get_obj_count(g);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t * o = lv_group_get_obj_by_index(g, i);
        if (o == from) past = true;
        else if (can_have_focus(o) && !transportbar_owns(o)) {
            if (past) return o;
            before = o;
        }
    }
    return before;
}

/// Most of the object, or of what its containers have room for, is on screen.
bool in_view(const lv_obj_t * o)
{
    lv_area_t a, c;
    lv_obj_get_coords(o, &a);
    int32_t w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    for (const lv_obj_t * p = lv_obj_get_parent(o); p; p = lv_obj_get_parent(p)) {
        lv_obj_get_coords(p, &c);
        w = LV_MIN(w, lv_area_get_width(&c));
        h = LV_MIN(h, lv_area_get_height(&c));
        a.x1 = LV_MAX(a.x1, c.x1);
        a.y1 = LV_MAX(a.y1, c.y1);
        a.x2 = LV_MIN(a.x2, c.x2);
        a.y2 = LV_MIN(a.y2, c.y2);
    }
    return a.x2 - a.x1 + 1 >= w * 7 / 8 && a.y2 - a.y1 + 1 >= h * 7 / 8;
}

/// Whether any style gives the object another look while it has the focus.
bool shows_focus(const lv_obj_t * o)
{
    static const uint8_t kProps[] = {LV_STYLE_OUTLINE_WIDTH, LV_STYLE_BORDER_WIDTH, LV_STYLE_BORDER_COLOR,
                                     LV_STYLE_BG_COLOR, LV_STYLE_BG_OPA};
    for (uint32_t state : {LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED}) {
        for (uint32_t part : {LV_PART_MAIN, LV_PART_KNOB, LV_PART_ITEMS}) {
            for (uint8_t prop : kProps) {
                if (lv_obj_has_style_prop(o, part | state, prop)) return true;
            }
        }
    }
    return false;
}

/// An outline round the object that a container would cut goes inside it.
void keep_ring_whole(lv_obj_t * o)
{
    const int32_t w = lv_obj_get_style_outline_width(o, LV_PART_MAIN);
    const int32_t out = w + lv_obj_get_style_outline_pad(o, LV_PART_MAIN);
    if (w <= 0 || out <= 0) return;
    lv_area_t a, c;
    lv_obj_get_coords(o, &a);
    lv_area_increase(&a, out, out);
    for (const lv_obj_t * p = lv_obj_get_parent(o); p; p = lv_obj_get_parent(p)) {
        lv_obj_get_coords(p, &c);
        const bool cut = a.x1 < c.x1 || a.x2 > c.x2 || a.y1 < c.y1 || a.y2 > c.y2;
        if (cut && !lv_obj_has_flag(p, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) {
            if (!lv_obj_check_type(o, &lv_slider_class)) nav_focus_ring(o, lv_obj_get_style_outline_color(o, LV_PART_MAIN));
            return;
        }
    }
}

void watch_cb(lv_timer_t *)
{
    lv_group_t * g = nav_group();
    if (!g || lv_group_get_obj_count(g) == 0) return;

    lv_obj_t * f = lv_group_get_focused(g);
    if (!f || !can_have_focus(f)) {
        lv_group_focus_obj(neighbour(g, f));
        f = lv_group_get_focused(g);
        if (!f || !can_have_focus(f)) return;
    }

    lv_obj_add_state(f, LV_STATE_FOCUS_KEY);
    if (transportbar_owns(f)) return;
    if (!shows_focus(f)) nav_focus_ring(f);

    /* At rest and still out of view: not while an animated scroll brings it,
     * nor where a finger scrolled to. The next turn of the encoder does. */
    if (finger_moves()) s_scrolled = f;
    lv_area_t now;
    lv_obj_get_coords(f, &now);
    const bool rests = now.x1 == s_wasX && now.y1 == s_wasY;
    s_wasX = now.x1;
    s_wasY = now.y1;
    if (!rests) return;
    if (in_view(f)) keep_ring_whole(f);
    else if (f != s_scrolled) lv_obj_scroll_to_view_recursive(f, LV_ANIM_OFF);
}

} // namespace

void nav_watch_start()
{
    if (s_watch) return;
    s_watch = lv_timer_create(watch_cb, kWatchMs, nullptr);
}

namespace {

/// What nav_group_open_for() keeps filled; the root's DELETE and the group's
/// end both come to the timer, which frees it.
struct Filled {
    lv_group_t * group;
    lv_obj_t *   root;
};

bool text_to_scroll(lv_obj_t * o)
{
    return lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && !lv_obj_is_editable(o) &&
           (lv_obj_get_scroll_bottom(o) > 0 || lv_obj_get_scroll_top(o) > 0);
}

/// Everything under @p o for the encoder, in the order it was made; true when
/// there was something.
bool collect(lv_obj_t * o, bool top, std::vector<lv_obj_t *> & out)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    if (!top && nav_acts(o)) {
        out.push_back(o);
        return true;
    }
    bool any = false;
    const uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n; i++) any |= collect(lv_obj_get_child(o, i), false, out);
    if (!any && text_to_scroll(o)) {
        out.push_back(o);
        any = true;
    }
    return any;
}

void fill(const Filled & f)
{
    std::vector<lv_obj_t *> want;
    collect(f.root, true, want);
    size_t own = 0;
    bool same = true;
    const uint32_t n = lv_group_get_obj_count(f.group);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t * o = lv_group_get_obj_by_index(f.group, i);
        if (transportbar_owns(o)) continue;
        same = same && own < want.size() && want[own] == o;
        own++;
    }
    if (same && own == want.size()) return;

    lv_obj_t * focused = lv_group_get_focused(f.group);
    const bool editing = lv_group_get_editing(f.group);
    lv_group_remove_all_objs(f.group);   // the top bar's keys come back by themselves
    lv_group_set_editing(f.group, false);
    bool still = false;
    for (lv_obj_t * o : want) {
        if (nav_acts(o)) lv_group_add_obj(f.group, o);
        else nav_add_scroll_area(f.group, o);
        still |= o == focused;
    }
    if (!still) return;
    lv_group_focus_obj(focused);
    lv_group_set_editing(f.group, editing);
}

void fill_cb(lv_timer_t * t)
{
    auto * f = static_cast<Filled *>(lv_timer_get_user_data(t));
    if (f->root && lv_group_is_alive(f->group)) {
        fill(*f);
        return;
    }
    if (f->root) lv_obj_remove_event_cb_with_user_data(f->root, nullptr, f);
    lv_timer_delete(t);
    delete f;
}

} // namespace

lv_group_t * nav_group_open_for(lv_obj_t * root)
{
    auto * f = new Filled{nav_group_open(), root};
    lv_obj_add_event_cb(root, [](lv_event_t * e) {
        static_cast<Filled *>(lv_event_get_user_data(e))->root = nullptr;
    }, LV_EVENT_DELETE, f);
    lv_timer_create(fill_cb, kWatchMs, f);
    lv_obj_update_layout(root);
    fill(*f);
    return f->group;
}

bool nav_reached(lv_obj_t * obj)
{
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_point_t p = {(a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2};
    lv_obj_t * on = lv_indev_search_obj(lv_layer_top(), &p);
    if (!on) on = lv_indev_search_obj(lv_screen_active(), &p);
    const auto holds = [](lv_obj_t * box, lv_obj_t * in) {
        while (in && in != box) in = lv_obj_get_parent(in);
        return in != nullptr;
    };
    /* A slider takes a press on its knob only: when what is under its middle
     * is the box it is in, nothing covers it. */
    return on && (holds(obj, on) || (lv_obj_has_flag(obj, LV_OBJ_FLAG_ADV_HITTEST) && holds(on, obj)));
}

/// A line of 2 px just inside the object grown by @p pad. Drawn, not a
/// border: that would push the object's content aside.
static void draw_frame(lv_event_t * e, lv_color_t color, int32_t pad)
{
    lv_obj_t * obj = lv_event_get_current_target_obj(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_area_increase(&a, pad, pad);
    lv_draw_border_dsc_t line;
    lv_draw_border_dsc_init(&line);
    line.color = color;
    line.width = CP_S(2);
    line.radius = LV_MAX(lv_obj_get_style_radius(obj, LV_PART_MAIN) + pad, 0);
    lv_draw_border(lv_event_get_layer(e), &line, &a);
}

/// The ring's two lines. The outer one is the outline, drawn again: a widget's
/// own parts and a border drawn last cover it where it lies inside.
static void ring_lines(lv_event_t * e)
{
    lv_obj_t * obj = lv_event_get_current_target_obj(e);
    if (!lv_obj_has_state(obj, LV_STATE_FOCUS_KEY)) return;
    const int32_t pad = lv_obj_get_style_outline_pad(obj, LV_PART_MAIN);
    draw_frame(e, lv_obj_get_style_outline_color(obj, LV_PART_MAIN), pad + CP_S(2));
    draw_frame(e, lv_color_hex(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)))), pad);
}

/// Under what is in the object, so that a focus in there keeps its ring.
static void picked_frame(lv_event_t * e)
{
    if (!lv_obj_has_state(lv_event_get_current_target_obj(e), LV_STATE_FOCUS_KEY)) draw_frame(e, kNavPicked, 0);
}

void nav_set_picked(lv_obj_t * obj, bool picked)
{
    /* Said on every repaint of a timer: nothing is done unless it changed. */
    bool was = false;
    for (uint32_t i = lv_obj_get_event_count(obj); i > 0 && !was; i--) {
        was = lv_event_dsc_get_cb(lv_obj_get_event_dsc(obj, i - 1)) == picked_frame;
    }
    if (was == picked) return;
    if (picked) lv_obj_add_event_cb(obj, picked_frame, LV_EVENT_DRAW_MAIN_END, nullptr);
    else lv_obj_remove_event_cb(obj, picked_frame);
    lv_obj_invalidate(obj);
}

void nav_focus_ring(lv_obj_t * obj, lv_color_t color, lv_color_t inner, int32_t pad)
{
    const bool slider = lv_obj_check_type(obj, &lv_slider_class);
    if (slider) pad = 4;   // a line inside a track is lost, and an inner one would cross the knob
    /* Turned too: the theme has an outline of its own for that state, which
     * would take over. */
    for (uint32_t state : {uint32_t{LV_STATE_FOCUS_KEY}, uint32_t{LV_STATE_FOCUS_KEY} | uint32_t{LV_STATE_EDITED}}) {
        lv_obj_set_style_outline_color(obj, color, state);
        lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, state);
        lv_obj_set_style_outline_width(obj, CP_S(2), state);
        lv_obj_set_style_outline_pad(obj, CP_S(pad), state);
    }
    lv_obj_remove_event_cb(obj, ring_lines);
    if (!slider) lv_obj_add_event_cb(obj, ring_lines, LV_EVENT_DRAW_POST,
                        reinterpret_cast<void *>(static_cast<uintptr_t>(lv_color_to_u32(inner) & 0xFFFFFF)));
}

} // namespace crosspad_gui

#endif // USE_LVGL
