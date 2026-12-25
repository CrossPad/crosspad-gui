// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/twin/twin_mirror.h"
#include "crosspad-gui/twin/app_feed.h"
#include "crosspad-gui/twin/state_feed.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <time.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#else
#include <mutex>
#endif

#include "crosspad/platform/IClock.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/status/CrosspadStatus.hpp"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/platform/IGuiPlatform.h"

namespace {

enum Kind : uint8_t { TOUCH = 0, ENCODER = 1, PAD = 2, POWER = 3, HOST = 4, CLOCK = 5, LOST = 6, STATUS = 8, APP = 9 };

/* An indev is read from the boot splash on, before the platform is there:
 * nobody follows yet. */
int64_t now_us()
{
    crosspad::IClock *c = crosspad::getPlatformServices().clock;
    return c ? c->getTimeUs() : 0;
}

/* The ring's lock: held for a few moves, from any task. */
#ifdef ESP_PLATFORM
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
struct Locked {
    Locked() { portENTER_CRITICAL(&s_mux); }
    ~Locked() { portEXIT_CRITICAL(&s_mux); }
};
void *big_calloc(size_t n) { return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
#else
std::mutex s_mux;
struct Locked {
    std::lock_guard<std::mutex> g{s_mux};
};
void *big_calloc(size_t n) { return calloc(1, n); }
#endif

void put7(uint8_t *p, uint64_t v, int n) { for (int i = n - 1; i >= 0; --i) { p[i] = v & 0x7F; v >>= 7; } }

/* The status frame's payload (twin_mirror.h, kind 8); 16 bytes. */
void status_payload(uint8_t *p)
{
    const crosspad::CrosspadStatus &status = crosspad_gui::platformStatus();
    const int b = status.batteryPct;
    p[0] = (uint8_t)(b < 0 ? 127 : (b > 126 ? 126 : b));
    p[1] = (uint8_t)((status.stm32.chargingStatus ? 1 : 0) | (status.stm32.sdDetected ? 2 : 0) |
                     (status.hostAlive(crosspad::getClock().getTimeUs()) ? 4 : 0) | (status.fwUpdateAvailable ? 8 : 0) |
                     (status.bluetoothActive ? 16 : 0) | (status.bluetoothConnected ? 32 : 0) |
                     (status.wifiConnected ? 64 : 0));
    p[2] = status.hostCpuPct > 127 ? 127 : status.hostCpuPct;
    put7(p + 3, status.hostRamUsedMb, 3);
    put7(p + 6, status.hostRamTotalMb, 3);
    p[9] = status.hostDawsInstalled & 0x7F;
    p[10] = status.hostDawsRunning & 0x7F;
    put7(p + 11, (uint64_t)time(nullptr), 5);
}

struct Event {
    uint32_t tick;
    uint8_t  kind;
    uint8_t  a;      // state / pad / hold
    int16_t  b;      // x / enc diff / velocity
    int16_t  c;      // y
};

/* Inputs arrive a few per second, a drag at the panel's ~100 Hz; the MIDI
 * task drains every millisecond. 256 is seconds of slack. */
constexpr unsigned kCap = 256;
/* The host's messages and an app's feed ride beside the ring: such an event's
 * length is in its b, its bytes in `bytes`, in the same order (a DAW's LCD row
 * is ~60 bytes, SysEx at most 256; a feed is cut into kPart pieces). */
constexpr unsigned kBytesCap = 8192;
constexpr unsigned kMsgMax = 300;
constexpr unsigned kPart = 240;

/* The ring, the host bytes and the pump's frames: one PSRAM block (tasks only,
 * no ISR, no DMA), taken when a twin attaches and handed back by the pump once
 * its keepalive has lapsed, so a board no twin talks to holds none of it. */
struct Buffers {
    Event   ring[kCap];
    uint8_t bytes[kBytesCap];
    uint8_t frame[16 + kMsgMax + kMsgMax / 7 + 2];
    uint8_t msg[kMsgMax];
};
/* Set and cleared under the lock; the pump reads it without the lock, because
 * only the pump frees it. */
std::atomic<Buffers *> s_buf{nullptr};
unsigned s_head = 0, s_tail = 0;
bool     s_lost = false;
unsigned s_bHead = 0, s_bTail = 0;

/* Keepalive: the host repeats TWIN 1 every couple of seconds. */
constexpr int64_t kAliveUs = 6 * 1000 * 1000;
std::atomic<int64_t> s_aliveUntil{0};
/* Twins that attached so far: a new one is told everything again. */
std::atomic<uint32_t> s_session{0};
/* The last pump could send: a computer is there. */
std::atomic<bool> s_hostUp{false};
std::atomic<bool> s_askView{false};

/* A clock frame this often while active: the twin's time moves in these steps. */
constexpr int64_t kClockUs = 20 * 1000;

constexpr unsigned kMaxIndev = 4;
/* hidden: the contact began on a text prompt (decided at the press, kept to
 * the end of its scroll, as the touch trace does). */
struct Tap { lv_indev_t *indev; lv_indev_read_cb_t inner; lv_indev_state_t state; bool hidden; };
Tap s_taps[kMaxIndev];
unsigned s_nTaps = 0;

/* Under the lock. */
bool room(unsigned events, unsigned bytes)
{
    const unsigned used = (s_head + kCap - s_tail) % kCap, usedB = (s_bHead + kBytesCap - s_bTail) % kBytesCap;
    return used + events < kCap && usedB + bytes < kBytesCap;
}
void put(Buffers *buf, const Event &e, const uint8_t *bytes)
{
    buf->ring[s_head] = e;
    s_head = (s_head + 1) % kCap;
    for (int i = 0; bytes && i < e.b; ++i) { buf->bytes[s_bHead] = bytes[i]; s_bHead = (s_bHead + 1) % kBytesCap; }
}

/* Stamped and queued under one lock, and the pump's clock is read under it
 * after draining: every event still to come carries a tick >= the last clock. */
void push(uint8_t kind, uint8_t a, int16_t b, int16_t c, const uint8_t *bytes = nullptr)
{
    if (!twin_mirror_active()) return;
    Locked lock;
    Buffers *buf = s_buf.load(std::memory_order_relaxed);
    if (!buf) return;
    if (room(1, bytes ? (unsigned)b : 0)) put(buf, Event{lv_tick_get(), kind, a, b, c}, bytes);
    else s_lost = true;
}

/* An input on a text prompt goes out as a LOST, never as itself: the twin
 * resyncs from TWIN_STATE, which holds structure and no text. */
void push_hidden()
{
    if (!twin_mirror_active()) return;
    Locked lock;
    s_lost = true;
}

void read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    Tap *t = nullptr;
    for (unsigned i = 0; i < s_nTaps; ++i) if (s_taps[i].indev == indev) t = &s_taps[i];
    if (!t) return;
    if (t->inner) t->inner(indev, data);
    if (!twin_mirror_active()) { t->state = data->state; return; }

    /* One frame per read that can matter, so the twin reads at the same ticks:
     * every read while held (long press, drag, the encoder's hold), and after
     * a touch release every read while a scroll is still being thrown (the
     * momentum decays per read, not per millisecond). An idle, released read
     * changes nothing in LVGL and is not sent. */
    const bool held = data->state == LV_INDEV_STATE_PRESSED;
    if (lv_indev_get_type(indev) == LV_INDEV_TYPE_ENCODER) {
        if (data->enc_diff != 0 || data->state != t->state || held) {
            int d = data->enc_diff;
            d = d < -63 ? -63 : (d > 63 ? 63 : d);
            if (twin_mirror_text_entry_open()) push_hidden();
            else push(ENCODER, data->state == LV_INDEV_STATE_PRESSED, (int16_t)(d + 64), 0);
        }
    } else {
        if (held && t->state != LV_INDEV_STATE_PRESSED) t->hidden = twin_mirror_text_entry_open();
        if (data->state != t->state || held || lv_indev_get_scroll_obj(indev) != nullptr) {
            if (t->hidden) push_hidden();
            else push(TOUCH, data->state == LV_INDEV_STATE_PRESSED, (int16_t)data->point.x, (int16_t)data->point.y);
        }
    }
    t->state = data->state;
}

/* F0 7D 1F 09 <kind> <tick>; returns its length. */
size_t head(uint8_t *f, uint8_t kind, uint32_t tick)
{
    f[0] = 0xF0; f[1] = 0x7D; f[2] = 0x1F; f[3] = 0x09; f[4] = kind;
    put7(f + 5, tick & 0x0FFFFFFF, 4);
    return 9;
}

/* 8-bit bytes in 7-bit groups: a byte of high bits, then up to 7 low ones. */
size_t pack(uint8_t *f, const uint8_t *msg, int len)
{
    size_t n = 0;
    for (int i = 0; i < len; i += 7) {
        uint8_t hi = 0;
        const int m = len - i < 7 ? len - i : 7;
        for (int k = 0; k < m; ++k) hi |= (uint8_t)((msg[i + k] >> 7) << k);
        f[n++] = hi;
        for (int k = 0; k < m; ++k) f[n++] = msg[i + k] & 0x7F;
    }
    return n;
}

/* The pump, once no twin keeps the mirror alive: the block goes back. A twin
 * that attaches meanwhile keeps it (the check is repeated under the lock). */
void release_buffers()
{
    Buffers *gone = nullptr;
    {
        Locked lock;
        if (twin_mirror_active()) return;
        gone = s_buf.load(std::memory_order_relaxed);
        s_buf.store(nullptr, std::memory_order_relaxed);
        s_head = s_tail = s_bHead = s_bTail = 0;
        s_lost = false;
    }
    free(gone);
}

} // namespace

/* The gui has no "is a prompt open" call, so this looks for the prompt's
 * keyboard among the overlay layer's children and grandchildren. */
bool twin_mirror_text_entry_open(void)
{
    lv_obj_t *layer = crosspad_gui::getOverlayParent();
    if (!layer) return false;
    for (uint32_t i = 0, n = lv_obj_get_child_count(layer); i < n; ++i) {
        lv_obj_t *c = lv_obj_get_child(layer, (int32_t)i);
        if (lv_obj_check_type(c, &lv_keyboard_class)) return true;
        for (uint32_t j = 0, m = lv_obj_get_child_count(c); j < m; ++j)
            if (lv_obj_check_type(lv_obj_get_child(c, (int32_t)j), &lv_keyboard_class)) return true;
    }
    return false;
}

void twin_mirror_attach(lv_indev_t *indev)
{
    if (!indev || s_nTaps >= kMaxIndev) return;
    s_taps[s_nTaps++] = Tap{indev, lv_indev_get_read_cb(indev), LV_INDEV_STATE_RELEASED};
    lv_indev_set_read_cb(indev, read_cb);
}

void twin_mirror_pad(uint8_t pad, uint8_t velocity) { push(PAD, pad, velocity, 0); }
void twin_mirror_power(bool hold)                   { push(POWER, hold ? 1 : 0, 0, 0); }

void twin_mirror_host(const uint8_t *msg, size_t len)
{
    if (msg && len && len <= kMsgMax) push(HOST, 0, (int16_t)len, 0, msg);
}

void twin_mirror_enable(bool on)
{
    if (!on) { s_aliveUntil.store(0); return; }
    /* The block is allocated outside the lock and installed under it, with the
     * keepalive, so the pump can never free it between the two. */
    Buffers *fresh = nullptr;
    for (;;) {
        bool have;
        {
            Locked lock;
            if (!s_buf.load(std::memory_order_relaxed) && fresh) {
                s_buf.store(fresh, std::memory_order_relaxed);
                fresh = nullptr;
            }
            have = s_buf.load(std::memory_order_relaxed) != nullptr;
            if (have) {
                if (!twin_mirror_active()) s_session.fetch_add(1);
                s_aliveUntil.store(now_us() + kAliveUs);
            }
        }
        if (have) break;
        fresh = (Buffers *)big_calloc(sizeof(Buffers));
        if (!fresh) return;   // no memory: the twin's next keepalive tries again
    }
    free(fresh);
}

bool twin_mirror_active(void) { return now_us() < s_aliveUntil.load(std::memory_order_relaxed); }

void twin_mirror_pump(void (*send)(const uint8_t *frame, size_t len))
{
    static int64_t s_clockAt = 0;
    s_hostUp.store(send != nullptr, std::memory_order_relaxed);
    if (send && s_askView.load(std::memory_order_relaxed) && s_askView.exchange(false)) {
        static const uint8_t kAsk[] = {0xF0, 0x7D, 0x1F, 0x0B, 0x01, 0xF7};
        send(kAsk, sizeof kAsk);
    }
    if (!twin_mirror_active()) {
        if (s_buf.load(std::memory_order_relaxed)) release_buffers();
        return;
    }
    Buffers *buf = s_buf.load(std::memory_order_relaxed);
    if (!send || !buf) return;
    uint8_t *const f = buf->frame;
    uint8_t *const msg = buf->msg;
    for (;;) {
        Event e;
        bool have = false, lost = false;
        uint32_t clock = 0;
        {
            Locked lock;
            if (s_tail != s_head) {
                e = buf->ring[s_tail]; s_tail = (s_tail + 1) % kCap; have = true;
                if (e.kind == HOST || e.kind == APP)
                    for (int i = 0; i < e.b; ++i) { msg[i] = buf->bytes[s_bTail]; s_bTail = (s_bTail + 1) % kBytesCap; }
            }
            else { lost = s_lost; s_lost = false; clock = lv_tick_get(); }
        }

        if (have) {
            size_t n = head(f, e.kind, e.tick);
            switch (e.kind) {
            case TOUCH: {
                const unsigned x = e.b < 0 ? 0 : (unsigned)e.b, y = e.c < 0 ? 0 : (unsigned)e.c;
                f[n++] = e.a; f[n++] = (x >> 7) & 0x7F; f[n++] = x & 0x7F; f[n++] = (y >> 7) & 0x7F; f[n++] = y & 0x7F;
                break;
            }
            case ENCODER: f[n++] = e.a; f[n++] = (uint8_t)e.b & 0x7F; break;
            case PAD:     f[n++] = e.a & 0x7F; f[n++] = (uint8_t)e.b & 0x7F; break;
            case POWER:   f[n++] = e.a; break;
            case APP:     f[n++] = e.a; n += pack(f + n, msg, e.b); break;
            case HOST:    n += pack(f + n, msg, e.b); break;
            }
            f[n++] = 0xF7;
            send(f, n);
            /* A long feed leaves in pieces, one a turn: the pads are read on
             * this task too. */
            if (e.kind == APP) return;
            continue;
        }
        const int64_t now = now_us();
        if (lost) {
            f[head(f, LOST, clock)] = 0xF7;
            send(f, 10);
        }
        /* The status goes out when anything in it but the seconds moved (the
         * clock shows minutes), and once more whenever a twin attaches. */
        static uint8_t s_sent[16];
        static uint32_t s_sentSession = 0;
        if (now - s_clockAt >= kClockUs) {
            uint8_t p[16];
            status_payload(p);
            const uint32_t session = s_session.load(std::memory_order_relaxed);
            static time_t s_sentMinute = 0;
            const time_t minute = time(nullptr) / 60;
            if (session != s_sentSession || memcmp(p, s_sent, 11) != 0 || minute != s_sentMinute) {
                s_sentSession = session;
                s_sentMinute = minute;
                memcpy(s_sent, p, sizeof s_sent);
                memcpy(f + head(f, STATUS, clock), p, 16); f[25] = 0xF7;
                send(f, 26);
            }
        }
        if (lost || now - s_clockAt >= kClockUs) {
            f[head(f, CLOCK, clock)] = 0xF7;
            send(f, 10);
            s_clockAt = now;
        }
        crosspad_gui::state_feed::pump(send);
        return;
    }
}

/* ── an app's feed (app_feed.h) ───────────────────────────────────────── */

namespace crosspad_gui::app_feed {

bool wanted() { return twin_mirror_active() && s_hostUp.load(std::memory_order_relaxed); }
uint32_t session() { return s_session.load(std::memory_order_relaxed); }

bool send(const char *app, const void *data, size_t len)
{
    if (!wanted()) return false;
    /* In pieces of kPart, each with the number still to come: the app's name
     * and its NUL first, then the bytes. Queued one by one, so that the lock is
     * never held for long; only this thread queues feeds. */
    const size_t name = strlen(app) + 1, total = name + len, parts = (total + kPart - 1) / kPart;
    if (name > 32) return false;
    {
        Locked lock;
        if (!room((unsigned)parts + 32, (unsigned)total + kMsgMax)) return false;
    }
    const uint32_t tick = lv_tick_get();
    uint8_t piece[kPart];
    for (size_t i = 0, at = 0; i < parts; ++i, at += kPart) {
        const size_t n = total - at < kPart ? total - at : kPart;
        const size_t fromName = at < name ? name - at : 0;
        memcpy(piece, app, fromName);
        memcpy(piece + fromName, static_cast<const uint8_t *>(data) + (at + fromName - name), n - fromName);
        Locked lock;
        Buffers *buf = s_buf.load(std::memory_order_relaxed);
        if (!buf || !room(1, (unsigned)n)) return false;   // the reader drops a feed with a piece missing
        put(buf, Event{tick, APP, (uint8_t)(parts - 1 - i), (int16_t)n, 0}, piece);
    }
    return true;
}

bool hostPresent() { return s_hostUp.load(std::memory_order_relaxed); }
void showOnComputer() { s_askView.store(true); }

#ifndef ESP_PLATFORM
static bool s_following = false;
static Receiver s_receiver = nullptr;
void setFollowing(bool on) { s_following = on; }
bool following() { return s_following; }
void setReceiver(Receiver r) { s_receiver = r; }
bool deliver(const uint8_t *data, size_t len, uint32_t tick)
{
    if (!s_receiver) return false;
    s_receiver(data, len, tick);
    return true;
}
#endif

} // namespace crosspad_gui::app_feed
