// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/dark_mode/dark_mode.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/boosts/boost_store.h"
#include "compass/browser/dev_mode/dev_mode.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/render_view_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_iterator.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "url/gurl.h"

namespace compass::dark_mode {

namespace {

using boosts::BoostMatch;

std::vector<BoostMatch> Matches(const PrefService* prefs, const char* pref) {
  std::vector<BoostMatch> matches;
  if (!prefs->FindPreference(pref)) {
    return matches;
  }
  for (const base::Value& value : prefs->GetList(pref)) {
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

bool AnyMatches(const PrefService* prefs, const char* pref, const GURL& url) {
  return std::ranges::any_of(
      Matches(prefs, pref),
      [&url](const BoostMatch& m) { return m.Matches(url); });
}

// Adds |url|'s host to |pref|'s patterns, unless one matches it already.
void AddHost(PrefService* prefs, const char* pref, const GURL& url) {
  if (AnyMatches(prefs, pref, url)) {
    return;
  }
  const std::optional<std::string> pattern =
      dev_mode::NormalizeHost(url.host());
  if (!pattern) {
    return;
  }
  ScopedListPrefUpdate update(prefs, pref);
  update->Append(*pattern);
}

// Takes every pattern matching |url| out of |pref|.
void RemoveHost(PrefService* prefs, const char* pref, const GURL& url) {
  if (!AnyMatches(prefs, pref, url)) {
    return;
  }
  ScopedListPrefUpdate update(prefs, pref);
  update->EraseIf([&url](const base::Value& value) {
    if (!value.is_string()) {
      return false;
    }
    base::expected<BoostMatch, std::string> match =
        BoostMatch::Parse(value.GetString());
    return match.has_value() && match->Matches(url);
  });
}

}  // namespace

bool IsValidAllSites(int value) {
  return value >= static_cast<int>(AllSites::kOff) &&
         value <= static_cast<int>(AllSites::kAlways);
}

AllSites GetAllSites(const PrefService* prefs) {
  if (!prefs || !prefs->FindPreference(prefs::kDarkModeAllSites)) {
    return AllSites::kOff;
  }
  const int value = prefs->GetInteger(prefs::kDarkModeAllSites);
  return IsValidAllSites(value) ? static_cast<AllSites>(value)
                                : AllSites::kOff;
}

bool CanEnable(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.host().empty();
}

bool IsEnabledFor(const PrefService* prefs,
                  const GURL& url,
                  bool compass_dark) {
  if (!prefs || !CanEnable(url)) {
    return false;
  }
  if (AnyMatches(prefs, prefs::kDarkModeHosts, url)) {
    return true;
  }
  switch (GetAllSites(prefs)) {
    case AllSites::kOff:
      return false;
    case AllSites::kWhenDark:
      if (!compass_dark) {
        return false;
      }
      break;
    case AllSites::kAlways:
      break;
  }
  return !AnyMatches(prefs, prefs::kDarkModeExcludedHosts, url);
}

void SetEnabledFor(PrefService* prefs, const GURL& url, bool enabled) {
  if (!CanEnable(url)) {
    return;
  }
  if (enabled) {
    RemoveHost(prefs, prefs::kDarkModeExcludedHosts, url);
    AddHost(prefs, prefs::kDarkModeHosts, url);
    return;
  }
  RemoveHost(prefs, prefs::kDarkModeHosts, url);
  if (GetAllSites(prefs) != AllSites::kOff) {
    AddHost(prefs, prefs::kDarkModeExcludedHosts, url);
  }
}

bool IsEnabledFor(content::WebContents* contents) {
  if (!contents || !CanEnable(contents->GetLastCommittedURL())) {
    return false;
  }
  return contents->GetOrCreateWebPreferences().force_dark_mode_enabled;
}

bool OverrideWebPreferences(content::WebContents* contents,
                            bool global_force_dark,
                            blink::web_pref::WebPreferences* prefs) {
  if (!contents) {
    return false;
  }
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  // Its pages get their preferences again when the settings change.
  DarkModeWatcherFactory::GetForProfile(profile);
  const bool compass_dark = prefs->preferred_color_scheme ==
                            blink::mojom::PreferredColorScheme::kDark;
  const bool dark =
      global_force_dark || IsEnabledFor(profile->GetPrefs(),
                                        contents->GetLastCommittedURL(),
                                        compass_dark);
  bool changed = false;
  if (prefs->force_dark_mode_enabled != dark) {
    prefs->force_dark_mode_enabled = dark;
    changed = true;
  }
  // A site with a dark theme of its own (prefers-color-scheme, or
  // color-scheme: dark) shows it, and Blink leaves it alone; the others
  // Blink darkens.
  if (dark && prefs->preferred_color_scheme !=
                  blink::mojom::PreferredColorScheme::kDark) {
    prefs->preferred_color_scheme = blink::mojom::PreferredColorScheme::kDark;
    prefs->preferred_root_scrollbar_color_scheme =
        blink::mojom::PreferredColorScheme::kDark;
    changed = true;
  }
  return changed;
}

DarkModeWatcher::DarkModeWatcher(Profile* profile) : profile_(profile) {
  registrar_.Init(profile->GetPrefs());
  for (const char* pref : {prefs::kDarkModeHosts, prefs::kDarkModeAllSites,
                           prefs::kDarkModeExcludedHosts}) {
    if (profile->GetPrefs()->FindPreference(pref)) {
      registrar_.Add(pref, base::BindRepeating(&DarkModeWatcher::OnChanged,
                                               base::Unretained(this)));
    }
  }
}

DarkModeWatcher::~DarkModeWatcher() = default;

void DarkModeWatcher::Shutdown() {
  registrar_.RemoveAll();
}

void DarkModeWatcher::OnChanged() {
  std::set<content::WebContents*> pages;
  std::unique_ptr<content::RenderWidgetHostIterator> hosts =
      content::RenderWidgetHost::GetRenderWidgetHosts();
  while (content::RenderWidgetHost* host = hosts->GetNextHost()) {
    content::RenderViewHost* view = content::RenderViewHost::From(host);
    content::WebContents* contents =
        view ? content::WebContents::FromRenderViewHost(view) : nullptr;
    if (contents && contents->GetBrowserContext() == profile_.get()) {
      pages.insert(contents);
    }
  }
  for (content::WebContents* contents : pages) {
    contents->OnWebPreferencesChanged();
  }
}

// static
DarkModeWatcher* DarkModeWatcherFactory::GetForProfile(Profile* profile) {
  return static_cast<DarkModeWatcher*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
DarkModeWatcherFactory* DarkModeWatcherFactory::GetInstance() {
  static base::NoDestructor<DarkModeWatcherFactory> instance;
  return instance.get();
}

DarkModeWatcherFactory::DarkModeWatcherFactory()
    : ProfileKeyedServiceFactory(
          "CompassDarkModeWatcher",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOwnInstance)
              .WithGuest(ProfileSelection::kOwnInstance)
              .Build()) {}

DarkModeWatcherFactory::~DarkModeWatcherFactory() = default;

std::unique_ptr<KeyedService>
DarkModeWatcherFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  return std::make_unique<DarkModeWatcher>(
      Profile::FromBrowserContext(context));
}

}  // namespace compass::dark_mode
