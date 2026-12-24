// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/move_tab.h"

#include <memory>
#include <utility>

#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"

namespace compass {

namespace {

bool IsInSession(BrowserWindowInterface* browser) {
  // Null in unit tests.
  const BrowserInitState* state = BrowserInitState::From(browser);
  return state && !state->omit_from_session_restore();
}

// Null in unit tests, and off the record.
SessionService* GetSession(BrowserWindowInterface* browser) {
  return SessionServiceFactory::GetForProfileIfExisting(browser->GetProfile());
}

}  // namespace

tabs::TabInterface* MoveTabToWindow(BrowserWindowInterface* from,
                                    int index,
                                    BrowserWindowInterface* to,
                                    int to_index,
                                    int add_types) {
  std::unique_ptr<tabs::TabModel> detached =
      from->GetTabStripModel()->DetachTabAtForInsertion(index);
  tabs::TabInterface* tab = detached.get();
  const bool was_in_session = IsInSession(from);
  const bool is_in_session = IsInSession(to);
  if (was_in_session && !is_in_session) {
    ForgetTabInSession(from, tab);
  }
  TabStripModel* strip = to->GetTabStripModel();
  const int inserted =
      strip->InsertDetachedTabAt(to_index, std::move(detached), add_types);
  SessionService* session = GetSession(to);
  if (session && !was_in_session && is_in_session) {
    // Its pages: what it showed meanwhile wasn't written.
    session->TabRestored(tab->GetContents(), strip->IsTabPinned(inserted));
  }
  return tab;
}

void ForgetTabInSession(BrowserWindowInterface* from, tabs::TabInterface* tab) {
  SessionService* session = GetSession(from);
  if (session && IsInSession(from)) {
    session->TabClosed(
        from->GetSessionID(),
        sessions::SessionTabHelper::IdForTab(tab->GetContents()));
  }
}

void KeepWindowInSession(BrowserWindowInterface* window) {
  SessionService* session = GetSession(window);
  if (session && IsInSession(window)) {
    session->SetWindowType(window->GetSessionID(), window->GetType());
  }
}

void SaveShownTabInSession(BrowserWindowInterface* window) {
  SessionService* session = GetSession(window);
  const int index = window->GetTabStripModel()->active_index();
  if (session && IsInSession(window) && index != TabStripModel::kNoTab) {
    session->SetSelectedTabInWindow(window->GetSessionID(), index);
  }
}

}  // namespace compass
