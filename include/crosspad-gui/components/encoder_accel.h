// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef USE_LVGL
#include "lvgl.h"
#include <cstdint>

namespace crosspad_gui {

/// On a control that steps the encoder its own way -- a FINE or a FAST of its
/// own: while it is edited, a fast turn is never multiplied on top of that.
constexpr lv_obj_flag_t kOwnEncoderSteps = LV_OBJ_FLAG_USER_3;

/// How far a fast turn goes: the detent rate, averaged over about 200 ms of
/// read windows, picks x1, x2, x4 or x8. A reversal and the first detent after
/// a pause are one unit, so correcting an overshoot is exact.
class EncoderSpeedUp {
public:
    /// One read window: @p detents turned (signed) by @p nowMs. The multiplier
    /// for this window's detents; 1 for a window without any.
    int multiplier(uint32_t nowMs, int detents);
    void reset();

    static constexpr int32_t  kRate2  = 7;     ///< detents per second for x2
    static constexpr int32_t  kRate4  = 18;    ///< ... x4
    static constexpr int32_t  kRate8  = 36;    ///< ... x8, the cap: 16 detents a turn
    static constexpr uint32_t kTauMs  = 200;
    static constexpr uint32_t kIdleMs = 500;

private:
    int32_t  rateX16_ = 0;      ///< detents per second, x16
    int      mult_ = 1;
    int      dir_ = 0;
    uint32_t lastMs_ = 0;
    uint32_t lastMoveMs_ = 0;
};

/// The detents of one read of the navigation encoder as it should report
/// them: multiplied where CrosspadSettings::encoderAccel allows (while a value
/// is edited, or everywhere) and the focused control does not step its own
/// way. Fed every read, moving or not.
int encoder_accel_steps(lv_indev_t * indev, uint32_t nowMs, int detents);

/// Forget the rate: the next detent is one unit.
void encoder_accel_reset();

} // namespace crosspad_gui

#endif // USE_LVGL
