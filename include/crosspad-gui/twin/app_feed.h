// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/**
 * @file app_feed.h
 * @brief An app's own state, sent to the computer that shows this CrossPad.
 *
 * A computer following a CrossPad replays its inputs (twin_mirror.h). For an
 * app whose screen comes from more than its inputs -- judged against the audio
 * clock, read from the card, or simply already open when the computer came --
 * that is not enough. Such an app sends what it shows, whenever that changes,
 * and the same app on the computer draws it with the same code:
 *
 *   on the CrossPad     if (app_feed::wanted() && (changed || app_feed::session() != told))
 *                           app_feed::send("Reps", bytes, n);
 *   on the computer     app_feed::setReceiver(apply);  // null when the app closes
 *
 * The bytes are the app's own format. The LVGL thread calls everything here.
 */

#include <cstddef>
#include <cstdint>

namespace crosspad_gui::app_feed {

/* ── on the CrossPad ── */

/// A computer follows this CrossPad now.
bool wanted();
/// Moves on with every computer that starts to follow: it knows nothing yet.
uint32_t session();
/// Hands @p len bytes to the app named @p app (its AppRegistry name, up to 31
/// characters) on the computer, whole or not at all: false when no computer
/// follows or the queue is full. Up to about 7 kB.
bool send(const char* app, const void* data, size_t len);

/// A computer is connected (it may not run the desktop CrossPad).
bool hostPresent();
/// Asks it to show this CrossPad: a running desktop CrossPad opens the view.
void showOnComputer();

/* ── on the computer ── */

/// This process shows another CrossPad: take no decision, save nothing. A
/// CrossPad never does: what an app does only then is not built for it.
#ifdef ESP_PLATFORM
constexpr bool following() { return false; }
#else
bool following();
#endif
/// @p tick is when the state was sent, in this side's lv_tick_get().
using Receiver = void (*)(const uint8_t* data, size_t len, uint32_t tick);
/// The app in front, while it is open.
#ifdef ESP_PLATFORM
inline void setReceiver(Receiver) {}
#else
void setReceiver(Receiver r);

/* the platform's: */
void setFollowing(bool on);
/// False when no app has a receiver.
bool deliver(const uint8_t* data, size_t len, uint32_t tick);
#endif

} // namespace crosspad_gui::app_feed
