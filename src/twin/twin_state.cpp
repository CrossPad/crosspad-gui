// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/twin/twin_state.h"

#include <mutex>

#include "crosspad/platform/IClock.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/song/ISongEngine.hpp"
#include "crosspad/status/CrosspadStatus.hpp"
#include "crosspad-gui/components/app_orchestrator.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/platform/GuiServices.h"
#include "crosspad-gui/platform/IGuiPlatform.h"

namespace twin_state {

size_t state_line(char *out, size_t cap, uint32_t tick, lv_obj_t *app_c, lv_group_t *group, const char *ble,
                  unsigned long imu)
{
    size_t n = 0;
    auto add = [&](auto... args) {
        const int w = snprintf(out + n, cap - n, args...);
        n = w < 0 ? n : (n + (size_t)w < cap ? n + (size_t)w : cap - 1);
    };
    auto *running = crosspad_gui::AppOrchestrator::getInstance().getRunningApp();
    if (running && !running->isStarted()) running = nullptr;
    crosspad::CrosspadSettings &cfg = crosspad_gui::platformSettings();
    const crosspad::CrosspadStatus &st = crosspad_gui::platformStatus();
    auto &gp = crosspad_gui::getGuiPlatform();

    add("TWIN_STATE tick=%lu app=%s cfg=L%uT%uQ%uP%u ", (unsigned long)tick, running ? running->getName() : "-",
        (unsigned)cfg.launcherStyle, (unsigned)cfg.themeColorIndex, cfg.quickSettingsEnabled ? 1u : 0u,
        (unsigned)cfg.perfStatsFlags);
    if (n + 64 < cap) n += describe(out + n, cap - n, app_c, crosspad_gui::getOverlayParent(), group);
    if (n >= cap) n = cap - 1;

    /* Levels the drawer's sliders hold, and the telemetry. */
    const crosspad_gui::HeapStats h = gp.getHeapStats();
    auto pct = [](size_t free, size_t total) { return total ? (unsigned)((uint64_t)(total - free) * 100 / total) : 0u; };
    add(" lvl=V%uR%uB%u st=b%dc%ds%dh%du%da%dn%dw%dm%up%u", (unsigned)cfg.masterFX.outVolumeCodec[0][0],
        (unsigned)cfg.RGBbrightness, (unsigned)cfg.LCDbrightness, (int)st.batteryPct, st.stm32.chargingStatus ? 1 : 0,
        st.stm32.sdDetected ? 1 : 0, st.hostAlive(crosspad::getClock().getTimeUs()) ? 1 : 0,
        st.fwUpdateAvailable ? 1 : 0, st.bluetoothActive ? 1 : 0, st.bluetoothConnected ? 1 : 0,
        st.wifiConnected ? 1 : 0, pct(h.sram_free, h.sram_total), pct(h.psram_free, h.psram_total));

    /* What apps read from the platform rather than from an input: the audio
     * routing, whether the STM takes pad config, the host the hub reported,
     * the song project open on the card (a space as %20). */
    crosspad_gui::AudioRouteState ar{};
    const bool haveAr = gp.getAudioRoute(ar);
    char song[40] = "-";
    if (auto *se = crosspad::getPlatformServices().songEngine) {
        std::lock_guard<std::recursive_mutex> g(se->songMutex());
        size_t o = 0;
        for (char c : se->song().name) {
            if (o + 4 >= sizeof song) break;
            if (c == ' ' || c == '%') o += (size_t)snprintf(song + o, sizeof song - o, "%%%02X", (unsigned)(uint8_t)c);
            else song[o++] = c;
        }
        song[o ? o : 1] = 0;
    }
    add(" ar=%d,%u,%u,%u,%u,%u,%u,%u,%u sc=%d host=%u,%lu,%lu,%u,%u fwl=%s song=%s", haveAr ? 1 : 0, ar.captureCodec,
        ar.adcInput[0], ar.adcInput[1], ar.dacOutput[0], ar.dacOutput[1], ar.mute[0], ar.mute[1], ar.preset,
        gp.hasStmConfigWrite() ? 1 : 0, (unsigned)st.hostCpuPct, (unsigned long)st.hostRamUsedMb,
        (unsigned long)st.hostRamTotalMb, (unsigned)st.hostDawsInstalled, (unsigned)st.hostDawsRunning,
        st.fwLatest[0] ? st.fwLatest : "-", song);
    add(" set=%08lx ble=%s imu=%lu", (unsigned long)settings_hash(cfg), ble, imu);
    return n;
}

} // namespace twin_state
