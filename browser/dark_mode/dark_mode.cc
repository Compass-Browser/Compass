// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/dark_mode/dark_mode.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "base/types/expected.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/dev_mode/dev_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"

namespace compass::dark_mode {

namespace {

using boosts::BoostMatch;

std::vector<BoostMatch> Matches(const PrefService* prefs) {
  std::vector<BoostMatch> matches;
  if (!prefs->FindPreference(prefs::kDarkModeHosts)) {
    return matches;
  }
  for (const base::Value& value : prefs->GetList(prefs::kDarkModeHosts)) {
    if (!value.is_string()) {
      continue;
    }
    base::expected<BoostMatch, std::string> match =
        BoostMatch::Parse(value.GetString());
    if (match.has_value()) {
      matches.push_back(std::move(match.value()));
    }
  }
  return matches;
}

}  // namespace

bool CanEnable(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.host().empty();
}

bool IsEnabledFor(const PrefService* prefs, const GURL& url) {
  if (!prefs || !CanEnable(url)) {
    return false;
  }
  return std::ranges::any_of(
      Matches(prefs), [&url](const BoostMatch& m) { return m.Matches(url); });
}

void SetEnabledFor(PrefService* prefs, const GURL& url, bool enabled) {
  if (!CanEnable(url)) {
    return;
  }
  if (enabled) {
    if (IsEnabledFor(prefs, url)) {
      return;
    }
    const std::optional<std::string> pattern =
        dev_mode::NormalizeHost(url.host());
    if (!pattern) {
      return;
    }
    ScopedListPrefUpdate update(prefs, prefs::kDarkModeHosts);
    update->Append(*pattern);
    return;
  }
  ScopedListPrefUpdate update(prefs, prefs::kDarkModeHosts);
  update->EraseIf([&url](const base::Value& value) {
    if (!value.is_string()) {
      return false;
    }
    base::expected<BoostMatch, std::string> match =
        BoostMatch::Parse(value.GetString());
    return match.has_value() && match->Matches(url);
  });
}

bool IsEnabledFor(content::WebContents* contents) {
  if (!contents) {
    return false;
  }
  return IsEnabledFor(
      Profile::FromBrowserContext(contents->GetBrowserContext())->GetPrefs(),
      contents->GetLastCommittedURL());
}

bool OverrideWebPreferences(content::WebContents* contents,
                            bool global_force_dark,
                            blink::web_pref::WebPreferences* prefs) {
  const bool dark = global_force_dark || IsEnabledFor(contents);
  if (prefs->force_dark_mode_enabled == dark) {
    return false;
  }
  prefs->force_dark_mode_enabled = dark;
  return true;
}

}  // namespace compass::dark_mode
