// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <optional>

#include "base/files/scoped_temp_dir.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "compass/browser/site_search/site_search_learner.h"
#include "compass/browser/site_search/site_search_service.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/test/history_service_test_util.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass::site_search {
namespace {

std::string Template(std::string_view url) {
  std::optional<LearnedSearch> learned = LearnSearch(GURL(url));
  return learned ? learned->url_template : "(none)";
}

std::u16string Query(std::string_view url) {
  std::optional<LearnedSearch> learned = LearnSearch(GURL(url));
  return learned ? learned->query : u"(none)";
}

TEST(SiteSearchLearnerTest, ReadsSearchPages) {
  EXPECT_EQ(Template("https://www.example.com/search?q=red+fox&utm_source=x"),
            "https://www.example.com/search?q={q}");
  EXPECT_EQ(Query("https://www.example.com/search?q=red+fox"), u"red fox");
  // Other parameters stay, but for paging and tracking.
  EXPECT_EQ(Template("https://shop.example/s?k=lamp&i=garden&page=3&ref=nb"),
            "https://shop.example/s?k={q}&i=garden");
  // An app's search, in its fragment.
  EXPECT_EQ(Template("https://app.plex.tv/desktop/"
                     "#!/search?pivot=top&query=test"),
            "https://app.plex.tv/desktop/#!/search?pivot=top&query={q}");
  EXPECT_EQ(Query("https://app.plex.tv/desktop/#!/search?query=caff%C3%A8"),
            u"caffè");
}

TEST(SiteSearchLearnerTest, LeavesOtherPagesAlone) {
  EXPECT_EQ(Template("https://example.com/"), "(none)");
  EXPECT_EQ(Template("https://example.com/watch?v=dQw4w9WgXcQ"), "(none)");
  // Numbers and ids aren't searches.
  EXPECT_EQ(Template("https://x.example/status/1?s=20"), "(none)");
  EXPECT_EQ(Template("https://example.com/r?q=a8f3e9c0b1d24e6f8a9b0c1d2e3f4a5b"),
            "(none)");
  EXPECT_EQ(Template("https://example.com/r?q=https://other.example/"),
            "(none)");
  EXPECT_EQ(Template("https://example.com/?q="), "(none)");
  EXPECT_EQ(Template("ftp://example.com/?q=cats"), "(none)");
}

TEST(SiteSearchLearnerTest, Names) {
  EXPECT_EQ(SiteKey(GURL("https://WWW.Example.com/x")), "example.com");
  EXPECT_EQ(SiteKey(GURL("chrome://settings")), "");
  EXPECT_EQ(NameForSite("app.plex.tv"), u"Plex");
  EXPECT_EQ(DomainLabel("news.bbc.co.uk"), "bbc");
  EXPECT_EQ(DomainLabel("app.plex.test"), "plex");
  EXPECT_EQ(DomainLabel("localhost"), "localhost");
}

class SiteSearchServiceTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    prefs_.registry()->RegisterBooleanPref(kEnabledPref, true);
    history_ = history::CreateHistoryService(dir_.GetPath(), true);
    ASSERT_TRUE(history_);
  }

  void TearDown() override {
    if (service_) {
      service_->Shutdown();
    }
    service_.reset();
    history_.reset();
    task_environment_.RunUntilIdle();
  }

  void Visit(std::string_view url, base::Time when = base::Time::Now()) {
    history_->AddPage(GURL(url), when, history::SOURCE_BROWSED);
  }

  void Settle() {
    task_environment_.FastForwardBy(base::Seconds(2));
    history::BlockUntilHistoryProcessesPendingRequests(history_.get());
    task_environment_.RunUntilIdle();
  }

  SiteSearchService& Start() {
    service_ = std::make_unique<SiteSearchService>(
        &prefs_, /*template_urls=*/nullptr, history_.get(),
        /*favicons=*/nullptr);
    Settle();
    EXPECT_TRUE(service_->learned_loaded_for_testing());
    return *service_;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::ScopedTempDir dir_;
  TestingPrefServiceSimple prefs_;
  std::unique_ptr<history::HistoryService> history_;
  std::unique_ptr<SiteSearchService> service_;
};

TEST_F(SiteSearchServiceTest, BuiltInSites) {
  SiteSearchService& service = Start();
  std::optional<Site> site = service.FindSite(u"yout", {});
  ASSERT_TRUE(site);
  EXPECT_EQ(site->name, u"YouTube");
  EXPECT_EQ(service.GetSearchURL(*site, u"cute cats"),
            GURL("https://www.youtube.com/results?search_query=cute+cats"));
  // Of a site's bangs, the shortest name.
  EXPECT_EQ(service.FindSite(u"google.com", {})->name, u"Google");
  // One word only.
  EXPECT_FALSE(service.FindSite(u"you tube", {}));
  EXPECT_FALSE(service.FindSite(u"youtube.com/x", {}));
  EXPECT_FALSE(service.FindSite(u"", {}));
}

TEST_F(SiteSearchServiceTest, HintsAndVisitsChoose) {
  Visit("https://www.github.com/compass");
  SiteSearchService& service = Start();
  // The most visited of the sites "g" names.
  EXPECT_EQ(service.FindSite(u"g", {})->id, "github.com");
  // The omnibox's results first.
  EXPECT_EQ(service.FindSite(u"g", {GURL("https://www.google.com/")})->id,
            "google.com");
}

TEST_F(SiteSearchServiceTest, LearnsFromHistoryAndForgets) {
  const char kResults[] = "https://app.plex.tv/desktop/#!/search?query=test";
  Visit(kResults);
  Visit("https://app.plex.tv/desktop/#!/search?query=other",
        base::Time::Now() - base::Hours(1));
  SiteSearchService& service = Start();

  std::optional<Site> site = service.FindSite(u"ple", {});
  ASSERT_TRUE(site);
  EXPECT_EQ(site->id, "app.plex.tv");
  EXPECT_EQ(site->name, u"Plex");
  EXPECT_TRUE(site->learned);
  EXPECT_EQ(service.GetSearchURL(*site, u"red fox"),
            GURL("https://app.plex.tv/desktop/#!/search?query=red%20fox"));
  EXPECT_EQ(service.GetPastQueries(*site, u"", 5),
            (std::vector<std::u16string>{u"test", u"other"}));
  EXPECT_EQ(service.GetPastQueries(*site, u"OT", 5),
            (std::vector<std::u16string>{u"other"}));

  // A new search there comes first.
  Visit("https://app.plex.tv/desktop/#!/search?query=newer");
  history::BlockUntilHistoryProcessesPendingRequests(history_.get());
  task_environment_.RunUntilIdle();
  EXPECT_EQ(service.GetPastQueries(*site, u"", 1),
            (std::vector<std::u16string>{u"newer"}));

  // Deleting its results pages from history forgets the site.
  history_->DeleteURLs({GURL(kResults),
                        GURL("https://app.plex.tv/desktop/"
                             "#!/search?query=other"),
                        GURL("https://app.plex.tv/desktop/"
                             "#!/search?query=newer")});
  Settle();
  EXPECT_FALSE(service.FindSite(u"ple", {}));
  EXPECT_FALSE(service.GetSite("app.plex.tv"));
}

TEST_F(SiteSearchServiceTest, Off) {
  Visit("https://app.plex.tv/desktop/#!/search?query=test");
  SiteSearchService& service = Start();
  prefs_.SetBoolean(kEnabledPref, false);
  EXPECT_FALSE(service.FindSite(u"yout", {}));
  EXPECT_FALSE(service.FindSite(u"ple", {}));
}

}  // namespace
}  // namespace compass::site_search
