// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/omnibox/bang_provider.h"

#include <memory>

#include "base/memory/scoped_refptr.h"
#include "base/test/task_environment.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/mock_autocomplete_provider_client.h"
#include "components/omnibox/browser/test_scheme_classifier.h"
#include "components/search_engines/search_engines_test_environment.h"
#include "components/search_engines/template_url_service.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "url/gurl.h"

namespace compass {
namespace {

const TemplateURLService::Initializer kSiteSearch[] = {
    {"wiki", "https://wiki.example/find?q={searchTerms}", "Example Wiki"},
};

class BangProviderTest : public testing::Test {
 protected:
  void SetUp() override {
    client_ = std::make_unique<MockAutocompleteProviderClient>();
    client_->set_template_url_service(
        search_engines_.template_url_service());
    provider_ = base::MakeRefCounted<BangProvider>(client_.get());
  }

  const ACMatches& Run(const std::u16string& text) {
    AutocompleteInput input(text, metrics::OmniboxEventProto::OTHER,
                            TestSchemeClassifier());
    provider_->Start(input, /*minimal_changes=*/false);
    return provider_->matches();
  }

  base::test::TaskEnvironment task_environment_;
  search_engines::SearchEnginesTestEnvironment search_engines_{
      {.template_url_service_initializer = kSiteSearch}};
  std::unique_ptr<MockAutocompleteProviderClient> client_;
  scoped_refptr<BangProvider> provider_;
};

TEST_F(BangProviderTest, BuiltInBangIsTheDefaultMatch) {
  const ACMatches& matches = Run(u"cute cats !yt");
  ASSERT_EQ(matches.size(), 1u);
  const AutocompleteMatch& match = matches[0];
  EXPECT_EQ(match.destination_url,
            GURL("https://www.youtube.com/results?search_query=cute+cats"));
  EXPECT_TRUE(match.allowed_to_be_default_match);
  EXPECT_EQ(match.relevance, BangProvider::kRelevance);
  EXPECT_EQ(match.type, omnibox::AutocompleteMatchType::kNavsuggest);
  EXPECT_EQ(match.contents, u"cute cats");
  EXPECT_EQ(match.description, u"YouTube");
  EXPECT_EQ(match.fill_into_edit, u"cute cats !yt");
}

TEST_F(BangProviderTest, NoQueryOpensTheSite) {
  const ACMatches& matches = Run(u"!gh");
  ASSERT_EQ(matches.size(), 1u);
  EXPECT_EQ(matches[0].destination_url, GURL("https://github.com/"));
  EXPECT_EQ(matches[0].type, omnibox::AutocompleteMatchType::kNavsuggest);
}

TEST_F(BangProviderTest, SiteSearchShortcutsAreBangs) {
  const ACMatches& matches = Run(u"!wiki tea");
  ASSERT_EQ(matches.size(), 1u);
  EXPECT_EQ(matches[0].destination_url,
            GURL("https://wiki.example/find?q=tea"));
  EXPECT_EQ(matches[0].description, u"Example Wiki");
}

TEST_F(BangProviderTest, NothingElse) {
  EXPECT_TRUE(Run(u"cute cats").empty());
  EXPECT_TRUE(Run(u"!nosuchbang cats").empty());
  EXPECT_TRUE(Run(u"wow! cats").empty());
}

}  // namespace
}  // namespace compass
