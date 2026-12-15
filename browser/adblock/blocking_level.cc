// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/adblock/blocking_level.h"

#include "base/check_op.h"
#include "compass/browser/adblock/adblock_service.h"
#include "compass/browser/adblock/filter_lists.h"

namespace compass::adblock {

namespace {

// Which built-in lists a level has on.
struct LevelLists {
  BlockingLevel level;
  bool easylist;
  bool easyprivacy;
  bool cookies;
};

constexpr LevelLists kLevels[] = {
    {BlockingLevel::kStandard, true, false, false},
    {BlockingLevel::kStrict, true, true, false},
    {BlockingLevel::kStrictest, true, true, true},
};

}  // namespace

BlockingLevel GetBlockingLevel(const PrefService* local_state) {
  bool easylist = false;
  bool easyprivacy = false;
  bool cookies = false;
  for (const FilterList& list : GetFilterLists(local_state)) {
    if (!list.builtin) {
      continue;
    }
    if (list.id == kEasyListId) {
      easylist = list.enabled;
    } else if (list.id == kEasyPrivacyId) {
      easyprivacy = list.enabled;
    } else if (list.id == kCookiesId) {
      cookies = list.enabled;
    }
  }
  for (const LevelLists& lists : kLevels) {
    if (lists.easylist == easylist && lists.easyprivacy == easyprivacy &&
        lists.cookies == cookies) {
      return lists.level;
    }
  }
  return BlockingLevel::kCustom;
}

void SetBlockingLevel(AdBlockService& service, BlockingLevel level) {
  CHECK_NE(level, BlockingLevel::kCustom);
  for (const LevelLists& lists : kLevels) {
    if (lists.level != level) {
      continue;
    }
    // Off first, then on: a list turned on downloads if it needs to.
    service.SetListEnabled(kCookiesId, lists.cookies);
    service.SetListEnabled(kEasyPrivacyId, lists.easyprivacy);
    service.SetListEnabled(kEasyListId, lists.easylist);
  }
}

}  // namespace compass::adblock
