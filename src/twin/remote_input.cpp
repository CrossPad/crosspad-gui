// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/twin/remote_input.h"

#include <atomic>

#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#else
#define EXT_RAM_BSS_ATTR
#include <mutex>
#endif

#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/twin/twin_mirror.h"

namespace live = crosspad::live;
using crosspad::control::PadInput;
using live::Input;
using live::InputKind;
using live::InputRefusal;
using live::PointerPhase;

namespace crosspad_gui::remote_input {
namespace {

constexpr uint32_t kIdleMs = 200;      // nobody follows: how soon one that comes is noticed
constexpr uint32_t kReadMs = 10;       // as often as a touched panel is read
constexpr uint32_t kActivityMs = 1000; // from one nudge of the screen's idle timer to the next
constexpr uint32_t kTellMs = 500;      // from one refusal told to the next
constexpr uint32_t kWaitsMs = 1000;    // ... and unasked, while the CrossPad waits for a hand

/* The port's task writes, the LVGL task reads: pointer, encoder and power, in
 * their order. 64 are more than a hand makes while a slow screen is built;
 * moves and turns that wait join up. */
constexpr unsigned kCap = 64;
EXT_RAM_BSS_ATTR Input s_ring[kCap];
unsigned s_head = 0, s_tail = 0;
std::atomic<bool> s_lost{false};
#ifdef ESP_PLATFORM
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
struct Locked {
    Locked() { portENTER_CRITICAL(&s_mux); }
    ~Locked() { portEXIT_CRITICAL(&s_mux); }
};
#else
std::mutex s_mux;
struct Locked { std::lock_guard<std::mutex> g{s_mux}; };
#endif

Source s_source;
std::atomic<uint32_t> s_heardAt{0};                      // lv_tick of the last frame
std::atomic<uint16_t> s_pads{0};                         // the computer's, held
std::atomic<uint8_t>  s_gate{(uint8_t)InputRefusal::None}; // refusal() as the LVGL task last saw it
std::atomic<uint8_t>  s_tell{0};
std::atomic<bool>     s_touched{false};                  // something was done: the screen stays lit

/* The LVGL task's. */
lv_indev_t *s_pointer = nullptr, *s_encoder = nullptr;
lv_indev_read_cb_t s_pointerInner = nullptr, s_encoderInner = nullptr;
bool    s_down = false, s_lifting = false, s_pushed = false;
int32_t s_x = 0, s_y = 0, s_turn = 0;

bool pop(Input& out)
{
    Locked lock;
    if (s_tail == s_head) return false;
    out = s_ring[s_tail];
    s_tail = (s_tail + 1) % kCap;
    return true;
}

void push(const Input& in)
{
    Locked lock;
    if (s_head != s_tail) {
        Input& last = s_ring[(s_head + kCap - 1) % kCap];
        if (in.kind == InputKind::Pointer && last.kind == in.kind && in.a == (uint8_t)PointerPhase::Move && last.a == in.a) {
            last = in;
            return;
        }
        const int turn = (int)last.a + in.a - 64;
        if (in.kind == InputKind::Turn && last.kind == in.kind && turn >= 1 && turn <= 127) {
            last.a = (uint8_t)turn;
            return;
        }
    }
    const unsigned next = (s_head + 1) % kCap;
    if (next == s_tail) { s_lost = true; return; }   // maybe the end of a press: all is let go
    s_ring[s_head] = in;
    s_head = next;
}

void clear()
{
    Locked lock;
    s_tail = s_head;
}

void pointer_read(lv_indev_t* indev, lv_indev_data_t* data)
{
    if (s_pointerInner) s_pointerInner(indev, data);
    if (s_lifting) {
        s_lifting = false;
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = s_x;
        data->point.y = s_y;
        return;
    }
    if (!s_down) return;
    if (data->state == LV_INDEV_STATE_PRESSED) {
        /* A hand on the panel. The computer's contact ends first, where it was
         * and without a click; the finger's begins with the next read. */
        s_down = false;
        lv_indev_wait_release(indev);
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->point.x = s_x;
    data->point.y = s_y;
    if (s_down) data->state = LV_INDEV_STATE_PRESSED;
}

void encoder_read(lv_indev_t* indev, lv_indev_data_t* data)
{
    if (s_encoderInner) s_encoderInner(indev, data);
    data->enc_diff = (int16_t)(data->enc_diff + s_turn);
    s_turn = 0;
    if (s_pushed) data->state = LV_INDEV_STATE_PRESSED;
}

/// The computer's contact ends where it is; what that means is the read's.
void lift()
{
    s_down = false;
    s_lifting = true;
    lv_indev_read(s_pointer);
}

void release_pads()
{
    const uint16_t held = s_pads.exchange(0);
    for (uint8_t i = 0; s_source.pad && i < 16; ++i)
        if (held >> i & 1) s_source.pad(PadInput::Release, i, 0);
}

/// Everything the computer holds, without a click where it was.
void let_go()
{
    clear();
    release_pads();
    s_turn = 0;
    if (s_down) {
        lv_indev_wait_release(s_pointer);
        lift();
    }
    if (s_pushed) {
        s_pushed = false;
        lv_indev_wait_release(s_encoder);
        lv_indev_read(s_encoder);
    }
}

void apply(const Input& in)
{
    switch (in.kind) {
        case InputKind::Pointer: {
            if (!s_pointer) return;
            const auto phase = (PointerPhase)in.a;
            // A move or a lift of a contact that a hand, a question or a silence has ended.
            if (phase != PointerPhase::Down && !s_down) return;
            if (phase == PointerPhase::Down && s_down) lift();
            lv_display_t* disp = lv_indev_get_display(s_pointer);
            s_x = LV_MIN((int32_t)in.b, lv_display_get_horizontal_resolution(disp) - 1);
            s_y = LV_MIN((int32_t)in.c, lv_display_get_vertical_resolution(disp) - 1);
            if (phase == PointerPhase::Up) return lift();
            s_down = true;
            lv_indev_read(s_pointer);
            break;
        }
        case InputKind::Turn:
            if (!s_encoder) return;
            s_turn += in.a - 64;
            lv_indev_read(s_encoder);
            break;
        case InputKind::Push:
            if (!s_encoder) return;
            s_pushed = in.a != 0;
            lv_indev_read(s_encoder);
            break;
        case InputKind::Power:
            if (s_source.power) s_source.power(in.a != 0);
            break;
        default:
            break;
    }
}

void tick(lv_timer_t* timer)
{
    static bool following = false;
    static uint32_t nudgedAt = 0;
    if (twin_mirror_active() != following) {
        following = !following;
        lv_timer_set_period(timer, following ? kReadMs : kIdleMs);
    }
    InputRefusal gate = refusal();
    s_gate.store((uint8_t)gate);
    static uint32_t waitsAt = 0;
    if (gate != InputRefusal::OnDevice) waitsAt = 0;
    else if (following && (!waitsAt || lv_tick_elaps(waitsAt) >= kWaitsMs)) {
        waitsAt = lv_tick_get() | 1;
        s_tell.store((uint8_t)gate);     // the computer does not show the question: it says that there is one
    }
    const bool silent = lv_tick_elaps(s_heardAt.load()) >= live::kInputLapseMs;
    const bool held = s_down || s_pushed || s_pads.load();
    if (!following || gate != InputRefusal::None || (held && silent) || s_lost.exchange(false)) {
        let_go();
        return;
    }
    Input in;
    const bool waited = pop(in);
    if (waited) {
        do {
            apply(in);
            // What it did may have raised a question: the rest is not for it.
            gate = refusal();
            if (gate != InputRefusal::None) {
                s_gate.store((uint8_t)gate);
                let_go();
                return;
            }
        } while (pop(in));
    } else if (s_down) {
        lv_indev_read(s_pointer);    // held still: a long press is counted by reads
    }
    const uint32_t now = lv_tick_get();
    if (s_touched.load() && now - nudgedAt >= kActivityMs) {
        s_touched.store(false);
        nudgedAt = now;
        getGuiPlatform().onUserInteraction(InteractionEvent::Pressed);
    }
}

} // namespace

InputRefusal refusal()
{
    const auto* settings = crosspad::CrosspadSettings::getInstance();
    if (settings && !settings->computerControl) return InputRefusal::SwitchedOff;
    if ((s_source.onDeviceOnly && s_source.onDeviceOnly()) || twin_mirror_text_entry_open()) return InputRefusal::OnDevice;
    return InputRefusal::None;
}

void attach(lv_indev_t* indev)
{
    if (!indev) return;
    const bool encoder = lv_indev_get_type(indev) == LV_INDEV_TYPE_ENCODER;
    (encoder ? s_encoder : s_pointer) = indev;
    (encoder ? s_encoderInner : s_pointerInner) = lv_indev_get_read_cb(indev);
    lv_indev_set_read_cb(indev, encoder ? encoder_read : pointer_read);
}

void start(const Source& source)
{
    static lv_timer_t* timer = nullptr;
    s_source = source;
    if (!timer) timer = lv_timer_create(tick, kIdleMs, nullptr);
}

void receive(const uint8_t* frame, size_t len)
{
    Input in;
    if (!twin_mirror_active() || !live::parseInput(frame, len, in) || in.kind == InputKind::Refused) return;
    s_heardAt.store(lv_tick_get());
    if (in.kind == InputKind::Alive) return;
    uint8_t gate = s_gate.load();
    if (s_source.onDeviceOnly && s_source.onDeviceOnly()) gate = (uint8_t)InputRefusal::OnDevice;
    if (gate != (uint8_t)InputRefusal::None) {
        s_tell.store(gate);
        return;
    }
    s_touched.store(true);
    if (in.kind == InputKind::Pad) {
        const uint16_t bit = (uint16_t)(1u << in.a);
        if (!in.b && !(s_pads.fetch_and((uint16_t)~bit) & bit)) return;   // let go already
        if (s_source.pad) s_source.pad(in.b ? PadInput::Press : PadInput::Release, in.a, (uint8_t)in.b);
        // After the press: a release_pads() between the two finds it on its next turn.
        if (in.b) s_pads.fetch_or(bit);
    } else if (in.kind == InputKind::Pressure) {
        if ((s_pads.load() >> in.a & 1) && s_source.pad) s_source.pad(PadInput::Pressure, in.a, (uint8_t)in.b);
    } else {
        push(in);
    }
}

void pump(void (*send)(const uint8_t* frame, size_t len))
{
    static uint32_t toldAt = 0;
    if (!send || !s_tell.load()) return;
    const uint32_t now = lv_tick_get();
    if (toldAt && now - toldAt < kTellMs) return;
    toldAt = now ? now : 1;
    uint8_t f[live::kInputFrame];
    live::inputFrame(f, {InputKind::Refused, s_tell.exchange(0)});
    send(f, sizeof f);
}

} // namespace crosspad_gui::remote_input
