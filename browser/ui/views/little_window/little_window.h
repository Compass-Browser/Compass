// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_VIEWS_LITTLE_WINDOW_LITTLE_WINDOW_H_
#define COMPASS_BROWSER_UI_VIEWS_LITTLE_WINDOW_LITTLE_WINDOW_H_

#include <memory>
#include <optional>
#include <vector>

#include "compass/browser/ui/compass_command_ids.h"

class BrowserWindowInterface;
class GURL;
class Profile;
struct StartupTab;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace tabs {
class TabModel;
}  // namespace tabs

namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace views {
class View;
}  // namespace views

namespace compass {

class SpaceModel;

// Little windows (Arc's Little Arc, docs/design/little-window.md): a link
// another app opens shows in a small window of its own, a popup-type
// `Browser` with a back button and "Open in <space>" (Cmd+O), which moves
// the page into the last active window's space as a Today entry.

// Whether |tabs| (links from another app) would open in little windows: they
// are all web pages or files, and there is at least one.
bool CanOpenInLittleWindows(const std::vector<StartupTab>& tabs);

// Opens each of |tabs| as OpenLinkFromAnotherApp() does (in a little window
// of |profile|, or in a space a link rule names), if they are all web pages
// or files; otherwise opens none and returns false. Before |profile|'s spaces
// have loaded, the links wait for them (and their rules). Called where links
// from other apps arrive: OpenStartupTabsInBrowserWithProfile() on macOS
// (app_controller_mac.mm), StartupBrowserCreatorImpl on Windows, whose
// links come on the command line (see patches/).
bool OpenInLittleWindows(const std::vector<StartupTab>& tabs,
                         Profile* profile);

// Opens |url|, from another app, in a new little window of |profile| over
// that app's window, and returns it.
BrowserWindowInterface* OpenLittleWindow(Profile* profile, const GURL& url);

// Where to open a little window last left at |bounds|, on a display with the
// work area |from|: at the same place of the one with |to|, moved and made
// smaller only as much as that needs.
gfx::Rect FitLittleWindowBounds(const gfx::Rect& bounds,
                                const gfx::Rect& from,
                                const gfx::Rect& to);

// Link routing (Arc's Air Traffic Control, docs/design/link-routing.md):
// |url|, a link from another app, opens in the space a rule names for its
// domain (OpenLinkInSpace()), else in a little window of |profile|
// (OpenLittleWindow()). The rules are every listed profile's, |profile|'s
// first (link_routing.h). Off the record, always a little window. Returns the
// window it opened in. Only links from other apps are routed: links inside
// Compass never come here.
BrowserWindowInterface* OpenLinkFromAnotherApp(Profile* profile,
                                               const GURL& url);

// Opens |url| as a new Today tab of |space|, one of |profile|'s spaces: in
// the last active window showing it, else the last active normal window, of
// any profile in the switcher, switched to it, else a new window; then
// activates that window and returns it. Null off the record (an incognito
// window is never used) or if no window could be made.
BrowserWindowInterface* OpenLinkInSpace(Profile* profile,
                                        const GURL& url,
                                        SpaceModel& space);

// Cmd+Option+N, Shift+Alt+N on Windows (kNewLittleWindowCommand,
// docs/design/shortcuts.md): a new little window on the new tab page, centered on |from|'s display.
BrowserWindowInterface* OpenNewLittleWindow(BrowserWindowInterface* from);

// The same shortcut pressed in another app (LittleWindowHotKey): a new
// little window of |profile| on the new tab page, over that app's window as
// a link from it would open (on the pointer's display without one).
BrowserWindowInterface* OpenNewLittleWindowOverOtherApp(Profile* profile);

// A sidebar entry dragged out of the sidebar (docs/design/sidebar.md,
// "Dragging out of the sidebar"): whether |point|, in screen coordinates, is
// over a Compass sidebar on top there. A page, the toolbar, another app or
// the desktop isn't; nor is a Compass window under another app's, or on
// another desktop.
bool IsOverCompassSidebar(const gfx::Point& point);

// Opens |tab|, taken out of a window, in a new little window of |profile|
// centered on |point|'s display (screen coordinates), and returns it.
BrowserWindowInterface* OpenTabInLittleWindowAt(
    Profile* profile,
    std::unique_ptr<tabs::TabModel> tab,
    const gfx::Point& point);

// The same for |url|, which opens in the new little window.
BrowserWindowInterface* OpenLittleWindowAt(Profile* profile,
                                           const GURL& url,
                                           const gfx::Point& point);

// Whether |browser| is a little window.
bool IsLittleWindow(BrowserWindowInterface* browser);

// Whether the window being created now is a little window: it has no native
// title bar, as a normal window (BrowserNativeWidgetMac, see patches/).
bool IsCreatingLittleWindow();

// The height of a little window's bar, which macOS centers the traffic
// lights on (BrowserNativeWidgetMac::GetWindowFrameTitlebarHeight(), see
// patches/), if |browser_view| is a little window's or is being created.
std::optional<int> GetLittleWindowBarHeight(views::View* browser_view);

// Whether |point| (in |browser_view|'s coordinates) is on a little window's
// frame or the empty part of its bar, which drag the window
// (BrowserView::NonClientHitTest(), see patches/).
bool IsOnLittleWindowCaption(views::View* browser_view,
                             const gfx::Point& point);

// Moves |browser|'s page into its profile's last active window (a new one if
// there's none) as the active tab; |browser| then closes. With |space| (one
// of the profile's spaces), into the last active window showing it, else the
// last active window switched to it. Returns the window it went to, or null
// if |browser| isn't a little window.
// |space| can be another |profile|'s, listed in the switcher: the page then
// opens anew there, as OpenLinkInSpace() does, and |browser| closes, unless
// the page asks before it closes and the user stays. That takes a moment, so
// it returns null.
BrowserWindowInterface* OpenLittleWindowInSpace(BrowserWindowInterface* browser,
                                                SpaceModel* space = nullptr,
                                                Profile* profile = nullptr);

// IDC_OPEN_FILE (Cmd+O) in a little window opens it in a space;
// kNewLittleWindowCommand opens a little window. Returns true if it handled
// |id|. Called from compass::HandleBrowserCommand().
bool HandleLittleWindowCommand(BrowserWindowInterface* browser, int id);

// The space menu (⌄) of |browser|, a little window, as it would open now.
ui::SimpleMenuModel* BuildLittleWindowSpaceMenuForTesting(
    BrowserWindowInterface* browser);

}  // namespace compass

#endif  // COMPASS_BROWSER_UI_VIEWS_LITTLE_WINDOW_LITTLE_WINDOW_H_
