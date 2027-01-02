# Changelog

Notable changes to crosspad-gui. The version is the triple in
`include/crosspad-gui/CrosspadGuiVersion.hpp` (bump rules there;
`library.json` carries the same number and `^` the core it requires, checked
by `scripts/check_manifest.py`). This file starts at 2.0.0; earlier releases
are described in their commits.

## 2.34.0 — 2027-01-02

- The drawer under the top bar has three tabs in its footer: SOUND (the levels there were), USB (the USB mode, what the
  computer hears, how loud) and REC (a take of the app, the microphones, a line or the computer onto the card, and the
  takes to hear, rename and delete). They need core's `ISoundPanel`; a platform without one shows SOUND alone.
- A swipe from the top edge opens the drawer in an app that hides the top row too; a red pill counts a take while the
  drawer is closed.

## 2.33.0 — 2027-01-02

- The launcher's shelf draws a kit's icon at 96x96 from a file of that size (`IFwViewService::requestLargeIcon()`,
  `kFwIconLargeSide`), where it stretched the 48x48 one. A platform without large icons changes nothing.
- The launcher's list names each firmware once, by name: the "Recent" part is gone.

## 2.32.0 — 2026-12-30

- A `LauncherRow` may have a firmware's icon, a heading over it and words of its own in the footer, for a list of
  apps to get.
- `launcher_home_choose()`: the encoder on a firmware, for the one just installed.
- `LauncherDownload::note`: what to know of a firmware before it starts, such as how to come back from it. The page
  turns a ring while there is no percent.

## 2.31.1 — 2026-12-30

- Firmware app: the Store / Updates tab bar has its height at every UI scale; above 1 it was cut to a strip.
  The pad curve editor's marker follows the scale too. Nothing changes on the board.

## 2.31.0 — 2026-12-30

- Requires crosspad-core 2.67: the file explorer asks for memory before it lists a folder, where it caught
  `std::bad_alloc`. Nothing in crosspad-gui catches any more, so a board can be built without C++ exceptions.

## 2.29.0 — 2026-12-30

- `IFwViewService::cardUnreadable()`: a card that is in the slot and answers but has no filesystem the platform mounts
  (exFAT, as cards over 32 GB are sold). The Firmware app's page then says "Card not readable: format it as FAT32"
  where it said "No SD card inserted". A platform that cannot tell keeps the default (false).

## 2.28.4 — 2026-12-30

- Firmware app, Updates: *Update all* asks before its install overwrites the other slot's firmware when that
  firmware is not on the SD card, as a single *Update* does. *Replace* queues every update, *Keep it* downloads the
  rest without installing, closing the question queues nothing.
- Closing *Update all*'s community warning (power button back, leaving the app) queues nothing too; only
  *Skip them* skips the community builds and goes on.

## 2.28.3 — 2026-12-30

- The container of an app is solid to LVGL again: it asked for clipped corners without having any, so the home screen
  was drawn under every area of every app. A picture on the board takes a quarter less time (an app's own drawing: 28 to
  21 ms, a fuller one 70 to 51 ms).

## 2.28.2 — 2026-12-29

- `create_segment_meter()` redraws the segments a tick changed as one area. A loud hit after silence changes more of a
  tall meter's segments than LVGL keeps areas for (`LV_INV_BUF_SIZE`, 32), and LVGL then redrew the whole screen.

## 2.28.1 — 2026-12-29

- Settings lists: `settings_row_dropdown()` sizes the button to its longest option, never under 90 px, and gives way
  to the row's label when both do not fit. Every list was 90 px wide: an option over about 8 letters ran under the
  arrow (`Mixer ROUTE`, `LINE1 (loop)`, `Neon Green`, `Server (advertise)`), and the open list grew to the right from
  the button's left edge, past the screen (Recording Source: 46 px). The open list is now as wide as its button.
  The widths Buffer and USB Mode set by hand are gone.

## 2.28.0 — 2026-12-28

- `IGuiPlatform::factoryResetErasesAll()` / `eraseAllAndRestart()`: a platform whose Factory Reset erases everything
  the device has saved and restarts it. The question then says what goes. Without them the reset is as before.

## 2.27.0 — 2026-12-25

- `launcher/launcher_home.h`: the home screen of the launcher firmware, as a list (what an unset or unknown setting
  means), a shelf or a map of the pads, with "did not start", the menu, Settings' "Home screen" row and a firmware's
  options over it. The launcher gives the firmwares (`LauncherModel`) and answers `LauncherHooks`; nothing in it reads
  flash, NVS or the network. Its rules (the 10 s countdown and what ends it, hit and hold, which firmware is on which
  pad) are `launcher/LauncherHome.hpp`, the list's order, letters and quick turns `launcher/LauncherList.hpp`, both
  without LVGL. The list has the same five rows of objects for 3 firmwares and for 120.
- `launcher/launcher_net.h`: the launcher's Wi-Fi page (the switch, the networks, scan again), a password's page with a
  keyboard for a finger and for the encoder, the connected network's page, and Updates. The launcher says what there is
  and is told what was chosen; the password is in no copy but its field's, which is wiped when the page closes.
- `launcher/launcher_download.h`: the page of a running download: how far it is, the check and the slot's writing (which
  nothing cancels), done, or why not with *Try again*.
- `components/pad_map.h`: the cells of the MODE map, for any screen that is a picture of the pads. The map looks as before.
- `cp_battery_symbol()`: the status bar's battery glyph for a charge.
- `fw_icons`: up to 13 icons held at once (8 before).

## 2.26.0 — 2026-12-23

- `twin/state_feed.h`: what the screens show that no input decides goes to the computer that follows this
  CrossPad (crosspad-core 2.65, `crosspad/live/`). A platform starts it with `state_feed::start()` and answers
  `caps=state` to `TWIN_HELLO`; without that nothing changes. Its 2 kB are there only while a computer follows.
  `state_feed::draft()` writes the open kit's edits where that computer finds them.
- `twin/remote_input.h`: that computer operates this CrossPad: its pointer, encoder, power button and pads arrive as
  the hand's do, in one order with them, and the mirror sends them back. A platform calls `attach()` before the
  mirror's, `start()`, `receive()` and `pump()`, and answers `caps=...,input`. Nothing is taken while a question for
  a hand alone or a text field is up (`onDeviceOnly`), or with Settings -> *Control from computer* off; what is held
  is let go of 0.5 s after the computer was last heard, without a click; a finger on the panel wins.
- `twin/place.h`: an app says where in it the CrossPad is, with one function for both directions, and a computer that
  comes late goes there. The kit selector, the file explorer, Settings and the top bar say theirs.
- `twin/app_feed.h`: `following()` is a constant on a CrossPad, so what only a computer's view does is not built for it.
- `OrchestratorConfig::in_launcher`: which registered apps the home screens and the MODE map offer, asked at every build.
- `TWIN_STATE` ends in `ring=`: whether the focused object shows its ring.
- `ui_toast_quiet()`: no toast and no kit loader bar for a while: a view that opens an app late has only old news.
- `mode_overlay_more_is_open()`; in a view the More page leaves the firmware kits to the CrossPad.
- `vu_levels()`, `transportbar_load()` and `statusbar_perf_shown()`: what those components show, read back.

## 2.25.0 — 2026-12-22

- **UI scale** (`design/cp_scale.h`): `cp_set_ui_scale()` / `cp_ui_scale()`, `CP_S()` for a length passed to
  LVGL, `cp_unscale()` for one read back, `cp_image_scale()` for a bitmap. 1 unless the platform sets it, and
  every one of them is the identity then: the board draws what it drew before. The PC simulator sets it from
  its window (`--hires`). On the board they are inline constants, with no code of their own.
- Every component's geometry goes through it.
- The transport bar, the boot splash and the home screens fill a panel wider than 320 px.
- `IGuiPlatform::getPowerSource()`: a platform with no battery shows "AC" in the battery, one on mains a bolt
  beside it. The default draws the battery from `CrosspadStatus` alone, as before.
- `HeapStats` counts in `size_t`, and the status bar's memory columns go on to "61M" and "18G": a computer's
  memory fits both. The board's figures read as before.
- No message over the boot splash: a toast raised under it and the kit loader's bar wait until it has gone
  (`boot_splash_covering()`); a kit loaded by then says nothing.
- `VoiceMeter::unlimited`: the voice count alone, without a ceiling.
- `design/cp_shapes.h`: anti-aliased triangles for glyphs which are 1 px boxes at scale 1. Above it the play
  triangle, the drawer's chevrons and the status bar's logo are drawn smooth.
- `powerButtonDown()`: the emulated power button is held, whichever key, mouse button or verb holds it.
- `components/wave_shape.h`: `WaveShape`, a waveform's lows and highs drawn as one picture instead of a fill per
  column, for a UI scale above 1. The scope view draws at the display's own pixels there too.
- `design/cp_style.h`: `cp_style_color()`, `cp_style_num()` and `cp_label_text()` set a style or a text only when
  it changes. LVGL redraws on every set; the transport bar was drawn again 8 times a second with nothing
  happening, on the board too.
- **`twin/`**: the CrossPad's side of being followed by a computer, moved here from platform-idf's `main/` so that the
  simulator can play it: `twin_mirror.h` (the inputs, sent as SysEx) and `twin_state.h` (the safety net; the whole
  `TWIN_STATE` line is `state_line()` now, one copy for both sides). The wire format is as it was.
- **`twin/app_feed.h`**: an app sends its own state to the same app on the computer that shows this CrossPad (frame
  kind 9), and can ask that computer to open the view (`F0 7D 1F 0B 01 F7`).
- The emulated power button's gestures go to the mirror, as the board's do.
- `components/nav_group.h`: the encoder's groups in one place. `nav_group_open()` / `nav_group_close()` instead of
  each window saving the group before it, so the order windows close in no longer matters; the header states
  what a screen owes the encoder.
- An app that opens no group gets one with everything a finger can use on it. It used to leave the encoder on the
  launcher under it.
- The focus is watched: on something hidden, disabled or scrolled away it moves or comes back into view.
- The theme's focus outline is white and opaque instead of blue at half opacity, and goes inside an object whose
  container would cut it. The Firmware app's tabs have it too.
- `nav_focus_ring()` draws two lines, light and dark, so that the focus reads on a dark, a bright and a coloured
  object alike; the top bar's keys are ink outside and white inside, and read on a key that is on, too. A slider's
  ring is white, 2 px.
- The switches of the settings rows follow the UI scale.
- One thing looks focused. `nav_set_picked()` / `kNavPicked` is the dim frame round what the keys act on while the
  encoder is on them; a window opened takes the focus mark off what is under it; the back row of Settings is no
  longer filled with the theme colour.
- The top bar's keys leave the encoder's walk while a window covers the bar (`transportbar_reached()`), and the power
  hold does nothing under one.
- `nav_add_scroll_area()`: text is scrolled by turning, and left at its end. A quick turn that goes over it no longer leaves
  the encoder dead on what comes after.
- Settings: back from a page, the focus is on the row it was opened from.
- File explorer: an empty folder is not walked into. DFU screen: a press or a power click asks to leave, where the
  encoder works. An app starting closes the drawer.
- `ui_tree_probe()`: `acts`, `hit` and `nav` for each widget; the display's own size instead of 320x240.
- `MainScreenConfig::encoder` and `FwAppHooks::homeGroup` are no longer read.

## 2.24.0 — 2026-12-20

### Added

- `LauncherConfig::heading` / `MainScreenConfig::list_heading`: the text of
  the home list's heading. Left at `nullptr` the heading is the loaded sample
  kit, as before. A firmware without the sample engine can load no kit, so
  its list said "No kit" for good; it passes its own name instead.

### Changed

- `markdown_render()` leaves out `<!-- ... -->` on a line, and a line that is
  only a comment. A page can carry marks for its build (the firmware's Help
  has `<!-- kit: ... -->`) and still read clean where it is shown unfiltered.

## 2.23.3 — 2026-12-20

### Changed

- Settings > Vibration: with no haptic driver online (`getVibration()
  .isAvailable()` false: no chip, a calibration that failed, the simulator)
  the page is one line, "Haptics: Not available". It offered nine rows that
  changed settings nothing read.

## 2.23.2 — 2026-12-20

### Changed

- `lv_label_update_text()` and `lv_label_update_text_fmt()`
  (`widgets/gui_helpers.h`): the periodic timers set a label's text only when
  it differs, so an unchanged label is no longer invalidated every tick.
- The status bar's icon row is built by one function per part.
- The text prompt and the WiFi bars compile without warnings.

## 2.23.1 — 2026-12-20

### Fixed

- New `components/text_keys.h`: `text_key_target()` and `text_key_type()`, where
  a hardware keyboard's keys go. A text prompt is the whole encoder group that
  holds its on-screen keyboard, so a key typed while the password eye has the
  focus lands in the field (and takes the focus back to the keys), and a
  platform asking whether a text field is open hears yes.
- Text prompt: a touch on the password eye no longer takes the encoder focus
  from the keys. Before, the tap left the focus on the eye: a USB keyboard
  typed nothing and its pad-block keys played the pads.

## 2.23.0 — 2026-12-20

Requires crosspad-core 2.59.0 (`MidiClock::Mode`).

### Added

- Settings -> MIDI: a "MIDI Clock" section, Clock Source (Auto, Internal, USB,
  MIDI In, BLE) and Clock Fallback (1 / 2 / 5 / 10 / 30 s, Never). Choosing
  MIDI In switches on the STM's Midi2ESP route, which is now a switch of its
  own under STM32 Routing ("MIDI -> CrossPad"), so it can be seen and turned
  off again.

## 2.22.0 — 2026-12-20

Requires crosspad-core 2.58.0.

### Added

- `transportbar_set_hidden()` / `transportbar_hidden()`: the whole top row (transport and
  status pages) off the screen, the app container growing into its 40 px, for an app that
  draws a transport of its own.

## 2.21.0 — 2026-12-19

- `IFwViewService::cardPresent()` (default `true`): Load App from SD says
  "No SD card inserted" above the slots' images while no card is in, and reads
  the card when one goes in. A platform overrides it where it can tell.

## 2.20.0 — 2026-12-13

Requires crosspad-core 2.55.0 (`transportTempoRequestable()`).

- The transport bar's BPM field takes an edit while the tempo follows another
  CrossPad's clock: the edit goes to that board, and its ticks bring the new
  tempo back. With any other host (a DAW) it still refuses with the toast.

## 2.19.0 — 2026-12-12

Requires crosspad-core 2.52.0 (`kLcdBrightnessMinPct` / `kLcdBrightnessMaxPct`).

- The two screen-brightness sliders (Settings -> Display, the quick-settings
  drawer) read their range from core's `kLcdBrightnessMinPct` /
  `kLcdBrightnessMaxPct` instead of the literals 5..100. The floor is 10 now:
  below it the panel cannot be read (measured, see core's 2.52.0 entry), and
  the loader and the settings import already clamp to the same constant.

## 2.18.0 — 2026-12-04

Requires crosspad-core 2.51.0 (`FwCategory`, `FwKitDetail::appVersions`,
`AppVersion::version`).

- Firmware views in the home map's look (2026-12-08): its palette and
  shapes shared through `fw_views_common.h` (`kFwBg`/`kFwCell`/`kFwText`/
  `kFwDim`/`kFwWarn`, `fw_button()`, `fw_panel()`, `fw_section_label()`,
  `fw_tag()`, `fw_stripe()`); flat tabs; Store shelves as one segmented key
  and a Community switch, 2 wide tiles a row (icon beside the name), an edge
  for on-the-card and community; Updates as a headline panel (`n updates`,
  status, progress bar, Check now, Update all) over rows with `have > new`;
  the kit card's keys under its head with tier/channel/size tags; More's
  firmware rows with the state in words. An unasked network-mode offer is not
  repeated for 10 minutes (a tab flipped back asked again each time).
- More as a page (2026-12-08): a head, the apps no pad opens as keys two a row
  (none: nothing, no "No other apps"), then the SD card's firmware as the
  Store's tiles with icons, under *On this board* (the slots) and *On the SD
  card*. The same tiles are **Load App from SD** (`fw_sd_app_create()` /
  `fw_sd_app_destroy()`, `FW_SD_APP_NAME`) for the grid and list home screens;
  More leaves that entry out. `fw_sd_kits_build()` now takes a flex column and
  adds a status line and the grid; `fw_sd_kits_grid()`. `mode_more_build()`
  returns the keys' container, nullptr when there are no apps.
  `TileGridConfig::held` (a long press, reported on its release, its click
  swallowed), `FwTileView::edge` (`FwEdge`, was `onCard`/`community`),
  `fw_short_version()` (`1.1.5-5-gaf6d0d8-dirty` -> `1.1.5+5*`),
  `fw_page_head()`. The list home screen shows the entry after Firmware
  (`ic_sd.png`); on the icon grid a name wider than its tile ends in dots and
  scrolls whole while the tile has the focus.
- Firmware app: the **Library tab is gone**. What is on the SD card is run
  from More on the home map (`fw/fw_sd_kits.h`): one row per kit at its newest
  version on the card or in a slot, the running kit first; a click runs it (a
  switch when the other slot holds it, else an install into the other slot and
  a restart), a long press opens the kit card (pin, delete, details). The app
  has two tabs, Store and Updates. `fw_library_view.h` is removed.
- Fewer questions (`fw_actions`): official firmware runs without one. Asked
  are only the community warning (once per kit, now also before a switch to a
  community build), "replace the other firmware?" when the slot to be written
  holds firmware the SD card has no copy of, and the warnings that exist for one
  target (an unverifiable image, an older pad-controller protocol, no rollback
  in the bootloader). Gone: "older version?", the switch confirmation, the
  install confirmation and "Run the new version now?" -- an *Install and run*
  (was *Install*) runs the new version as soon as it is in the other slot, while
  the app is open. The card's *Install and run* for a package on the card is
  now *Run*.
- Updates: **Update all** (two or more updates) downloads every kit's update
  one after the other and ends with the running kit's install and the restart
  into it (`fw_actions_update_all()`); a single row's *Update* installs and runs
  the running kit's update and downloads any other kit's. A *This firmware*
  section lists the running kit's version and every app's own version.
- Store: shelves **Music / Tools / Games** (the catalog's per-kit `category`)
  and a **Community** switch (off: official kits only); both stay as left for
  the boot. The status is one line; a grid with less than two rows of room
  scrolls (`fw_grid_create`).
- Kit card: each app chip shows the app's own version (the kit's
  `app_versions`, else for the running image the build's `AppVersion` table).
- `hasFwViewService()`; `fw_running_app()` (an app id to its registered app)
  moved from the kit card to `fw_views_common.h`.

## 2.17.0 — 2026-12-04

- A finger on the screen before the platform is installed no longer resets
  the board. The firmware attaches the touch callbacks while its boot splash
  plays and calls `bootstrap()` only after it, up to 6 s later; a press in
  between ran `gui_touchpad_event_cb()` into the assert of
  `getGuiPlatform()` (a panic on the LVGL task; on the first boot after an
  update it rolled the update back). The callback now ignores the touch, the
  swipe recogniser recognises nothing, and `powerBack()` /
  `powerToggleQuickSettings()` answer "nothing" until a platform is there.
- `guiPlatformOrNull()` (`platform/IGuiPlatform.h`): the installed platform
  or `nullptr`, for code LVGL can run before `setGuiPlatform()`.

## 2.16.1 — 2026-12-03

- File explorer: "Go back..." scrolls the left pane to the folder it came out
  of. The row was highlighted and its contents listed on the right, but a row
  below the pane's first screenful stayed out of view (from the sixth folder
  down on the board): no row lit, and with the encoder no cursor until the
  next detent. The row is focused in the call that creates it, and the
  into-view test read its coordinates before the list had placed it.
- Settings: the green header button ("Exit Settings", "< Display", ...) no
  longer cuts the tails of g, y and p. The theme's 8 px vertical padding left
  the label row 16 px for a 17 px line; the button now has no vertical
  padding and the text centres in its 32 px.

## 2.16.0 — 2026-12-02

- Encoder speed-up (`components/encoder_accel.h`): a fast turn of the
  navigation encoder steps x2, x4 or x8 by its detent rate (averaged over
  ~200 ms; a reversal or the first detent after 0.5 s is one unit).
  Settings → Display → "Encoder speed-up": Off, Editing (default) or Always
  (the focus walk too), `CrosspadSettings::encoderAccel`. A control
  with its own FINE or FAST sets `kOwnEncoderSteps` (`LV_OBJ_FLAG_USER_3`)
  and is never multiplied while edited. The platform's encoder read calls
  `encoder_accel_steps()`. Requires core 2.49.0.

## 2.15.0 — 2026-12-02

- The file explorer (`lv_CreateFileExplorer`) is every app's file picker: a
  listing is one block of names (not a string a row, which on the board is
  internal RAM), folders then files each by name, 40 rows a pane a page
  ("earlier" / "N more"), and `rememberAs` (last argument) reopens it in the
  folder each app left it in.

## 2.14.0 — 2026-11-25

- Settings → Programming → DFU Mode: the DFU screen has a way out. It said
  "Press encoder to exit DFU mode", but in the ROM bootloader the STM reads
  neither the encoder nor the power button, and nothing listened. The screen
  is now a panel on the overlay layer (above Settings, which it no longer
  wipes); a tap asks "Leave DFU mode?" (a tap during a USB update would cut
  it off) and Leave calls `ISettingsUI::leaveStm32Dfu()` and closes the
  panel. The text no longer sends the player to an ST-LINK: a failed update
  is run again over USB DFU. Requires core 2.47.0.
- `IGuiPlatform::maxAudioSampleRate()` (default 0 = no limit): Settings →
  Audio, "Sample Rate" lists only the `AudioEngineSettings::kSampleRates` the
  platform can run, instead of a fixed "44100 / 48000 / 96000". The board
  stops at 48 kHz; with 96000 picked its kits played an octave down.

## 2.13.2 — 2026-11-10

- Settings → USB, "Recording Source": the read-only "Custom" entry's index is
  the number of options before it, not a hard-coded 6, so a preset added to
  `kRoutePresetOptions` (before "Custom") is selectable instead of reading as
  Custom and being refused.

## 2.13.1 — 2026-11-10

- MODE map: the Arrange cell's hint says 8 tracks (`AudioSong::kTracks`,
  held by a `static_assert`), not 4.

## 2.13.0 — 2026-11-08

- `kDragsHorizontal` (`touch_gesture.h`, `LV_OBJ_FLAG_USER_4`): an object
  that pans sideways under a finger (a zoomed waveform) sets it, and a
  horizontal swipe started on it is that drag, not back or forward.

## 2.12.0 — 2026-11-07

- `AppOrchestrator::historyTop()`: the app the screen came from while a
  launch is decided in the pre-launch hook.

## 2.11.9 — 2026-11-07

- Home screen grid: the tiles start under the top bar, and with more apps
  than fit the grid scrolls, so the encoder's focus and a drag reach every
  row. Centred rows that overflowed put the first row under the top bar,
  out of reach. Tiles that all fit stay centred and do not scroll.

## 2.11.8 — 2026-11-06

- Settings → System → Power Long-Press snaps a hold that is not one of its
  presets to the nearest one and writes it back, as Dim/Sleep After do. A
  v1.1.1 backup's 4 s hold showed "2.4s" while the STM held for 3.7 s.

## 2.11.7 — 2026-11-06

- Settings → System → Power Long-Press offers 1, 1.5, 2, 2.4 and 3 s, 2.4 s
  by default (was up to 4 s, 4 s by default): the STM 1.16 hold ladder is
  40 % shorter, and it clamps the hold under its 4.2 s ship threshold.

## 2.11.6 — 2026-11-04

- The status bar shows the charging bolt and the host companion's USB glyph
  side by side. They shared one slot and the USB glyph won, so a board
  charging from a computer running the hub never showed that it charged.

## 2.11.5 — 2026-11-04

- Quick-settings drawer: the volume sliders carry the outputs' names, one
  per output, where the platform names them (`IOutputLevels`) -- on the
  CrossPad "Speakers", "Phones" and "Line out", as Settings and the Mixer.
  They read "Out 1" and "Out 2" and set Line out (the jack marked Out 3/4)
  and the speakers alone; the phones (Out 1/2) had no slider. Without
  `IOutputLevels` the two codec levels are "Phones" and "Line out", as in
  Settings, and the volume overlay says the same.
- Quick-settings drawer: the rows share the height under the bar, at most
  34 px each, so the footer (memory, the close arrow) is no longer cut off
  at the bottom of the screen; the name column is 70 px ("Speakers").

## 2.11.4 — 2026-11-03

- File explorer (the pad editor's sample browser): the encoder walks every
  row to the end of the list, then Close and Load, then the transport bar.
  Rows go up eight at a time, and the bar's keys -- which join a screen's
  group once it has a member -- sat after the first chunk, so turning reached
  the top bar a dozen rows in. `FooterLast()` now puts the footer and every
  other member behind the rows, after each chunk, keeping the focus.
- File explorer: going back lands on the folder you came from. Up a level
  (Go back..., the power button) the left pane focuses the folder just left
  and the right pane shows its contents at once -- it stood empty, and the
  focus went to the first folder. Back from the right pane focuses the
  folder whose contents it was showing, not "Go back...".
- File explorer: "Go back..." stays the first row at the top of the left
  pane. Turning up a page near the top scrolled the list past its start
  (`lv_obj_scroll_by` is unbounded) and left an empty band above it; the
  page flips are `lv_obj_scroll_by_bounded` now, at both ends.

## 2.11.3 — 2026-10-31

- Settings: the encoder works on a page a dropdown's choice rebuilt (USB
  Mode, the theme colour, Dim/Sleep). The dropdown was deleted inside its own
  `VALUE_CHANGED`, before it took the encoder out of editing, so every turn
  went to the new page as a key and only a power click left; clearing a page
  now ends editing, and USB Mode rebuilds after the event.

## 2.11.2 — 2026-10-31

- Settings → USB: what a host records is the Mixer's USB bus, set on its
  ROUTE page; "Recording Source" moved under "Routing (advanced, until
  restart)", its "Sampler" is "Mixer ROUTE", and the choice is no longer
  saved (`CrosspadSettings::usbAudioPreset` is not written).
- The outputs are named as the board's jacks are: Capture Codec "0 - Phones",
  "1 - Line out"; the fallback sliders "Phones" and "Line out".

## 2.11.1 — 2026-10-29

Paired with crosspad-core 2.24.0.

- 2.10.2 (below) together with main's 2.11.0 (`VoiceMeter.full`, an engine
  at its own ceiling).

## 2.10.2 — 2026-10-28

- The kit loader bar says `KIT LOADED  EMPTY` for a kit with no sample on any
  pad (`kit_loader_done(0, 0)`), not `0/0`.

## 2.10.1 — 2026-10-27

Paired with crosspad-core 2.24.0.

### Fixed

- A toast (`ui_toast_show()`) is never wider than the screen: a message longer
  than a line wraps, centred, where it was centred past both edges.

## 2.10.0 — 2026-10-25

Paired with crosspad-core 2.24.0.

### Added

- Settings → MIDI: "USB -> MIDI" and "ESP -> MIDI" (the STM routes them to the
  TRS OUT jack from STM 1.14) and "MIDI Out Type" (Type A / Type B,
  `Stm32Settings::midiOutType`, written to `REG_CTL_MIDI_OUT_TYPE`).

## 2.9.0 — 2026-10-24

Paired with crosspad-core 2.17.0.

### Added

- The transport bar has a DUB key of its own, between REC and PLAY: REC is
  always `transportRecord()`, DUB `transportOverdub()` (an overdub used to be
  REC pressed while playing): an open ring and a dot over "DUB". The bar
  follows "CrossPad UX2000 Touch.html" v2: the transport keys stay 38 px,
  BPM is 40 (14 px digits), POS 38 (16 px), METRO 28 and the voices and
  battery 44, the count over an 18 x 8 battery.
- `metronome_popup`: held, METRO opens the metronome's options -- volume (5 %
  a step), density 1/4 / 1/8 / 1/16, count-in off / 1 bar / 2 bars --
  heard at once, closed by Done, a tap beside the card or the power button.

## 2.8.0 — 2026-10-24

### Added

- Settings → Info ends with a **Legal** section: the copyright and the
  licence (GPL-3.0-or-later) as rows, and *No warranty* → **Read**, a dialog
  saying the software comes with no warranty, that CrossPad is not designed
  or certified for safety-critical use, and where the licence text is — the
  notices GPL-3.0 section 5(d) asks an interactive program to show. Leaving
  Settings closes the dialog.

## 2.7.8 — 2026-10-23

### Fixed

- The transport bar's tempo tile asked its font with a bare `0` for the part:
  LVGL 9.4 (the simulator) makes `lv_part_t` an enum and the build failed;
  `LV_PART_MAIN`.

## 2.7.7 — 2026-10-23

Paired with crosspad-core 2.16.0 (built and run on the board: smoke,
app_churn, song_bounce). No change in crosspad-gui itself.

## 2.7.6 — 2026-10-23

Paired with crosspad-core 2.14.0. No change in crosspad-gui itself.

## 2.7.5 — 2026-10-23

Paired with crosspad-core 2.13.0. No change in crosspad-gui itself.

## 2.7.4 — 2026-10-23

Paired with crosspad-core 2.12.0. No change in crosspad-gui itself.

## 2.7.3 — 2026-10-23

Paired with crosspad-core 2.11.0. No change in crosspad-gui itself.

## 2.7.2 — 2026-10-23

Paired with crosspad-core 2.10.1. No change in crosspad-gui itself.

## 2.7.1 — 2026-10-23

Paired with crosspad-core 2.10.0. No change in crosspad-gui itself.

## 2.7.0 — 2026-10-22

The transport bar shows the audio render's load. Requires crosspad-core 2.9.0.

### Added

- `IGuiPlatform::getDspLoad()` (`DspLoad`): the render's average and longest
  pass as a share of a block, and the passes over a block since boot.
- The VOICES tile's caption is `CPU nn%` where the platform measures it: the
  average, smoothed; an ink chip in amber from 75 % (at 85 % the engines stop
  adding voices) and red from 90 % or for a second after a late block.

## 2.6.1 — 2026-10-22

Paired with crosspad-core 2.8.0 (every seq track keeps a scene of its own).
No change in crosspad-gui itself.

## 2.6.0 — 2026-10-22

The MODE map's pads are buttons. Requires crosspad-core 2.7.0.

### Changed

- The map's pad logic is `buttonsOnly()`: only a finger reaches it and picks
  an app, and that press is not a note of the take. A pattern playing and a
  host's MIDI keep sounding through the instrument or app under the map,
  where they used to be swallowed while it was up.

## 2.5.0 — 2026-10-22

The screen's widgets for hosts.

- `crosspad_gui::ui_tree_probe()` returns the visible widgets of the active
  screen and the top layer as flat `UiNode` data (class, LCD rectangle, text,
  interactive / checked / disabled / focused); `ui_tree_json()` serialises
  them for a host tool (the web twin's GUI map). `components/ui_probe.h`,
  LVGL thread only, host-tested in `tests/test_ui_probe.cpp`.
- Nothing existing changes; no core change.

## 2.4.2 — 2026-10-22

- Paired with crosspad-core 2.6.0 (a Pitch track beside two kit tracks). No
  change of its own.

## 2.4.1 — 2026-10-21

- Paired with crosspad-core 2.5.0 (the Slice kit). No change of its own.

## 2.4.0 — 2026-10-21

The UX 2000 top bar (Steve's 1.29.0), redone on 2.x's row.

- The transport bar is 40 px of seven tiles, 36 tall ("CrossPad UX2000
  Touch.html", v2): BPM, the position under the state word (STOP, COUNT,
  PLAY, REC, DUB), MODE, REC (an overdub onto what plays, DUB in the key),
  PLAY/STOP in one key (held: stop and back to 1.1), the metronome flashing
  on the beat (longer on the one), and VOICES with the battery. Encoder
  order BPM, position, MODE, REC, PLAY, metronome, battery; the power
  button's hold jumps to PLAY. `TRANSPORT_BAR_HEIGHT` 40: the app container
  is 200 px under it.
- Kept from 2.x: the row the bar shares with the status bar as its second
  page (dragged sideways, or the VOICES + battery tile -- the last key in the
  rotation -- and the status bar's arrow), the drawer pulled from the top
  edge, a long press on MODE to the status bar, a tap on a key leaving the
  encoder's focus where it was, back from the keys to the screen's last
  control. MODE still opens 2.x's map.
- Paired with crosspad-core 2.3.0.

## 2.3.0 — 2026-10-21

The 1.x line's Hit window settings (1.29.0 there), on 2.x's split settings
files.

- Settings -> Analog / Velocity -> Hit window: the window's length (the press
  debounce, 2..15 ms, which had no control), Mode Fixed / Adaptive (STM 1.12
  ends the window once the press has peaked), adaptive minimum, peak drop and
  peak samples. Each writes its register at once; `stm_push_config` and the
  pad-tuning import carry the four new registers too.
- Paired with crosspad-core 2.3.0.

## 2.2.0 — 2026-10-20

From the UX 2000 line (Steve's 1.29.0 there), on 2.x's widgets.

- The way back: `AppOrchestrator` keeps the registered apps opened since the
  last one opened from home, at most 8 (`historyBack()`, `clearHistory()`);
  a start of one already in it drops what was opened after it. A power
  click on an app that declines it opens the app it was opened from, and
  goes home only when there is none. Launcher rows, a pick on the home map,
  `mode_overlay_go_home()` and a rebuilt main screen start it afresh.
- `PerfStats` carries headroom in kB -- internal RAM free and its low-water
  mark, PSRAM free and its largest block -- and the audio render's load
  (`dsp_pct`) and overruns. The status bar shows them in two-line columns,
  inverted near a limit, and PSRAM free / largest block always.
- The launcher list re-reads the kit's name every 500 ms: a load made under
  an app changes it.
- `LV_STATUS_BAR_HEIGHT` is 30, the transport bar's height: at 22 the app
  container moved on every swap of the two bars.
- Paired with crosspad-core 2.2.0.

### Not taken from the UX 2000 line

- The 40 px transport bar of seven tiles (BPM, position, MODE, REC/DUB,
  PLAY/STOP in one key with a hold to stop back to 1.1, the metronome
  flashing on the beat, voices and battery), and the MODE list (one row per
  pad, home, ACTIVE/ON tags). 2.x keeps its 30 px transport bar, which
  swipes to the status bar as the row's second page, and its MODE map: one
  of the three home screens (grid, list, pad map; Settings -> Display), with
  More on pad 8. The two designs replace the same widgets, and 2.x's carry
  the swipe, the home styles and their tests; the list and the tile bar are
  to be redone on top of them if they are still wanted.

## 2.1.0 — 2026-10-19

- `VirtualPadGrid::setLedSource()`: the grid can show what the LED strip
  shows (pressed, playing, a dimmed Loop pad) instead of only each pad's
  resting colour. Default unchanged.
- The top bar slides between the transport and the status icons; the
  quick-settings drawer opens on a pull from the top edge and closes on a
  push, and its backdrop closes on a tap, not on a drag (from 1.x master).
- `AppBase` sends the transport home as an app opens and closes
  (`transportGoHome()`), so REC/PLAY on the top bar never stay greyed after
  an app that claimed them.
- Back (power click) from transport keys the encoder was turned onto lands on
  the screen's last control in one click; `transportbar_toggle_focus()`
  answers false when the screen has nothing to take the focus back, and
  `powerBack()` then moves on to the app.
- The file explorer stops adding rows below 40 kB of free PSRAM and says how
  many it left out, instead of an LVGL assert.
- Paired with crosspad-core 2.1.0.

## 2.0.0 — 2026-10-18

The open-source baseline: gui is LVGL plus crosspad-core, links on its own
and asks the platform for everything else through `IGuiPlatform` and
`PlatformServices`. Requires crosspad-core 2.0.0. Contains 1.24.0 … 1.28.0
(one slider per physical output, the kit loader in the context row,
`create_segment_meter`, Settings → Audio → Buffer, the scope's SPECTRUM mode),
described in their commits.

### Removed

- The `settings`, `status` and `status_c` globals a platform had to define:
  gui reads what the platform passed to `crosspad_platform_init()` through
  `crosspad_gui::platformSettings()` / `platformStatus()`
  (`crosspad-gui/platform/GuiServices.h`), and the status bar keeps its own
  container. A platform must no longer define them.
- `radial_menu.h` (`lv_CreateRadialMenu`, `lv_DestroyRadialMenu` and their
  types).
- `App::sequencer()`, `addCLICommand()`, `sendEvent()`, `postGuiUpdate()`,
  `registerCLICommands()`. A platform must no longer implement `App`'s
  accessors (duplicate symbols).
- `styleWaveformBox` and the `styleKitBrowser*` styles: crosspad-sampler
  defines them.
- `crosspad_gui::IFileSystem`, `PosixFileSystem`, `setFileSystem()`,
  `getFileSystem()` (use crosspad-core's `IFileSystem`), the file-system
  argument of `bootstrap()` (now `bootstrap(IGuiPlatform*)`) and
  `GuiStartConfig::filesystem`.
- The old BLE MIDI panel API: `lv_CreateMidiBLE`, `lv_MidiBLE_destroy`,
  `midi_ble_get_callbacks` and the two-field `MidiBleCallbacks`.
- `crosspad-gui/components/spectrum_math.h` (`spectrum_hann()`,
  `spectrum_map_bars()`, `spectrum_bar_hz()`, `spectrum_levels()`): the
  scope's SPECTRUM arithmetic is crosspad-core's `dsp/SpectrumBars.hpp`.
- `assets/pomoc.png`, `assets/instrukcja.png`.
- `freertos` from the ESP-IDF component's REQUIRES.

### Changed
- The launcher defaults to the list; Factory Reset puts it back to the list.

- `create_segment_meter()` and `kSegmentMeterW` moved from the global namespace
  into `crosspad_gui::`, like every other gui API.
- When an app's root is deleted outside `destroyApp()` (e.g. by
  `lv_obj_clean()`), `AppBase` calls the app's destroy function with
  `nullptr`: release what the app owns, delete nothing. A destroy function
  must guard its delete: `if (root) lv_obj_delete_async(root);`.
- `AppBase::start()` with a create function that returns no root logs an
  error and leaves the app not started; a later `start()` tries again.
- `IGuiPlatform::postToGui()` must never make its caller wait: it is called
  from pad-logic callbacks and event-bus handlers the LVGL thread may be
  waiting for.
- Every app start closes the MODE map first, programmatic starts included.
- Settings → System → **Factory Reset** asks first: a dialog *Factory
  reset?* with **Cancel** (where the encoder starts) and **Reset** (red).
  Cancel, the power button's back or leaving Settings change nothing.
- Settings no longer offers rows that changed nothing: Display → Launcher
  where no launcher is built, Audio → Audio Engine, Pads & LEDs → Note Off on
  Release and Upper Row Functions, Vibration → On Error, MIDI → Send to STM,
  BLE -> MIDI and the STM32 routing switches other than MIDI -> Thru and
  MIDI -> USB, System → Wake Brightness. Their settings keys are still
  stored, backed up and pushed as before.

### Added

- `crosspad-gui/platform/GuiServices.h`: `platformSettings()`,
  `platformStatus()`.
- `App`'s accessors (`padManager()`, `ledController()`, `status()`,
  `settings()`) implemented in gui (`src/app/App.cpp`) over
  `PlatformServices`.
- `PowerButtonClassifier`: the click/hold timing of the power button for the
  hardware and the emulated button alike; `kPowerHoldMs`,
  `kPowerWakeGuardMs`, `kPowerLightCancelWindowMs`.
- Montserrat 10, 12, 14, 16, 18 and 24 with Latin-1 Supplement and Latin
  Extended-A under LVGL's own symbol names, their generator
  (`tools/fonts/generate.py`) and `cmake/crosspad_gui_fonts.cmake`
  (`crosspad_gui_replace_lvgl_fonts()`).
- `boot_splash`: the cold-boot splash, with `boot_splash_reveal()`.
- `midi_ble_settings_build()` and the new `MidiBleCallbacks`: one Settings
  BLE MIDI page for every platform; a row whose callback is null is not
  shown.
- The Firmware app (`crosspad-gui/fw/`): Library, Store and Updates views,
  kit card, actions, icons and `fw_app`, behind `IFwViewService`
  (`setFwViewService()`, `FwAppHooks`); the kit card's action table
  `FwCardActions.hpp` (`fwCardPlan()`, from crosspad-core);
  `platform/psram_placement.h` (`CROSSPAD_GUI_PSRAM_BSS`).
- `AppOrchestrator::setBeforeLaunchHandler()`.
- `IGuiPlatform::storagePath()`: where a card path is on the platform
  (identity by default).
- `ModeKind::More` and `mode_more`: pad 8 of the MODE map lists every app no
  pad opens.
- `settings_ui` split into one source per category; the public header is
  unchanged.
- `main_screen_has_launcher()` (`main_screen.h`): whether the last
  `build_main_screen()` built a launcher.

### Fixed

- `ui_modal_selection()` with a title answered the option's index plus one.
- `scope_view` allocates its canvas and its SPECTRUM buffers with `lv_malloc`
  instead of an ESP heap call (and builds with MSVC, which has no
  `aligned_alloc`).
