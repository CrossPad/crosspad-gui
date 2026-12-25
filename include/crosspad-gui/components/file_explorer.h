// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef USE_LVGL
#include "lvgl.h"
#include <string>
#include "crosspad-gui/twin/place.h"

namespace crosspad_gui {

/// One row of the explorer: a path as the explorer was given it (the folder it
/// lists, plus the name), never the platform's file system path.
struct FileItem {
    std::string path;
    std::string name;
    bool isFolder;
};

/// The explorer as a part of its owner's place (twin/place.h): made before the
/// other values are read, shown once arrived() says so.
class FileExplorerPlace {
public:
    explicit FileExplorerPlace(Place& p);
    /// @p open is what the owner opens it with. Its Close is what closes it.
    void show(Place& p, void (*open)()) const;
    /// It covers its owner: what is under it need not be said, and there may be no room to.
    bool isOpen() const { return open_; }
private:
    bool open_ = false, pane_ = false;
    std::string folder_, looked_;
    int count_ = 0;             // entries in the folder
};

} // namespace crosspad_gui

// File type filter
enum FileFilter {
    FILTER_NONE   = 0,   // Show folders only
    FILTER_AUDIO  = 1,   // .wav, .mp3
    FILTER_IMAGE  = 2,   // .png, .bmp, .gif
    FILTER_CONFIG = 3,   // .txt, .json
    FILTER_ALL    = 4    // All files
};

// Get the currently selected file (valid after load callback)
crosspad_gui::FileItem GetCurrentFile();

// Get the currently selected folder
crosspad_gui::FileItem GetCurrentFolder();

// Create a file explorer widget
// @param parent     Parent LVGL object
// @param fileFilter Which file types to show
// @param startPath  Initial directory path
// @param cb         Callback for Load button (receives LV_EVENT_CLICKED)
// @param user_data  User data passed to the callback
// @param rememberAs Who opens it (an app's name): it opens again in the folder
//                   it was left in under that name -- for as long as the
//                   board runs, and on startPath when that folder is gone.
//                   nullptr: always on startPath.
// @return Container object, or NULL if already opened
lv_obj_t * lv_CreateFileExplorer(lv_obj_t * parent, FileFilter fileFilter,
                                  const std::string & startPath,
                                  lv_event_cb_t cb, void * user_data = nullptr,
                                  const char * rememberAs = nullptr);

// Optional: set a callback to preview files on focus (e.g. audio playback)
// @param cb Called with the full file path when a file is focused/clicked,
//           and with nullptr when the explorer closes (stop the audition)
typedef void (*file_preview_cb_t)(const char * path);
void file_explorer_set_preview_callback(file_preview_cb_t cb);

// Optional: set callbacks for scan lifecycle (e.g. pause/resume background tasks)
typedef void (*file_scan_lifecycle_cb_t)();
void file_explorer_set_scan_callbacks(file_scan_lifecycle_cb_t beforeScan,
                                       file_scan_lifecycle_cb_t afterScan);

#endif // USE_LVGL
