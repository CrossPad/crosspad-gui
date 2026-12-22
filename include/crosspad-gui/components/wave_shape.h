// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file wave_shape.h
 * @brief A waveform's lows and highs drawn as one picture, for a UI scale above 1.
 *
 * At scale 1 a wave is some 300 one-pixel fills. A large window has four times
 * the columns, and as many draw tasks took a third of a frame each. WaveShape
 * keeps the filled columns as a mask of the box's size, made again only when
 * the columns or the size change, and draws spans of it in any colour.
 *
 * ```cpp
 * static crosspad_gui::WaveShape s_shape;          // one per picture
 * // in the object's LV_EVENT_DRAW_MAIN:
 * s_shape.set(box, overview.lo16, overview.hi16);
 * s_shape.draw(layer, box.x1, box.x2, dim);
 * s_shape.draw(layer, selX1, selX2, lit);
 * ```
 *
 * On the board (scale 1, always) it is empty and holds no RAM.
 */

#ifdef USE_LVGL
#include "lvgl.h"
#include <cstdint>
#include <vector>

namespace crosspad_gui {

#if defined(ESP_PLATFORM)

class WaveShape {
public:
    void set(const lv_area_t&, const std::vector<int16_t>&, const std::vector<int16_t>&, bool = false) {}
    void draw(lv_layer_t*, int32_t, int32_t, lv_color_t) const {}
};

#else

class WaveShape {
public:
    /// The columns' lowest and highest samples, stretched over @p box (screen
    /// coordinates), full scale its height. Neighbours that do not meet are
    /// joined, and a flat line keeps a thickness that shows. @p mirrored: the
    /// first column at the right.
    void set(const lv_area_t& box, const std::vector<int16_t>& lo, const std::vector<int16_t>& hi,
             bool mirrored = false);

    /// The part of it between two screen columns (both drawn), in @p color.
    void draw(lv_layer_t* layer, int32_t x1, int32_t x2, lv_color_t color) const;

private:
    void render();

    std::vector<int16_t> lo_, hi_;
    bool                 mirrored_ = false;
    float                thin_ = 0;
    lv_area_t            box_{};
    int32_t              w_ = 0, h_ = 0;
    std::vector<uint8_t> mask_;      ///< A8, w_ x h_
    lv_draw_buf_t        picture_{};
};

#endif

} // namespace crosspad_gui

#endif // USE_LVGL
