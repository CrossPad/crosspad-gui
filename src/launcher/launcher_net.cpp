// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/launcher/launcher_net.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "../fw/fw_text.h"
#include "key_pad.h"
#include "launcher_page.h"

/* Wi-Fi, a network's password, the connected network, Updates: what they show
 * is the launcher's word, what is chosen on them goes back to it. */

namespace crosspad_gui {

using namespace launcher;

namespace {

/// A row's key, out of what it is of.
uint32_t key_of(const char* text) {
    uint32_t h = 2166136261u;
    for (; *text; ++text) h = (h ^ static_cast<uint8_t>(*text)) * 16777619u;
    return h;
}

struct WifiPage final : ListPage {
    LauncherWifiHooks hooks;
    std::vector<LauncherNet> nets;
    bool on = false;
    bool scanning = false;

    ~WifiPage() override {
        if (hooks.closed) hooks.closed(hooks.user);
    }

    void set(const LauncherWifi& w) {
        on = w.on;
        scanning = w.scanning;
        nets.assign(w.nets, w.nets + (w.nets ? w.count : 0));
        std::stable_partition(nets.begin(), nets.end(), [](const LauncherNet& n) {
            return n.state == LauncherNetState::Connected || n.state == LauncherNetState::Connecting;
        });
    }
    const LauncherNet* find(const char* ssid) const {
        for (const LauncherNet& n : nets)
            if (strcmp(n.ssid, ssid) == 0) return &n;
        return nullptr;
    }

    Kind kind() const override { return Kind::Wifi; }
    const char* title() const override { return "Wi-Fi"; }
    size_t rows() const override { return on ? nets.size() + 2 : 1; }
    const LauncherNet* net_at(size_t row) const { return row > 0 && row <= nets.size() ? &nets[row - 1] : nullptr; }
    const char* heading(size_t row) const override { return row == 1 ? "Networks" : nullptr; }
    uint32_t key(size_t row) const override {
        const LauncherNet* n = net_at(row);
        return n ? key_of(n->ssid) : row == 0 ? 0 : 1;
    }

    void look(size_t row, RowLook& out) const override {
        if (row == 0) {
            fw_text::copy(out.text, "Wi-Fi", sizeof out.text);
            out.rightIs = on ? RowLook::Right::On : RowLook::Right::Off;
            return;
        }
        const LauncherNet* n = net_at(row);
        if (!n) {
            fw_text::copy(out.text, "Scan again", sizeof out.text);
            fw_text::copy(out.sub, scanning ? "looking for networks..." : nets.empty() ? "no network found" : "", sizeof out.sub);
            return;
        }
        shown_text(n->ssid, out.text, sizeof out.text);
        const char* sub = n->open ? "open" : "password";
        switch (n->state) {
            case LauncherNetState::New: break;
            case LauncherNetState::Saved: sub = "saved"; break;
            case LauncherNetState::Connecting: sub = "connecting..."; break;
            case LauncherNetState::Connected:
                sub = "connected";
                out.subColor = CROSSPAD_THEME_PRIMARY;
                break;
            case LauncherNetState::WrongPassword:
            case LauncherNetState::Failed:
                sub = n->state == LauncherNetState::WrongPassword ? "wrong password" : n->why[0] ? n->why : "no answer";
                out.subColor = kError;
                break;
        }
        fw_text::copy(out.sub, sub, sizeof out.sub);
    }

    void pressed(size_t row) override;
};

WifiPage* wifi_page() { return static_cast<WifiPage*>(page_find(ListPage::Kind::Wifi)); }

struct NetPage final : ListPage {
    char ssid[kLauncherSsidMax + 1] = {};
    char name[64] = {};
    bool open = false;

    Kind kind() const override { return Kind::Net; }
    const char* title() const override { return name; }
    size_t rows() const override { return 2; }
    void look(size_t row, RowLook& out) const override {
        fw_text::copy(out.text, row == 0 ? "Disconnect" : open ? "Forget network" : "Forget password", sizeof out.text);
    }
    void pressed(size_t row) override {
        char net[sizeof ssid];
        fw_text::copy(net, ssid, sizeof net);
        launcher_page_close();   // this goes with it
        WifiPage* wifi = wifi_page();
        if (!wifi) return;
        const LauncherWifiHooks h = wifi->hooks;
        if (auto* does = row == 0 ? h.disconnect : h.forget) does(net, h.user);
    }
};

// ── A password ──────────────────────────────────────────────────────────────

/// Whatever the compiler thinks of it.
void wipe(char* text, size_t n) {
    volatile char* t = text;
    for (size_t i = 0; i < n; ++i) t[i] = '\0';
}

struct PassPage final : ListPage, KeyPad::User {
    char ssid[kLauncherSsidMax + 1] = {};
    char name[64] = {};
    char text[kLauncherPasswordMax + 1] = {};
    size_t length = 0;
    char error[28] = {};
    bool waiting = false;            ///< for the network's answer
    lv_obj_t* field = nullptr;
    lv_obj_t* shown = nullptr;       ///< reads `text` itself: there is no copy to wipe
    lv_obj_t* cursor = nullptr;
    lv_obj_t* hint = nullptr;
    KeyPad pad;

    ~PassPage() override { wipe(text, sizeof text); }

    Kind kind() const override { return Kind::Keys; }
    bool has_rows() const override { return false; }
    const char* title() const override { return name; }
    size_t rows() const override { return 0; }
    void look(size_t, RowLook&) const override {}
    void pressed(size_t) override {}

    void on_screen(lv_obj_t* root, lv_group_t* group, Frame& frame) override {
        constexpr int32_t kX = 4, kY = Frame::kTop, kH = 30;
        const int32_t w = frame.w - 2 * kX;
        field = lv_obj_create(root);
        lv_obj_remove_style_all(field);
        lv_obj_set_pos(field, CP_S(kX), CP_S(kY));
        lv_obj_set_size(field, CP_S(w), CP_S(kH));
        lv_obj_set_style_radius(field, CP_S(6), 0);
        lv_obj_set_style_bg_color(field, lv_color_hex(0x20242A), 0);
        lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
        lv_obj_remove_flag(field, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        shown = text_line(field, &lv_font_montserrat_16, kText, kPad, 6, 10, LV_TEXT_ALIGN_LEFT);
        lv_label_set_long_mode(shown, LV_LABEL_LONG_CLIP);
        cursor = lv_obj_create(field);
        lv_obj_remove_style_all(cursor);
        lv_obj_set_size(cursor, CP_S(2), CP_S(18));
        lv_obj_set_y(cursor, CP_S(6));
        lv_obj_set_style_bg_color(cursor, CROSSPAD_THEME_PRIMARY, 0);
        lv_obj_set_style_bg_opa(cursor, LV_OPA_COVER, 0);
        hint = text_line(field, &lv_font_montserrat_14, kSub, 0, 7, 10, LV_TEXT_ALIGN_RIGHT);
        pad.create(root, group, frame.head, *this, frame.h - Frame::kFoot - KeyPad::kRowH * KeyPad::kRows - 2, frame.w);
        refresh();
        moved();
    }
    void off_screen(bool rootGoes) override {
        if (!field) return;
        lv_label_set_text_static(shown, "");
        pad.destroy(rootGoes);
        if (!rootGoes) lv_obj_delete(field);
        field = nullptr;
    }

    /// The field: the end of the text, and at its right what there is to say of it.
    void refresh() {
        if (!field) return;              // under another page
        const bool few = length < kLauncherPasswordMin;
        const char* say = waiting ? "Connecting..." : error[0] ? error : few ? "8+ characters" : "";
        line_text(hint, say);
        lv_obj_set_style_text_color(hint, error[0] && !waiting ? kError : kSub, 0);
        const lv_font_t* const small = &lv_font_montserrat_14, * const font = &lv_font_montserrat_16;
        const auto wide = [](const char* s, const lv_font_t* f) {
            lv_point_t size;
            lv_text_get_size(&size, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            return cp_unscale(size.x + CP_S(1) - 1);
        };
        const int32_t w = cp_unscale(lv_obj_get_style_width(field, LV_PART_MAIN));
        const int32_t hintW = say[0] ? wide(say, small) + 1 : 0;
        lv_obj_set_width(hint, CP_S(std::max<int32_t>(hintW, 1)));
        lv_obj_set_x(hint, CP_S(w - kPad - hintW));
        const int32_t room = w - 2 * kPad - 4 - (hintW ? hintW + kPad : 0);
        const char* from = text;
        while (*from && wide(from, font) > room) ++from;
        const int32_t textW = *from ? wide(from, font) : 0;
        lv_label_set_text_static(shown, from);
        lv_obj_set_width(shown, CP_S(textW + 1));
        lv_obj_set_x(cursor, CP_S(kPad + textW + 1));
        pad.set_ready(!few && !waiting);
    }

    /// What the network said to the password that was tried here.
    /// @p n: nullptr, it is not there any more.
    void answer(const LauncherNet* n) {
        if (!waiting || (n && n->state == LauncherNetState::Connecting)) return;
        waiting = false;
        fw_text::copy(error, !n ? "Network not found" : n->state == LauncherNetState::WrongPassword ? "Wrong password"
                             : n->why[0] ? n->why : "No answer", sizeof error);
        refresh();
    }

    void typed(char c) override {
        waiting = false;
        error[0] = '\0';
        if (length < kLauncherPasswordMax) text[length++] = c;
        refresh();
    }
    void deleted() override {
        waiting = false;
        error[0] = '\0';
        if (length) text[--length] = '\0';
        refresh();
    }
    void entered() override {
        WifiPage* wifi = wifi_page();
        if (waiting || !wifi || !wifi->hooks.join) return;
        if (length < kLauncherPasswordMin) {
            fw_text::copy(error, "8+ characters", sizeof error);   // as before, but now it matters
            return refresh();
        }
        waiting = true;
        error[0] = '\0';
        refresh();
        const LauncherWifiHooks h = wifi->hooks;
        char net[sizeof ssid], password[sizeof text];   // it may close this page, and read them after that
        memcpy(net, ssid, sizeof net);
        memcpy(password, text, sizeof password);
        h.join(net, password, h.user);
        wipe(password, sizeof password);
    }
    bool counts() override { return click_counts(); }
    void moved() override { page_frame().set_foot(pad.chosen() < 0 ? "Press: back" : "Press: type    Hold: delete", kSub, ""); }

private:
    static constexpr int32_t kPad = 8;
};

void WifiPage::pressed(size_t row) {
    const LauncherWifiHooks h = hooks;
    if (row == 0) {
        on = !on;
        const bool now = on;
        page_update();
        if (h.allow) h.allow(now, h.user);
        return;
    }
    const LauncherNet* at = net_at(row);
    if (!at) {
        if (scanning || !h.scan) return;
        scanning = true;
        page_refresh();
        h.scan(h.user);
        return;
    }
    const LauncherNet n = *at;
    switch (n.state) {
        case LauncherNetState::Connecting: return;
        case LauncherNetState::Connected: {
            auto* page = new NetPage;
            fw_text::copy(page->ssid, n.ssid, sizeof page->ssid);
            shown_text(n.ssid, page->name, sizeof page->name);
            page->open = n.open;
            page_push(page);
            return;
        }
        case LauncherNetState::New:
        case LauncherNetState::WrongPassword:
        case LauncherNetState::Failed:
            if (!n.open && !(n.kept && n.state == LauncherNetState::Failed)) {
                auto* page = new PassPage;
                fw_text::copy(page->ssid, n.ssid, sizeof page->ssid);
                shown_text(n.ssid, page->name, sizeof page->name);
                page_push(page);
                return;
            }
            [[fallthrough]];
        case LauncherNetState::Saved:
            if (h.join) h.join(n.ssid, nullptr, h.user);
            return;
    }
}

// ── Updates ─────────────────────────────────────────────────────────────────

struct UpdatesPage final : ListPage {
    enum class What : uint8_t { Connect, Firmware, Launcher, Check, Automatic, Beta };
    struct Item {
        What what;
        int fw = -1;
    };

    LauncherUpdatesHooks hooks;
    bool online = false, automatic = false, beta = false;
    char checked[40] = {}, note[72] = {}, launcherVersion[crosspad::kFwPkgVersionMax] = {};

    void set(const LauncherUpdateInfo& i) {
        online = i.online;
        automatic = i.automatic;
        beta = i.beta;
        fw_text::copy(checked, i.checked ? i.checked : "", sizeof checked);
        fw_text::copy(note, i.note ? i.note : "", sizeof note);
        fw_text::copy(launcherVersion, i.launcherVersion ? i.launcherVersion : "", sizeof launcherVersion);
    }

    static bool own_new() { return model().launcherNewVersion && model().launcherNewVersion[0]; }
    Item at(size_t row) const {
        if (!online && row-- == 0) return {What::Connect};
        for (size_t i = 0; i < rules().count(); ++i) {
            const int fw = rules().fwOnShelf(i);
            if (model().fw[fw].newVersion[0] && row-- == 0) return {What::Firmware, fw};
        }
        if (own_new() && row-- == 0) return {What::Launcher};
        return {row == 0 ? What::Check : row == 1 ? What::Automatic : What::Beta};
    }

    Kind kind() const override { return Kind::Updates; }
    const char* title() const override { return "Updates"; }
    size_t rows() const override {
        size_t n = (online ? 0 : 1) + (own_new() ? 1 : 0) + 3;
        for (size_t i = 0; i < rules().count(); ++i)
            if (model().fw[rules().fwOnShelf(i)].newVersion[0]) ++n;
        return n;
    }
    uint32_t key(size_t row) const override {
        const Item i = at(row);
        return i.fw >= 0 ? key_of(model().fw[i.fw].id) : static_cast<uint32_t>(i.what);
    }

    void look(size_t row, RowLook& out) const override {
        const Item i = at(row);
        const char* text = "";
        const auto update = [&out](const char* from, const char* to) {
            snprintf(out.sub, sizeof out.sub, from[0] ? "%s to %s" : "%s%s", from, to);
            fw_text::copy(out.right, "Update", sizeof out.right);
            out.rightIs = RowLook::Right::Badge;
        };
        switch (i.what) {
            case What::Connect:
                text = "Connect to Wi-Fi";
                fw_text::copy(out.sub, "needed to download", sizeof out.sub);
                break;
            case What::Firmware:
                shown_name(model().fw[i.fw], out.text, sizeof out.text);
                return update(model().fw[i.fw].version, model().fw[i.fw].newVersion);
            case What::Launcher:
                fw_text::copy(out.text, "Launcher", sizeof out.text);
                return update(launcherVersion, model().launcherNewVersion);
            case What::Check:
                text = "Check now";
                if (model().updates == LauncherUpdates::Checking) {
                    fw_text::copy(out.sub, "checking...", sizeof out.sub);
                    out.rightIs = RowLook::Right::Busy;
                } else if (note[0]) {
                    shown_text(note, out.sub, sizeof out.sub);
                    out.subColor = kError;
                } else if (!checked[0]) {
                    fw_text::copy(out.sub, "not checked yet", sizeof out.sub);
                } else if (const size_t found = launcherNewCount(model())) {
                    snprintf(out.sub, sizeof out.sub, "%u new version%s  -  %s", static_cast<unsigned>(found), found == 1 ? "" : "s", checked);
                    out.subColor = kNew;
                } else if (!online) {
                    snprintf(out.sub, sizeof out.sub, "checked %s", checked);
                } else {
                    snprintf(out.sub, sizeof out.sub, "all up to date  -  %s", checked);
                    out.subColor = CROSSPAD_THEME_PRIMARY;
                }
                break;
            case What::Automatic:
                text = "Check automatically";
                out.rightIs = automatic ? RowLook::Right::On : RowLook::Right::Off;
                break;
            case What::Beta:
                text = "Beta versions";
                out.rightIs = beta ? RowLook::Right::On : RowLook::Right::Off;
                break;
        }
        fw_text::copy(out.text, text, sizeof out.text);
    }

    void pressed(size_t row) override {
        const Item i = at(row);
        const LauncherUpdatesHooks h = hooks;
        switch (i.what) {
            case What::Connect: return act({LauncherAct::Wifi});
            case What::Firmware:
            case What::Launcher:
                if (!online) return act({LauncherAct::Wifi});
                if (h.update) h.update(i.fw >= 0 ? &model().fw[i.fw] : nullptr, h.user);
                return;
            case What::Check:
                if (!online) return act({LauncherAct::Wifi});
                if (h.check && model().updates != LauncherUpdates::Checking) h.check(h.user);
                return;
            case What::Automatic:
            case What::Beta: {
                bool& it = i.what == What::Beta ? beta : automatic;
                it = !it;
                const bool now = it;
                page_refresh();
                if (auto* tell = i.what == What::Beta ? h.beta : h.automatic) tell(now, h.user);
                return;
            }
        }
    }
};

} // namespace

// ── The launcher's calls ────────────────────────────────────────────────────

void launcher_wifi_open(const LauncherWifiHooks& hooks, const LauncherWifi& wifi) {
    if (!launcher_home_is_open()) return;
    auto* page = new WifiPage;
    page->hooks = hooks;
    page->set(wifi);
    page_push(page);
}

void launcher_wifi_update(const LauncherWifi& wifi) {
    const WifiPage* page = wifi_page();
    if (!page) return;
    ListPage* at;
    for (size_t i = 0; (at = page_at(i)); ++i)
        if (at->kind() == ListPage::Kind::Wifi) static_cast<WifiPage*>(at)->set(wifi);
    page_update();
    // What is over it, or under yet another page, and has nothing more to be there for, goes.
    for (size_t i = 0; (at = page_at(i));) {
        bool goes = false;
        if (at->kind() == ListPage::Kind::Net) {
            const LauncherNet* n = page->find(static_cast<NetPage*>(at)->ssid);
            goes = !n || n->state != LauncherNetState::Connected;
        } else if (at->kind() == ListPage::Kind::Keys) {
            auto* pass = static_cast<PassPage*>(at);
            const LauncherNet* n = page->find(pass->ssid);
            goes = !page->on || (n && n->state == LauncherNetState::Connected);
            if (!goes && (n || !page->scanning)) pass->answer(n);
        }
        if (goes) page_drop(at);
        else ++i;
    }
}

void launcher_updates_open(const LauncherUpdatesHooks& hooks, const LauncherUpdateInfo& info) {
    if (!launcher_home_is_open()) return;
    auto* page = new UpdatesPage;
    page->hooks = hooks;
    page->set(info);
    page_push(page);
}

void launcher_updates_update(const LauncherUpdateInfo& info) {
    ListPage* at;
    for (size_t i = 0; (at = page_at(i)); ++i)
        if (at->kind() == ListPage::Kind::Updates) static_cast<UpdatesPage*>(at)->set(info);
    page_update();
}

} // namespace crosspad_gui

#endif // USE_LVGL
