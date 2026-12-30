// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/file_explorer.h"
#include "crosspad-gui/styles/styles.h"
#include "crosspad/platform/PlatformServices.hpp"
#include "crosspad/platform/PosixFileSystem.hpp"
#include "crosspad/util/HeapRoom.hpp"
#include "gui_test_platform.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

/// A card with one kits folder: a kit folder, a hidden one and a loose sample.
class CardFs final : public crosspad::PosixFileSystem {
public:
    std::vector<std::string> listed;
    bool kitAGone = false;   ///< the card changed: kits/A is not there any more

    bool list(const char* dir, EntryFn each, void* ctx) override {
        listed.emplace_back(dir);
        if (kitAGone && std::string(dir) == "/card/crosspad/kits/A") return false;
        if (std::string(dir) != "/card/crosspad/kits") return true;
        each(ctx, "A", true);
        each(ctx, ".fx", true);
        each(ctx, "kick.wav", false);
        return true;
    }
};

/// A card root with the crosspad folder and a WAV dropped there from a
/// computer; /crosspad/recordings holds two takes and a sample-pack folder the
/// user copied in beside them.
class LooseFs final : public crosspad::PosixFileSystem {
public:
    bool list(const char* dir, EntryFn each, void* ctx) override {
        const std::string d(dir);
        if (d == "/card" || d == "/card/") {
            each(ctx, "crosspad", true);
            each(ctx, "loop.wav", false);
        } else if (d == "/card/crosspad") {
            each(ctx, "recordings", true);
            each(ctx, "kits", true);
        } else if (d == "/card/crosspad/recordings") {
            each(ctx, "rec_002.wav", false);
            each(ctx, "pack", true);
            each(ctx, "notes.txt", false);
            each(ctx, "rec_001.wav", false);
        } else if (d == "/card/crosspad/recordings/pack") {
            each(ctx, "snare.wav", false);
        }
        return true;
    }
};

void on_load(lv_event_t*) {}

/// A card whose folder @p dir holds @p count entries named "<prefix>NNN",
/// handed out last first -- the order a card's directory is in is not the
/// order anyone reads it in.
class BigFolderFs final : public crosspad::PosixFileSystem {
public:
    std::string dir;
    std::string prefix;
    std::string ext;
    bool folders = false;
    int count = 0;

    bool list(const char* d, EntryFn each, void* ctx) override {
        if (std::string(d) != dir) return true;
        for (int i = count - 1; i >= 0; --i) {
            char name[32];
            std::snprintf(name, sizeof(name), "%s%03d%s", prefix.c_str(), i, ext.c_str());
            each(ctx, name, folders);
        }
        return true;
    }
};

/// The explorer's two panes, left then right: its lv_list children.
std::vector<lv_obj_t*> panes(lv_obj_t* explorer) {
    std::vector<lv_obj_t*> out;
    for (uint32_t i = 0; i < lv_obj_get_child_count(explorer); ++i) {
        lv_obj_t* c = lv_obj_get_child(explorer, (int32_t)i);
        if (lv_obj_check_type(c, &lv_list_class)) out.push_back(c);
    }
    return out;
}

/// What row @p i of @p list says.
std::string row_text(lv_obj_t* list, uint32_t i) {
    lv_obj_t* row = lv_obj_get_child(list, (int32_t)i);
    lv_obj_t* label = row ? lv_obj_get_child(row, -1) : nullptr;
    return label ? lv_label_get_text(label) : std::string();
}

/// Long enough, in small steps, for every row of a page to have gone up: the
/// rows are built a chunk per timer tick.
void settle(guitest::GuiFixture& f) {
    for (int i = 0; i < 100; ++i) f.advance(20);
}

void click(lv_obj_t* list, uint32_t i) {
    lv_obj_send_event(lv_obj_get_child(list, (int32_t)i), LV_EVENT_CLICKED, nullptr);
}

} // namespace

TEST_CASE("file explorer: lists the platform's storage path, rows keep the card path", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    CardFs card;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load);
    REQUIRE(explorer);
    f.advance(1000);

    REQUIRE_FALSE(card.listed.empty());
    CHECK(card.listed.front() == "/card/crosspad/kits");
    CHECK(GetCurrentFolder().path == "/crosspad/kits");

    /* A folder highlighted on the left is listed on the right: by the row's
     * path, which is the card path the explorer was opened on plus the name. */
    lv_group_t* group = lv_indev_get_group(f.gui.encoder);
    /* A, kick.wav, the footer, "Go back..." and round to A again. */
    for (int i = 0; i < 8 && card.listed.size() < 2; ++i) {
        lv_group_focus_next(group);
        f.advance(300);
    }
    REQUIRE(card.listed.size() == 2);
    CHECK(card.listed[1] == "/card/crosspad/kits/A");
    for (const std::string& dir : card.listed) CHECK(dir.find(".fx") == std::string::npos);

    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: a big folder is listed by name, forty rows a page", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    BigFolderFs card;
    card.dir = "/card/crosspad/recordings";
    card.prefix = "rec_";
    card.ext = ".wav";
    card.count = 100;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/recordings", on_load);
    REQUIRE(explorer);
    settle(f);
    const std::vector<lv_obj_t*> p = panes(explorer);
    REQUIRE(p.size() == 2);
    lv_obj_t* left = p[0];

    /* A leaf: the takes on the left, by name, the way back above them and
     * the rest of the folder below. */
    REQUIRE(lv_obj_get_child_count(left) == 1 + 40 + 1);
    CHECK(row_text(left, 1) == "rec_000.wav");
    CHECK(row_text(left, 40) == "rec_039.wav");
    CHECK(row_text(left, 41) == "60 more");

    click(left, 41);
    settle(f);
    REQUIRE(lv_obj_get_child_count(left) == 1 + 1 + 40 + 1);
    CHECK(row_text(left, 1) == "earlier");
    CHECK(row_text(left, 2) == "rec_040.wav");
    CHECK(row_text(left, 42) == "20 more");

    click(left, 42);
    settle(f);
    REQUIRE(lv_obj_get_child_count(left) == 1 + 1 + 20);
    CHECK(row_text(left, 2) == "rec_080.wav");

    /* A take on the last page is the one picked, by its card path. */
    click(left, 2);
    CHECK(GetCurrentFile().path == "/crosspad/recordings/rec_080.wav");

    click(left, 1);
    settle(f);
    CHECK(row_text(left, 2) == "rec_040.wav");

    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: a folder too big for the memory left is an empty one", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    BigFolderFs card;
    card.dir = "/card/crosspad/recordings";
    card.prefix = "rec_";
    card.ext = ".wav";
    card.count = 100;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    /* Room for the first names, not for the thirty-third: the listing stops
     * halfway, and half a folder must not pass for all of it. */
    static int asked;
    asked = 0;
    crosspad::heapRoomForTest() = [](size_t) { return ++asked <= 2; };
    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/recordings", on_load);
    settle(f);
    crosspad::heapRoomForTest() = nullptr;
    CHECK(asked > 2);
    REQUIRE(explorer);
    for (lv_obj_t* pane : panes(explorer)) {
        for (uint32_t i = 0; i < lv_obj_get_child_count(pane); ++i) CHECK(row_text(pane, i).rfind("rec_", 0) != 0);
    }
    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: back out of a folder lands on its row, on its page", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    BigFolderFs card;
    card.dir = "/card/crosspad/kits";
    card.prefix = "KIT";
    card.folders = true;
    card.count = 50;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load);
    REQUIRE(explorer);
    settle(f);
    lv_obj_t* left = panes(explorer)[0];
    REQUIRE(row_text(left, 41) == "10 more");
    click(left, 41);
    settle(f);
    REQUIRE(row_text(left, 7) == "KIT045");

    /* Into KIT045 (a long press enters a folder on the left), then back. */
    lv_obj_send_event(lv_obj_get_child(left, 7), LV_EVENT_LONG_PRESSED, nullptr);
    settle(f);
    CHECK(GetCurrentFolder().path == "/crosspad/kits/KIT045");
    click(left, 0);
    settle(f);

    CHECK(GetCurrentFolder().path == "/crosspad/kits");
    CHECK(row_text(left, 1) == "earlier");
    lv_group_t* group = lv_indev_get_group(f.gui.encoder);
    lv_obj_t* focused = lv_group_get_focused(group);
    REQUIRE(focused);
    CHECK(lv_obj_get_parent(focused) == left);
    CHECK(lv_obj_get_index(focused) == 7);

    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: back out of a folder below the fold scrolls to its row", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    BigFolderFs card;
    card.dir = "/card/crosspad/kits";
    card.prefix = "KIT";
    card.folders = true;
    card.count = 30;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load);
    REQUIRE(explorer);
    settle(f);
    lv_obj_t* left = panes(explorer)[0];
    lv_group_t* group = lv_indev_get_group(f.gui.encoder);

    /* Row 9 goes up with the first chunk, in the call that lists the folder;
     * row 21 two timer ticks later. Both are below what the pane shows. */
    for (const uint32_t rowAt : {9u, 21u}) {
        char name[16];
        std::snprintf(name, sizeof(name), "KIT%03u", (unsigned)(rowAt - 1));
        CAPTURE(name);
        REQUIRE(row_text(left, rowAt) == name);

        /* Into the folder (a long press enters one on the left), then back. */
        lv_obj_send_event(lv_obj_get_child(left, (int32_t)rowAt), LV_EVENT_LONG_PRESSED, nullptr);
        settle(f);
        REQUIRE(GetCurrentFolder().path == std::string("/crosspad/kits/") + name);
        click(left, 0);
        settle(f);
        REQUIRE(GetCurrentFolder().path == "/crosspad/kits");

        lv_obj_t* focused = lv_group_get_focused(group);
        REQUIRE(focused);
        REQUIRE(lv_obj_get_parent(focused) == left);
        CHECK(lv_obj_get_index(focused) == (int32_t)rowAt);

        /* The highlighted row is one the pane shows, whole. */
        lv_area_t row, box;
        lv_obj_get_coords(focused, &row);
        lv_obj_get_coords(left, &box);
        CAPTURE(row.y1, row.y2, box.y1, box.y2, lv_obj_get_scroll_y(left));
        CHECK(row.y1 >= box.y1);
        CHECK(row.y2 <= box.y2);
    }

    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: each app opens it where it left it", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    CardFs card;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load, nullptr, "appA");
    REQUIRE(explorer);
    settle(f);
    lv_obj_t* left = panes(explorer)[0];
    REQUIRE(row_text(left, 1) == "A");
    lv_obj_send_event(lv_obj_get_child(left, 1), LV_EVENT_LONG_PRESSED, nullptr);   // into A
    settle(f);
    REQUIRE(GetCurrentFolder().path == "/crosspad/kits/A");
    lv_obj_delete(explorer);
    f.advance(10);

    /* The same app: back in A. */
    explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load, nullptr, "appA");
    REQUIRE(explorer);
    settle(f);
    CHECK(GetCurrentFolder().path == "/crosspad/kits/A");
    lv_obj_delete(explorer);
    f.advance(10);

    /* Another app, and a caller that remembers nothing: where they ask. */
    explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load, nullptr, "appB");
    REQUIRE(explorer);
    CHECK(GetCurrentFolder().path == "/crosspad/kits");
    lv_obj_delete(explorer);
    f.advance(10);
    explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load);
    REQUIRE(explorer);
    CHECK(GetCurrentFolder().path == "/crosspad/kits");
    lv_obj_delete(explorer);
    f.advance(10);

    /* A folder that is gone: where the app asks, not an empty listing. */
    card.kitAGone = true;
    explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/kits", on_load, nullptr, "appA");
    REQUIRE(explorer);
    settle(f);
    CHECK(GetCurrentFolder().path == "/crosspad/kits");
    CHECK(row_text(panes(explorer)[0], 1) == "A");
    lv_obj_delete(explorer);
    f.advance(10);
}

TEST_CASE("file explorer: files beside a folder are listed after it", "[file_explorer]") {
    guitest::GuiFixture f;
    initStyles();
    LooseFs card;
    crosspad::getPlatformServices().setFileSystem(&card);
    f.gui.storageRoot = "/card";

    lv_obj_t* explorer = lv_CreateFileExplorer(f.screen, FILTER_AUDIO, "/crosspad/recordings", on_load);
    REQUIRE(explorer);
    settle(f);
    const std::vector<lv_obj_t*> p = panes(explorer);
    REQUIRE(p.size() == 2);
    lv_obj_t* left = p[0];
    lv_obj_t* right = p[1];

    /* The takes stay on the left beside the pack folder: folders first, then
     * the filter's files, each by name; notes.txt is not audio. */
    REQUIRE(lv_obj_get_child_count(left) == 1 + 3);
    CHECK(row_text(left, 0) == "Go back...");
    CHECK(row_text(left, 1) == "pack");
    CHECK(row_text(left, 2) == "rec_001.wav");
    CHECK(row_text(left, 3) == "rec_002.wav");
    /* Opened on the folder, its contents on the right. */
    CHECK(row_text(right, 1) == "snare.wav");

    /* A take on the left is picked by its card path, and the right pane no
     * longer shows the folder the highlight left. */
    lv_group_focus_obj(lv_obj_get_child(left, 2));
    settle(f);
    CHECK(GetCurrentFile().path == "/crosspad/recordings/rec_001.wav");
    CHECK(lv_obj_get_child_count(right) == 0);
    click(left, 3);
    CHECK(GetCurrentFile().path == "/crosspad/recordings/rec_002.wav");

    /* Back on the folder: its contents come back on the right. */
    lv_group_focus_obj(lv_obj_get_child(left, 1));
    settle(f);
    REQUIRE(lv_obj_get_child_count(right) == 2);
    CHECK(row_text(right, 1) == "snare.wav");

    /* Up to the card root: a WAV dropped there is a row of its own. */
    click(left, 0);
    settle(f);
    click(left, 0);
    settle(f);
    REQUIRE(GetCurrentFolder().path == "/");
    REQUIRE(lv_obj_get_child_count(left) == 1 + 2);
    CHECK(row_text(left, 1) == "crosspad");
    CHECK(row_text(left, 2) == "loop.wav");
    click(left, 2);
    CHECK(GetCurrentFile().path == "/loop.wav");

    lv_obj_delete(explorer);
    f.advance(10);
}
