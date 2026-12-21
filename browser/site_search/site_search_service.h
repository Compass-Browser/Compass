// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_SERVICE_H_
#define COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_SERVICE_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile_keyed_service_factory.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/keyed_service/core/keyed_service.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

class PrefService;
class Profile;
class TemplateURLService;

namespace favicon {
class FaviconService;
}

namespace history {
class HistoryService;
}

// Searching a site from the command bar, as Arc's Tab to search
// (docs/design/command-bar.md, "Searching a site"): type a site's name, press
// Tab, and what's typed next searches that site.
namespace compass::site_search {

// The profile pref that turns it on (default on).
inline constexpr char kEnabledPref[] = "compass.search.site_scopes";

// A site that can be searched.
struct Site {
  Site();
  Site(const Site&);
  Site& operator=(const Site&);
  ~Site();

  // Its key (SiteKey(): the host without "www."), which names it to the
  // command bar's page.
  std::string id;
  std::u16string name;
  // Its front page.
  GURL home;
  // Its search URL with "{q}" (a bang's, or learned from history); empty
  // when a search engine searches it.
  std::string url_template;
  // The search engine (or site search shortcut) that searches it, if one
  // does: its keyword, which also gives suggestions.
  std::u16string keyword;
  // Visits to the site in history.
  int visits = 0;
  // Learned from history only (not a bang or a search engine).
  bool learned = false;
};

// The sites a profile can search: the built-in bangs' sites, its search
// engines and site search shortcuts, and sites whose search results pages
// are in its history. Those last ones are worked out from history whenever
// it's asked, never stored: deleting the pages from history forgets them.
// Off the record, only the first two.
class SiteSearchService : public KeyedService,
                          public ::history::HistoryServiceObserver {
 public:
  // |history| and |favicons| may be null (off the record, tests).
  SiteSearchService(PrefService* prefs,
                    TemplateURLService* template_urls,
                    ::history::HistoryService* history,
                    favicon::FaviconService* favicons);
  SiteSearchService(const SiteSearchService&) = delete;
  SiteSearchService& operator=(const SiteSearchService&) = delete;
  ~SiteSearchService() override;

  bool IsEnabled() const;

  // The site |typed| names: the start of its name or host, one word. Among
  // several, the first whose site |hints| (the omnibox's results, best
  // first) has, else the most visited, else the shortest name.
  std::optional<Site> FindSite(std::u16string_view typed,
                               const std::vector<GURL>& hints) const;

  // The site with |id|, if it can still be searched.
  std::optional<Site> GetSite(std::string_view id) const;

  // |site|'s results page for |query|; its front page for an empty one.
  GURL GetSearchURL(const Site& site, std::u16string_view query) const;

  // What was searched on |site| before (its results pages in history),
  // starting with |prefix|, most recent first.
  std::vector<std::u16string> GetPastQueries(const Site& site,
                                             std::u16string_view prefix,
                                             size_t max) const;

  // |site|'s color: its icon's, if that has one bright enough to tint with.
  // Nothing while it's being worked out; |on_ready| runs once it is.
  std::optional<SkColor> GetColor(const Site& site,
                                  base::OnceClosure on_ready);

  // History has been read once (tests).
  bool learned_loaded_for_testing() const { return loaded_; }

  // KeyedService:
  void Shutdown() override;

  // ::history::HistoryServiceObserver:
  void OnURLVisited(::history::HistoryService* history_service,
                    const ::history::VisitedURLInfo& info) override;
  void OnHistoryDeletions(::history::HistoryService* history_service,
                          const ::history::DeletionInfo& deletion_info) override;
  void OnHistoryServiceLoaded(::history::HistoryService* history_service) override;

  // What history says, read on its thread.
  struct Learned {
    Learned();
    Learned(Learned&&);
    Learned& operator=(Learned&&);
    ~Learned();

    // Site key to its search URL (the most recent results page's).
    std::map<std::string, std::string> templates;
    // Site key to what was searched there, most recent first, at most 20.
    std::map<std::string, std::vector<std::u16string>> queries;
    // Site key to its visits.
    std::map<std::string, int> visits;
  };

 private:
  // Every site, built-in, engine and learned, by key.
  std::map<std::string, Site> CollectSites() const;

  void Reload();
  void OnLoaded(std::unique_ptr<Learned> learned);
  void OnFavicon(std::string id,
                 const favicon_base::FaviconRawBitmapResult& result);

  raw_ptr<PrefService> prefs_;
  raw_ptr<TemplateURLService> template_urls_;
  raw_ptr<::history::HistoryService> history_;
  raw_ptr<favicon::FaviconService> favicons_;

  Learned learned_;
  bool loaded_ = false;
  // History changed while a reload ran: run another.
  bool reload_again_ = false;
  bool reloading_ = false;
  // Deletions come in bursts.
  base::OneShotTimer reload_timer_;

  // Site key to its color (nullopt: none to tint with), and who waits for
  // one being worked out.
  std::map<std::string, std::optional<SkColor>> colors_;
  std::map<std::string, std::vector<base::OnceClosure>> color_waiters_;

  base::CancelableTaskTracker history_tracker_;
  base::CancelableTaskTracker favicon_tracker_;
  base::ScopedObservation<::history::HistoryService,
                          ::history::HistoryServiceObserver>
      history_observation_{this};
  base::WeakPtrFactory<SiteSearchService> weak_factory_{this};
};

class SiteSearchServiceFactory : public ProfileKeyedServiceFactory {
 public:
  static SiteSearchService* GetForProfile(Profile* profile);
  static SiteSearchServiceFactory* GetInstance();

 private:
  friend base::NoDestructor<SiteSearchServiceFactory>;

  SiteSearchServiceFactory();
  ~SiteSearchServiceFactory() override;

  // ProfileKeyedServiceFactory:
  std::unique_ptr<KeyedService> BuildServiceInstanceForBrowserContext(
      content::BrowserContext* context) const override;
};

}  // namespace compass::site_search

#endif  // COMPASS_BROWSER_SITE_SEARCH_SITE_SEARCH_SERVICE_H_
