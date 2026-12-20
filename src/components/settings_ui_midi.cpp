// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings: the MIDI category.

#ifdef USE_LVGL

#include "settings_ui_internal.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad/settings/CrosspadSettings.hpp"
#include "crosspad/midi/MidiClock.hpp"
#include "crosspad/stm32/reg_map.h"

using namespace crosspad;

namespace crosspad_gui {

using namespace settings_detail;

// ---- MIDI ----

// STM note-offset presets (semitones). int8_t field <- dropdown index.
static const int8_t kNoteOffsetVals[] = { -24, -12, -7, -5, 0, 5, 7, 12, 24 };
static uint8_t s_noteOffsetIdx = 4;  // default index -> 0 semitones

static void stm_midi_chan_cb(lv_event_t*) {
    auto* s = get_settings(); if (!s) return;
    crosspad_gui::getGuiPlatform().writeStmConfig8(REG_CTL_MIDI_CHAN, s->stm.midiChannel);
}
static void stm_midi_out_type_cb(lv_event_t*) {
    auto* s = get_settings(); if (!s) return;
    crosspad_gui::getGuiPlatform().writeStmConfig8(REG_CTL_MIDI_OUT_TYPE, s->stm.midiOutType);
}
static void stm_note_offset_cb(lv_event_t*) {
    auto* s = get_settings(); if (!s) return;
    if (s_noteOffsetIdx >= (sizeof(kNoteOffsetVals)/sizeof(kNoteOffsetVals[0]))) s_noteOffsetIdx = 4;
    s->stm.noteOffset = kNoteOffsetVals[s_noteOffsetIdx];
    crosspad_gui::getGuiPlatform().writeStmConfig8(REG_CTL_NOTE_OFFSET, (uint8_t)s->stm.noteOffset);
}

// The "MIDI -> CrossPad" switch on this page, while the page is up.
static lv_obj_t* s_midi2espSw = nullptr;

static void midi2esp_sw_deleted_cb(lv_event_t*) { s_midi2espSw = nullptr; }

// The clock reads both bytes itself (platform, within ~20 ms). MIDI In only
// hears TRS MIDI IN when the STM hands that stream to the ESP, so choosing it
// turns that route on (the routing is pushed to the STM on its next sync), and
// the route's own switch below shows it: it stays on when another source is
// picked, and that switch turns it off.
static void clock_source_cb(lv_event_t*) {
    auto* s = get_settings(); if (!s) return;
    if (s->midiClockSource != (uint8_t)MidiClock::Mode::MidiIn || s->stmRouting.Midi2ESP) return;
    s->stmRouting.Midi2ESP = true;
    if (s_midi2espSw) lv_obj_add_state(s_midi2espSw, LV_STATE_CHECKED);
}

void settings_detail::cat_build_midi(lv_obj_t * parent, lv_group_t * group) {
    auto* s = get_settings();
    if (!s) return;

    settings_section_header(parent, "MIDI Clock");

    // Auto: the USB host's clock when it sends one, else the device's own.
    // Internal: always the device's own (master). USB / MIDI In / BLE: that input only.
    settings_row_dropdown(parent, group, "Clock Source", MidiClock::kModeLabels,
                          &s->midiClockSource, clock_source_cb);

    // How long the followed clock may stay silent before the device runs its own;
    // Never waits for it instead.
    settings_row_dropdown(parent, group, "Clock Fallback", MidiClock::kFallbackLabels,
                          &s->midiClockFallback);

    settings_section_header(parent, "Keypad Routing");

    settings_row_switch(parent, group, "Send to BLE",
                        &s->keypad.send2BLE);

    settings_row_switch(parent, group, "Send to USB",
                        &s->keypad.send2USB);

    settings_row_switch(parent, group, "Send CC",
                        &s->keypad.sendCC);

    settings_section_header(parent, "STM32 Routing");

    settings_row_switch(parent, group, "MIDI -> Thru",
                        &s->stmRouting.Midi2MidiThru);

    settings_row_switch(parent, group, "MIDI -> USB",
                        &s->stmRouting.Midi2USB);

    // TRS MIDI IN to the ESP: notes and the clock (Clock Source MIDI In turns it on).
    lv_obj_t* m2e = settings_row_switch(parent, group, "MIDI -> CrossPad",
                                        &s->stmRouting.Midi2ESP);
    s_midi2espSw = lv_obj_get_child(m2e, 1);
    lv_obj_add_event_cb(s_midi2espSw, midi2esp_sw_deleted_cb, LV_EVENT_DELETE, nullptr);

    settings_row_switch(parent, group, "USB -> MIDI",
                        &s->stmRouting.USB2Midi);

    settings_row_switch(parent, group, "ESP -> MIDI",
                        &s->stmRouting.ESP2Midi);

    // Which ring of the TRS OUT jack carries the data (STM 1.14).
    settings_row_dropdown(parent, group, "MIDI Out Type",
                          "Type A\nType B",
                          &s->stm.midiOutType, stm_midi_out_type_cb);

    settings_section_header(parent, "ESP32 Routing");

    // The one ESP forwarding path that reaches a listener (MidiInputHandler).
    settings_row_switch(parent, group, "MIDI -> BLE",
                        &s->esp32Routing.Midi2BLE);

    settings_section_header(parent, "STM Pads (MIDI)");
    // MIDI channel 0..15 (display 1..16 is fine to leave as 0..15 raw)
    settings_row_slider(parent, group, "STM MIDI Channel", 0, 15,
                        &s->stm.midiChannel, stm_midi_chan_cb);
    // Note offset preset dropdown -> kNoteOffsetVals
    {
        // sync proxy index from the stored value
        s_noteOffsetIdx = 4;
        for (uint8_t i = 0; i < sizeof(kNoteOffsetVals)/sizeof(kNoteOffsetVals[0]); ++i)
            if (kNoteOffsetVals[i] == s->stm.noteOffset) { s_noteOffsetIdx = i; break; }
        settings_row_dropdown(parent, group, "Note Offset",
                              "-24\n-12\n-7\n-5\n0\n+5\n+7\n+12\n+24",
                              &s_noteOffsetIdx, stm_note_offset_cb);
    }
}

} // namespace crosspad_gui

#endif // USE_LVGL
