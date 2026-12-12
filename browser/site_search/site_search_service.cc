// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/site_search/site_search_service.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "compass/browser/site_search/site_search_learner.h"
#include "compass/components/omnibox/bangs.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_database.h"
#include "components/history/core/browser/history_db_task.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/url_database.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "ui/gfx/color_analysis.h"
#include "ui/gfx/color_utils.h"

namespace compass::site_search {

namespace {

constexpr size_t kMaxQueries = 20;
constexpr int kIconSize = 32;

std::u16string Fold(std::u16string_view text) {
  return base::i18n::ToLower(text);
}

// Adds |query| to |queries| (most recent first) if it isn't there.
void AddQuery(std::vector<std::u16string>& queries,
              const std::u16string& query) {
  const std::u16string folded = Fold(query);
  if (std::ranges::any_of(queries, [&](const std::u16string& known) {
        return Fold(known) == folded;
      })) {
    return;
  }
  queries.push_back(query);
}

// Reads every URL in history on its thread.
class LoadTask : public history::HistoryDBTask {
 public:
  explicit LoadTask(
      base::OnceCallback<void(std::unique_ptr<SiteSearchService::Learned>)>
          done)
      : done_(std::move(done)),
        learned_(std::make_unique<SiteSearchService::Learned>()) {}

  bool RunOnDBThread(history::HistoryBackend* backend,
                     history::HistoryDatabase* db) override {
    history::URLDatabase::URLEnumerator enumerator;
    if (!db || !db->InitURLEnumeratorForEverything(&enumerator)) {
      return true;
    }
    // Site key to its results pages: when, what was searched, the URL.
    struct Search {
      base::Time when;
      std::u16string query;
      std::string url_template;
    };
    std::map<std::string, std::vector<Search>> searches;
    history::URLRow row;
    while (enumerator.GetNextURL(&row)) {
      const std::string key = SiteKey(row.url());
      if (key.empty()) {
        continue;
      }
      learned_->visits[key] += std::max(row.visit_count(), 1);
      if (std::optional<LearnedSearch> search = LearnSearch(row.url())) {
        searches[key].push_back({row.last_visit(), std::move(search->query),
                                 std::move(search->url_template)});
      }
    }
    for (auto& [key, list] : searches) {
      std::ranges::sort(list, std::greater<>(), &Search::when);
      learned_->templates[key] = list.front().url_template;
      std::vector<std::u16string>& queries = learned_->queries[key];
      for (const Search& search : list) {
        if (queries.size() == kMaxQueries) {
          break;
        }
        AddQuery(queries, search.query);
      }
    }
    return true;
  }

  void DoneRunOnMainThread() override {
    std::move(done_).Run(std::move(learned_));
  }

 private:
  base::OnceCallback<void(std::unique_ptr<SiteSearchService::Learned>)> done_;
  std::unique_ptr<SiteSearchService::Learned> learned_;
};

// Whether |typed| (folded) starts |site|'s name, host or domain.
bool Names(const Site& site, const std::u16string& typed) {
  std::u16string name = Fold(site.name);
  std::erase(name, u' ');
  return base::StartsWith(name, typed) ||
         base::StartsWith(base::UTF8ToUTF16(site.id), typed) ||
         base::StartsWith(base::UTF8ToUTF16(DomainLabel(site.id)), typed);
}

}  // namespace

Site::Site() = default;
Site::Site(const Site&) = default;
Site& Site::operator=(const Site&) = default;
Site::~Site() = default;

SiteSearchService::Learned::Learned() = default;
SiteSearchService::Learned::Learned(Learned&&) = default;
SiteSearchService::Learned& SiteSearchService::Learned::operator=(Learned&&) =
    default;
SiteSearchService::Learned::~Learned() = default;

SiteSearchService::SiteSearchService(PrefService* prefs,
                                     TemplateURLService* template_urls,
                                     history::HistoryService* history,
                                     favicon::FaviconService* favicons)
    : prefs_(prefs),
      template_urls_(template_urls),
      history_(history),
      favicons_(favicons) {
  if (history_) {
    history_observation_.Observe(history_.get());
    if (history_->BackendLoaded()) {
      Reload();
    }
  }
}

SiteSearchService::~SiteSearchService() = default;

void SiteSearchService::Shutdown() {
  history_observation_.Reset();
  history_tracker_.TryCancelAll();
  favicon_tracker_.TryCancelAll();
  reload_timer_.Stop();
  history_ = nullptr;
  favicons_ = nullptr;
  template_urls_ = nullptr;
  prefs_ = nullptr;
}

bool SiteSearchService::IsEnabled() const {
  return prefs_ && (!prefs_->FindPreference(kEnabledPref) ||
                    prefs_->GetBoolean(kEnabledPref));
}

std::map<std::string, Site> SiteSearchService::CollectSites() const {
  std::map<std::string, Site> sites;
  // The bangs' sites; of a site's several bangs, the shortest name ("Google",
  // not "Google Maps").
  for (const bangs::Bang& bang : bangs::GetBangs()) {
    const GURL url = bangs::FillSearchURL(bang.url, u"");
    const std::string key = SiteKey(url);
    if (key.empty()) {
      continue;
    }
    Site& site = sites[key];
    if (!site.id.empty() && site.name.size() <= bang.name.size()) {
      continue;
    }
    site.id = key;
    site.name = base::UTF8ToUTF16(bang.name);
    site.home = url;
    site.url_template = std::string(bang.url);
  }

  // Search engines and site search shortcuts. One Chromium added by itself
  // from a page's search form only while the site is in history.
  if (template_urls_ && template_urls_->loaded()) {
    for (const TemplateURL* engine : template_urls_->GetTemplateURLs()) {
      if (engine->is_active() == TemplateURLData::ActiveStatus::kFalse ||
          !engine->url_ref().SupportsReplacement(
              template_urls_->search_terms_data())) {
        continue;
      }
      const GURL home = GURL(engine->url()).GetWithEmptyPath();
      const std::string key = SiteKey(home);
      if (key.empty()) {
        continue;
      }
      const bool auto_added = engine->safe_for_autoreplace() &&
                              engine->prepopulate_id() == 0 &&
                              engine->policy_origin() ==
                                  TemplateURLData::PolicyOrigin::kNoPolicy;
      if (auto_added && !learned_.visits.contains(key)) {
        continue;
      }
      Site& site = sites[key];
      if (!site.keyword.empty()) {
        continue;
      }
      if (site.id.empty()) {
        site.id = key;
        site.name = engine->short_name();
        site.home = home;
      }
      site.keyword = engine->keyword();
    }
  }

  // Sites searched before, while their results pages are in history.
  if (IsEnabled()) {
    for (const auto& [key, url_template] : learned_.templates) {
      Site& site = sites[key];
      if (!site.id.empty()) {
        continue;
      }
      site.id = key;
      site.name = NameForSite(key);
      site.home = bangs::FillSearchURL(url_template, u"");
      site.url_template = url_template;
      site.learned = true;
    }
  }
  for (auto& [key, site] : sites) {
    if (auto it = learned_.visits.find(key); it != learned_.visits.end()) {
      site.visits = it->second;
    }
  }
  return sites;
}

std::optional<Site> SiteSearchService::FindSite(
    std::u16string_view typed,
    const std::vector<GURL>& hints) const {
  if (!IsEnabled()) {
    return std::nullopt;
  }
  const std::u16string folded =
      Fold(base::TrimWhitespace(typed, base::TRIM_ALL));
  if (folded.empty() || folded.size() > 64 ||
      folded.find_first_of(u" \t/:?#") != std::u16string::npos) {
    return std::nullopt;
  }
  const std::map<std::string, Site> sites = CollectSites();
  // The site the omnibox's results lead to first.
  for (const GURL& hint : hints) {
    auto it = sites.find(SiteKey(hint));
    if (it != sites.end() && Names(it->second, folded)) {
      return it->second;
    }
  }
  const Site* best = nullptr;
  for (const auto& [key, site] : sites) {
    if (!Names(site, folded)) {
      continue;
    }
    if (!best || site.visits > best->visits ||
        (site.visits == best->visits &&
         (site.name.size() < best->name.size() ||
          (site.name.size() == best->name.size() && site.name < best->name)))) {
      best = &site;
    }
  }
  return best ? std::optional<Site>(*best) : std::nullopt;
}

std::optional<Site> SiteSearchService::GetSite(std::string_view id) const {
  if (!IsEnabled()) {
    return std::nullopt;
  }
  std::map<std::string, Site> sites = CollectSites();
  auto it = sites.find(std::string(id));
  if (it == sites.end()) {
    return std::nullopt;
  }
  return std::move(it->second);
}

GURL SiteSearchService::GetSearchURL(const Site& site,
                                     std::u16string_view query) const {
  if (query.empty()) {
    return site.home;
  }
  if (!site.keyword.empty() && template_urls_) {
    if (const TemplateURL* engine =
            template_urls_->GetTemplateURLForKeyword(site.keyword)) {
      return GURL(engine->url_ref().ReplaceSearchTerms(
          TemplateURLRef::SearchTermsArgs(std::u16string(query)),
          template_urls_->search_terms_data()));
    }
  }
  if (site.url_template.empty()) {
    return GURL();
  }
  return bangs::FillSearchURL(site.url_template, query);
}

std::vector<std::u16string> SiteSearchService::GetPastQueries(
    const Site& site,
    std::u16string_view prefix,
    size_t max) const {
  std::vector<std::u16string> queries;
  auto it = learned_.queries.find(site.id);
  if (!IsEnabled() || it == learned_.queries.end()) {
    return queries;
  }
  const std::u16string folded = Fold(prefix);
  for (const std::u16string& query : it->second) {
    if (queries.size() == max) {
      break;
    }
    const std::u16string candidate = Fold(query);
    if (base::StartsWith(candidate, folded) && candidate != folded) {
      queries.push_back(query);
    }
  }
  return queries;
}

std::optional<SkColor> SiteSearchService::GetColor(const Site& site,
                                                   base::OnceClosure on_ready) {
  if (auto it = colors_.find(site.id); it != colors_.end()) {
    return it->second;
  }
  if (!favicons_) {
    colors_[site.id] = std::nullopt;
    return std::nullopt;
  }
  std::vector<base::OnceClosure>& waiters = color_waiters_[site.id];
  waiters.push_back(std::move(on_ready));
  if (waiters.size() == 1) {
    favicons_->GetRawFaviconForPageURL(
        site.home, {favicon_base::IconType::kFavicon}, kIconSize,
        /*fallback_to_host=*/true,
        base::BindOnce(&SiteSearchService::OnFavicon,
                       weak_factory_.GetWeakPtr(), site.id),
        &favicon_tracker_);
  }
  return std::nullopt;
}

void SiteSearchService::OnFavicon(
    std::string id,
    const favicon_base::FaviconRawBitmapResult& result) {
  std::optional<SkColor> color;
  if (result.is_valid()) {
    const SkColor mean = color_utils::CalculateKMeanColorOfPNG(
        base::span<const uint8_t>(*result.bitmap_data));
    color_utils::HSL hsl;
    color_utils::SkColorToHSL(mean, &hsl);
    // Gray, nearly black or nearly white icons have nothing to tint with.
    if (hsl.s >= 0.25 && hsl.l >= 0.2 && hsl.l <= 0.8) {
      color = mean;
    }
  }
  colors_[id] = color;
  std::vector<base::OnceClosure> waiters = std::move(color_waiters_[id]);
  color_waiters_.erase(id);
  for (base::OnceClosure& waiter : waiters) {
    std::move(waiter).Run();
  }
}

void SiteSearchService::OnURLVisited(history::HistoryService* history_service,
                                     const history::VisitedURLInfo& info) {
  const std::string key = SiteKey(info.url_row.url());
  if (key.empty()) {
    return;
  }
  ++learned_.visits[key];
  if (std::optional<LearnedSearch> search = LearnSearch(info.url_row.url())) {
    learned_.templates[key] = search->url_template;
    std::vector<std::u16string>& queries = learned_.queries[key];
    std::erase_if(queries, [&](const std::u16string& known) {
      return Fold(known) == Fold(search->query);
    });
    queries.insert(queries.begin(), search->query);
    if (queries.size() > kMaxQueries) {
      queries.resize(kMaxQueries);
    }
  }
}

void SiteSearchService::OnHistoryDeletions(
    history::HistoryService* history_service,
    const history::DeletionInfo& deletion_info) {
  if (deletion_info.IsAllHistory()) {
    learned_ = Learned();
  }
  // What's left is read again: a site whose results pages went is
  // forgotten.
  reload_timer_.Start(FROM_HERE, base::Seconds(1),
                      base::BindOnce(&SiteSearchService::Reload,
                                     base::Unretained(this)));
}

void SiteSearchService::OnHistoryServiceLoaded(
    history::HistoryService* history_service) {
  Reload();
}

void SiteSearchService::Reload() {
  if (!history_) {
    return;
  }
  if (reloading_) {
    reload_again_ = true;
    return;
  }
  reloading_ = true;
  history_->ScheduleDBTask(
      FROM_HERE,
      std::make_unique<LoadTask>(base::BindOnce(
          &SiteSearchService::OnLoaded, weak_factory_.GetWeakPtr())),
      &history_tracker_);
}

void SiteSearchService::OnLoaded(std::unique_ptr<Learned> learned) {
  reloading_ = false;
  learned_ = std::move(*learned);
  loaded_ = true;
  if (reload_again_) {
    reload_again_ = false;
    Reload();
  }
}

// static
SiteSearchService* SiteSearchServiceFactory::GetForProfile(Profile* profile) {
  return static_cast<SiteSearchService*>(
      GetInstance()->GetServiceForBrowserContext(profile, /*create=*/true));
}

// static
SiteSearchServiceFactory* SiteSearchServiceFactory::GetInstance() {
  static base::NoDestructor<SiteSearchServiceFactory> instance;
  return instance.get();
}

SiteSearchServiceFactory::SiteSearchServiceFactory()
    : ProfileKeyedServiceFactory(
          "CompassSiteSearch",
          ProfileSelections::Builder()
              .WithRegular(ProfileSelection::kOwnInstance)
              .WithGuest(ProfileSelection::kOwnInstance)
              .Build()) {
  DependsOn(TemplateURLServiceFactory::GetInstance());
  DependsOn(HistoryServiceFactory::GetInstance());
  DependsOn(FaviconServiceFactory::GetInstance());
}

SiteSearchServiceFactory::~SiteSearchServiceFactory() = default;

std::unique_ptr<KeyedService>
SiteSearchServiceFactory::BuildServiceInstanceForBrowserContext(
    content::BrowserContext* context) const {
  Profile* profile = Profile::FromBrowserContext(context);
  // Off the record: no history, so the bangs' sites and the search engines
  // only. IMPLICIT_ACCESS gives none there.
  return std::make_unique<SiteSearchService>(
      profile->GetPrefs(), TemplateURLServiceFactory::GetForProfile(profile),
      HistoryServiceFactory::GetForProfile(profile,
                                           ServiceAccessType::IMPLICIT_ACCESS),
      FaviconServiceFactory::GetForProfile(profile,
                                           ServiceAccessType::IMPLICIT_ACCESS));
}

}  // namespace compass::site_search
