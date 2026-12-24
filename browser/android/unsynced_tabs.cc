// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/android/unsynced_tabs.h"

namespace compass {

namespace {

UnsyncedTabCheck g_check = nullptr;

}  // namespace

bool IsTabInUnsyncedSpace(Profile* profile, int tab_id) {
  return g_check && g_check(profile, tab_id);
}

void SetUnsyncedTabCheck(UnsyncedTabCheck check) {
  g_check = check;
}

}  // namespace compass
