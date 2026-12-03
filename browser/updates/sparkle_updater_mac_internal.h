// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UPDATES_SPARKLE_UPDATER_MAC_INTERNAL_H_
#define COMPASS_BROWSER_UPDATES_SPARKLE_UPDATER_MAC_INTERNAL_H_

// The Sparkle updater and its bridge, for sparkle_updater_mac.mm and its
// test. Objective-C++ only.

#import <Foundation/Foundation.h>
#import <Sparkle/Sparkle.h>

#include <string_view>

#include "compass/browser/updates/update_hooks.h"
#include "components/prefs/pref_change_registrar.h"

// Sparkle is loaded at run time (dev builds don't bundle it), so its classes
// are looked up by name and nothing links against the framework; the headers
// only declare the protocols and types.

namespace compass::updates {
class SparkleUpdater;
}

// Sparkle's delegate and user driver. The driver shows nothing: updates check,
// download and wait silently, and Chromium's own UI (the app menu's update
// item, the About page) reports them and relaunches.
@interface CompassSparkleBridge : NSObject <SPUUpdaterDelegate, SPUUserDriver>
- (instancetype)initWithOwner:(compass::updates::SparkleUpdater*)owner;
@end

namespace compass::updates {

// Checks at launch, instead of when Sparkle's schedule says (for testing).
inline constexpr char kCheckForUpdatesSwitch[] = "compass-check-for-updates";

class SparkleUpdater : public Updater {
 public:
  SparkleUpdater();
  SparkleUpdater(const SparkleUpdater&) = delete;
  SparkleUpdater& operator=(const SparkleUpdater&) = delete;
  ~SparkleUpdater() override;

  bool Start();

  // Tests: |updater| stands in for Sparkle's, already started.
  void StartForTesting(SPUUpdater* updater);
  CompassSparkleBridge* bridge_for_testing() { return bridge_; }

  // Updater:
  void CheckNow(CheckCallback callback) override;
  bool InstallAndRelaunch() override;

  // From the bridge (main thread).
  std::string_view channel() const;
  void OnUpdateFound();
  void OnNoUpdate();
  void OnProgress(int progress);
  void OnFailed(NSError* error);

  // The update is downloaded and installs on quit; |handler| installs it now
  // and relaunches.
  void OnReadyToInstall(SUAppcastItem* item, void (^handler)(void));

 private:
  // A new channel takes effect at once: check it now.
  void WatchChannel();
  void Report(CheckStatus status,
              int progress = 0,
              const std::u16string& message = std::u16string());
  void OnChannelChanged();

  SPUUpdater* __strong updater_ = nil;
  CompassSparkleBridge* __strong bridge_ = nil;
  void (^install_handler_)(void) = nil;
  bool downloading_ = false;
  CheckCallback callback_;
  PrefChangeRegistrar channel_;
};

}  // namespace compass::updates

#endif  // COMPASS_BROWSER_UPDATES_SPARKLE_UPDATER_MAC_INTERNAL_H_
