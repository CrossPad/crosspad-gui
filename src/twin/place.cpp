// SPDX-License-Identifier: GPL-3.0-or-later
#include "crosspad-gui/twin/place.h"

#include <cstring>

#include "crosspad-gui/components/app_orchestrator.h"
#include "crosspad-gui/components/mode_overlay.h"
#include "crosspad-gui/components/status_bar.h"
#include "crosspad-gui/components/transport_bar.h"

namespace live = crosspad::live;

namespace crosspad_gui {
namespace {

/* What lies over the app, or beside it. */
enum : uint8_t { kStatusPage = 1, kHidden = 2, kDrawer = 4, kModeMap = 8 };

Place::Fn s_fn = nullptr;

const char* s_screen = nullptr;        // the one that is not in the launcher
Place::Opener s_open = nullptr;
const char* (*s_under)() = nullptr;

uint8_t bar()
{
    return (uint8_t)((transportbar_shown() ? 0 : kStatusPage) | (transportbar_hidden() ? kHidden : 0) |
                     (statusbar_drawer_is_open() ? kDrawer : 0) | (mode_overlay_is_open() ? kModeMap : 0));
}

const char* front()
{
    ILvglApp* app = AppOrchestrator::getInstance().getForegroundApp();
    return app && app->getName() ? app->getName() : "";
}

} // namespace

bool Place::full(size_t more)
{
    if (at_ + more <= (out_ ? live::Place::kMaxBytes : in_->size)) return false;
    ok_ = false;
    return true;
}

/* Seven bits a byte, the lowest first; how far from the least one. */
int32_t Place::number(int32_t v, int32_t min, int32_t max)
{
    if (out_) {
        uint32_t left = v <= min ? 0 : (uint32_t)((v < max ? v : max) - min);
        do {
            if (full(1)) return v;
            out_->bytes[at_++] = (uint8_t)((left & 0x7F) | (left > 0x7F ? 0x80 : 0));
            left >>= 7;
        } while (left);
        return v;
    }
#ifndef ESP_PLATFORM
    if (at_ == in_->size) return v;              // from before this value was sent
    uint32_t sum = 0;
    for (int shift = 0;; shift += 7) {
        if (shift > 28 || full(1)) { ok_ = false; return v; }
        const uint8_t b = in_->bytes[at_++];
        sum |= (uint32_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) break;
    }
    if (sum > (uint32_t)max - (uint32_t)min) { ok_ = false; return v; }
    return (int32_t)((uint32_t)min + sum);
#else
    return v;
#endif
}

void Place::text(std::string& v, size_t max)
{
    if (out_) {
        const std::string t = live::clipped(v, max);
        if (full(1 + t.size())) return;
        out_->bytes[at_++] = (uint8_t)t.size();
        std::memcpy(out_->bytes + at_, t.data(), t.size());
        at_ += t.size();
        return;
    }
#ifndef ESP_PLATFORM
    if (at_ == in_->size) return;
    const size_t n = in_->bytes[at_++];
    if (n > max || full(n)) { ok_ = false; return; }
    const char* from = reinterpret_cast<const char*>(in_->bytes + at_);
    at_ += n;
    for (size_t i = 0; i < n; ++i) if ((uint8_t)from[i] < 0x20 || from[i] == 0x7F) { ok_ = false; return; }
    if (live::clipped(v, max).compare(0, std::string::npos, from, n) != 0) v.assign(from, n);   // else its own, uncut
#endif
}

void Place::path(std::string& v, size_t max)
{
#ifndef ESP_PLATFORM
    if (in_) {
        std::string t = live::clipped(v, max);
        const std::string own = t;
        text(t, max);
        if (!ok_ || t == own) return;
        if (!t.empty() && (t[0] != '/' || t.find_first_of("\\:") != std::string::npos || (t + "/").find("/../") != std::string::npos)) {
            ok_ = false;
            return;
        }
        v = t;
        return;
    }
#endif
    text(v, max);
}

void Place::set(Fn fn) { s_fn = fn; }
void Place::clear(Fn fn) { if (s_fn == fn) s_fn = nullptr; }
void Place::setOpener(const char* screen, Opener open, const char* (*under)())
{
    s_screen = screen; s_open = open; s_under = under;
}

live::Place Place::here()
{
    live::Place out;
    const char* app = front();
    out.app = live::clipped(app, 31);
    out.bar = bar();
    if (s_screen && s_under && !std::strcmp(app, s_screen)) out.under = live::clipped(s_under(), 31);
    if (s_fn && *app) {
        Place p;
        p.out_ = &out;
        s_fn(p);
        out.size = p.ok_ ? (uint8_t)p.at_ : 0;
    }
    return out;
}

bool Place::go(const live::Place& there)
{
#ifndef ESP_PLATFORM
    if (there.app != front()) return false;
    if (!(there.bar & kHidden) && transportbar_shown() == ((there.bar & kStatusPage) != 0)) transportbar_show(!(there.bar & kStatusPage));
    if (statusbar_drawer_is_open() != ((there.bar & kDrawer) != 0)) statusbar_toggle_drawer();
    if (mode_overlay_is_open() != ((there.bar & kModeMap) != 0)) (there.bar & kModeMap) ? mode_overlay_open() : mode_overlay_close();
    if (!s_fn || !there.size) return true;
    Place p;
    p.in_ = &there;
    s_fn(p);
    return p.ok_;
#else
    (void)there;
    return false;
#endif
}

bool Place::open(const live::Place& there)
{
#ifndef ESP_PLATFORM
    return s_open && s_screen && there.app == s_screen && s_open(there.under.c_str());
#else
    (void)there;
    return false;
#endif
}

} // namespace crosspad_gui
