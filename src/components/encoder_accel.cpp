// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/encoder_accel.h"
#include "crosspad/settings/CrosspadSettings.hpp"

namespace crosspad_gui {

namespace {

/// A stalled read (a card read, a big redraw) is not a long quiet, and two
/// reads in one tick do not divide by zero.
constexpr uint32_t kMaxWindowMs = 500;

int32_t tierRate(int mult) {
    return mult >= 8 ? EncoderSpeedUp::kRate8 : mult >= 4 ? EncoderSpeedUp::kRate4
                                              : mult >= 2 ? EncoderSpeedUp::kRate2 : 0;
}

EncoderSpeedUp s_speedUp;

} // namespace

int EncoderSpeedUp::multiplier(uint32_t nowMs, int detents) {
    uint32_t dt = nowMs - lastMs_;
    if (dt < 1) dt = 1;
    if (dt > kMaxWindowMs) dt = kMaxWindowMs;
    lastMs_ = nowMs;

    const int mag = detents < 0 ? -detents : detents;
    const int dir = detents < 0 ? -1 : 1;
    if (mag && (dir != dir_ || nowMs - lastMoveMs_ >= kIdleMs)) {
        dir_ = dir;
        lastMoveMs_ = nowMs;
        rateX16_ = 0;
        mult_ = 1;
        return 1;
    }

    const int32_t inst = (int32_t)((uint32_t)mag * 1000u * 16u / dt);
    rateX16_ += (inst - rateX16_) * (int32_t)dt / (int32_t)(dt + kTauMs);
    if (!mag) return 1;
    lastMoveMs_ = nowMs;

    const int32_t rate = rateX16_ / 16;
    int target = rate >= kRate8 ? 8 : rate >= kRate4 ? 4 : rate >= kRate2 ? 2 : 1;
    /* Down only once the rate is well under the tier: a hand at a boundary
     * would otherwise flicker between two step sizes mid-move. */
    if (target < mult_ && rate * 4 >= tierRate(mult_) * 3) target = mult_;
    mult_ = target;
    return mult_;
}

void EncoderSpeedUp::reset() { *this = EncoderSpeedUp(); }

int encoder_accel_steps(lv_indev_t * indev, uint32_t nowMs, int detents) {
    const int mult = s_speedUp.multiplier(nowMs, detents);
    if (mult == 1) return detents;

    const crosspad::CrosspadSettings * cfg = crosspad::CrosspadSettings::getInstance();
    const crosspad::EncoderAccel mode = cfg ? cfg->encoderAccel : crosspad::EncoderAccel::Off;
    if (mode == crosspad::EncoderAccel::Off) return detents;

    lv_group_t * group = indev ? lv_indev_get_group(indev) : nullptr;
    const bool editing = group && lv_group_get_editing(group);
    if (editing) {
        lv_obj_t * focused = lv_group_get_focused(group);
        if (focused && lv_obj_has_flag(focused, kOwnEncoderSteps)) return detents;
        return detents * mult;
    }
    return mode == crosspad::EncoderAccel::Everywhere ? detents * mult : detents;
}

void encoder_accel_reset() { s_speedUp.reset(); }

} // namespace crosspad_gui

#endif // USE_LVGL
