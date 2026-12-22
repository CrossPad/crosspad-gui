// SPDX-License-Identifier: GPL-3.0-or-later

#if defined(USE_LVGL) && !defined(ESP_PLATFORM)
#include "crosspad-gui/components/wave_shape.h"
#include "crosspad-gui/design/cp_scale.h"

#include <algorithm>
#include <cmath>

namespace crosspad_gui {

void WaveShape::set(const lv_area_t& box, const std::vector<int16_t>& lo,
                    const std::vector<int16_t>& hi, bool mirrored)
{
    box_ = box;
    const int32_t w = lv_area_get_width(&box), h = lv_area_get_height(&box);
    const float thin = std::max(1.0f, cp_ui_scale() * 0.45f);
    if (w == w_ && h == h_ && mirrored == mirrored_ && thin == thin_ && lo == lo_ && hi == hi_) return;
    w_ = w;
    h_ = h;
    mirrored_ = mirrored;
    thin_ = thin;
    lo_ = lo;
    hi_ = hi;
    render();
}

void WaveShape::render()
{
    mask_.clear();
    const size_t cols = std::min(lo_.size(), hi_.size());
    if (!cols || w_ <= 0 || h_ <= 0) return;
    const uint32_t stride = lv_draw_buf_width_to_stride(static_cast<uint32_t>(w_), LV_COLOR_FORMAT_A8);
    mask_.assign(static_cast<size_t>(stride) * static_cast<size_t>(h_), 0);

    const float mid = static_cast<float>(h_) * 0.5f, scale = mid / 32768.0f;
    float prevTop = 0, prevBottom = 0;
    for (int32_t i = 0; i < w_; ++i) {
        const size_t c0 = std::min(cols - 1, static_cast<size_t>(static_cast<uint64_t>(i) * cols / w_));
        const size_t c1 = std::max(c0 + 1, static_cast<size_t>(static_cast<uint64_t>(i + 1) * cols / w_));
        const float low  = *std::min_element(lo_.begin() + c0, lo_.begin() + c1);
        const float high = *std::max_element(hi_.begin() + c0, hi_.begin() + c1);
        float top = mid - high * scale, bottom = mid - low * scale;
        if (bottom - top < thin_) {
            const float centre = (top + bottom) * 0.5f;
            top = centre - thin_ * 0.5f;
            bottom = centre + thin_ * 0.5f;
        }
        const float ownTop = top, ownBottom = bottom;
        if (i) {
            top = std::min(top, prevBottom);
            bottom = std::max(bottom, prevTop);
        }
        prevTop = ownTop;
        prevBottom = ownBottom;
        top = std::max(top, 0.0f);
        bottom = std::min(bottom, static_cast<float>(h_));

        uint8_t* column = mask_.data() + (mirrored_ ? w_ - 1 - i : i);
        const int32_t last = std::min(h_ - 1, static_cast<int32_t>(std::ceil(bottom)) - 1);
        for (int32_t y = static_cast<int32_t>(top); y <= last; ++y) {
            const float cover = std::min(bottom, static_cast<float>(y + 1)) - std::max(top, static_cast<float>(y));
            if (cover > 0.0f) column[static_cast<size_t>(y) * stride] = static_cast<uint8_t>(cover * 255.0f + 0.5f);
        }
    }
    lv_draw_buf_init(&picture_, static_cast<uint32_t>(w_), static_cast<uint32_t>(h_), LV_COLOR_FORMAT_A8,
                     stride, mask_.data(), static_cast<uint32_t>(mask_.size()));
}

void WaveShape::draw(lv_layer_t* layer, int32_t x1, int32_t x2, lv_color_t color) const
{
    if (!layer || mask_.empty()) return;
    const lv_area_t whole = layer->_clip_area;
    lv_area_t part = whole;
    part.x1 = std::max(part.x1, std::max(x1, box_.x1));
    part.x2 = std::min(part.x2, std::min(x2, box_.x2));
    if (part.x1 > part.x2) return;

    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &picture_;
    d.recolor = color;
    layer->_clip_area = part;    // the task keeps the clip it is made under
    lv_draw_image(layer, &d, &box_);
    layer->_clip_area = whole;
}

} // namespace crosspad_gui
#endif // USE_LVGL && !ESP_PLATFORM
