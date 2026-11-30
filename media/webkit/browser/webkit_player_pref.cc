// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/webkit_player_pref.h"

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

bool IsWebKitPlayerOn(content::BrowserContext* context) {
  if (!IsFairPlayEnabled() || !context) {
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

bool IsWebKitPlayerOnFor(const PrefService* prefs, const GURL& url) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (key.empty()) {
    return false;
  }
  if (prefs) {
    if (std::optional<bool> choice =
            prefs->GetDict(compass::prefs::kWebKitPlayerSites).FindBool(key)) {
      return *choice;
    }
  }
  return IsBuiltInWebKitPlayerSite(url);
}

void SetWebKitPlayerFor(PrefService* prefs, const GURL& url, bool on) {
  const std::string key = WebKitPlayerSiteKey(url);
  if (!prefs || key.empty()) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, compass::prefs::kWebKitPlayerSites);
  if (on == IsBuiltInWebKitPlayerSite(url)) {
    update->Remove(key);
  } else {
    update->Set(key, on);
  }
}

}  // namespace compass::webkit
