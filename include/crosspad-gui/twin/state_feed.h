// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file state_feed.h
 * @brief What this CrossPad's screens show that no input decides, sent to the
 *        computer that follows it.
 *
 * The CrossPad's side of crosspad-core's `crosspad/live/`: a timer on the LVGL
 * task reads the engines and the bars, twin_mirror_pump() sends what changed,
 * between the inputs. Its memory (2 kB, PSRAM on the board) is there only
 * while a computer follows. A platform that starts it answers `caps=state` to
 * TWIN_HELLO.
 */

#include "crosspad/live/LiveState.hpp"

#include <cstddef>
#include <cstdint>

namespace crosspad_gui::state_feed {

/// What only the platform knows. Asked on the LVGL task.
struct Source {
    const char* cardRoot = "";                          ///< the card's mount point: taken off paths
    void (*kitLoad)(bool& loading, int& percent) = nullptr;
    void (*device)(crosspad::live::Device&) = nullptr;
};

/// LVGL task, once the services are there.
void start(const Source& source);

/// The computer missed a frame: everything again. Any task.
void again();

/// The computer has not got the edits of the current kit: they are written for it (live::writeDraft()).
/// Any task.
void draft();

/// The task that owns the port: sends the next frame that is due.
void pump(void (*send)(const uint8_t* frame, size_t len));

} // namespace crosspad_gui::state_feed
