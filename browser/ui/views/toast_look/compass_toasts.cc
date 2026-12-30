// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toast_look/compass_toasts.h"

#include <string>

#include "base/functional/bind.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/api/toast_registry.h"
#include "chrome/browser/ui/toasts/api/toast_specification.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_WIN)
#include "compass/browser/ui/audio_player/audio_player_ui.h"
#endif

namespace compass::toasts {
namespace {

// "Turn Off": the site plays with Widevine again, as the site information
// popup's switch would do, and the tab showing it reloads.
void TurnOffWebKitPlayer(BrowserWindowInterface* window,
                         const base::Value& data) {
  const std::string* spec = data.GetIfString();
  if (!window || !spec) {
    return;
  }
  const GURL url(*spec);
  Profile* profile = window->GetProfile();
  webkit::SetWebKitPlayerFor(profile->GetPrefs(), url, false);
  tabs::TabInterface* tab = window->GetActiveTabInterface();
  if (!tab) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (webkit::WebKitPlayerSiteKey(contents->GetLastCommittedURL()) ==
      webkit::WebKitPlayerSiteKey(url)) {
    contents->GetController().Reload(content::ReloadType::NORMAL,
                                     /*check_for_repost=*/true);
  }
}

// The pill, in the tab's window if the tab is the one shown.
void ShowWebKitPlayerToast(content::WebContents* contents, const GURL& url) {
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  if (!tab || !tab->IsActivated()) {
    return;
  }
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  ToastController* controller = window ? ToastController::From(window) : nullptr;
  if (!controller) {
    return;
  }
  ToastParams params(ToastId::kCompassWebKitPlayer);
  params.action_button_callback_data = base::Value(url.spec());
  controller->MaybeShowToast(std::move(params));
}

}  // namespace

void RegisterCompassToasts(ToastRegistry* registry) {
  registry->RegisterToast(
      ToastId::kCompassWebKitPlayer,
      ToastSpecification::Builder(vector_icons::kVideoLibraryIcon,
#if BUILDFLAG(IS_WIN)
                                  // Windows: Edge with PlayReady
                                  // (docs/design/present-as-edge.md).
                                  IDS_COMPASS_WEBKIT_PLAYER_TOAST_EDGE)
#else
                                  IDS_COMPASS_WEBKIT_PLAYER_TOAST)
#endif
          .AddActionButton(IDS_COMPASS_WEBKIT_PLAYER_TOAST_TURN_OFF,
                           base::BindRepeating(&TurnOffWebKitPlayer))
          .AddCloseButton()
          // It shows as the page loads again, as Safari.
          .SetPersistOnNavigation()
          .Build());
  webkit::SetSiteMovedToWebKitCallback(
      base::BindRepeating(&ShowWebKitPlayerToast));

#if BUILDFLAG(IS_WIN)
  InstallAudioPlayerUi();
#endif

  // Copy Text from Image (text_from_image/text_from_image.cc).
  registry->RegisterToast(
      ToastId::kCompassTextFromImageCopied,
      ToastSpecification::Builder(vector_icons::kContentCopyIcon,
                                  IDS_COMPASS_TEXT_FROM_IMAGE_COPIED)
          .Build());
  registry->RegisterToast(
      ToastId::kCompassNoTextInImage,
      ToastSpecification::Builder(vector_icons::kInfoIcon,
                                  IDS_COMPASS_TEXT_FROM_IMAGE_NONE)
          .Build());
  registry->RegisterToast(
      ToastId::kCompassTextFromImageFailed,
      ToastSpecification::Builder(vector_icons::kInfoIcon,
                                  IDS_COMPASS_TEXT_FROM_IMAGE_FAILED)
          .Build());
}

}  // namespace compass::toasts
