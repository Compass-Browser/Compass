// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/link_routing.h"

#include <string>
#include <utility>
#include <vector>

#include "base/test/bind.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/testing_profile.h"
#include "chrome/test/base/testing_profile_manager.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/two_profile_test.h"
#include "compass/browser/window_sync/window_features.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

constexpr char kGitHub[] = "https://github.com/compass";
constexpr char kGist[] = "https://gist.github.com/1";

class LinkRoutingTest : public TwoProfileTest {
 protected:
  void SetUp() override {
    TwoProfileTest::SetUp();
    ListOther();
    home_ = &list().active_space();
  }

  // Each rule as "<domain> <profile>", in order.
  std::vector<std::string> Rules(Profile* first) {
    std::vector<std::string> rules;
    for (const ProfileLinkRule& rule : GetLinkRules(first)) {
      rules.push_back(rule.rule.domain +
                      (rule.profile == profile() ? " own" : " other") +
                      (rule.space.space ? "" : " broken"));
    }
    return rules;
  }

  SpaceModel* Route(Profile* first, const char* url) {
    return FindRoutedSpace(first, GURL(url)).space;
  }

  raw_ptr<SpaceModel> home_ = nullptr;
};

TEST_F(LinkRoutingTest, FindsAnotherProfilesRule) {
  ASSERT_TRUE(other_list().SetLinkRule("github.com", other_home_->id()));

  const SpaceDirectory::Entry entry =
      FindRoutedSpace(profile(), GURL(kGitHub));
  EXPECT_EQ(entry.profile, other_profile_.get());
  EXPECT_EQ(entry.space, other_home_.get());
  EXPECT_FALSE(Route(profile(), "https://example.com/"));
}

TEST_F(LinkRoutingTest, TheMostSpecificRuleWins) {
  ASSERT_TRUE(list().SetLinkRule("github.com", home_->id()));
  ASSERT_TRUE(other_list().SetLinkRule("gist.github.com", other_home_->id()));

  // Whichever profile was used last.
  for (Profile* first : {static_cast<Profile*>(profile()),
                         static_cast<Profile*>(other_profile_.get())}) {
    EXPECT_EQ(Route(first, kGist), other_home_.get());
    EXPECT_EQ(Route(first, kGitHub), home_.get());
  }
}

TEST_F(LinkRoutingTest, AtATieTheLastUsedProfileWins) {
  // Two devices can each have made one before they synced.
  ASSERT_TRUE(list().SetLinkRule("github.com", home_->id()));
  ASSERT_TRUE(other_list().SetLinkRule("github.com", other_home_->id()));

  EXPECT_EQ(Route(profile(), kGitHub), home_.get());
  EXPECT_EQ(Route(other_profile_, kGitHub), other_home_.get());
}

TEST_F(LinkRoutingTest, AmongOtherProfilesTheSwitchersOrderWins) {
  TestingProfile* third = profile_manager()->CreateTestingProfile("third");
  directory().List(third);
  Settle();
  SpaceList& third_list = SpaceService::Get(third)->space_list();
  SpaceModel* third_home = &third_list.active_space();
  ASSERT_TRUE(other_list().SetLinkRule("github.com", other_home_->id()));
  ASSERT_TRUE(third_list.SetLinkRule("github.com", third_home->id()));

  EXPECT_EQ(Route(profile(), kGitHub), other_home_.get());
  directory().MoveSpace(*third_home, 0);
  EXPECT_EQ(Route(profile(), kGitHub), third_home);
}

TEST_F(LinkRoutingTest, IgnoresRulesWhoseSpaceIsGone) {
  SpaceModel* work = list().AddSpace(1, u"Work");
  ASSERT_TRUE(list().SetLinkRule("gist.github.com", work->id()));
  ASSERT_TRUE(other_list().SetLinkRule("github.com", other_home_->id()));
  EXPECT_EQ(Route(profile(), kGist), work);

  list().RemoveSpace(*work);
  // The next best one, here another profile's.
  EXPECT_EQ(Route(profile(), kGist), other_home_.get());
  EXPECT_THAT(Rules(profile()),
              ElementsAre("gist.github.com own broken", "github.com other"));
}

TEST_F(LinkRoutingTest, OffTheRecordHasNoRules) {
  ASSERT_TRUE(list().SetLinkRule("github.com", home_->id()));
  Profile* incognito = profile()->GetPrimaryOTRProfile(/*create=*/true);

  EXPECT_FALSE(Route(incognito, kGitHub));
  EXPECT_THAT(Rules(incognito), IsEmpty());
}

TEST_F(LinkRoutingTest, ListsSpacesByProfile) {
  SpaceModel* work = list().AddSpace(1, u"Work");
  ASSERT_THAT(Spaces(), ElementsAre(home_.get(), other_home_.get(), work));

  std::vector<std::pair<SpaceModel*, size_t>> spaces;
  for (const LinkRuleSpace& space : GetLinkRuleSpaces(profile())) {
    spaces.emplace_back(space.entry.space, space.index);
  }
  EXPECT_THAT(spaces, ElementsAre(std::pair(home_.get(), 0u),
                                  std::pair(work, 2u),
                                  std::pair(other_home_.get(), 1u)));
  EXPECT_EQ(GetLinkRuleSpaces(other_profile_)[0].entry.space,
            other_home_.get());
  EXPECT_THAT(GetLinkRuleSpaces(
                  profile()->GetPrimaryOTRProfile(/*create=*/true)),
              IsEmpty());
}

TEST_F(LinkRoutingTest, ASetRuleLivesWithItsSpace) {
  ASSERT_TRUE(SetLinkRule(profile(), "github.com", {profile(), home_}));
  EXPECT_THAT(Rules(profile()), ElementsAre("github.com own"));

  // Pointed at the other profile's space, it moves there: one rule per
  // domain.
  ASSERT_TRUE(SetLinkRule(profile(), "github.com",
                          {other_profile_, other_home_}));
  EXPECT_THAT(Rules(profile()), ElementsAre("github.com other"));
  EXPECT_FALSE(list().link_rules().Find("github.com"));
  EXPECT_EQ(FindLinkRuleSpace(profile(), "github.com").space,
            other_home_.get());

  // And back. A rule for a subdomain is another one, and stays.
  ASSERT_TRUE(SetLinkRule(profile(), "gist.github.com",
                          {other_profile_, other_home_}));
  ASSERT_TRUE(SetLinkRule(other_profile_, "github.com", {profile(), home_}));
  EXPECT_THAT(Rules(profile()),
              ElementsAre("github.com own", "gist.github.com other"));

  EXPECT_FALSE(SetLinkRule(profile(), "Not a domain", {profile(), home_}));
  EXPECT_FALSE(SetLinkRule(profile(), "example.com", {}));
}

TEST_F(LinkRoutingTest, RemovesOnlyTheRuleForThatSpace) {
  ASSERT_TRUE(list().SetLinkRule("github.com", home_->id()));
  ASSERT_TRUE(other_list().SetLinkRule("github.com", other_home_->id()));

  RemoveLinkRule(profile(), "github.com", other_home_->id());
  EXPECT_THAT(Rules(profile()), ElementsAre("github.com own"));
  RemoveLinkRule(profile(), "github.com", home_->id());
  EXPECT_THAT(Rules(profile()), IsEmpty());
}

TEST_F(LinkRoutingTest, RulesGoWithASpaceThatChangesProfile) {
  SpaceModel* work = list().AddSpace(1, u"Work");
  const base::Uuid id = work->id();
  ASSERT_TRUE(list().SetLinkRule("github.com", id));
  ASSERT_TRUE(list().SetLinkRule("example.com", id));
  ASSERT_TRUE(list().SetLinkRule("home.test", home_->id()));
  // One the other profile has already stays as it is there.
  ASSERT_TRUE(other_list().SetLinkRule("example.com", other_home_->id()));

  MoveSpaceToProfile(profile(), *work, other_profile_);
  Settle();

  EXPECT_THAT(Rules(profile()), ElementsAre("home.test own",
                                            "example.com other",
                                            "github.com other"));
  const SpaceDirectory::Entry entry =
      FindRoutedSpace(profile(), GURL(kGitHub));
  EXPECT_EQ(entry.profile, other_profile_.get());
  ASSERT_TRUE(entry.space);
  EXPECT_EQ(entry.space->id(), id);
  EXPECT_EQ(Route(profile(), "https://example.com/"), other_home_.get());
}

TEST_F(LinkRoutingTest, LinksWaitForProfilesThatAreLoading) {
  bool known = false;
  RunWhenLinkRulesKnown(profile(), {GURL(kGitHub)},
                        base::BindLambdaForTesting([&] { known = true; }));
  // Everything is in: at once.
  EXPECT_TRUE(known);

  // A listed profile's spaces are still on the way.
  TestingProfile* third = profile_manager()->CreateTestingProfile("third");
  directory().List(third);
  ASSERT_FALSE(directory().IsLoaded());
  ASSERT_TRUE(list().SetLinkRule("example.com", home_->id()));
  known = false;
  RunWhenLinkRulesKnown(profile(), {GURL(kGitHub)},
                        base::BindLambdaForTesting([&] { known = true; }));
  EXPECT_FALSE(known);
  // A parent domain's rule doesn't settle it: the other profile can have a
  // better one.
  bool subdomain = false;
  RunWhenLinkRulesKnown(profile(), {GURL("https://a.example.com/")},
                        base::BindLambdaForTesting([&] { subdomain = true; }));
  EXPECT_FALSE(subdomain);
  // The last used profile's rule for the host itself does.
  bool exact = false;
  RunWhenLinkRulesKnown(profile(), {GURL("https://example.com/")},
                        base::BindLambdaForTesting([&] { exact = true; }));
  EXPECT_TRUE(exact);
  // Every link counts.
  bool both = false;
  RunWhenLinkRulesKnown(profile(),
                        {GURL("https://example.com/"), GURL(kGitHub)},
                        base::BindLambdaForTesting([&] { both = true; }));
  EXPECT_FALSE(both);

  Settle();
  EXPECT_TRUE(directory().IsLoaded());
  EXPECT_TRUE(known);
  EXPECT_TRUE(subdomain);
  EXPECT_TRUE(both);
}

TEST_F(LinkRoutingTest, LinksDontWaitForeverForAProfile) {
  // A listed profile that can't load: its service is gone. The profile itself
  // stays, as the directory keeps it alive.
  TestingProfile* third = profile_manager()->CreateTestingProfile("third");
  directory().List(third);
  directory().OnServiceDestroyed(SpaceService::Get(third));
  ASSERT_FALSE(directory().IsLoaded());

  bool known = false;
  RunWhenLinkRulesKnown(profile(), {GURL(kGitHub)},
                        base::BindLambdaForTesting([&] { known = true; }));
  Settle();
  EXPECT_FALSE(known);
  task_environment()->FastForwardBy(kLinkRulesTimeout);
  EXPECT_TRUE(known);
}

}  // namespace
}  // namespace compass
