// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Sparkle updater (sparkle_updater_mac.mm) with a fake SPUUpdater: what
// Compass tells Sparkle (channels, choices) and what it reports from
// Sparkle's callbacks (check status, progress, the pending version).

#import <Foundation/Foundation.h>

#include <string>
#include <vector>

#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/task_environment.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "chrome/browser/upgrade_detector/build_state.h"
#include "chrome/test/base/testing_browser_process.h"
#include "compass/browser/updates/sparkle_updater_mac_internal.h"
#include "compass/browser/updates/update_hooks.h"
#include "compass/browser/updates/update_prefs.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

// Stands in for SPUUpdater: what the updater asks of it.
@interface FakeSparkleUpdater : NSObject
@property(nonatomic) BOOL sessionInProgress;
@property(nonatomic) int checks;
- (void)checkForUpdatesInBackground;
@end

@implementation FakeSparkleUpdater
@synthesize sessionInProgress = _sessionInProgress;
@synthesize checks = _checks;
- (void)checkForUpdatesInBackground {
  ++_checks;
}
@end

// Stands in for SUAppcastItem.
@interface FakeAppcastItem : NSObject
@property(nonatomic, copy) NSString* versionString;
@property(nonatomic, copy) NSString* displayVersionString;
@end

@implementation FakeAppcastItem
@synthesize versionString = _versionString;
@synthesize displayVersionString = _displayVersionString;
@end

namespace compass::updates {
namespace {

struct Report {
  CheckStatus status;
  int progress;
  std::u16string message;
};

class SparkleUpdaterTest : public testing::Test {
 protected:
  void SetUp() override {
    local_state_ = TestingBrowserProcess::GetGlobal()->GetTestingLocalState();
    if (!local_state_->FindPreference(kUpdateChannelPref)) {
      RegisterUpdatePrefs(local_state_->registry());
    }
    SetChannel(kChannelStable);
    fake_ = [[FakeSparkleUpdater alloc] init];
    updater_.StartForTesting(static_cast<SPUUpdater*>(static_cast<id>(fake_)));
    bridge_ = updater_.bridge_for_testing();
  }

  void TearDown() override {
    local_state_->ClearPref(kUpdateChannelPref);
    TestingBrowserProcess::GetGlobal()->GetBuildState()->SetUpdate(
        BuildState::UpdateType::kNone, base::Version(), std::nullopt);
  }

  void SetChannel(const char* channel) {
    local_state_->SetString(kUpdateChannelPref, channel);
  }

  // Starts a check that records every report.
  void Check() {
    updater_.CheckNow(base::BindRepeating(
        [](std::vector<Report>* reports, CheckStatus status, int progress,
           const std::u16string& message) {
          reports->push_back({status, progress, message});
        },
        &reports_));
  }

  CheckStatus LastStatus() const {
    EXPECT_FALSE(reports_.empty());
    return reports_.empty() ? CheckStatus::kFailed : reports_.back().status;
  }

  SUAppcastItem* Item(NSString* display_version) {
    FakeAppcastItem* item = [[FakeAppcastItem alloc] init];
    item.versionString = @"20990101.0000";
    item.displayVersionString = display_version;
    return static_cast<SUAppcastItem*>(static_cast<id>(item));
  }

  SPUUpdater* Sparkle() {
    return static_cast<SPUUpdater*>(static_cast<id>(fake_));
  }

  base::test::SingleThreadTaskEnvironment task_environment_{
      base::test::SingleThreadTaskEnvironment::MainThreadType::UI};
  raw_ptr<TestingPrefServiceSimple> local_state_ = nullptr;
  FakeSparkleUpdater* __strong fake_ = nil;
  SparkleUpdater updater_;
  CompassSparkleBridge* __strong bridge_ = nil;
  std::vector<Report> reports_;
};

// Stable takes stable releases (untagged items); each channel also takes
// the ones before it.
TEST_F(SparkleUpdaterTest, AllowedChannels) {
  EXPECT_EQ([bridge_ allowedChannelsForUpdater:Sparkle()].count, 0u);
  SetChannel(kChannelBeta);
  EXPECT_TRUE([[bridge_ allowedChannelsForUpdater:Sparkle()]
      isEqualToSet:[NSSet setWithObject:@"beta"]]);
  SetChannel(kChannelCanary);
  NSSet* canary = [NSSet setWithObjects:@"beta", @"canary", nil];
  EXPECT_TRUE(
      [[bridge_ allowedChannelsForUpdater:Sparkle()] isEqualToSet:canary]);
}

// Never a prompt: checks are automatic.
TEST_F(SparkleUpdaterTest, NeverAsksPermission) {
  EXPECT_FALSE(
      [bridge_ updaterShouldPromptForPermissionToCheckForUpdates:Sparkle()]);
}

TEST_F(SparkleUpdaterTest, CheckThenUpToDate) {
  Check();
  EXPECT_EQ(fake_.checks, 1);
  EXPECT_EQ(LastStatus(), CheckStatus::kChecking);

  [bridge_
      updaterDidNotFindUpdate:Sparkle()
                        error:[NSError errorWithDomain:@"SUSparkleErrorDomain"
                                                  code:SUNoUpdateError
                                              userInfo:nil]];
  EXPECT_EQ(LastStatus(), CheckStatus::kUpToDate);
}

// A check while one runs doesn't start another: it says where that one is.
TEST_F(SparkleUpdaterTest, CheckWhileASessionRuns) {
  fake_.sessionInProgress = YES;
  Check();
  EXPECT_EQ(fake_.checks, 0);
  EXPECT_EQ(LastStatus(), CheckStatus::kChecking);

  [bridge_ updater:Sparkle() didFindValidUpdate:Item(@"1.0")];
  EXPECT_EQ(LastStatus(), CheckStatus::kUpdating);
  Check();
  EXPECT_EQ(fake_.checks, 0);
  EXPECT_EQ(LastStatus(), CheckStatus::kUpdating);
}

// "No update" as an error is up to date; another error says why.
TEST_F(SparkleUpdaterTest, Errors) {
  Check();
  [bridge_ updater:Sparkle()
      didAbortWithError:[NSError errorWithDomain:@"SUSparkleErrorDomain"
                                            code:SUNoUpdateError
                                        userInfo:nil]];
  EXPECT_EQ(LastStatus(), CheckStatus::kUpToDate);

  [bridge_ updater:Sparkle()
      failedToDownloadUpdate:Item(@"1.0")
                       error:[NSError errorWithDomain:@"SUSparkleErrorDomain"
                                                 code:SUDownloadError
                                             userInfo:@{
                                               NSLocalizedDescriptionKey :
                                                   @"The download failed."
                                             }]];
  EXPECT_EQ(LastStatus(), CheckStatus::kFailed);
  EXPECT_EQ(reports_.back().message, u"The download failed.");

  __block bool acknowledged = false;
  [bridge_ showUpdaterError:[NSError errorWithDomain:@"x" code:1 userInfo:nil]
            acknowledgement:^{
              acknowledged = true;
            }];
  EXPECT_TRUE(acknowledged);
  EXPECT_EQ(LastStatus(), CheckStatus::kFailed);
}

// Download progress in percent, unknown (-1) before the length and while
// extracting, never past 100.
TEST_F(SparkleUpdaterTest, Progress) {
  Check();
  [bridge_ showDownloadInitiatedWithCancellation:^{
  }];
  EXPECT_EQ(LastStatus(), CheckStatus::kUpdating);
  EXPECT_EQ(reports_.back().progress, -1);

  const size_t before = reports_.size();
  [bridge_ showDownloadDidReceiveDataOfLength:10];
  // No length known: nothing to say.
  EXPECT_EQ(reports_.size(), before);

  [bridge_ showDownloadDidReceiveExpectedContentLength:200];
  [bridge_ showDownloadDidReceiveDataOfLength:40];
  EXPECT_EQ(reports_.back().progress, 25);
  [bridge_ showDownloadDidReceiveDataOfLength:1000];
  EXPECT_EQ(reports_.back().progress, 100);

  [bridge_ showDownloadDidStartExtractingUpdate];
  EXPECT_EQ(reports_.back().progress, -1);

  // A new download starts over.
  [bridge_ showDownloadInitiatedWithCancellation:^{
  }];
  [bridge_ showDownloadDidReceiveExpectedContentLength:100];
  [bridge_ showDownloadDidReceiveDataOfLength:10];
  EXPECT_EQ(reports_.back().progress, 10);
}

// Sparkle asking the driver (a critical update) still downloads it.
TEST_F(SparkleUpdaterTest, UpdateFoundThroughTheDriverInstalls) {
  Check();
  __block bool replied = false;
  __block SPUUserUpdateChoice choice = SPUUserUpdateChoiceDismiss;
  [bridge_ showUpdateFoundWithAppcastItem:Item(@"1.0")
                                    state:static_cast<SPUUserUpdateState*>(
                                              [[NSObject alloc] init])
                                    reply:^(SPUUserUpdateChoice c) {
                                      replied = true;
                                      choice = c;
                                    }];
  EXPECT_TRUE(replied);
  EXPECT_EQ(choice, SPUUserUpdateChoiceInstall);
  EXPECT_EQ(LastStatus(), CheckStatus::kUpdating);
}

// Downloaded: it installs on quit, or now with InstallAndRelaunch(); a newer
// version is the pending one.
TEST_F(SparkleUpdaterTest, ReadyToInstall) {
  EXPECT_FALSE(updater_.InstallAndRelaunch());

  Check();
  __block int installs = 0;
  EXPECT_TRUE([bridge_ updater:Sparkle()
         willInstallUpdateOnQuit:Item(@"999.0.0.0")
      immediateInstallationBlock:^{
        ++installs;
      }]);
  EXPECT_EQ(LastStatus(), CheckStatus::kNearlyUpdated);
  EXPECT_EQ(PendingVersion(), base::Version("999.0.0.0"));
  BuildState* build = TestingBrowserProcess::GetGlobal()->GetBuildState();
  EXPECT_EQ(build->update_type(), BuildState::UpdateType::kNormalUpdate);
  EXPECT_EQ(build->installed_version(), base::Version("999.0.0.0"));

  // A check now says so, without asking Sparkle.
  const int checks = fake_.checks;
  Check();
  EXPECT_EQ(fake_.checks, checks);
  EXPECT_EQ(LastStatus(), CheckStatus::kNearlyUpdated);
  // So does "no update" afterwards.
  [bridge_ updaterDidNotFindUpdate:Sparkle()
                             error:[NSError errorWithDomain:@"x"
                                                       code:SUNoUpdateError
                                                   userInfo:nil]];
  EXPECT_EQ(LastStatus(), CheckStatus::kNearlyUpdated);

  EXPECT_TRUE(updater_.InstallAndRelaunch());
  EXPECT_EQ(installs, 1);
}

// A release on the same Chromium (or an unreadable version) is reported
// just above the running one, so the app menu offers to relaunch.
TEST_F(SparkleUpdaterTest, SameChromiumIsJustAbove) {
  const base::Version running = version_info::GetVersion();
  const base::Version above(running.GetString() + ".1");
  for (NSString* display :
       @[ base::SysUTF8ToNSString(running.GetString()), @"1.0", @"", @"x" ]) {
    [bridge_ updater:Sparkle()
           willInstallUpdateOnQuit:Item(display)
        immediateInstallationBlock:^{
        }];
    EXPECT_EQ(PendingVersion(), above) << base::SysNSStringToUTF8(display);
    EXPECT_EQ(TestingBrowserProcess::GetGlobal()
                  ->GetBuildState()
                  ->installed_version(),
              above);
  }
}

// The driver's path to the same: the reply installs, once.
TEST_F(SparkleUpdaterTest, ReadyThroughTheDriver) {
  Check();
  __block std::vector<SPUUserUpdateChoice> choices;
  [bridge_ showReadyToInstallAndRelaunch:^(SPUUserUpdateChoice choice) {
    choices.push_back(choice);
  }];
  EXPECT_EQ(LastStatus(), CheckStatus::kNearlyUpdated);
  EXPECT_TRUE(choices.empty());

  EXPECT_TRUE(updater_.InstallAndRelaunch());
  ASSERT_EQ(choices.size(), 1u);
  EXPECT_EQ(choices[0], SPUUserUpdateChoiceInstall);
  updater_.InstallAndRelaunch();
  EXPECT_EQ(choices.size(), 1u);
}

// A new channel checks at once, unless a check runs or an update waits.
TEST_F(SparkleUpdaterTest, ChannelChangeChecks) {
  SetChannel(kChannelBeta);
  EXPECT_EQ(fake_.checks, 1);

  fake_.sessionInProgress = YES;
  SetChannel(kChannelCanary);
  EXPECT_EQ(fake_.checks, 1);

  fake_.sessionInProgress = NO;
  [bridge_ updater:Sparkle()
         willInstallUpdateOnQuit:Item(@"999.0.0.0")
      immediateInstallationBlock:^{
      }];
  SetChannel(kChannelStable);
  EXPECT_EQ(fake_.checks, 1);
}

}  // namespace
}  // namespace compass::updates
