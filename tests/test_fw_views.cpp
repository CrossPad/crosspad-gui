// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "crosspad-gui/app/App.hpp"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/ui_tile_grid.h"
#include "crosspad-gui/components/ui_toast.h"
#include "crosspad-gui/fw/fw_actions.h"
#include "crosspad-gui/fw/fw_app.h"
#include "crosspad-gui/fw/fw_kit_card.h"
#include "crosspad-gui/fw/fw_sd_kits.h"
#include "crosspad-gui/fw/fw_store_view.h"
#include "crosspad-gui/fw/fw_updates_view.h"
#include "crosspad-gui/fw/fw_views_common.h"
#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/styles/styles.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "fw_fake_service.h"
#include "gui_test_platform.h"
#include "lvgl_headless.h"

using crosspad::FwChannel;
using crosspad::FwSlotState;
using crosspad::FwTier;

namespace {

constexpr int32_t kPageW = 312;
constexpr int32_t kPageH = 206;   // the app's page under its tab bar
constexpr uint32_t kTickMs = 250;

/// A Firmware view on a page of the size the app gives it, the fake service registered.
struct FwFixture : guitest::GuiFixture {
    guitest::FakeFwService svc;
    lv_obj_t* page = nullptr;

    FwFixture() {
        initStyles();
        crosspad_gui::setFwViewService(&svc);
        lv_obj_set_style_bg_color(screen, kFwBg, 0);   // the app's background: snapshots look like the board
        page = lv_obj_create(screen);
        lv_obj_remove_style_all(page);
        lv_obj_set_size(page, kPageW, kPageH);
        lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    }
    ~FwFixture() {
        ui_toast_dismiss();   // a toast an action showed must not outlive this screen
        fw_actions_forget();
        fw_kit_card_close();
        lv_timer_handler();
        crosspad_gui::setOverlayParent(nullptr);
        crosspad_gui::setFwViewService(nullptr);
    }
    /// One refresh of `refresh` on a new LVGL tick (the views poll once a tick).
    void tick(void (*refresh)()) {
        advance(kTickMs);
        refresh();
    }
    void snapshot(const char* name) {
        const char* dir = std::getenv("FW_VIEWS_SNAPSHOT_DIR");
        if (!dir) return;
        char path[512];
        std::snprintf(path, sizeof path, "%s/%s.png", dir, name);
        CHECK(lvgl_headless_write_png(path));
    }
};

lv_obj_t* find_label(lv_obj_t* root, const char* text, bool prefix = false) {
    if (lv_obj_check_type(root, &lv_label_class)) {
        const char* t = lv_label_get_text(root);
        if (prefix ? std::strncmp(t, text, std::strlen(text)) == 0 : std::strcmp(t, text) == 0) return root;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i)
        if (lv_obj_t* hit = find_label(lv_obj_get_child(root, static_cast<int32_t>(i)), text, prefix)) return hit;
    return nullptr;
}

/// Visible on screen: neither it nor an ancestor is hidden.
bool shown(lv_obj_t* obj) {
    if (!obj) return false;
    for (; obj; obj = lv_obj_get_parent(obj))
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
    return true;
}

/// The kit card's button labelled `text` (the label's parent), or nullptr.
lv_obj_t* card_button(const char* text) {
    lv_obj_t* l = find_label(crosspad_gui::getOverlayParent(), text);
    return l ? lv_obj_get_parent(l) : nullptr;
}

lv_obj_t* tile_grid(lv_obj_t* page) {
    lv_obj_t* root = lv_obj_get_child(page, 0);
    return root ? lv_obj_get_child(root, 1) : nullptr;   // status, grid, (footer)
}

} // namespace

/// More's list as mode_more builds it: a flex column filling the page.
lv_obj_t* more_list(lv_obj_t* page) {
    lv_obj_t* list = lv_obj_create(page);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    return list;
}

/// The More tile whose name label reads `name` (the label's parent), or nullptr.
lv_obj_t* sd_row(lv_obj_t* root, const char* name) {
    lv_obj_t* l = find_label(root, name);
    return l ? lv_obj_get_parent(l) : nullptr;
}

TEST_CASE("fw sd kits: a card that cannot be read is told from an empty slot", "[fw_views]") {
    FwFixture f;
    f.svc.card = false;
    f.svc.unreadable = true;
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "", "sampler", "v1.1.0");
    lv_obj_t* list = more_list(f.page);

    fw_sd_kits_build(list, f.group);
    lv_obj_t* line = find_label(list, "Card not readable: format it as FAT32");
    REQUIRE(line != nullptr);
    CHECK(find_label(list, "No SD card inserted") == nullptr);
    lv_obj_update_layout(list);
    CHECK(lv_obj_get_width(line) <= 300);   // one line of the 320 px screen
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK_FALSE(lv_obj_has_flag(line, LV_OBJ_FLAG_HIDDEN));

    f.svc.unreadable = false;   // the card is pulled: the slot is empty
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK(find_label(list, "No SD card inserted") == line);

    f.svc.unreadable = true;   // and one that cannot be read goes back in
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK(find_label(list, "Card not readable: format it as FAT32") == line);

    fw_sd_kits_close();
}

TEST_CASE("fw sd kits: without a card the page says so and still lists the slots", "[fw_views]") {
    FwFixture f;
    f.svc.card = false;
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "", "sampler", "v1.1.0");
    lv_obj_t* list = more_list(f.page);

    fw_sd_kits_build(list, f.group);
    lv_obj_t* line = find_label(list, "No SD card inserted");
    REQUIRE(line != nullptr);
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK(find_label(fw_sd_kits_grid(), "ON THIS BOARD") != nullptr);
    CHECK_FALSE(lv_obj_has_flag(line, LV_OBJ_FLAG_HIDDEN));

    f.svc.card = true;   // a card goes in: the line goes, its packages are read
    f.svc.addPackage("alpha", "1.0.0", "Alpha");
    f.advance(kTickMs);
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK(lv_obj_has_flag(line, LV_OBJ_FLAG_HIDDEN));
    CHECK(find_label(fw_sd_kits_grid(), "ON THE SD CARD") != nullptr);

    fw_sd_kits_close();
}

TEST_CASE("fw sd kits: one row per kit at its newest version, the running kit first", "[fw_views]") {
    FwFixture f;
    f.svc.addPackage("alpha", "1.0.0", "Alpha");
    f.svc.addPackage("sampler", "1.1.0", "Sampler");
    f.svc.addPackage("sampler", "1.2.0", "Sampler");
    f.svc.addPackage("lofi", "0.3.0", "Lo-Fi").community = true;
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "sampler-1.1.0", "sampler", "v1.1.0");
    f.svc.setSlot(1, FwSlotState::Installed, false, "", "daw", "v0.9.0");   // flashed over USB: no package
    lv_obj_t* list = more_list(f.page);

    fw_sd_kits_build(list, f.group);
    CHECK(f.svc.uiTabV == "more");
    CHECK(find_label(list, "Reading the SD card...") != nullptr);
    f.advance(kTickMs);
    f.advance(kTickMs);

    CHECK(f.svc.uiItemsV == 5);   // Sampler at 1.2.0, and the slot's 1.1.0 that runs
    lv_obj_t* grid = fw_sd_kits_grid();
    REQUIRE(grid != nullptr);
    auto tile = [&](uint32_t i) { return crosspad_gui::ui_tile_grid_tile_of(grid, i); };
    CHECK(find_label(grid, "ON THIS BOARD") != nullptr);
    CHECK(find_label(grid, "ON THE SD CARD") != nullptr);
    CHECK(find_label(tile(0), "Sampler") != nullptr);                              // the running image leads
    CHECK(find_label(tile(0), LV_SYMBOL_PLAY " 1.1.0") != nullptr);
    CHECK(find_label(tile(1), "daw") != nullptr);                                  // then the other slot's
    CHECK(find_label(tile(1), "0.9.0 \xC2\xB7 slot B") != nullptr);
    CHECK(find_label(tile(2), "1.2.0 \xC2\xB7 newer") != nullptr);                // the card: its kit's newer one first
    crosspad_gui::ui_tile_grid_select(grid, 4, false);   // Lo-Fi, after Alpha: below the fold
    CHECK(find_label(tile(4), "Lo-Fi") != nullptr);
    CHECK(find_label(tile(4), "0.3.0 " LV_SYMBOL_WARNING) != nullptr);
    crosspad_gui::ui_tile_grid_select(grid, 0, false);
    f.snapshot("fw_sd_kits");

    fw_sd_kits_close();
    CHECK(f.svc.opens == f.svc.closes);
    CHECK(f.svc.uiTabV == "-");
}

TEST_CASE("fw sd kits: a kit the catalog has a newer version of says so", "[fw_views]") {
    FwFixture f;
    f.svc.addPackage("sampler", "1.1.0", "Sampler");
    f.svc.addPackage("alpha", "1.0.0", "Alpha");
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "sampler-1.1.0", "sampler", "v1.1.0");
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.1.0", FwChannel::Stable, FwTier::Official);
    f.svc.addStoreVersion(k, "2.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addStoreVersion(k, "2.1.0-beta", FwChannel::Beta, FwTier::Official);   // another channel: not offered
    auto& a = f.svc.addStoreKit("alpha", "Alpha", FwTier::Official);
    f.svc.addStoreVersion(a, "1.0.0", FwChannel::Stable, FwTier::Official);
    lv_obj_t* list = more_list(f.page);

    fw_sd_kits_build(list, f.group);
    for (int i = 0; i < 4; ++i) f.advance(kTickMs);

    lv_obj_t* grid = fw_sd_kits_grid();
    REQUIRE(grid != nullptr);
    lv_obj_t* sampler = crosspad_gui::ui_tile_grid_tile_of(grid, 0);
    CHECK(find_label(sampler, LV_SYMBOL_PLAY " 1.1.0") != nullptr);
    lv_obj_t* note = find_label(sampler, LV_SYMBOL_RIGHT " 2.0.0 available");   // whole: not cut with dots
    REQUIRE(note != nullptr);
    CHECK(shown(note));
    lv_obj_t* alpha = crosspad_gui::ui_tile_grid_tile_of(grid, 1);
    CHECK(find_label(alpha, "Alpha") != nullptr);
    CHECK(find_label(alpha, LV_SYMBOL_RIGHT " 1.0.0 available") == nullptr);   // up to date: no note
    f.snapshot("fw_sd_kits_update");

    fw_sd_kits_close();
    CHECK(f.svc.opens == f.svc.closes);
}

TEST_CASE("fw sd kits: official firmware runs without a question, community is warned about once", "[fw_views]") {
    FwFixture f;
    f.svc.addPackage("sampler", "1.1.0", "Sampler");
    f.svc.addPackage("doom", "1.0.0", "DOOM");
    f.svc.addPackage("lofi", "0.3.0", "Lo-Fi").community = true;
    f.svc.addPackage("daw", "0.9.0", "DAW");
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "sampler-1.1.0", "sampler", "v1.1.0");
    f.svc.setSlot(1, FwSlotState::Confirmed, false, "daw-0.9.0", "daw", "v0.9.0");   // a copy is on the card
    lv_obj_t* list = more_list(f.page);
    fw_sd_kits_build(list, f.group);
    f.advance(kTickMs);
    f.advance(kTickMs);

    SECTION("a package on the card: installed into the other slot at once") {
        lv_obj_send_event(sd_row(list, "DOOM"), LV_EVENT_CLICKED, nullptr);
        f.advance(1);
        REQUIRE(f.svc.flows.size() == 1);
        CHECK(f.svc.flows[0] == "install:doom-1.0.0");
    }
    SECTION("the other slot's kit: a switch at once") {
        lv_obj_send_event(sd_row(list, "DAW"), LV_EVENT_CLICKED, nullptr);
        f.advance(1);
        REQUIRE(f.svc.flows.size() == 1);
        CHECK(f.svc.flows[0] == "switch");
    }
    SECTION("a long press opens the kit card when it is released") {
        lv_obj_t* row = sd_row(list, "DOOM");
        lv_obj_send_event(row, LV_EVENT_PRESSED, nullptr);
        lv_obj_send_event(row, LV_EVENT_LONG_PRESSED, nullptr);
        f.advance(1);
        CHECK_FALSE(fw_kit_card_is_open());
        lv_obj_send_event(row, LV_EVENT_RELEASED, nullptr);
        lv_obj_send_event(row, LV_EVENT_CLICKED, nullptr);   // LVGL clicks after the release: not a run
        f.advance(1);
        CHECK(fw_kit_card_is_open());
        CHECK(f.svc.uiCardV == "doom@1.0.0");
        CHECK(f.svc.flows.empty());
    }
    SECTION("the running kit: nothing to do") {
        lv_obj_send_event(sd_row(list, "Sampler"), LV_EVENT_CLICKED, nullptr);
        f.advance(1);
        CHECK(f.svc.flows.empty());
    }
    SECTION("a community build: the warning first, then not again") {
        lv_obj_send_event(sd_row(list, "Lo-Fi"), LV_EVENT_CLICKED, nullptr);
        f.advance(1);
        CHECK(f.svc.flows.empty());
        lv_obj_t* yes = find_label(crosspad_gui::getOverlayParent(), "Continue");
        REQUIRE(yes != nullptr);
        lv_obj_send_event(lv_obj_get_parent(yes), LV_EVENT_CLICKED, nullptr);
        f.advance(1);
        f.advance(1);
        REQUIRE(f.svc.flows.size() == 1);
        CHECK(f.svc.flows[0] == "install:lofi-0.3.0");
        CHECK(f.svc.communityOk("lofi"));
    }
    fw_sd_kits_close();
}

TEST_CASE("fw sd kits: a slot whose firmware is not on the card is asked about before it is replaced", "[fw_views]") {
    FwFixture f;
    f.svc.addPackage("doom", "1.0.0", "DOOM");
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "", "sampler", "v1.1.0");
    f.svc.setSlot(1, FwSlotState::Confirmed, false, "", "daw", "v0.9.0");   // only in the slot
    lv_obj_t* list = more_list(f.page);
    fw_sd_kits_build(list, f.group);
    f.advance(kTickMs);
    f.advance(kTickMs);
    lv_obj_send_event(sd_row(list, "DOOM"), LV_EVENT_CLICKED, nullptr);
    f.advance(1);
    CHECK(f.svc.flows.empty());
    CHECK(find_label(crosspad_gui::getOverlayParent(), "Slot B holds daw v0.9.0, which is not on the SD card: it will be gone.") != nullptr);
    fw_sd_kits_close();
}

TEST_CASE("fw sd kits: an empty card says so, a card that cannot be read is reported", "[fw_views]") {
    {
        FwFixture f;
        lv_obj_t* list = more_list(f.page);
        fw_sd_kits_build(list, f.group);
        f.advance(kTickMs);
        f.advance(kTickMs);
        CHECK(f.svc.uiItemsV == 0);
        lv_obj_t* empty = find_label(list, "No firmware on the SD card");
        REQUIRE(empty != nullptr);
        CHECK(shown(empty));
        fw_sd_kits_close();
    }
    {
        FwFixture f;
        f.svc.scanFails = true;
        lv_obj_t* list = more_list(f.page);
        fw_sd_kits_build(list, f.group);
        for (int i = 0; i < 40; ++i) f.advance(kTickMs);   // 10 s: every retry has run
        CHECK(find_label(list, "Could not read the SD card") != nullptr);
        fw_sd_kits_close();
    }
    {
        FwFixture f;   // no service: More has no firmware section
        crosspad_gui::setFwViewService(nullptr);
        lv_obj_t* list = more_list(f.page);
        fw_sd_kits_build(list, f.group);
        CHECK(lv_obj_get_child_count(list) == 0);
        fw_sd_kits_close();
        crosspad_gui::setFwViewService(&f.svc);
    }
}

TEST_CASE("fw short version: a build between tags fits a tile", "[fw_views]") {
    char out[24];
    const auto shortv = [&](const char* v) {
        fw_short_version(v, out, sizeof out);
        return std::string(out);
    };
    CHECK(shortv("1.1.5") == "1.1.5");
    CHECK(shortv("v1.1.5") == "1.1.5");
    CHECK(shortv("1.1.5-5-gaf6d0d8") == "1.1.5+5");
    CHECK(shortv("1.1.5-5-gaf6d0d8-dirty") == "1.1.5+5*");
    CHECK(shortv("1.1.5-dirty") == "1.1.5*");
    CHECK(shortv("1.2.0-beta.1") == "1.2.0-beta.1");             // a pre-release tag stays whole
    CHECK(shortv("1.2.0-beta-3-g1234abc") == "1.2.0-beta+3");
    CHECK(shortv("af6d0d8") == "af6d0d8");                       // describe --always without a tag
    CHECK(shortv("") == "");
    CHECK(shortv(nullptr) == "");
}

TEST_CASE("fw sd app: Load App from SD is the tiles under a title, and lets them go", "[fw_views]") {
    FwFixture f;
    f.svc.addPackage("doom", "1.0.0", "DOOM");
    lv_obj_t* root = fw_sd_app_create(f.page);
    REQUIRE(root != nullptr);
    CHECK(find_label(root, FW_SD_APP_NAME) != nullptr);
    f.advance(kTickMs);
    f.advance(kTickMs);
    CHECK(f.svc.uiItemsV == 1);
    CHECK(find_label(root, "DOOM") != nullptr);
    lv_group_t* group = lv_indev_get_group(crosspad_gui::getGuiPlatform().getNavigationEncoder());
    REQUIRE(group != nullptr);
    CHECK(lv_group_get_focused(group) == crosspad_gui::ui_tile_grid_tile_of(fw_sd_kits_grid(), 0));   // the encoder is on the first kit
    fw_sd_app_destroy(root);
    CHECK(fw_sd_kits_grid() == nullptr);
    CHECK(f.svc.opens == f.svc.closes);
    f.advance(1);
}

TEST_CASE("fw store: a shelf at a time, each tile at its channel's version, community behind its switch", "[fw_views]") {
    FwFixture f;
    f.svc.storeData.fetched = 1791763200;   // 2026-10-12
    auto& sampler = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(sampler, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addStoreVersion(sampler, "1.1.0", FwChannel::Beta, FwTier::Official);
    auto& drums = f.svc.addStoreKit("drums", "Drums", FwTier::Official);
    f.svc.addStoreVersion(drums, "2.0.0", FwChannel::Stable, FwTier::Official);
    auto& lofi = f.svc.addStoreKit("lofi", "Lo-Fi", FwTier::Community);
    f.svc.addStoreVersion(lofi, "0.3.0", FwChannel::Stable, FwTier::Community);
    auto& doom = f.svc.addStoreKit("doom", "DOOM", FwTier::Official);
    doom.category = crosspad::FwCategory::Games;
    f.svc.addStoreVersion(doom, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addPackage("sampler", "1.0.0", "Sampler");

    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    CHECK(f.svc.uiTabV == "store");
    CHECK(f.svc.leases == 1);   // a shown Store holds the views' lease
    CHECK(f.svc.checks == 1);   // and checks the catalog
    f.tick(fw_store_view_refresh);
    f.tick(fw_store_view_refresh);

    // Music, official only: Drums and Sampler.
    CHECK(f.svc.uiItemsV == 2);
    CHECK(f.svc.uiStoreV == "ok");
    CHECK(f.svc.uiSelKey == "drums@2.0.0");   // official kits by name: Drums, Sampler
    CHECK(find_label(f.page, "Official") == nullptr);   // one section, no title over it
    CHECK(find_label(f.page, "Catalog of 2026-10-12") != nullptr);
    CHECK(find_label(f.page, "1.0.0 " LV_SYMBOL_OK) != nullptr);   // stable, and on the card
    CHECK(find_label(f.page, "DOOM") == nullptr);
    f.snapshot("fw_store");

    // The Community switch: the community kits in a section of their own.
    lv_obj_t* community = nullptr;
    for (uint32_t i = 0; i < lv_group_get_obj_count(f.group); ++i) {
        lv_obj_t* o = lv_group_get_obj_by_index(f.group, i);
        if (lv_obj_check_type(o, &lv_switch_class)) community = o;
    }
    REQUIRE(community != nullptr);
    lv_obj_add_state(community, LV_STATE_CHECKED);
    lv_obj_send_event(community, LV_EVENT_VALUE_CHANGED, nullptr);
    CHECK(f.svc.uiItemsV == 3);
    CHECK(find_label(f.page, "Official") != nullptr);
    CHECK(find_label(f.page, "Community") != nullptr);
    CHECK(find_label(f.page, "0.3.0 " LV_SYMBOL_WARNING) != nullptr);   // a community build
    f.snapshot("fw_store_community");

    // The Games shelf.
    lv_obj_t* games = find_label(f.page, "Games");
    REQUIRE(games != nullptr);
    lv_obj_send_event(lv_obj_get_parent(games), LV_EVENT_CLICKED, nullptr);
    CHECK(f.svc.uiItemsV == 1);
    CHECK(f.svc.uiSelKey == "doom@1.0.0");
    CHECK(lv_obj_has_state(lv_obj_get_parent(games), LV_STATE_CHECKED));
    f.snapshot("fw_store_games");

    fw_store_view_close();
    CHECK(f.svc.leases == 0);   // the lease goes with the tab

    // The shelf and the switch are where they were left; put them back for the next test.
    fw_store_view_build(f.page, f.group);
    f.tick(fw_store_view_refresh);
    CHECK(f.svc.uiItemsV == 1);
    lv_obj_send_event(lv_obj_get_parent(find_label(f.page, "Music")), LV_EVENT_CLICKED, nullptr);
    for (uint32_t i = 0; i < lv_group_get_obj_count(f.group); ++i) {
        lv_obj_t* o = lv_group_get_obj_by_index(f.group, i);
        if (!lv_obj_check_type(o, &lv_switch_class)) continue;
        lv_obj_remove_state(o, LV_STATE_CHECKED);
        lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, nullptr);
    }
    fw_store_view_close();
}

TEST_CASE("fw store: offline it keeps the cached catalog and says why", "[fw_views]") {
    FwFixture f;
    f.svc.storeData.fetched = 1791763200;
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.wifiAllowed = false;
    f.svc.wifiFailReason = crosspad::WifiFail::Disabled;

    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    f.tick(fw_store_view_refresh);
    f.tick(fw_store_view_refresh);
    CHECK(f.svc.checks == 0);
    CHECK(f.svc.uiItemsV == 1);
    CHECK(find_label(f.page, "Catalog of 2026-10-12 - WiFi is off - see Settings > WiFi") != nullptr);
    CHECK(f.svc.offers.empty());   // only no_mem offers network mode
    fw_store_view_close();

    f.svc.wifiFailReason = crosspad::WifiFail::NoMem;
    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    REQUIRE(f.svc.offers.size() == 1);
    CHECK(f.svc.offers[0] == crosspad_gui::kFwNetTabStore);
    fw_store_view_close();

    // Shown again a moment later (a tab flipped back): not asked again.
    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    CHECK(f.svc.offers.size() == 1);
    fw_store_view_close();
}

TEST_CASE("fw store: a catalog never fetched, or of another board", "[fw_views]") {
    FwFixture f;
    f.svc.storeLoad = crosspad::FwStoreLoad::Missing;
    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    f.tick(fw_store_view_refresh);
    f.tick(fw_store_view_refresh);
    CHECK(f.svc.uiItemsV == 0);
    CHECK(f.svc.uiStoreV == "missing");
    CHECK(find_label(f.page, "Never fetched") != nullptr);
    CHECK(find_label(f.page, "Nothing on this shelf yet") != nullptr);
    fw_store_view_close();

    f.svc.storeLoad = crosspad::FwStoreLoad::OtherBoard;
    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    f.tick(fw_store_view_refresh);
    f.tick(fw_store_view_refresh);
    CHECK(find_label(f.page, "Store unavailable - catalog of another board") != nullptr);
    fw_store_view_close();
}

TEST_CASE("fw updates: a row per kit with a newer version, Update installs the running kit's", "[fw_views]") {
    FwFixture f;
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addStoreVersion(k, "1.1.0", FwChannel::Stable, FwTier::Official);
    f.svc.addPackage("sampler", "1.0.0", "Sampler");
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "sampler-1.0.0", "sampler", "v1.0.0");

    fw_updates_view_build(f.page, f.group);
    fw_updates_view_shown();
    f.tick(fw_updates_view_refresh);
    f.tick(fw_updates_view_refresh);
    CHECK(f.svc.uiTabV == "updates");
    CHECK(f.svc.uiItemsV == 1);
    CHECK(find_label(f.page, "Running v1.2.0, checked 2026-10-12") != nullptr);
    CHECK(find_label(f.page, "Channel, check at startup") != nullptr);   // the Settings shortcut, not in network mode
    lv_obj_t* row = find_label(f.page, "1.0.0  " LV_SYMBOL_RIGHT "  1.1.0");
    REQUIRE(row != nullptr);
    lv_obj_t* update = find_label(lv_obj_get_parent(row), "Update");
    REQUIRE(update != nullptr);
    f.snapshot("fw_updates");

    CHECK(find_label(f.page, "THIS FIRMWARE") != nullptr);
    CHECK(find_label(f.page, "1 update") != nullptr);
    // Only apps this image registered: the build's table lists every app submodule on disk.
    CHECK(find_label(f.page, "0.24.3") == nullptr);
    lv_obj_t* all = find_label(f.page, "Update all");
    REQUIRE(all != nullptr);
    CHECK(lv_obj_has_flag(lv_obj_get_parent(all), LV_OBJ_FLAG_HIDDEN));   // one update: its own row is enough

    lv_obj_send_event(lv_obj_get_parent(update), LV_EVENT_CLICKED, nullptr);
    f.advance(1);   // an empty other slot asks nothing
    REQUIRE(f.svc.downloads.size() == 1);
    CHECK(f.svc.downloads[0] == "sampler@1.1.0+install");

    // The install lands in the other slot: the new version runs without a question.
    f.svc.busy = true;
    f.tick(fw_updates_view_refresh);
    f.svc.busy = false;
    f.svc.state = crosspad_gui::FwUpdaterState::ReadyToRestart;
    f.svc.targetKit = "sampler";
    f.svc.target = "1.1.0";
    f.svc.readyVersion = "1.1.0";
    f.tick(fw_updates_view_refresh);
    f.advance(1);
    REQUIRE(f.svc.flows.size() == 1);
    CHECK(f.svc.flows[0] == "switch");
    fw_updates_view_close();
}

TEST_CASE("fw updates: Update all downloads every kit, then installs and runs the running one", "[fw_views]") {
    FwFixture f;
    const char* kits[] = {"sampler", "doom", "pong"};
    for (const char* id : kits) {
        auto& k = f.svc.addStoreKit(id, id, FwTier::Official);
        f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official);
        f.svc.addStoreVersion(k, "1.1.0", FwChannel::Stable, FwTier::Official);
        f.svc.addPackage(id, "1.0.0", id);
    }
    f.svc.setSlot(0, FwSlotState::Confirmed, true, "pong-1.0.0", "pong", "v1.0.0");
    fw_updates_view_build(f.page, f.group);
    fw_updates_view_shown();
    f.tick(fw_updates_view_refresh);
    f.tick(fw_updates_view_refresh);
    CHECK(f.svc.uiItemsV == 3);
    lv_obj_t* all = find_label(f.page, "Update all");
    REQUIRE(all != nullptr);
    f.snapshot("fw_updates_all");
    lv_obj_send_event(lv_obj_get_parent(all), LV_EVENT_CLICKED, nullptr);

    // One job at a time: each starts once the one before has ended.
    for (int job = 0; job < 3; ++job) {
        REQUIRE(f.svc.downloads.size() == static_cast<size_t>(job + 1));
        const std::string& d = f.svc.downloads.back();
        const bool install = d.find("+install") != std::string::npos;
        f.svc.busy = true;
        f.tick(fw_updates_view_refresh);
        f.svc.busy = false;
        f.svc.targetKit = d.substr(0, d.find('@'));
        f.svc.target = "1.1.0";
        f.svc.state = install ? crosspad_gui::FwUpdaterState::ReadyToRestart : crosspad_gui::FwUpdaterState::Idle;
        f.tick(fw_updates_view_refresh);
    }
    REQUIRE(f.svc.downloads.size() == 3);
    CHECK(f.svc.downloads[0] == "doom@1.1.0");
    CHECK(f.svc.downloads[1] == "sampler@1.1.0");
    CHECK(f.svc.downloads[2] == "pong@1.1.0+install");   // the running kit last
    f.advance(1);
    REQUIRE(f.svc.flows.size() == 1);
    CHECK(f.svc.flows[0] == "switch");
    CHECK_FALSE(fw_actions_update_all_running());
    fw_updates_view_close();
}

/// Updates with doom, sampler and the running pong to update; slot B holds daw,
/// which is in no package on the card.
struct UpdateAllFixture : FwFixture {
    static constexpr const char* kLost = "Slot B holds daw v0.9.0, which is not on the SD card: it will be gone.";

    explicit UpdateAllFixture(FwTier tier = FwTier::Official) {
        const char* kits[] = {"sampler", "doom", "pong"};
        for (const char* id : kits) {
            const FwTier t = std::strcmp(id, "pong") == 0 ? tier : FwTier::Official;
            auto& k = svc.addStoreKit(id, id, t);
            svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, t);
            svc.addStoreVersion(k, "1.1.0", FwChannel::Stable, t);
            svc.addPackage(id, "1.0.0", id);
        }
        svc.setSlot(0, FwSlotState::Confirmed, true, "pong-1.0.0", "pong", "v1.0.0");
        svc.setSlot(1, FwSlotState::Confirmed, false, "", "daw", "v0.9.0");
        fw_updates_view_build(page, group);
        fw_updates_view_shown();
        tick(fw_updates_view_refresh);
        tick(fw_updates_view_refresh);
    }
    ~UpdateAllFixture() { fw_updates_view_close(); }

    void updateAll() {
        lv_obj_t* all = find_label(page, "Update all");
        REQUIRE(all != nullptr);
        lv_obj_send_event(lv_obj_get_parent(all), LV_EVENT_CLICKED, nullptr);
    }
    /// A dialog's button labelled `text`; the page's own buttons are not on the overlay layer.
    void press(const char* text) {
        lv_obj_t* b = card_button(text);
        REQUIRE(b != nullptr);
        lv_obj_send_event(b, LV_EVENT_CLICKED, nullptr);
        advance(1);
    }
    bool asked() { return find_label(crosspad_gui::getOverlayParent(), kLost, true) != nullptr; }
    /// Ends every job the batch starts, one at a time.
    void runJobs() {
        for (size_t job = 0; job < svc.downloads.size(); ++job) {
            const std::string d = svc.downloads[job];
            svc.busy = true;
            tick(fw_updates_view_refresh);
            svc.busy = false;
            svc.targetKit = d.substr(0, d.find('@'));
            svc.target = "1.1.0";
            svc.state = d.find("+install") != std::string::npos ? crosspad_gui::FwUpdaterState::ReadyToRestart
                                                                : crosspad_gui::FwUpdaterState::Idle;
            tick(fw_updates_view_refresh);
        }
        advance(1);
    }
};

TEST_CASE("fw updates: Update all asks before the other slot's only copy is overwritten", "[fw_views]") {
    UpdateAllFixture f;
    f.updateAll();
    REQUIRE(f.asked());
    f.tick(fw_updates_view_refresh);   // nothing starts behind the question
    CHECK(f.svc.downloads.empty());

    SECTION("Replace queues every update") {
        f.press("Replace");
        f.runJobs();
        CHECK(f.svc.downloads == std::vector<std::string>{"doom@1.1.0", "sampler@1.1.0", "pong@1.1.0+install"});
        CHECK(f.svc.flows == std::vector<std::string>{"switch"});
    }
    SECTION("Keep it leaves out the install and downloads the rest") {
        f.press("Keep it");
        f.runJobs();
        CHECK(f.svc.downloads == std::vector<std::string>{"doom@1.1.0", "sampler@1.1.0"});
        CHECK(f.svc.flows.empty());
    }
    SECTION("the power button's back queues nothing") {
        crosspad_gui::powerBack();
        f.advance(1);
        f.tick(fw_updates_view_refresh);
        CHECK_FALSE(f.asked());
        CHECK(f.svc.downloads.empty());
        CHECK_FALSE(fw_actions_update_all_running());
    }
    SECTION("closing the app queues nothing and leaves no dialog") {
        fw_actions_forget();
        f.advance(1);
        f.tick(fw_updates_view_refresh);
        CHECK_FALSE(f.asked());
        CHECK_FALSE(crosspad_gui::ui_back_has_overlay());
        CHECK(f.svc.downloads.empty());
        CHECK_FALSE(fw_actions_update_all_running());
    }
    SECTION("closing the app after the answer still queues nothing") {
        lv_obj_send_event(card_button("Replace"), LV_EVENT_CLICKED, nullptr);
        fw_actions_forget();
        f.advance(1);
        f.tick(fw_updates_view_refresh);
        CHECK(f.svc.downloads.empty());
        CHECK_FALSE(fw_actions_update_all_running());
    }
}

TEST_CASE("fw updates: Update all asks about the slot after the community warning", "[fw_views]") {
    UpdateAllFixture f(FwTier::Community);   // the running kit's update
    f.updateAll();
    CHECK_FALSE(f.asked());

    SECTION("accepted, the slot is asked about next") {
        lv_obj_t* yes = card_button("Update all");
        REQUIRE(yes != nullptr);
        lv_obj_send_event(yes, LV_EVENT_CLICKED, nullptr);
        fw_updates_view_refresh();   // between the two questions nothing starts
        CHECK(f.svc.downloads.empty());
        f.advance(1);
        REQUIRE(f.asked());
        f.press("Replace");
        CHECK(f.svc.downloads == std::vector<std::string>{"doom@1.1.0"});
    }
    SECTION("the power button's back queues nothing") {
        crosspad_gui::powerBack();
        f.advance(1);
        f.tick(fw_updates_view_refresh);
        CHECK_FALSE(f.asked());
        CHECK_FALSE(crosspad_gui::ui_back_has_overlay());
        CHECK(f.svc.downloads.empty());
        CHECK_FALSE(fw_actions_update_all_running());
    }
    SECTION("closing the app queues nothing and leaves no dialog") {
        fw_actions_forget();
        f.advance(1);
        f.tick(fw_updates_view_refresh);
        CHECK_FALSE(crosspad_gui::ui_back_has_overlay());
        CHECK(f.svc.downloads.empty());
        CHECK_FALSE(fw_actions_update_all_running());
    }
    SECTION("skipped, nothing would be lost and nothing more is asked") {
        f.press("Skip them");
        CHECK_FALSE(f.asked());
        CHECK(f.svc.downloads == std::vector<std::string>{"doom@1.1.0"});
    }
}

TEST_CASE("fw updates: up to date, no catalog, and network mode", "[fw_views]") {
    FwFixture f;
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addPackage("sampler", "1.0.0", "Sampler");
    fw_updates_view_build(f.page, f.group);
    f.tick(fw_updates_view_refresh);
    f.tick(fw_updates_view_refresh);
    CHECK(find_label(f.page, "Up to date") != nullptr);
    fw_updates_view_close();

    f.svc.storeLoad = crosspad::FwStoreLoad::Missing;
    f.svc.netMode = true;
    fw_updates_view_build(f.page, f.group);
    f.tick(fw_updates_view_refresh);
    f.tick(fw_updates_view_refresh);
    CHECK(find_label(f.page, "No catalog yet") != nullptr);
    CHECK(find_label(f.page, "Channel, check at startup") == nullptr);
    fw_updates_view_close();
}

TEST_CASE("fw kit card: the buttons are fwCardPlan's", "[fw_views]") {
    FwFixture f;
    f.svc.detailData.appCount = 0;
    std::snprintf(f.svc.detailData.description, sizeof f.svc.detailData.description, "Drums and samples.");
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official);
    f.svc.addStoreVersion(k, "1.1.0", FwChannel::Stable, FwTier::Official);
    fw_store_view_build(f.page, f.group);   // a host keeps the views' data open
    f.tick(fw_store_view_refresh);

    SECTION("a catalog version not on the card: Download and Install") {
        FwTarget t{};
        std::snprintf(t.kit, sizeof t.kit, "sampler");
        std::snprintf(t.version, sizeof t.version, "1.1.0");
        crosspad_gui::setOverlayParent(f.screen);   // on the screen, so a snapshot shows it
        fw_kit_card_open(t, crosspad_gui::kFwNetTabStore);
        f.tick(fw_store_view_refresh);
        f.tick(fw_store_view_refresh);
        REQUIRE(fw_kit_card_is_open());
        CHECK(f.svc.uiCardV == "sampler@1.1.0");
        CHECK(shown(card_button("Download")));
        CHECK(shown(card_button("Install and run")));
        CHECK_FALSE(shown(card_button("Delete from card")));
        CHECK_FALSE(shown(card_button("Run")));
        CHECK(find_label(f.screen, "Drums and samples.") != nullptr);
        CHECK(find_label(f.screen, "Older versions (1)") != nullptr);
        f.snapshot("fw_kit_card");
        fw_kit_card_close();
        CHECK(f.svc.uiCardV == "-");
    }
    SECTION("an image the other slot rolled back: try the slot again, or reinstall") {
        f.svc.addPackage("sampler", "1.0.0", "Sampler");
        f.svc.setSlot(1, FwSlotState::RolledBack, false, "sampler-1.0.0", "sampler", "v1.0.0");
        fw_views_slots_invalidate();   // the slots are read again after a flow or an install, as here
        f.svc.scanLibrary();
        f.tick(fw_store_view_refresh);
        FwTarget t{};
        std::snprintf(t.kit, sizeof t.kit, "sampler");
        std::snprintf(t.version, sizeof t.version, "1.0.0");
        std::snprintf(t.pkg, sizeof t.pkg, "sampler-1.0.0");
        fw_kit_card_open(t, crosspad_gui::kFwNetTabStore);
        f.tick(fw_store_view_refresh);
        REQUIRE(fw_kit_card_is_open());
        CHECK(shown(card_button("Try this slot again")));
        CHECK(shown(card_button("Reinstall")));
        CHECK(shown(card_button("Pin")));
        lv_obj_t* del = card_button("Delete from card");
        CHECK(shown(del));
        CHECK(lv_obj_has_state(del, LV_STATE_DISABLED));   // still in a slot: never deleted
        CHECK(find_label(crosspad_gui::getOverlayParent(), "In slot B - it did not start last time") != nullptr);
    }
    SECTION("a pinned package is not offered Delete; Unpin writes the card") {
        f.svc.addPackage("sampler", "1.0.0", "Sampler").pinned = true;
        f.svc.scanLibrary();
        f.tick(fw_store_view_refresh);
        FwTarget t{};
        std::snprintf(t.kit, sizeof t.kit, "sampler");
        std::snprintf(t.version, sizeof t.version, "1.0.0");
        std::snprintf(t.pkg, sizeof t.pkg, "sampler-1.0.0");
        fw_kit_card_open(t, crosspad_gui::kFwNetTabStore);
        f.tick(fw_store_view_refresh);
        REQUIRE(fw_kit_card_is_open());
        CHECK_FALSE(shown(card_button("Delete from card")));
        lv_obj_t* unpin = card_button("Unpin");
        REQUIRE(shown(unpin));
        lv_obj_send_event(unpin, LV_EVENT_CLICKED, nullptr);
        REQUIRE(f.svc.pins.size() == 1);
        CHECK(f.svc.pins[0] == "sampler-1.0.0=0");
        f.tick(fw_store_view_refresh);
        CHECK(shown(card_button("Delete from card")));
        // Each key holds its text: a row too narrow for all of them wraps.
        lv_obj_update_layout(crosspad_gui::getOverlayParent());
        lv_obj_t* row = lv_obj_get_parent(card_button("Delete from card"));
        int keys = 0;
        for (uint32_t i = 0; i < lv_obj_get_child_count(row); ++i) {
            lv_obj_t* b = lv_obj_get_child(row, static_cast<int32_t>(i));
            if (!shown(b)) continue;
            ++keys;
            INFO(lv_label_get_text(lv_obj_get_child(b, 0)));
            CHECK(lv_obj_get_width(lv_obj_get_child(b, 0)) <= lv_obj_get_content_width(b));
        }
        CHECK(keys >= 3);
    }
    fw_store_view_close();
}

TEST_CASE("fw store: icons only for the tiles in view, given back when the tab closes", "[fw_views]") {
    FwFixture f;
    f.svc.iconsValid = true;
    char kit[8];
    for (int i = 0; i < 12; ++i) {
        std::snprintf(kit, sizeof kit, "kit%02d", i);
        auto& k = f.svc.addStoreKit(kit, kit, FwTier::Official);
        f.svc.addStoreVersion(k, "1.0.0", FwChannel::Stable, FwTier::Official, true);
    }
    fw_store_view_build(f.page, f.group);
    fw_store_view_shown();
    f.tick(fw_store_view_refresh);   // the catalog lands, the visible tiles ask
    f.tick(fw_store_view_refresh);   // the icons land
    CHECK(f.svc.uiItemsV == 12);
    CHECK(f.svc.iconsHeld == 6);   // two rows of three
    fw_store_view_close();
    CHECK(f.svc.iconsHeld == 0);
}

TEST_CASE("fw app: a tab button's click builds that page and closes the one left", "[fw_views]") {
    FwFixture f;
    static lv_group_t* s_home;
    static int s_tails;
    s_home = f.group;
    s_tails = 0;
    static const crosspad_gui::FwAppHooks hooks = {
        [](lv_obj_t* page, lv_group_t* group, lv_obj_t** tail, size_t cap) -> size_t {
            ++s_tails;
            lv_obj_t* close = lv_button_create(page);
            lv_group_add_obj(group, close);
            if (cap) tail[0] = close;
            return cap ? 1 : 0;
        },
        nullptr, nullptr, [] { return s_home; }};
    App app(f.screen, "Firmware", nullptr,
            [](lv_obj_t* parent, App* a) { return crosspad_gui::fw_app_create(parent, a, hooks); },
            crosspad_gui::fw_app_destroy);
    app.start(f.screen);
    CHECK(f.svc.uiHostV == "app");
    CHECK(f.svc.uiTabV == "store");
    CHECK(crosspad_gui::fw_app_container() == f.screen);
    CHECK(f.svc.leases == 1);

    lv_obj_t* tabs = lv_obj_get_child(app.getAppContainer(), 0);
    lv_obj_t* bar = lv_tabview_get_tab_bar(tabs);
    lv_obj_t* content = lv_tabview_get_content(tabs);
    CHECK(lv_obj_get_child_count(bar) == 2);   // Store, Updates: what is on the card is in More
    lv_obj_send_event(lv_obj_get_child(bar, 1), LV_EVENT_CLICKED, nullptr);
    f.advance(kTickMs);
    CHECK(lv_obj_get_child_count(lv_obj_get_child(content, 0)) == 0);   // the Store page went
    f.advance(kTickMs);
    CHECK(f.svc.uiTabV == "updates");
    CHECK(s_tails == 1);   // the platform's block ends the Updates tab
    CHECK(f.svc.leases == 1);   // the Store let go, the Updates tab holds it

    app.destroyApp();
    f.advance(kTickMs);
    CHECK(f.svc.leases == 0);
    CHECK(f.svc.uiTabV == "-");
    CHECK(crosspad_gui::fw_app_container() == nullptr);
    CHECK(lv_indev_get_group(f.gui.encoder) == f.group);
}

TEST_CASE("fw app: a root deleted with the screen tears the app down and frees nothing twice", "[fw_views]") {
    FwFixture f;
    f.svc.iconsValid = true;
    f.svc.addPackage("sampler", "1.1.0", "Sampler");
    auto& k = f.svc.addStoreKit("sampler", "Sampler", FwTier::Official);
    f.svc.addStoreVersion(k, "1.2.0", FwChannel::Stable, FwTier::Official);
    static lv_group_t* s_home;
    static int s_tailsBuilt, s_tailsDeleted, s_tailsForgotten;
    s_home = f.group;
    s_tailsBuilt = s_tailsDeleted = s_tailsForgotten = 0;
    static const crosspad_gui::FwAppHooks hooks = {
        [](lv_obj_t* page, lv_group_t* group, lv_obj_t** tail, size_t cap) -> size_t {
            ++s_tailsBuilt;
            lv_obj_t* close = lv_button_create(page);
            lv_group_add_obj(group, close);
            if (cap) tail[0] = close;
            return cap ? 1 : 0;
        },
        [](bool deleteBlock) { ++(deleteBlock ? s_tailsDeleted : s_tailsForgotten); },
        nullptr, [] { return s_home; }};
    App app(f.screen, "Firmware", nullptr,
            [](lv_obj_t* parent, App* a) { return crosspad_gui::fw_app_create(parent, a, hooks); },
            crosspad_gui::fw_app_destroy);

    // Each tab in turn, the root lost while that tab is up.
    for (int tab = 0; tab < 2; ++tab) {
        app.start(f.screen);
        lv_obj_t* tabs = lv_obj_get_child(app.getAppContainer(), 0);
        if (tab > 0) lv_obj_send_event(lv_obj_get_child(lv_tabview_get_tab_bar(tabs), tab), LV_EVENT_CLICKED, nullptr);
        f.advance(kTickMs);
        f.advance(kTickMs);   // the scan and the catalog land, icons are asked and arrive
        REQUIRE(f.svc.opens > f.svc.closes);

        lv_obj_clean(f.screen);   // a launcher rebuild takes the app's tree with it
        CHECK_FALSE(app.isStarted());
        CHECK(f.svc.opens == f.svc.closes);   // every view let go of the data
        CHECK(f.svc.leases == 0);
        CHECK(f.svc.iconsHeld == 0);
        CHECK(f.svc.uiTabV == "-");
        CHECK(crosspad_gui::fw_app_container() == nullptr);
        CHECK(lv_indev_get_group(f.gui.encoder) == f.group);

        // Nothing points into the freed tree: the views' refreshes and the
        // app's timer find no root, and async deletes queued for it are gone.
        fw_store_view_refresh();
        fw_updates_view_refresh();
        f.advance(kTickMs);
        f.page = nullptr;
    }
    CHECK(s_tailsBuilt == 1);
    CHECK(s_tailsForgotten == 2);   // every root-less teardown forgets the block, built or not
    CHECK(s_tailsDeleted == 0);

    app.start(f.screen);   // and it starts again as new
    f.advance(kTickMs);
    CHECK(f.svc.uiTabV == "store");
    CHECK(f.svc.uiItemsV == 1);
    app.destroyApp();
    f.advance(kTickMs);
    CHECK(f.svc.opens == f.svc.closes);
}
