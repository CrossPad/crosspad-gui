// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef USE_LVGL

#include "crosspad-gui/platform/touchpad_interaction.h"
#include "crosspad-gui/platform/IGuiPlatform.h"

namespace crosspad_gui {

void gui_touchpad_event_cb(lv_event_t *event)
{
    /* The indev is read from the moment it exists, the platform is installed
     * later: a firmware attaches this while its boot splash plays. A finger on
     * the panel in between asserted in getGuiPlatform() and reset the board. */
    IGuiPlatform *platform = guiPlatformOrNull();
    if (!platform) return;

    lv_event_code_t code = lv_event_get_code(event);
    using IE = InteractionEvent;

    switch (code)
    {
    case LV_EVENT_PRESSED:
        platform->onUserInteraction(IE::Pressed);
        break;
    case LV_EVENT_PRESS_LOST:
        platform->onUserInteraction(IE::PressLost);
        break;
    case LV_EVENT_LONG_PRESSED:
        platform->onUserInteraction(IE::LongPressed);
        break;
    case LV_EVENT_LONG_PRESSED_REPEAT:
        platform->onUserInteraction(IE::LongPressedRepeat);
        break;
    case LV_EVENT_RELEASED:
        platform->onUserInteraction(IE::Released);
        break;
    default:
        break;
    }
}

} // namespace crosspad_gui

#endif // USE_LVGL
