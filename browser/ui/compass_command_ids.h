// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_COMPASS_COMMAND_IDS_H_
#define COMPASS_BROWSER_UI_COMPASS_COMMAND_IDS_H_

#include "chrome/app/chrome_command_ids.h"

namespace compass {

// Browser commands of Compass's own, beside upstream's
// (chrome/app/chrome_command_ids.h), in a range upstream doesn't use. They
// aren't in upstream's command updater (which, with browser actions on, only
// knows commands that have an action): BrowserCommandController hands them
// to compass::HandleBrowserCommand() (command_bar.h) first, and they're
// always enabled.

// Cmd+Option+N: a new little window (docs/design/little-window.md).
inline constexpr int kNewLittleWindowCommand = 39950;

// The app menu's sync row: opens chrome://compass-sync (app_menu_sync.h).
inline constexpr int kOpenSyncPageCommand = 39951;

// Cmd+Shift+M: mutes the active tab, or unmutes it (docs/design/sidebar.md,
// "Sound").
inline constexpr int kToggleTabMuteCommand = 39952;

// Cmd+Shift+E: shows or hides the chat with Claude (docs/design/claude.md,
// "Chat panel").
inline constexpr int kToggleClaudeCommand = 39953;

// Cmd+Z and Cmd+Shift+Z outside text: undo and redo closing sidebar entries
// (docs/design/sidebar.md, "Undo closing"). In text, they undo and redo the
// typing, as the Edit menu does.
inline constexpr int kUndoCloseTabCommand = 39954;
inline constexpr int kRedoCloseTabCommand = 39955;

// Cmd+Option+R (Shift+Alt+R on Windows and Linux): enters or leaves Reader
// in the active tab (docs/design/reader-mode.md).
inline constexpr int kToggleReaderModeCommand = 39956;

// Cmd+Shift+D (Ctrl+Shift+D on Windows and Linux; upstream's Bookmark All
// Tabs, which Compass removes): turns development mode on for the active
// tab's site, or off (docs/design/dev-mode.md).
inline constexpr int kToggleDevModeCommand = 39957;

// Ctrl+Cmd+P (Ctrl+Shift+Y on Windows and Linux): Capture Screenshot's
// overlay in its picture-in-picture mode, a dragged region of the active
// tab shown live in picture-in-picture (docs/design/screenshots.md).
inline constexpr int kRegionPipCommand = 39958;

// Help › Send Feedback… (macOS) and the app menu's Send feedback…: the
// feedback form over the window (docs/design/analytics.md).
inline constexpr int kSendFeedbackCommand = 39959;

// New Blank Window (docs/design/spaces.md, "Blank windows"). No keys of its
// own; Settings › Shortcuts can give it some.
inline constexpr int kNewBlankWindowCommand = 39960;

inline bool IsCompassCommand(int id) {
  return id == kNewLittleWindowCommand || id == kOpenSyncPageCommand ||
         id == kToggleTabMuteCommand || id == kToggleClaudeCommand ||
         id == kUndoCloseTabCommand || id == kRedoCloseTabCommand ||
         id == kToggleReaderModeCommand || id == kToggleDevModeCommand ||
         id == kRegionPipCommand || id == kSendFeedbackCommand ||
         id == kNewBlankWindowCommand;
}

// Upstream commands of features Compass removes: bookmarks and the reading
// list (pinned tabs are the bookmarks), horizontal tabs (the sidebar is the
// tab strip), tab search (the command bar finds tabs), the app menu's
// profile row (a space picks its profile), and tab groups: the app menu's
// groups menu and the macOS Tab menu's Group Tab (folders are its groups),
// naming windows (a window shows a space, named already) and Customize
// Chrome's side panel (a space's theme is in its editor).
// BrowserCommandController reports them unsupported, so no menu, shortcut
// or caller can run them, and the menus leave them out.
inline bool IsRemovedCommand(int id) {
  switch (id) {
    case IDC_BOOKMARK_THIS_TAB:
    case IDC_BOOKMARK_ALL_TABS:
    case IDC_SHOW_BOOKMARK_BAR:
    case IDC_SHOW_BOOKMARK_MANAGER:
    case IDC_SHOW_BOOKMARK_SIDE_PANEL:
    case IDC_BOOKMARKS_MENU:
    case IDC_FOCUS_BOOKMARKS:
    case IDC_BOOKMARK_BAR_SUBMENU:
    case IDC_BOOKMARK_BAR_SUBMENU_ALWAYS_HIDE:
    case IDC_BOOKMARK_BAR_SUBMENU_ALWAYS_SHOW:
    case IDC_BOOKMARK_BAR_SUBMENU_ONLY_ON_NTP:
    case IDC_READING_LIST_MENU:
    case IDC_READING_LIST_MENU_ADD_TAB:
    case IDC_READING_LIST_MENU_SHOW_UI:
    case IDC_CONTENT_CONTEXT_ADD_LINK_TO_READING_LIST:
    case IDC_TOGGLE_VERTICAL_TABS:
    case IDC_TAB_SEARCH:
    case IDC_TAB_SEARCH_TOGGLE_PIN:
    case IDC_PROFILE_MENU_IN_APP_MENU:
    case IDC_SAVED_TAB_GROUPS_MENU:
    case IDC_WINDOW_GROUP_TAB:
    case IDC_GROUP_TARGET_TAB:
    case IDC_NAME_WINDOW:
    case IDC_SHOW_CUSTOMIZE_CHROME_SIDE_PANEL:
      return true;
    default:
      return false;
  }
}

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_COMPASS_COMMAND_IDS_H_
