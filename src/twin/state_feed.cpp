// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/twin/state_feed.h"

#include <atomic>
#include <cstdlib>
#include <mutex>
#include <new>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#include "lvgl.h"

#include "crosspad/led/ILedStrip.hpp"
#include "crosspad/live/StateFeed.hpp"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad-gui/components/app_orchestrator.h"
#include "crosspad-gui/components/status_bar.h"
#include "crosspad-gui/components/transport_bar.h"
#include "crosspad-gui/components/vu_meter.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/twin/app_feed.h"
#include "crosspad-gui/twin/place.h"

namespace live = crosspad::live;

namespace crosspad_gui::state_feed {
namespace {

constexpr uint32_t kIdleMs = 200;      // nobody follows: how soon one that comes is noticed
constexpr uint32_t kLiveMs = 33;       // LEDs and the transport
constexpr uint32_t kSlowEvery = 3;     // turns: the rest
constexpr uint32_t kDeviceEvery = 30;

Source s_source;
std::atomic<bool> s_draft{false};      // asked for
/* Held by the reader while it encodes and by the pump while it copies a frame
 * out, never while one is sent. */
std::mutex s_mutex;
live::StateFeed* s_feed = nullptr;

void* take(size_t n)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return std::malloc(n);
#endif
}

void drop()
{
    std::lock_guard<std::mutex> l(s_mutex);
    if (!s_feed) return;
    s_feed->~StateFeed();
    std::free(s_feed);
    s_feed = nullptr;
}

template <class T> void put(const T& section, uint32_t tick)
{
    std::lock_guard<std::mutex> l(s_mutex);
    if (s_feed) s_feed->put(section, tick);
}

live::Leds readLeds()
{
    live::Leds out;
    const auto* strip = crosspad::getPlatformServices().ledStrip;
    for (uint16_t i = 0; strip && i < 16; ++i) {
        const crosspad::RgbColor c = strip->getPixel(i);
        out.rgb[i][0] = c.R; out.rgb[i][1] = c.G; out.rgb[i][2] = c.B;
    }
    return out;
}

live::Meters readMeters()
{
    const auto byte = [](uint32_t v) { return (uint8_t)(v > 255 ? 255 : v); };
    live::Meters m;
    const VoiceMeter v = getGuiPlatform().getVoiceMeter();
    m.voices = v.active; m.streaming = v.streaming; m.limit = v.limit; m.full = v.full; m.unlimited = v.unlimited;
    transportbar_load(m.renderPct, m.overruns);
    vu_levels(m.levelL, m.levelR);
    const PerfStats& p = statusbar_perf_shown();
    m.fps = byte(p.fps); m.cpu0 = byte(p.cpu0_pct); m.cpu1 = byte(p.cpu1_pct); m.dspPct = byte(p.dsp_pct);
    m.sramFreeKb = p.sram_free_kb; m.sramMinKb = p.sram_min_kb;
    m.psramFreeKb = p.psram_free_kb; m.psramBlockKb = p.psram_block_kb;
    return m;
}

void tick(lv_timer_t* timer)
{
    static uint32_t told = 0, turn = 0;
    if (!app_feed::wanted()) {
        if (s_feed) { drop(); lv_timer_set_period(timer, kIdleMs); }
        return;
    }
    if (!s_feed) {
        void* room = take(sizeof(live::StateFeed));
        if (!room) return;                       // asked again in a moment
        std::lock_guard<std::mutex> l(s_mutex);
        s_feed = new (room) live::StateFeed;
        turn = 0;
        told = app_feed::session();
        lv_timer_set_period(timer, kLiveMs);
    } else if (told != app_feed::session()) {
        told = app_feed::session();
        again();
    }
    if (s_draft.exchange(false)) live::writeDraft();
    const uint32_t now = lv_tick_get();
    put(live::readTransport(), now);
    put(readLeds(), now);
    if (turn % kSlowEvery == 0) {
        bool loading = false;
        int percent = 0;
        if (s_source.kitLoad) s_source.kitLoad(loading, percent);
        put(live::readSong(), now);
        put(live::readKit(loading, percent), now);
        put(live::readWork(s_source.cardRoot), now);
        put(readMeters(), now);
        put(Place::here(), now);
        put(live::readSockets(), now);
    }
    if (turn % kDeviceEvery == 0) {
        live::Device d;
        if (s_source.device) s_source.device(d);
        put(d, now);
        live::Apps apps;
        auto& home = AppOrchestrator::getInstance();
        for (const auto& app : home.getApps())
            if (app && home.inLauncher(app->getName()) && !apps.add(app->getName())) break;
        put(apps, now);
    }
    ++turn;
}

} // namespace

void start(const Source& source)
{
    static lv_timer_t* timer = nullptr;
    s_source = source;
    if (!timer) timer = lv_timer_create(tick, kIdleMs, nullptr);
}

void again()
{
    std::lock_guard<std::mutex> l(s_mutex);
    if (s_feed) s_feed->again();
}

void draft() { s_draft.store(true); }

void pump(void (*send)(const uint8_t* frame, size_t len))
{
    /* Copied out, so that the lock is not held while it is sent. */
#ifdef ESP_PLATFORM
    EXT_RAM_BSS_ATTR static uint8_t out[live::kMaxFrame];
#else
    static uint8_t out[live::kMaxFrame];
#endif
    size_t n = 0;
    {
        std::unique_lock<std::mutex> l(s_mutex, std::try_to_lock);
        if (!l.owns_lock() || !s_feed) return;    // the reader has it: next millisecond
        n = s_feed->next(out, lv_tick_get());
    }
    if (n) send(out, n);
}

} // namespace crosspad_gui::state_feed
