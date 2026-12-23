// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file remote_input.h
 * @brief The computer that shows this CrossPad plays and operates it.
 *
 * The CrossPad's side of crosspad-core's `live/InputWire.hpp`. A pointer and
 * the encoder enter the CrossPad's own input devices, under the mirror, so
 * they reach LVGL and go back to the computer as a hand's do; pads and the
 * power button go where the platform takes its own. A hand wins: while the
 * panel is touched the computer's pointer is dropped; both encoders add up.
 *
 * One gate, refusal(): nothing is taken while a question is up that only a
 * hand may answer or a text is being typed, nor with "Control from computer"
 * off. What was held then is let go without a click, and so is everything
 * once the computer falls silent.
 *
 * Works only while the computer keeps the mirror alive (twin_mirror.h).
 */

#include "lvgl.h"

#include "crosspad/control/PadInput.hpp"
#include "crosspad/live/InputWire.hpp"

#include <cstddef>
#include <cstdint>

namespace crosspad_gui::remote_input {

/// What only the platform knows.
struct Source {
    bool (*onDeviceOnly)() = nullptr;   ///< a question for a hand alone is up. Any task.
    void (*pad)(crosspad::control::PadInput kind, uint8_t pad, uint8_t value) = nullptr;   ///< Any task; does not wait.
    void (*power)(bool hold) = nullptr; ///< LVGL task.
};

/// LVGL task. Before twin_mirror_attach() of the same device: the mirror has to see these inputs.
void attach(lv_indev_t* indev);
/// LVGL task, once the services are there.
void start(const Source& source);

/// A frame from the computer, on the task that owns the port.
void receive(const uint8_t* frame, size_t len);
/// The same task: tells the computer what was refused.
void pump(void (*send)(const uint8_t* frame, size_t len));

/// Why an input would not be taken now. LVGL task.
crosspad::live::InputRefusal refusal();

} // namespace crosspad_gui::remote_input
