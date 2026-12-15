// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ADBLOCK_BLOCKING_LEVEL_H_
#define COMPASS_BROWSER_ADBLOCK_BLOCKING_LEVEL_H_

class PrefService;

namespace compass::adblock {

class AdBlockService;

// Compass Shield's blocking levels (docs/design/ad-blocker.md, "Compass
// Shield"): which built-in lists are on. The user's own lists aren't part
// of a level.
enum class BlockingLevel {
  // EasyList: ads.
  kStandard,
  // EasyList and EasyPrivacy: ads and trackers.
  kStrict,
  // EasyList, EasyPrivacy and the EasyList Cookie List: cookie notices too.
  kStrictest,
  // The built-in lists match no level (turned on or off in settings).
  kCustom,
};

// The level the built-in lists in `local_state` match.
BlockingLevel GetBlockingLevel(const PrefService* local_state);

// Turns the built-in lists on or off for `level` (not kCustom) the way the
// settings' list switches do, so the ruleset is built again.
void SetBlockingLevel(AdBlockService& service, BlockingLevel level);

}  // namespace compass::adblock

#endif  // COMPASS_BROWSER_ADBLOCK_BLOCKING_LEVEL_H_
