// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/components/file_explorer.h"
#include "crosspad-gui/components/nav_group.h"
#include "crosspad-gui/styles/styles.h"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/widgets/gui_helpers.h"
#include "crosspad-gui/widgets/footer_button.h"
#include "crosspad-gui/components/power_gesture.h"
#include "crosspad/platform/IFileSystem.hpp"
#include "crosspad/util/HeapRoom.hpp"
#include "crosspad-gui/components/ui_toast.h"

#include <vector>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <new>
#include <utility>

#include "crosspad-gui/platform/IGuiPlatform.h"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/twin/app_feed.h"

static lv_group_t * file_explorer_group = nullptr;
/* Two panes: the folders of the current directory on the left, and whatever
 * the highlighted one holds on the right. For picking a sample out of a kit
 * that is the whole job -- the old single list made you walk into a folder and
 * back out again to see what was in the next one. */
static lv_obj_t * itemList = NULL;      // left: folders (or files, in a leaf)
static lv_obj_t * fileList = NULL;      // right: what the highlighted folder holds
static lv_obj_t * loadButton = NULL;
static lv_obj_t * closeButton = NULL;

/// Rows carry (pane << 16 | index); these indices are the rows that are not
/// entries: the one that goes back, and the two that turn the page.
static constexpr size_t kBackRow    = 0xFFFF;
static constexpr size_t kEarlierRow = 0xFFFE;
static constexpr size_t kMoreRow    = 0xFFFD;

/* A pane shows a page of its listing at a time. A row costs a few kB of PSRAM
 * and a stop for the encoder: the recordings folder grows a take at a time
 * and a card of kits runs to eighty, and every row of them at once is what
 * ran the board out of PSRAM (see kBuildPsramFloor). Forty a page, as the
 * Recorder's own list had before it used this one. */
static constexpr size_t kPageRows = 40;
static size_t s_page[2] = {0, 0};
static int s_activePane = 0;            // which pane the encoder is walking

#define MAX_PATH_LEN 128

static crosspad_gui::FileItem currentFile;
// Set only on an explicit click. Reaching Load with the encoder walks focus
// back over the other entries, so focus-follows-selection would swap the pick
// for whatever it passed last.
static bool currentFilePinned = false;
static crosspad_gui::FileItem currentFolder;
static lv_subject_t Folder;

/* A directory as a pane holds it: every name in one block and a table of where
 * each starts, not a string a row. Allocations up to 64 B come from the
 * board's internal RAM, and a folder of a few hundred takes listed a string
 * each would empty it -- the same reason the sample tools' CardFolder is laid
 * out this way. */
namespace {
struct Listing {
    std::string           dir;      // the folder listed, as the explorer was given it
    std::string           names;    // every name, each ended by '\0'
    std::vector<uint32_t> offsets;  // where each name starts in names
    std::vector<bool>     folder;

    size_t      size() const { return offsets.size(); }
    bool        empty() const { return offsets.empty(); }
    const char* name(size_t i) const { return names.c_str() + offsets[i]; }
    bool        isFolder(size_t i) const { return folder[i]; }
    std::string path(size_t i) const {
        return !dir.empty() && dir.back() == '/' ? dir + name(i) : dir + "/" + name(i);
    }
    crosspad_gui::FileItem item(size_t i) const { return {path(i), name(i), isFolder(i)}; }
    void clear() { dir.clear(); names.clear(); offsets.clear(); folder.clear(); }
};
} // namespace

static Listing entries;      // the left pane's listing
static Listing subEntries;   // the right pane's listing
static std::string subFolderPath;                        // what the right pane shows

static bool alreadyOpened = false;
// The folder the explorer was opened on: the back gesture climbs out of
// subfolders down to it, and closes the explorer once there.
static std::string s_rootPath;
static uint32_t s_backToken = 0;

/* Where each caller left the explorer, by the name it opened it under, so the
 * next open goes back there: an app's own folder, not the last one any app
 * looked in. A handful of entries, kept while the board runs. */
static std::vector<std::pair<std::string, std::string>> s_lastFolders;
static std::string s_rememberAs;          // this open's name, "" = remember nothing

static const std::string * LastFolderOf(const std::string & who) {
    for (const auto & e : s_lastFolders) if (e.first == who) return &e.second;
    return nullptr;
}

static void RememberFolder(const std::string & who, const std::string & folder) {
    for (auto & e : s_lastFolders) {
        if (e.first == who) { e.second = folder; return; }
    }
    s_lastFolders.emplace_back(who, folder);
}
static FileFilter _fileFilter;

// Optional callbacks
static file_preview_cb_t s_previewCb = nullptr;
static file_scan_lifecycle_cb_t s_beforeScanCb = nullptr;
static file_scan_lifecycle_cb_t s_afterScanCb = nullptr;

// Debounced preview: FOCUSED fires per detent, and previewing each one floods
// the SD/audio path. The timer fires once the selection rests.
static lv_timer_t * s_previewTimer = nullptr;
static char         s_previewPath[MAX_PATH_LEN] = {0};

/* The right pane is a directory listing, and a listing is a card read on the
 * LVGL thread. Debounced for the same reason as the preview: spinning past ten
 * folders must not queue ten scans, only the one you stopped on. */
static lv_timer_t * s_subTimer = nullptr;
static char         s_subWanted[MAX_PATH_LEN] = {0};

static void previewTimer_cb(lv_timer_t * t) {
    lv_timer_pause(t); // one-shot per arming
    if (s_previewPath[0] && s_previewCb) {
        s_previewCb(s_previewPath);
    }
}

static void SchedulePreview(const char * path) {
    strncpy(s_previewPath, path, MAX_PATH_LEN - 1);
    s_previewPath[MAX_PATH_LEN - 1] = '\0';
    if (!s_previewTimer) s_previewTimer = lv_timer_create(previewTimer_cb, 220, nullptr);
    lv_timer_reset(s_previewTimer); // restart the window on each new focus
    lv_timer_resume(s_previewTimer);
}

static void UpdateFileList();
static void FocusPane(int pane);

/* @p path's entries, hidden ones left out, each named by @p path plus its
 * name: the platform's storagePath() is where the listing is read, never what
 * a row says. Out of memory halfway it is an empty listing. False when it
 * cannot be read. */
static bool ListDirectory(const std::string & path, Listing & out) {
    out.clear();
    out.dir = path;
    /* Asked every few names, for what that many of the longest add once every
     * buffer has doubled: a board has no exception to catch (HeapRoom.hpp). */
    constexpr size_t kStep = 16;
    constexpr size_t kLongestName = 256;
    bool room = true;
    const bool read = crosspad::getFileSystem().forEach(
        crosspad_gui::getGuiPlatform().storagePath(path), [&](const char * name, bool isDir) {
            if (!room || name[0] == '.') return;
            if (out.size() % kStep == 0 &&
                !crosspad::heapHasRoom(2 * (out.names.size() + sizeof(uint32_t) * out.size() + kStep * kLongestName))) {
                room = false;
                return;
            }
            out.offsets.push_back((uint32_t)out.names.size());
            out.names.append(name);
            out.names.push_back('\0');
            out.folder.push_back(isDir);
        });
    if (room) return read;
    out.clear();
    out.dir = path;
    return false;
}

/* A row is not cheap -- seven widgets, their styles, an entry in the encoder
 * group -- and a directory of seventy of them held the LVGL thread long enough
 * for the task watchdog to fire. They go up a chunk at a time now: the first
 * screenful is there at once and the rest arrives while the list is already
 * being used. */
static constexpr uint32_t kBuildTickMs = 10;
static constexpr size_t   kBuildChunk  = 8;
/* Per pane: the right one starts filling the moment the selection on the left
 * settles, which is while the left one may still be going up. One shared state
 * meant the left build was abandoned half-listed. */
/* Rows stop going up below this much free PSRAM, and a toast says how many of
 * the pane's are missing. The pad editor's explorer on a card of 86 kits, a
 * kit loaded, left the board 19.6 kB of PSRAM from 290 kB at the launcher, and
 * where that ran out first -- a kit loading under the boot's update check --
 * the row that did not fit was an LVGL assert. What is left keeps the screen
 * drawing; the rows that went up still work. */
static constexpr uint32_t kBuildPsramFloor = 40 * 1024;
static std::vector<uint16_t> s_buildOrder[2];
static size_t       s_buildNext[2]  = {0, 0};
static bool         s_buildRun[2]   = {false, false};
static lv_timer_t * s_buildTimer = nullptr;
/* Back up a level: the left row of the folder it came out of, focused once
 * that row has gone up (0 = none). */
static uint32_t     s_landRow = 0;

static void SubScanTimer_cb(lv_timer_t * t) {
    lv_timer_pause(t);
    if (!s_subWanted[0]) return;
    if (subFolderPath == s_subWanted) return;   // already on the right
    subFolderPath = s_subWanted;
    subEntries.clear();
    ListDirectory(subFolderPath, subEntries);
    UpdateFileList();
}

static void ScheduleSubScan(const std::string & path) {
    snprintf(s_subWanted, sizeof(s_subWanted), "%s", path.c_str());
    if (!s_subTimer) s_subTimer = lv_timer_create(SubScanTimer_cb, 180, nullptr);
    lv_timer_reset(s_subTimer);
    lv_timer_resume(s_subTimer);
}

void file_explorer_set_preview_callback(file_preview_cb_t cb) {
    s_previewCb = cb;
}

void file_explorer_set_scan_callbacks(file_scan_lifecycle_cb_t beforeScan,
                                       file_scan_lifecycle_cb_t afterScan) {
    s_beforeScanCb = beforeScan;
    s_afterScanCb = afterScan;
}

crosspad_gui::FileItem GetCurrentFile() { return currentFile; }
crosspad_gui::FileItem GetCurrentFolder() { return currentFolder; }

// Forward declarations
static bool IndexDirectory(const std::string & path);
static void UpdateEntriesList(const std::string & landOn = std::string());
static void UpdateFileList();
static void FocusPane(int pane);
static void ItemSelected_cb(lv_event_t * e);

static bool MatchesFilter(const std::string & filename) {
    if (_fileFilter == FILTER_NONE) return false;
    if (_fileFilter == FILTER_ALL) return true;

    std::string lower = filename;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

    auto endsWith = [&](const char * ext) {
        size_t extLen = strlen(ext);
        return lower.size() >= extLen && lower.compare(lower.size() - extLen, extLen, ext) == 0;
    };

    switch (_fileFilter) {
        case FILTER_AUDIO:
            return endsWith(".wav") || endsWith(".mp3");
        case FILTER_IMAGE:
            return endsWith(".png") || endsWith(".bmp") || endsWith(".gif");
        case FILTER_CONFIG:
            return endsWith(".txt") || endsWith(".json");
        default:
            return false;
    }
}

static void SetFolderTitle(const std::string & path) {
    std::string cropped;
    if (path.length() > 30) cropped = path.substr(path.length() - 30);
    else cropped = path;
    lv_subject_copy_string(&Folder, cropped.c_str());
}

// One level up, as far as the card's own root: "Go back..." used to stop at
// /crosspad, which put every sample anyone wanted to use inside that one
// folder. Samples live wherever they were dropped off a computer, so the whole
// card is reachable now -- the same ground the Recorder's browser covers. The
// start folder is still where the explorer opens, and the power gesture still
// closes it there rather than climbing (see explorerBack_cb); "/" is its own
// parent, so there is no climbing past it either.
static void GoUpOneLevel() {
    const std::string cameFrom = currentFolder.path;
    size_t pos = currentFolder.path.find_last_of('/');
    std::string newPath = (pos != std::string::npos) ? currentFolder.path.substr(0, pos) : "";
    currentFolder.path = newPath.empty() ? "/" : newPath;
    pos = currentFolder.path.find_last_of('/');
    currentFolder.name = (pos != std::string::npos) ? currentFolder.path.substr(pos + 1) : currentFolder.path;
    currentFilePinned = false;   // new listing, old pick is gone
    if (IndexDirectory(currentFolder.path)) {
        SetFolderTitle(currentFolder.path);
        UpdateEntriesList(cameFrom);
    }
}

// Close with nothing picked. Routed through the Load button because the owner
// hung its teardown (delete the explorer, take the encoder back, resume its
// timers) on that callback; a bare delete here would skip all of it.
static void CloseExplorer() {
    alreadyOpened = false;
    currentFile = {"", "", false};
    currentFilePinned = false;
    if (loadButton) lv_obj_send_event(loadButton, LV_EVENT_CLICKED, NULL);
}

/* The power button's short click, while the explorer is up: one folder level
 * per click, then out of the explorer — never straight out of the app, which
 * is what the framework fallback would have done from three levels deep. */
static bool explorerBack_cb(void *) {
    if (!alreadyOpened) return false;
    /* Out of the contents pane before out of the folder: the right pane is a
     * level of its own as far as the back button is concerned. */
    if (s_activePane == 1) {
        FocusPane(0);
        return true;
    }
    /* Climb only while the listing is *below* the folder the explorer was
     * opened on. The in-list "Go back..." can walk above it, all the way to the
     * card's root — and a rule of "not the start folder, so go up" would then
     * climb forever and never close the explorer. */
    const bool below = currentFolder.path.size() > s_rootPath.size() &&
                       currentFolder.path.compare(0, s_rootPath.size(), s_rootPath) == 0;
    if (below) {
        GoUpOneLevel();
        return true;
    }
    CloseExplorer();
    return true;
}

// ── Main creation ───────────────────────────────────────────────────────────

lv_obj_t * lv_CreateFileExplorer(lv_obj_t * parent, FileFilter fileFilter,
                                  const std::string & startPath,
                                  lv_event_cb_t cb, void * user_data,
                                  const char * rememberAs)
{
    if (alreadyOpened) return NULL;
    alreadyOpened = true;
    _fileFilter = fileFilter;
    currentFile = {"", "", false};
    currentFilePinned = false;
    s_rememberAs = rememberAs ? rememberAs : "";
    const std::string * last = s_rememberAs.empty() ? nullptr : LastFolderOf(s_rememberAs);
    currentFolder = {last ? *last : startPath, "", true};
    /* The back gesture still climbs to where the caller asked, then closes. */
    s_rootPath = startPath;

    file_explorer_group = crosspad_gui::nav_group_open();

    // PCT(100) ties to the parent's post-layout box rather than a stale
    // content_height; SCROLLABLE off so children cannot push past the bounds.
    //
    // FLOATING is what makes the two lines after it mean anything. Without it a
    // parent that lays its children out -- the Sampler's app container is a flex
    // column -- appends this under the ones already there and ignores the
    // set_pos: measured on the board, the lists began at y=156 and Close and
    // Load landed at y=297 on a 240 px screen, which is the missing bottom.
    // Floating takes the container out of the parent's layout, so "cover the
    // parent" is what it does, in a laid-out parent or a bare one. The
    // Recorder's own browser overlay has had this from the start.
    lv_obj_t * cont = lv_obj_create(parent);
    lv_obj_add_flag(cont, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(cont, 0, 0);
    lv_obj_add_style(cont, &styleAppContainer, 0);
    lv_obj_remove_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(cont, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_update_layout(cont);

    // Every deletion path: Load, Close, app exit, async wipe.
    lv_obj_add_event_cb(cont, [](lv_event_t *) {
        alreadyOpened = false;
        itemList = NULL;
        fileList = NULL;
        loadButton = NULL;
        closeButton = NULL;
        s_activePane = 0;
        entries.clear();
        subEntries.clear();
        subFolderPath.clear();
        if (s_previewTimer) {
            lv_timer_delete(s_previewTimer);
            s_previewTimer = nullptr;
        }
        /* An audition outlives no browser: no path means stop. */
        if (s_previewCb) s_previewCb(nullptr);
        if (s_subTimer) {
            lv_timer_delete(s_subTimer);
            s_subTimer = nullptr;
        }
        if (s_buildTimer) {
            lv_timer_delete(s_buildTimer);
            s_buildTimer = nullptr;
        }
        s_buildRun[0] = s_buildRun[1] = false;
        s_buildNext[0] = s_buildNext[1] = 0;
        s_buildOrder[0].clear();
        s_buildOrder[1].clear();
        if (!s_rememberAs.empty()) RememberFolder(s_rememberAs, currentFolder.path);
        s_rememberAs.clear();
        crosspad_gui::ui_back_remove(s_backToken);
        s_backToken = 0;
        crosspad_gui::nav_group_close(file_explorer_group);
    }, LV_EVENT_DELETE, NULL);

    // Subject for folder title
    static char buf1[MAX_PATH_LEN];
    static char buf2[MAX_PATH_LEN];
    lv_subject_init_string(&Folder, buf1, buf2, MAX_PATH_LEN, currentFolder.path.c_str());

    /* The list stops above the footer, so a long listing cannot displace the
     * buttons -- but how much room that leaves is measured, not assumed. A
     * fixed 144 px of list was right for one parent only, the app container,
     * and every other caller lost its footer off the bottom of whatever it
     * handed over: the Sampler's pad editor opens this over the app container
     * and the pitched editor over its own, and the two did not agree. */
    const int titleY    = 4;
    const int listY     = 28;
    const int listLR    = 8;
    const int contW     = cp_unscale(lv_obj_get_content_width(cont));
    const int btnW      = 90;
    const int btnGap    = 12;
    const int btnXOff   = (btnW + btnGap) / 2;

    // Absolute layout: no flex re-flow.
    lv_obj_set_layout(cont, LV_LAYOUT_NONE);
    const int titleW = contW - 2 * listLR;
    const int listW  = contW - 2 * listLR;
    const int titleX = (contW - titleW) / 2;
    const int listX  = (contW - listW) / 2;

    // Title label
    lv_obj_t * title = lv_label_create(cont);
    lv_label_bind_text(title, &Folder, NULL);
    lv_obj_add_style(title, &styleTitle, 0);
    lv_obj_set_size(title, CP_S(titleW), LV_SIZE_CONTENT);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(title, CP_S(titleX), CP_S(titleY));

    closeButton = lv_CreateFooterButton(cont, "Close", -btnXOff, [](lv_event_t *) {
        CloseExplorer();
    });
    lv_obj_set_width(closeButton, CP_S(btnW));

    loadButton = lv_CreateFooterButton(cont, "Load", btnXOff, cb, user_data);
    lv_obj_set_width(loadButton, CP_S(btnW));

    /* Where the footer actually landed, bottom-aligned in whatever height this
     * parent gave: the lists get what is left above it. */
    lv_obj_update_layout(cont);
    const int footerTop = cp_unscale(lv_obj_get_y(closeButton));
    int listH = footerTop - listY - 6;
    if (listH < 48) listH = 48;     // a parent too short to be comfortable still lists

    /* Two panes of equal width. The lists are not in the encoder group -- their
     * rows are, and only those of the pane being walked (see FocusPane). */
    const int paneGap = 6;
    const int paneW   = (listW - paneGap) / 2;
    auto makePane = [&](int x) {
        lv_obj_t * list = lv_list_create(cont);
        lv_obj_add_style(list, &styleFileExplorerList, 0);
        lv_obj_add_style(list, &styleFileExplorerScrollbar, LV_PART_SCROLLBAR);
        lv_obj_set_size(list, CP_S(paneW), CP_S(listH));
        lv_obj_set_pos(list, CP_S(x), CP_S(listY));
        /* The theme draws the border after the children, a second pass over the
         * whole list on every refresh, for one pixel of black on a dark
         * screen. */
        lv_obj_set_style_border_post(list, false, 0);
        lv_obj_set_style_pad_all(list, 0, 0);
        return list;
    };
    itemList = makePane(listX);
    fileList = makePane(listX + paneW + paneGap);

    s_backToken = crosspad_gui::ui_back_push(explorerBack_cb, nullptr);

    /* A folder remembered from before that cannot be read now -- another card,
     * a folder deleted -- is not where to open: where the caller asked is. */
    if (!IndexDirectory(currentFolder.path) && currentFolder.path != startPath) {
        currentFolder = {startPath, "", true};
        SetFolderTitle(startPath);
        IndexDirectory(startPath);
    }
    lv_async_call([](void *) {
        UpdateEntriesList();
    }, NULL);

    return cont;
}

// ── Directory scanning ──────────────────────────────────────────────────────

static bool IndexDirectory(const std::string & path) {
    if (s_beforeScanCb) s_beforeScanCb();

    entries.clear();
    bool ok = ListDirectory(path, entries);

    if (s_afterScanCb) s_afterScanCb();
    return ok;
}

// ── Update list UI ──────────────────────────────────────────────────────────

/// Row styling and wiring, shared by both panes. The tag is (pane << 16 | idx).
static void AttachRow(lv_obj_t * btn, int pane, size_t idx) {
    void * tag = (void *)(intptr_t)(((size_t)pane << 16) | (idx & 0xFFFF));
    lv_obj_add_event_cb(btn, ItemSelected_cb, LV_EVENT_CLICKED, tag);
    lv_obj_add_event_cb(btn, ItemSelected_cb, LV_EVENT_FOCUSED, tag);
    lv_obj_add_event_cb(btn, ItemSelected_cb, LV_EVENT_LONG_PRESSED, tag);
    /* The default theme grows a button on press and rings it on focus, both
     * animated (LV_THEME_DEFAULT_GROW, LV_THEME_DEFAULT_TRANSITION_TIME): a
     * transformed or outlined row stops covering its own area, which put
     * everything underneath back into the redraw.
     *
     * Neutralised with local values, never removed. Taking those styles out of
     * the object wholesale -- and blanking the transition pointer along with
     * them -- is what crashed the browser on entry. */
    lv_obj_set_style_transform_width(btn, 0, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(btn, 0, LV_STATE_PRESSED);
    lv_obj_set_style_outline_width(btn, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(btn, 0, LV_STATE_FOCUSED);
    /* Opaque, in the list's own colour: a transparent row covers nothing, so
     * every pixel of it was drawn through the list's background and the
     * container behind that. Same picture, one fill instead of three. */
    lv_obj_set_style_bg_color(btn, CROSSPAD_THEME_PRIMARY, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    /* Small rows, and the cost follows them down twice over: a shorter row is
     * fewer pixels to repaint when the selection lands on it, and a 10 px glyph
     * is about half the coverage of a 14 px one -- text is what this list
     * spends its time drawing. */
    lv_obj_set_style_text_font(btn, &lv_font_montserrat_10, 0);
    lv_obj_set_style_pad_ver(btn, CP_S(2), 0);
    lv_obj_set_style_pad_hor(btn, CP_S(4), 0);
    lv_obj_set_style_pad_column(btn, CP_S(4), 0);
    lv_obj_set_height(btn, CP_S(18));
    lv_obj_add_style(btn, &styleFileExplorerEntry, 0);
    lv_obj_add_style(btn, &styleFileExplorerEntrySelected, LV_STATE_FOCUSED);
    lv_obj_add_style(btn, &styleFileExplorerEntrySelected, LV_STATE_FOCUS_KEY);
    /* lv_button_create() sets SCROLL_ON_FOCUS itself and LVGL's version of it
     * animates the scroll -- every frame of that animation repaints the whole
     * list. Off; the focus handler brings the row into view in one step. */
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICK_FOCUSABLE);
}

/// Where @p path is in a pane's @p order, or npos.
static size_t OrderIndexOf(const std::vector<uint16_t> & order, const Listing & vec,
                           const std::string & path) {
    if (path.empty()) return std::string::npos;
    for (size_t k = 0; k < order.size(); ++k) {
        if (order[k] < vec.size() && vec.path(order[k]) == path) return k;
    }
    return std::string::npos;
}

static size_t PageBegin(int pane) { return s_page[pane] * kPageRows; }
static size_t PageEnd(int pane) {
    return std::min(s_buildOrder[pane].size(), PageBegin(pane) + kPageRows);
}
/// Rows above a page's first entry: the way back, and "earlier" past page one.
static uint32_t RowsAbove(int pane) { return s_page[pane] ? 2 : 1; }

/// Where the folder at @p path goes in the left pane -- its row, counting
/// "Go back..." as row 0 -- built yet or not; 0 when it is not on the page
/// shown.
static uint32_t LeftRowOf(const std::string & path) {
    const size_t k = OrderIndexOf(s_buildOrder[0], entries, path);
    if (k == std::string::npos || k < PageBegin(0) || k >= PageEnd(0)) return 0;
    return RowsAbove(0) + (uint32_t)(k - PageBegin(0));
}

/// Back up a level: focus the folder it came out of once its row is up --
/// unless the encoder has moved on from "Go back..." meanwhile.
static void LandIfBuilt() {
    if (!s_landRow || !itemList || !file_explorer_group) return;
    if (lv_obj_get_child_count(itemList) <= s_landRow) return;
    lv_obj_t * row = lv_obj_get_child(itemList, s_landRow);
    s_landRow = 0;
    lv_obj_t * focused = lv_group_get_focused(file_explorer_group);
    if (focused && focused != lv_obj_get_child(itemList, 0)) return;
    lv_group_focus_obj(row);
}

/// Hand the encoder the rows of one pane, plus the two footer buttons.
///
/// Only the active pane's rows are in the group: with seventy kits on the left,
/// walking through all of them to reach the contents on the right would be no
/// better than the single list this replaced.
static void FocusPane(int pane) {
    s_activePane = pane;
    if (!file_explorer_group) return;

    lv_group_remove_all_objs(file_explorer_group);
    lv_obj_t * list = (pane == 0) ? itemList : fileList;
    uint32_t rows = list ? lv_obj_get_child_count(list) : 0;
    for (uint32_t i = 0; i < rows; ++i) {
        lv_group_add_obj(file_explorer_group, lv_obj_get_child(list, i));
    }
    if (closeButton) lv_group_add_obj(file_explorer_group, closeButton);
    if (loadButton)  lv_group_add_obj(file_explorer_group, loadButton);

    /* Past the row that only goes back: arriving on the contents pane should
     * put the encoder on the first thing in it, and coming back from it on
     * the folder whose contents those were -- not on "Go back...". */
    uint32_t landing = 0;
    if (pane == 1) landing = rows > 1 ? 1 : 0;
    else if (const uint32_t r = LeftRowOf(subFolderPath); r < rows) landing = r;
    if (rows > 0) lv_group_focus_obj(lv_obj_get_child(list, landing));
    else if (closeButton) lv_group_focus_obj(closeButton);
}

static const char * FilterSymbol() {
    switch (_fileFilter) {
        case FILTER_AUDIO:  return LV_SYMBOL_AUDIO;
        case FILTER_IMAGE:  return LV_SYMBOL_IMAGE;
        case FILTER_CONFIG: return LV_SYMBOL_SETTINGS;
        default:            return LV_SYMBOL_FILE;
    }
}

/// Put the footer buttons back after the rows, and whatever else is in the
/// group after them too: the transport bar's keys join every screen's group at
/// its end as soon as it has a member -- here after the first chunk of rows --
/// so the rows that went up later sat behind them, and the encoder reached the
/// top bar a dozen rows into the list. The group walks in add order. Run after
/// every chunk; it moves nothing once the order is right.
static void FooterLast() {
    if (!file_explorer_group) return;
    auto isRow = [](lv_obj_t * o) {
        lv_obj_t * p = o ? lv_obj_get_parent(o) : nullptr;
        return p && (p == itemList || p == fileList);
    };
    const uint32_t n = lv_group_get_obj_count(file_explorer_group);
    uint32_t lastRow = 0;
    bool anyRow = false;
    for (uint32_t i = 0; i < n; ++i) {
        if (isRow(lv_group_get_obj_by_index(file_explorer_group, i))) { lastRow = i; anyRow = true; }
    }
    std::vector<lv_obj_t *> tail;               // the bar's keys, in their order
    bool misplaced = false;
    for (uint32_t i = 0; i < n; ++i) {
        lv_obj_t * o = lv_group_get_obj_by_index(file_explorer_group, i);
        if (!o || isRow(o)) continue;
        if (anyRow && i < lastRow) misplaced = true;
        if (o != closeButton && o != loadButton) tail.push_back(o);
    }
    if (!misplaced) return;
    lv_obj_t * focused = lv_group_get_focused(file_explorer_group);
    if (closeButton) { lv_group_remove_obj(closeButton); lv_group_add_obj(file_explorer_group, closeButton); }
    if (loadButton)  { lv_group_remove_obj(loadButton);  lv_group_add_obj(file_explorer_group, loadButton); }
    for (lv_obj_t * o : tail) { lv_group_remove_obj(o); lv_group_add_obj(file_explorer_group, o); }
    if (focused && lv_group_get_focused(file_explorer_group) != focused) lv_group_focus_obj(focused);
}

/// One row at the end of a pane, in the encoder's walk when it is that pane's.
static lv_obj_t * AddRow(lv_obj_t * list, int pane, const char * icon, const char * text, size_t idx) {
    lv_obj_t * row = lv_list_add_button(list, icon, text);
    AttachRow(row, pane, idx);
    /* Appended in order, so the group order stays the row order. */
    if (pane == s_activePane && file_explorer_group) lv_group_add_obj(file_explorer_group, row);
    return row;
}

/// Fill one pane's rows a chunk at a time.
static void BuildChunk(int pane) {
    if (pane < 0 || pane > 1 || !s_buildRun[pane]) return;
    lv_obj_t * list = (pane == 0) ? itemList : fileList;
    if (!list) { s_buildRun[pane] = false; return; }
    const Listing & vec = (pane == 0) ? entries : subEntries;

    const char * fileSymbol = FilterSymbol();
    const size_t end = PageEnd(pane);
    size_t built = 0;
    bool starved = false;
    while (s_buildNext[pane] < end && built < kBuildChunk) {
        const crosspad_gui::HeapStats heap = crosspad_gui::getGuiPlatform().getHeapStats();
        /* A view of a CrossPad has the CrossPad's numbers here. */
        if (!crosspad_gui::app_feed::following() && heap.psram_total > 0 && heap.psram_free < kBuildPsramFloor) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Not enough memory: %u of %u shown",
                     (unsigned)(s_buildNext[pane] - PageBegin(pane)), (unsigned)(end - PageBegin(pane)));
            ui_toast_show(msg, 3000, UI_TOAST_WARNING);
            s_buildNext[pane] = end;
            starved = true;
            break;
        }
        const size_t idx = s_buildOrder[pane][s_buildNext[pane]++];
        if (idx >= vec.size()) continue;
        AddRow(list, pane, vec.isFolder(idx) ? LV_SYMBOL_DIRECTORY : fileSymbol, vec.name(idx), idx);
        ++built;
    }

    if (s_buildNext[pane] >= end && s_buildRun[pane]) {
        s_buildRun[pane] = false;
        /* The rest of the listing, a page further on: not when the page
         * itself ran out of memory, there is no room for more. */
        if (!starved && end < s_buildOrder[pane].size()) {
            char more[24];
            snprintf(more, sizeof(more), "%u more", (unsigned)(s_buildOrder[pane].size() - end));
            AddRow(list, pane, LV_SYMBOL_DOWN, more, kMoreRow);
        }
    }
    if (pane == s_activePane && (built || !s_buildRun[pane])) FooterLast();
    if (pane == 0 && built) LandIfBuilt();
}

static void BuildTimer_cb(lv_timer_t *) {
    BuildChunk(0);
    BuildChunk(1);
    if (!s_buildRun[0] && !s_buildRun[1] && s_buildTimer) lv_timer_pause(s_buildTimer);
}

/// a before b, by name, case left out: a card's directory is in the order the
/// files were written, which is no order to look for one in.
static bool NameBefore(const char * a, const char * b) {
    for (; *a && *b; ++a, ++b) {
        const int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return ca < cb;
    }
    return *b != 0;
}

/// Indices of what belongs in a pane: folders first, then the filter's files,
/// each by name.
static std::vector<uint16_t> PaneOrder(const Listing & vec, bool foldersOnly) {
    std::vector<uint16_t> order;
    order.reserve(vec.size());
    const size_t n = std::min<size_t>(vec.size(), kMoreRow);   // the indices above are rows of their own
    for (size_t i = 0; i < n; ++i) {
        if (vec.isFolder(i)) order.push_back((uint16_t)i);
    }
    const size_t folders = order.size();
    if (!foldersOnly && _fileFilter != FILTER_NONE) {
        for (size_t i = 0; i < n; ++i) {
            if (!vec.isFolder(i) && MatchesFilter(vec.name(i))) order.push_back((uint16_t)i);
        }
    }
    auto byName = [&](uint16_t a, uint16_t b) { return NameBefore(vec.name(a), vec.name(b)); };
    std::sort(order.begin(), order.begin() + folders, byName);
    std::sort(order.begin() + folders, order.end(), byName);
    return order;
}

/// Fill @p pane with page @p page of @p order, under the rows already in it.
static void StartBuild(int pane, std::vector<uint16_t> order, size_t page = 0) {
    if (pane < 0 || pane > 1) return;
    lv_obj_t * list = (pane == 0) ? itemList : fileList;
    s_buildOrder[pane] = std::move(order);
    const size_t pages = (s_buildOrder[pane].size() + kPageRows - 1) / kPageRows;
    s_page[pane] = pages ? std::min(page, pages - 1) : 0;
    s_buildNext[pane]  = PageBegin(pane);
    s_buildRun[pane]   = !s_buildOrder[pane].empty();
    if (s_page[pane] && list) AddRow(list, pane, LV_SYMBOL_UP, "earlier", kEarlierRow);
    BuildChunk(pane);                          // the first screenful, straight away
    if (!s_buildRun[pane]) { if (pane == s_activePane) FooterLast(); return; }
    if (!s_buildTimer) s_buildTimer = lv_timer_create(BuildTimer_cb, kBuildTickMs, nullptr);
    lv_timer_reset(s_buildTimer);
    lv_timer_resume(s_buildTimer);
}

/// The next or the previous page of a pane, the encoder on its first entry.
/// The left pane's highlight goes with its page, so the right one empties
/// until the new highlight has been listed.
static void TurnPage(int pane, int delta) {
    lv_obj_t * list = (pane == 0) ? itemList : fileList;
    if (!list || (delta < 0 && s_page[pane] == 0)) return;
    std::vector<uint16_t> order = std::move(s_buildOrder[pane]);
    const size_t page = s_page[pane] + delta;
    s_buildRun[pane] = false;
    lv_list_cleanup(list);
    lv_obj_scroll_to_y(list, 0, LV_ANIM_OFF);
    if (pane == 0) {
        subEntries.clear();
        subFolderPath.clear();
        s_buildRun[1] = false;
        s_buildOrder[1].clear();
        if (fileList) lv_list_cleanup(fileList);
        AttachRow(lv_list_add_button(list, LV_SYMBOL_LEFT, "Go back..."), 0, kBackRow);
    } else {
        AttachRow(lv_list_add_button(list, LV_SYMBOL_LEFT, "Folders"), 1, kBackRow);
    }
    FocusPane(pane);
    StartBuild(pane, std::move(order), page);
    if (lv_obj_get_child_count(list) > RowsAbove(pane)) {
        lv_group_focus_obj(lv_obj_get_child(list, (int32_t)RowsAbove(pane)));
    }
}

/// The right pane: what the folder highlighted on the left holds.
static void UpdateFileList() {
    if (!fileList) return;
    lv_list_cleanup(fileList);
    lv_obj_scroll_to_y(fileList, 0, LV_ANIM_OFF);   // the old listing's offset would hide the first rows

    if (subEntries.empty()) {
        if (!subFolderPath.empty()) {
            lv_obj_t * empty = lv_list_add_text(fileList, "empty");
            lv_obj_set_style_text_font(empty, &lv_font_montserrat_10, 0);
        }
        if (s_activePane == 1) FocusPane(0);   // nothing here to walk
        return;
    }

    /* A way back to the folders that does not need the power button. */
    lv_obj_t * back = lv_list_add_button(fileList, LV_SYMBOL_LEFT, "Folders");
    AttachRow(back, 1, kBackRow);
    if (s_activePane == 1) FocusPane(1);   // the rows it was walking are gone
    StartBuild(1, PaneOrder(subEntries, false));
}

/// Empty the right pane: a file highlighted on the left is not a folder to
/// look into.
static void ClearContentsPane() {
    s_subWanted[0] = '\0';
    if (s_subTimer) lv_timer_pause(s_subTimer);
    s_buildRun[1] = false;
    s_buildOrder[1].clear();
    subEntries.clear();
    subFolderPath.clear();
    if (fileList) lv_list_cleanup(fileList);
}

/// The left pane: the folders here, then the filter's files. Folders alone
/// used to be listed once there was one: a sample pack copied into the
/// recordings hid every take beside it, and a WAV at the card root was in no
/// row at all (the right pane lists a folder's contents, never the current
/// folder's own files).
static void UpdateEntriesList(const std::string & landOn) {
    if (!itemList) return;
    s_landRow = 0;
    lv_list_cleanup(itemList);
    lv_obj_scroll_to_y(itemList, 0, LV_ANIM_OFF);   // "Go back..." at the top, whatever was scrolled before
    subEntries.clear();
    subFolderPath.clear();
    if (fileList) lv_list_cleanup(fileList);

    lv_obj_t * back = lv_list_add_button(itemList, LV_SYMBOL_LEFT, "Go back...");
    AttachRow(back, 0, kBackRow);

    /* Back up a level: the page that holds the folder it came out of. */
    std::vector<uint16_t> order = PaneOrder(entries, false);
    const size_t landAt = OrderIndexOf(order, entries, landOn);
    FocusPane(0);
    StartBuild(0, std::move(order), landAt == std::string::npos ? 0 : landAt / kPageRows);
    /* Back up a level: on the folder it came out of, its contents on the right
     * at once -- the pane stood empty, and the focus went to the first folder. */
    if (const uint32_t row = LeftRowOf(landOn)) {
        subFolderPath = landOn;
        ListDirectory(subFolderPath, subEntries);
        UpdateFileList();
        s_landRow = row;
        LandIfBuilt();
        return;
    }
    /* On the first entry rather than on "Go back...", so the right pane has
     * something in it the moment the browser opens. */
    if (lv_obj_get_child_count(itemList) > 1) {
        lv_group_focus_obj(lv_obj_get_child(itemList, 1));
    }
}

// The path MUST be taken by value: `item` lives in `entries`, which
// IndexDirectory() clears before refilling. By reference, every entry's path
// was built from a destroyed string — names survived through SSO, heap paths
// came back empty, and the picked sample was stored as "".
static void EnterFolder(const crosspad_gui::FileItem & item)
{
    const std::string folderPath = item.path;
    currentFolder = item;
    currentFilePinned = false;   // new listing, old pick is gone
    SetFolderTitle(folderPath);
    IndexDirectory(folderPath);
    UpdateEntriesList();
}

// ── Item selection callback ─────────────────────────────────────────────────

static void ItemSelected_cb(lv_event_t * e) {
    const lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * entry = (lv_obj_t *)lv_event_get_target_obj(e);

    const size_t tag  = (size_t)(intptr_t)lv_event_get_user_data(e);
    const int    pane = (int)(tag >> 16);
    const size_t idx  = tag & 0xFFFF;

    if (code == LV_EVENT_FOCUSED) {
        /* By the page, not by the row. Every scroll repaints the whole pane,
         * and a row-at-a-time scroll pays that on every click of the encoder.
         * Landing the row that left the view at the far edge leaves a
         * screenful of margin in the direction of travel, so the next few
         * clicks only restyle two rows. Bounded: a page up near the top
         * scrolled past it, and the pane opened with an empty band where
         * "Go back..." belongs (a page down past the end, the same below). */
        lv_obj_t * list = (pane == 0) ? itemList : fileList;
        if (list) {
            /* A row focused in the call that made it has not been placed yet:
             * backing out of a folder lands on its row as soon as that row is
             * up, and its coordinates then were the list's top -- "in view",
             * so the list stayed where it was and the highlight was on a row
             * below it. Nothing to do once the layout is current. */
            lv_obj_update_layout(list);
            lv_area_t row, box;
            lv_obj_get_coords(entry, &row);
            lv_obj_get_coords(list, &box);
            if (row.y1 < box.y1)      lv_obj_scroll_by_bounded(list, 0, box.y2 - row.y2, LV_ANIM_OFF);
            else if (row.y2 > box.y2) lv_obj_scroll_by_bounded(list, 0, box.y1 - row.y1, LV_ANIM_OFF);
        }
    }

    /* The rows that are not entries at all. */
    if (idx == kBackRow) {
        if (code == LV_EVENT_CLICKED) {
            if (pane == 0) GoUpOneLevel();
            else           FocusPane(0);
        }
        return;
    }
    if (idx == kEarlierRow || idx == kMoreRow) {
        if (code == LV_EVENT_CLICKED) TurnPage(pane, idx == kMoreRow ? 1 : -1);
        return;
    }

    const Listing & vec = (pane == 0) ? entries : subEntries;
    if (idx >= vec.size()) return;
    /* By value: entering a folder relists the pane this row is from. */
    const crosspad_gui::FileItem it = vec.item(idx);
    const crosspad_gui::FileItem * item = &it;

    switch (code) {
    case LV_EVENT_LONG_PRESSED:
        if (item->isFolder) {
            EnterFolder(*item);
        } else {
            currentFile = *item;
            currentFilePinned = true;
            if (loadButton) lv_obj_send_event(loadButton, LV_EVENT_CLICKED, NULL);
        }
        break;

    case LV_EVENT_CLICKED:
        if (item->isFolder) {
            /* On the left a folder is not entered, it is looked into: the
             * click hands the encoder to its contents, already listed on the
             * right. Entering it -- making it the current directory -- is what
             * a click on the right does, which is how a kit with subfolders
             * stays reachable. */
            if (pane == 0) {
                /* Pressed before the debounce got round to it: the pane has to
                 * hold this folder's contents now, not in 180 ms. */
                if (subFolderPath != item->path) {
                    subFolderPath = item->path;
                    subEntries.clear();
                    ListDirectory(subFolderPath, subEntries);
                    UpdateFileList();
                }
                if (!subEntries.empty()) FocusPane(1);   // "empty" is no row to stand on
            } else {
                EnterFolder(*item);
            }
        } else {
            if (s_previewCb) s_previewCb(item->path.c_str());
            currentFile = *item;
            currentFilePinned = true;
        }
        break;

    case LV_EVENT_FOCUSED:
        if (item->isFolder) {
            /* The right pane follows the highlight on the left. */
            if (pane == 0) ScheduleSubScan(item->path);
            break;
        }
        /* A file on the left has no contents: the right pane drops the
         * folder the highlight came from, and a scan still pending for it. */
        if (pane == 0) ClearContentsPane();
        // Folders never become the selection, or focusing one on the way to
        // Load leaves the button silently doing nothing.
        if (!currentFilePinned) currentFile = *item;
        if (s_previewCb && lv_indev_get_type(lv_indev_active()) == LV_INDEV_TYPE_ENCODER) {
            SchedulePreview(item->path.c_str());
        }
        break;

    default:
        break;
    }
}

// ── Where it is, for a computer that shows it ───────────────────────────────

namespace crosspad_gui {

FileExplorerPlace::FileExplorerPlace(Place& p)
{
    open_ = alreadyOpened;
    pane_ = s_activePane == 1;
    if (open_) { folder_ = currentFolder.path; looked_ = subFolderPath; count_ = (int)entries.size(); }
    p.flag(open_); p.flag(pane_);
    p.path(folder_); p.path(looked_);
    p.num(count_, 0, UINT16_MAX);
}

void FileExplorerPlace::show(Place& p, void (*open)()) const
{
#ifndef ESP_PLATFORM
    if (!open_) { if (alreadyOpened) CloseExplorer(); return; }
    if (!alreadyOpened) open();
    if (!alreadyOpened) return p.later();
    // The same folder with less in it: the rest was still on its way when this side listed it.
    if (currentFolder.path != folder_ || subFolderPath != looked_ || (int)entries.size() != count_) {
        if (!IndexDirectory(folder_)) { IndexDirectory(currentFolder.path); return p.later(); }
        currentFolder = {folder_, "", true};
        SetFolderTitle(folder_);
        UpdateEntriesList(looked_);
        if ((int)entries.size() != count_) p.later();
    }
    if (pane_ != (s_activePane == 1)) FocusPane(pane_ ? 1 : 0);
#else
    (void)p; (void)open;
#endif
}

} // namespace crosspad_gui

#endif // USE_LVGL
