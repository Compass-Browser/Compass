// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/widevine_helper_offer.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "compass/media/webkit/browser/widevine_helper_installer.h"
#include "compass/media/webkit/browser/widevine_helper_win.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace compass::webkit {

namespace {

struct State {
  raw_ptr<WidevineHelperUi> ui = nullptr;
  bool asking = false;
  // Not again until Compass restarts.
  bool declined = false;
};

State& GetState() {
  static base::NoDestructor<State> state;
  return *state;
}

// `contents`' page, if it still shows the site (WebKitPlayerSiteKey()).
void ReloadSite(content::WebContents* contents, const std::string& site) {
  if (contents &&
      WebKitPlayerSiteKey(contents->GetLastCommittedURL()) == site) {
    contents->GetController().Reload(content::ReloadType::NORMAL,
                                     /*check_for_repost=*/true);
  }
}

void OnProgress(base::WeakPtr<content::WebContents> contents,
                int64_t received,
                int64_t total) {
  if (WidevineHelperUi* ui = GetState().ui) {
    ui->ShowProgress(contents.get(), received, total);
  }
}

void OnInstalled(base::WeakPtr<content::WebContents> contents,
                 const std::string& site,
                 WidevineHelperInstaller::Result result) {
  State& state = GetState();
  switch (result) {
    case WidevineHelperInstaller::Result::kInstalled:
      ReloadSite(contents.get(), site);
      if (state.ui) {
        state.ui->ShowReady(contents.get());
      }
      break;
    case WidevineHelperInstaller::Result::kFailed:
      state.declined = true;
      if (state.ui) {
        state.ui->ShowFailed(contents.get());
      }
      break;
    case WidevineHelperInstaller::Result::kCancelled:
      state.declined = true;
      if (state.ui) {
        state.ui->Hide();
      }
      break;
  }
}

void Install(content::WebContents* contents) {
  WidevineHelperInstaller& installer = WidevineHelperInstaller::Get();
  base::WeakPtr<content::WebContents> weak = contents->GetWeakPtr();
  // Already on its way for another tab, whose count goes on.
  if (!installer.IsInstalling()) {
    OnProgress(weak, 0, installer.download_size());
  }
  installer.Install(
      base::BindOnce(&OnInstalled, weak,
                     WebKitPlayerSiteKey(contents->GetLastCommittedURL())),
      base::BindRepeating(&OnProgress, weak));
}

void OnAnswer(base::WeakPtr<content::WebContents> contents,
              std::optional<bool> yes) {
  State& state = GetState();
  state.asking = false;
  if (!yes) {
    return;
  }
  if (!*yes) {
    state.declined = true;
    return;
  }
  WidevineHelperInstaller::Get().Allow();
  if (contents) {
    Install(contents.get());
  }
}

}  // namespace

void SetWidevineHelperUi(WidevineHelperUi* ui) {
  GetState().ui = ui;
}

void OfferWidevineHelper(content::WebContents* contents, bool user_asked) {
  if (WidevineHelper::IsInstalled()) {
    ReloadSite(contents, WebKitPlayerSiteKey(contents->GetLastCommittedURL()));
    return;
  }
  State& state = GetState();
  if (user_asked) {
    state.declined = false;
  }
  if (state.declined || state.asking) {
    return;
  }
  if (WidevineHelperInstaller::Get().IsAllowed()) {
    Install(contents);
    return;
  }
  if (!state.ui) {
    return;
  }
  state.asking = true;
  state.ui->Ask(contents, WidevineHelperInstaller::Get().download_size(),
                base::BindOnce(&OnAnswer, contents->GetWeakPtr()));
}

}  // namespace compass::webkit
