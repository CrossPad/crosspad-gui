// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "list_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "../fw/fw_text.h"

/* The home as a list: the firmwares used last, then all of them by name. Its
 * corner is the launcher's menu; no pad does anything here. */

namespace crosspad_gui::launcher {

namespace {

constexpr uint32_t kFlashMs = 700;

/// The first letter a quick turn came to, large over the list. There is no
/// font of that size: it is the largest one's letter, enlarged once.
struct BigLetter {
    static constexpr int32_t kH = 44;

    lv_obj_t* box = nullptr;
    lv_obj_t* img = nullptr;
    lv_draw_buf_t* picture = nullptr;
    char shown = 0;
    uint32_t since = 0;

    void create(lv_obj_t* root, int32_t w, int32_t h) {
        box = lv_obj_create(root);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, CP_S(96), CP_S(96));
        lv_obj_set_pos(box, CP_S(w - 116), CP_S(h - 148));
        lv_obj_set_style_radius(box, CP_S(16), 0);
        lv_obj_set_style_bg_color(box, CROSSPAD_THEME_PRIMARY, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_remove_flag(box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
        img = lv_image_create(box);
        lv_obj_set_style_image_recolor(img, kKeyDark, 0);
        lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
        lv_obj_center(img);
    }

    void show(char c) {
        since = lv_tick_get();
        if (c != shown) draw(c);
        lv_obj_set_hidden(box, false);
    }

    void draw(char c) {
        clear();
        lv_font_glyph_dsc_t g = {};
        if (!lv_font_get_glyph_dsc(&lv_font_montserrat_24, &g, static_cast<uint32_t>(c), 0) || !g.box_w || !g.box_h) return;
        const int32_t w = CP_S(kH) * g.box_w / g.box_h, h = CP_S(kH);
        lv_draw_buf_t* small = lv_draw_buf_create(g.box_w, g.box_h, LV_COLOR_FORMAT_A8, LV_STRIDE_AUTO);
        if (!small) return;
        const void* drawn = lv_font_get_glyph_bitmap(&g, small);
        lv_font_glyph_release_draw_data(&g);
        if (drawn) picture = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_A8, LV_STRIDE_AUTO);
        if (picture) {
            enlarge(*small, *picture, w, h);
            shown = c;
            lv_image_set_src(img, picture);
        }
        lv_draw_buf_destroy(small);
    }

    /// Between the pixels, and then the edge made narrow again: as sharp as a font's.
    static void enlarge(const lv_draw_buf_t& from, lv_draw_buf_t& to, int32_t w, int32_t h) {
        const int32_t fw = from.header.w, fh = from.header.h;
        const auto at = [&](int32_t x, int32_t y) -> int32_t {
            return x < 0 || y < 0 || x >= fw || y >= fh ? 0 : from.data[y * from.header.stride + x];
        };
        for (int32_t y = 0; y < h; ++y) {
            const int32_t sy = (2 * y + 1) * fh * 128 / h - 128, y0 = sy >> 8, dy = sy & 0xFF;
            for (int32_t x = 0; x < w; ++x) {
                const int32_t sx = (2 * x + 1) * fw * 128 / w - 128, x0 = sx >> 8, dx = sx & 0xFF;
                const int32_t top = at(x0, y0) * (256 - dx) + at(x0 + 1, y0) * dx;
                const int32_t low = at(x0, y0 + 1) * (256 - dx) + at(x0 + 1, y0 + 1) * dx;
                const int32_t v = (top * (256 - dy) + low * dy) >> 16;
                to.data[y * to.header.stride + x] = static_cast<uint8_t>(std::clamp<int32_t>((v - 128) * h / fh + 128, 0, 255));
            }
        }
    }

    void tick(uint32_t now) {
        if (!lv_obj_has_flag(box, LV_OBJ_FLAG_HIDDEN) && now - since >= kFlashMs) lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
    }

    void clear() {
        if (!picture) return;
        lv_image_set_src(img, nullptr);
        lv_draw_buf_destroy(picture);
        picture = nullptr;
        shown = 0;
    }
};

uint32_t hash_of(const char* text, uint32_t h) {
    for (; *text; ++text) h = (h ^ static_cast<uint8_t>(*text)) * 16777619u;
    return h;
}

struct ListHome final : ListSource {
    Frame frame;
    RowList list;
    LauncherList order;
    BigLetter big;

    bool none() const { return order.rows() == 0; }   // one row then: where to get some

    size_t rows() const override { return none() ? 1 : order.rows(); }

    void look(size_t row, RowLook& out) const override {
        const int i = order.fwAt(row);
        if (i < 0) {
            fw_text::copy(out.text, "Get more apps", sizeof out.text);
            fw_text::copy(out.sub, "No firmware yet", sizeof out.sub);
            return;
        }
        const LauncherFw& fw = model().fw[i];
        shown_name(fw, out.text, sizeof out.text);
        const bool bad = failed(fw);
        const char* state = bad ? "did not start" : fw.ready ? "" : "on card";
        const char* parts[] = {order.sameName(model().fw, row) ? fw.id : "", fw.version, state};
        size_t at = 0;
        for (const char* part : parts) {
            if (!part[0] || at >= sizeof out.sub) continue;
            const int n = snprintf(out.sub + at, sizeof out.sub - at, "%s%s", at ? "  -  " : "", part);
            at += n > 0 ? static_cast<size_t>(n) : 0;
        }
        if (bad) out.subColor = kError;
        if (fw.newVersion[0]) {
            out.rightIs = RowLook::Right::Badge;
            fw_text::copy(out.right, fw.newVersion, sizeof out.right);
        }
        out.icon = &fw;
    }

    const char* heading(size_t row) const override {
        if (!order.parts()) return nullptr;
        return row == order.firstByName() ? "All A-Z" : row == 0 ? "Recent" : nullptr;
    }

    uint32_t key(size_t row) const override {
        const int i = order.fwAt(row);
        const bool recent = order.parts() && row < order.recent();
        return i < 0 ? 0 : hash_of(model().fw[i].id, recent ? 2166136261u : 2166136299u);
    }

    void pressed(size_t row) override {
        const int i = order.fwAt(row);
        if (i < 0) act({LauncherAct::Store});
        else act({LauncherAct::Start, static_cast<int16_t>(i)});
    }

    bool held(size_t row, lv_event_t* e) override {
        const int i = order.fwAt(row);
        if (i < 0 || !hold_ok(e)) return false;
        act({LauncherAct::Options, static_cast<int16_t>(i)});
        return true;
    }

    void corner() override {
        if (rules().listOnce()) leave_list_once();
        else launcher_menu_open();
    }

    bool click_counts() override { return click_ok(); }
    void chose() override { list_refresh(); }
    bool letters() const override { return order.parts(); }
    int jump(int row, int dir) const override { return order.jump(model().fw, row, dir); }
    void jumped(size_t row) override {
        if (const char c = order.letterAt(model().fw, row)) big.show(c);
    }
};
ListHome* s;

bool fits(const char* text, int32_t w) {
    lv_point_t size;
    lv_text_get_size(&size, text, &lv_font_montserrat_14, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x <= CP_S(w);
}

} // namespace

void list_build(lv_obj_t* root, int32_t w, int32_t h) {
    s = new ListHome{};
    lv_obj_set_style_bg_color(root, kListBg, 0);
    s->order.set(model(), rules().lastUsed());
    s->frame.create(root, w, h);
    const bool once = rules().listOnce();
    s->frame.set_head(once ? LV_SYMBOL_LEFT : LV_SYMBOL_BARS, once ? "Pads" : "Menu");
    s->list.create(root, home_group(), s->frame.head, Frame::kTop, w, s->frame.body());
    // The countdown lies over the list's last lines.
    lv_obj_move_foreground(s->frame.barBack);
    lv_obj_move_foreground(s->frame.bar);
    s->big.create(root, w, h);
    s->list.show(*s, 0);
}

void list_update() {
    if (!s) return;
    s->order.set(model(), rules().lastUsed());
    // Until a person has moved it, at the first: the countdown's.
    s->list.update(!touched() || rules().counting());
}

void list_choose(int fw) {
    if (!s) return;
    for (size_t row = 0; row < s->order.rows(); ++row)
        if (s->order.fwAt(row) == fw) return s->list.choose(static_cast<int>(row));
}

void list_refresh() {
    if (!s) return;
    const uint32_t left = rules().secondsLeft(lv_tick_get());
    char text[96], right[24] = "";
    lv_color_t color = kSub;
    const int row = s->list.chosen();
    if (left) {
        char name[crosspad::kFwDisplayNameMax];
        shown_name(model().fw[rules().countdownFw()], name, sizeof name);
        snprintf(text, sizeof text, "%s starts in %u s", launcherShortName(name), static_cast<unsigned>(left));
        fw_text::copy(right, "Touch: stop", sizeof right);
        if (!fits(text, s->frame.w - 110)) snprintf(text, sizeof text, "Starts in %u s", static_cast<unsigned>(left));
        color = CROSSPAD_THEME_PRIMARY;
    } else if (row < 0) {
        fw_text::copy(text, rules().listOnce() ? "Press: back" : "Press: menu", sizeof text);
    } else if (s->none()) {
        fw_text::copy(text, "Press: open", sizeof text);
    } else {
        fw_text::copy(text, "Press: start    Hold: options", sizeof text);
        s->order.position(static_cast<size_t>(row), right, sizeof right);
    }
    s->frame.set_foot(text, color, right);
    s->frame.set_count(left, kLauncherCountdownMs / 1000);

    launcherUpdatesText(model(), text, sizeof text);
    const auto found = static_cast<unsigned>(launcherNewCount(model()));
    const int32_t room = s->frame.note_width();
    static constexpr char kReady[] = " ready: ";
    if (found == 1 && !fits(text, room))   // "Update ready: Studio 1.3.0" -> "Update: Studio 1.3.0"
        if (char* ready = strstr(text, kReady)) memmove(ready, ready + sizeof kReady - 3, strlen(ready + sizeof kReady - 3) + 1);
    if (found && !fits(text, room)) snprintf(text, sizeof text, "Updates ready: %u", found);
    s->frame.set_note(text, found ? kNew : kSub);
    s->frame.corner.update();
}

void list_tick() {
    if (s) s->big.tick(lv_tick_get());
}

bool list_icons_retry() { return s && s->list.icons_retry(); }

void list_destroy() {
    if (!s) return;
    s->list.destroy();
    s->big.clear();
    delete s;
    s = nullptr;
}

} // namespace crosspad_gui::launcher

#endif // USE_LVGL
