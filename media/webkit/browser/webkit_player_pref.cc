// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/webkit_player_pref.h"

#include <optional>

#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/media/webkit/common/webkit_player_features.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace compass::webkit {

namespace {
// prefs::kWidevineHelperSites' values.
constexpr char kHelperAudio[] = "audio";
constexpr char kHelperVideo[] = "video";
}  // namespace

bool IsWebKitPlayerOn(content::BrowserContext* context) {
  if (!IsProtectedVideoSitesAvailable() || !context) {
    return false;
  }
  PrefService* prefs = user_prefs::UserPrefs::Get(context);
  return prefs && prefs->GetBoolean(compass::prefs::kWebKitPlayerEnabled);
}

bool IsWebKitPlayerSite(content::BrowserContext* context, const GURL& url) {
  if (!IsWebKitPlayerOn(context)) {
    return false;
  }
  return IsWebKitPlayerOnFor(user_prefs::UserPrefs::Get(context), url);
}

bool IsWidevineHelperSite(content::BrowserContext* context, const GURL& url) {
  return IsWebKitPlayerSite(context, url) &&
         IsWidevineHelperSiteByDefault(user_prefs::UserPrefs::Get(context),
                                       url);
}

bool IsWidevineHelperSiteByDefault(const PrefService* prefs, const GURL& url) {
  return IsWidevineHelperEnabled() && IsWebKitPlayerAutoSite(prefs, url) &&
         !IsBuiltInProtectedVideoSite(url) &&
         !HasLeftWidevineHelper(prefs, url);
}

void KeepWidevineHelperForAudio(PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty() ||
      prefs->GetDict(compass::prefs::kWidevineHelperSites).contains(key)) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, compass::prefs::kWidevineHelperSites);
  update->Set(key, kHelperAudio);
}

bool LeaveWidevineHelperForVideo(PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty() ||
      prefs->GetDict(compass::prefs::kWidevineHelperSites).contains(key)) {
    return false;
  }
  ScopedDictPrefUpdate(prefs, compass::prefs::kWidevineHelperSites)
      ->Set(key, kHelperVideo);
  ScopedDictPrefUpdate(prefs, compass::prefs::kWebKitPlayerAutoSites)
      ->Remove(key);
  return true;
}

bool HasLeftWidevineHelper(const PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty()) {
    return false;
  }
  const std::string* kind =
      prefs->GetDict(compass::prefs::kWidevineHelperSites).FindString(key);
  return kind && *kind == kHelperVideo;
}

bool CanChooseWebKitPlayerFor(const GURL& url) {
  return !WebKitPlayerSiteKey(url).empty();
}

std::string WebKitPlayerSiteKey(const GURL& url) {
  if (!url.SchemeIs(url::kHttpsScheme) || url.host().empty()) {
    return std::string();
  }
  std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return domain.empty() ? std::string(url.host()) : domain;
}

namespace {

SiteMovedToWebKitCallback& SiteMovedCallback() {
  static base::NoDestructor<SiteMovedToWebKitCallback> callback;
  return *callback;
}

// What the site does without the user's choice.
bool IsDefaultOn(const PrefService* prefs, const GURL& url) {
  return IsBuiltInProtectedVideoSite(url) ||
         IsWebKitPlayerAutoSite(prefs, url);
}

std::optional<bool> UserChoice(const PrefService* prefs,
                               const std::string& key) {
  if (!prefs) {
    return std::nullopt;
  }
  return prefs->GetDict(compass::prefs::kWebKitPlayerSites).FindBool(key);
}

const char* FailureName(WidevineFailure failure) {
  switch (failure) {
    case WidevineFailure::kLicenceRefused:
      return "licence-refused";
    case WidevineFailure::kKeysRestricted:
      return "keys-restricted";
    case WidevineFailure::kNoLicence:
      return "no-licence";
  }
  return "";
}

}  // namespace

bool IsWebKitPlayerOnFor(const PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (key.empty()) {
    return false;
  }
  if (std::optional<bool> choice = UserChoice(prefs, key)) {
    return *choice;
  }
  return IsDefaultOn(prefs, url);
}

void SetSiteMovedToWebKitCallback(SiteMovedToWebKitCallback callback) {
  SiteMovedCallback() = std::move(callback);
}

void NotifySiteMovedToWebKit(content::WebContents* contents, const GURL& url) {
  if (SiteMovedCallback()) {
    SiteMovedCallback().Run(contents, url);
  }
}

bool IsWebKitPlayerAutoSite(const PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  return prefs && !key.empty() &&
         prefs->GetDict(compass::prefs::kWebKitPlayerAutoSites).contains(key);
}

bool MoveToWebKitPlayerAfterWidevineFailure(PrefService* prefs,
                                            const GURL& url,
                                            WidevineFailure failure) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty() || IsWebKitPlayerOnFor(prefs, url) ||
      UserChoice(prefs, key).has_value()) {
    return false;
  }
  ScopedDictPrefUpdate update(prefs, compass::prefs::kWebKitPlayerAutoSites);
  update->Set(key, FailureName(failure));
  return true;
}

void SetWebKitPlayerFor(PrefService* prefs, const GURL& url, bool on) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, compass::prefs::kWebKitPlayerSites);
  if (on == IsDefaultOn(prefs, url)) {
    update->Remove(key);
  } else {
    update->Set(key, on);
  }
}

}  // namespace compass::webkit
