// SPDX-License-Identifier: GPL-3.0-or-later
// The picture of a waveform for a UI scale above 1: each column from its low
// to its high, neighbours joined, and only the span asked for in the colour
// asked for.
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/wave_shape.h"
#include "lvgl_headless.h"

#include <algorithm>
#include <vector>

namespace {

constexpr int32_t kW = 40, kH = 32;

struct Canvas {
    lv_obj_t*      obj;
    lv_draw_buf_t* buf;

    Canvas() {
        lvgl_headless_init();
        buf = lv_draw_buf_create(kW, kH, LV_COLOR_FORMAT_RGB888, LV_STRIDE_AUTO);
        obj = lv_canvas_create(lv_screen_active());
        lv_canvas_set_draw_buf(obj, buf);
    }
    ~Canvas() {
        lv_obj_delete(obj);
        lv_draw_buf_destroy(buf);
    }
    template <typename F> void draw(F&& f) {
        lv_canvas_fill_bg(obj, lv_color_black(), LV_OPA_COVER);
        lv_layer_t layer;
        lv_canvas_init_layer(obj, &layer);
        f(&layer);
        lv_canvas_finish_layer(obj, &layer);
    }
    bool red(int32_t x, int32_t y) const { return lv_canvas_get_px(obj, x, y).red > 64; }
    bool blue(int32_t x, int32_t y) const { return lv_canvas_get_px(obj, x, y).blue > 64; }
    /// The lit rows of a column, first and last; {-1, -1} when dark.
    std::pair<int32_t, int32_t> rows(int32_t x) const {
        int32_t a = -1, b = -1;
        for (int32_t y = 0; y < kH; ++y) {
            if (!red(x, y) && !blue(x, y)) continue;
            if (a < 0) a = y;
            b = y;
        }
        return {a, b};
    }
};

const lv_area_t kBox = {0, 0, kW - 1, kH - 1};

} // namespace

TEST_CASE("WaveShape draws each column from its low to its high", "[wave_shape]") {
    Canvas c;
    crosspad_gui::WaveShape shape;
    std::vector<int16_t> lo(kW, -16384), hi(kW, 16384);
    for (int i = kW / 2; i < kW; ++i) lo[i] = hi[i] = 0;
    c.draw([&](lv_layer_t* l) {
        shape.set(kBox, lo, hi);
        shape.draw(l, 0, 9, lv_color_hex(0xFF0000));
        shape.draw(l, 10, kW - 1, lv_color_hex(0x0000FF));
    });
    CHECK(c.rows(3) == std::pair<int32_t, int32_t>{8, 23});
    CHECK(c.red(9, 16));
    CHECK_FALSE(c.blue(9, 16));
    CHECK(c.blue(10, 16));
    CHECK_FALSE(c.red(10, 16));
    const auto flat = c.rows(kW - 2);      // silence is still a line
    CHECK(flat.first >= 15);
    CHECK(flat.second <= 16);
    CHECK(flat.first >= 0);

    /* New columns under the same box, mirrored. */
    c.draw([&](lv_layer_t* l) {
        shape.set(kBox, lo, hi, true);
        shape.draw(l, 0, kW - 1, lv_color_hex(0xFF0000));
    });
    CHECK(c.rows(kW - 4) == std::pair<int32_t, int32_t>{8, 23});
    CHECK(c.rows(2).first >= 15);
}

TEST_CASE("WaveShape joins neighbours and stretches the columns it has", "[wave_shape]") {
    Canvas c;
    crosspad_gui::WaveShape shape;
    /* Two values far apart, twenty screen columns each: one unbroken line. */
    c.draw([&](lv_layer_t* l) {
        shape.set(kBox, {-20000, 20000}, {-20000, 20000});
        shape.draw(l, -100, 1000, lv_color_hex(0xFF0000));
    });
    for (int32_t x = 1; x < kW; ++x) {
        const auto a = c.rows(x - 1), b = c.rows(x);
        INFO("column " << x);
        REQUIRE(b.first >= 0);
        CHECK(b.first <= a.second + 1);
        CHECK(a.first <= b.second + 1);
    }
    /* More columns than the box: a peak in any of them shows. */
    std::vector<int16_t> lo(kW * 10, 0), hi(kW * 10, 0);
    hi[155] = 32767;
    c.draw([&](lv_layer_t* l) {
        shape.set(kBox, lo, hi);
        shape.draw(l, 0, kW - 1, lv_color_hex(0xFF0000));
    });
    CHECK(c.rows(15).first == 0);

    c.draw([&](lv_layer_t* l) {            // nothing to draw, nothing drawn
        shape.set(kBox, {}, {});
        shape.draw(l, 0, kW - 1, lv_color_hex(0xFF0000));
    });
    CHECK(c.rows(15).first == -1);
}
