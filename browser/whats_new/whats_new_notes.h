// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_NOTES_H_
#define COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_NOTES_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"
#include "url/gurl.h"

// The release notes behind the "Compass updated" card and compass://whats-new
// (docs/design/whats-new.md): website/changelog/<platform>.json, which
// tools/website/changelog_json.py makes from the changelog pages.
namespace compass::whats_new {

struct Item {
  // Empty for an item without one (a fix, a footnote).
  std::string title;
  std::string text;
  // The icon its card shows, from the notes (changelog_json.py's GLYPHS);
  // the page draws a sparkle for one it doesn't know.
  std::string glyph;

  bool operator==(const Item&) const = default;
};

struct Release {
  Release();
  Release(const Release&);
  Release(Release&&);
  Release& operator=(const Release&);
  Release& operator=(Release&&);
  ~Release();

  // Compass's version, "YYYYMMDD.HHMM".
  std::string version;
  // "stable", "beta", "canary" or empty.
  std::string channel;
  // ISO, "2026-12-01", or empty.
  std::string date;
  std::string chromium;
  // One line on what matters. Empty for a release without one, which never
  // brings up the card on its own.
  std::string lead;
  std::vector<Item> items;
};

// Whether |version| is a Compass version: 8 digits, a dot, 4 digits. Such
// versions compare as strings.
bool IsCompassVersion(std::string_view version);

// The releases in a notes file, newest first; nullopt if it isn't one.
// Releases with a malformed version are left out.
std::optional<std::vector<Release>> ParseNotes(const base::Value& json);

// The releases after |since| up to and including |until|, newest first.
// An empty |since| means just the newest release up to |until|; an empty
// |until|, no upper bound (dev builds).
std::vector<Release> ReleasesBetween(const std::vector<Release>& releases,
                                     std::string_view since,
                                     std::string_view until);

// The newest release in |releases| (as ReleasesBetween() gives them) with a
// lead, or null.
const Release* NewestWithLead(const std::vector<Release>& releases);

// This platform's notes on compassbrowser.org, and its changelog page.
GURL NotesUrl();
GURL ChangelogUrl();

}  // namespace compass::whats_new

#endif  // COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_NOTES_H_
