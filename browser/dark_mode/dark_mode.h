// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_
#define COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"

class GURL;
class PrefService;
class Profile;

namespace content {
class WebContents;
}

namespace blink::web_pref {
struct WebPreferences;
}

// Dark mode for sites: Blink darkens the pages of the sites the user picked,
// or of every site (docs/design/dark-mode.md, #21). The sites are host
// patterns in prefs::kDarkModeHosts (and, left out of every site,
// prefs::kDarkModeExcludedHosts), kept as development mode keeps its own
// (compass::dev_mode::NormalizeHost(), BoostMatch).
namespace compass::dark_mode {

// prefs::kDarkModeAllSites.
enum class AllSites {
  // Only the sites the user picked.
  kOff = 0,
  // Every site while Compass is dark (its pages' preferred color scheme).
  kWhenDark = 1,
  kAlways = 2,
};
AllSites GetAllSites(const PrefService* prefs);
bool IsValidAllSites(int value);

// Whether a page at |url| can be darkened: http and https.
bool CanEnable(const GURL& url);

// Whether pages at |url| are darkened; |compass_dark|: whether Compass is
// dark, for AllSites::kWhenDark.
bool IsEnabledFor(const PrefService* prefs,
                  const GURL& url,
                  bool compass_dark = false);

// Darkens |url|'s host (taking it out of the sites left out), or stops
// darkening it: takes out every pattern of the picked sites that matches it,
// and while every site may be darkened, leaves the host out.
void SetEnabledFor(PrefService* prefs, const GURL& url, bool enabled);

// Whether |contents|' page is darkened now (its web preferences).
bool IsEnabledFor(content::WebContents* contents);

// Upstream's ChromeContentBrowserClient::OverrideWebPreferences() and
// OverrideWebPreferencesAfterNavigation() call it (patch), with the
// preferred color scheme already worked out: turns Blink's auto dark mode on
// for a darkened site's page, and asks the page for its dark scheme, so a
// site with a dark theme of its own shows that one and Blink darkens only
// the others. Never turns it off: the global flag
// (prefs::kWebKitForceDarkModeEnabled) stays as it was. True if it changed
// |prefs|.
bool OverrideWebPreferences(content::WebContents* contents,
                            bool global_force_dark,
                            blink::web_pref::WebPreferences* prefs);

// Gives every page of a profile its web preferences again when the dark mode
// settings change, so they show at once. Made with the profile's first page
// (OverrideWebPreferences()).
class DarkModeWatcher : public KeyedService {
 public:
  explicit DarkModeWatcher(Profile* profile);
  DarkModeWatcher(const DarkModeWatcher&) = delete;
  DarkModeWatcher& operator=(const DarkModeWatcher&) = delete;
  ~DarkModeWatcher() override;

  // KeyedService:
  void Shutdown() override;

 private:
  void OnChanged();

  raw_ptr<Profile> profile_;
  PrefChangeRegistrar registrar_;
};

class DarkModeWatcherFactory : public ProfileKeyedServiceFactory {
 public:
  static DarkModeWatcher* GetForProfile(Profile* profile);
  static DarkModeWatcherFactory* GetInstance();

 private:
  friend base::NoDestructor<DarkModeWatcherFactory>;

  DarkModeWatcherFactory();
  ~DarkModeWatcherFactory() override;

  // ProfileKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace compass::dark_mode

#endif  // COMPASS_BROWSER_DARK_MODE_DARK_MODE_H_
