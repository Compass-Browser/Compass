// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/whats_new/whats_new_notes.h"

#include <algorithm>
#include <utility>

#include "base/command_line.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"

namespace compass::whats_new {
namespace {

constexpr char kSite[] = "https://compassbrowser.org/changelog/";

// Reads the notes from another URL, e.g. a local copy of website/changelog
// before it's published (docs/design/whats-new.md, "Trying it").
constexpr char kNotesUrlSwitch[] = "compass-whats-new-notes";

#if BUILDFLAG(IS_MAC)
constexpr char kPlatform[] = "mac";
#elif BUILDFLAG(IS_WIN)
constexpr char kPlatform[] = "windows";
#else
constexpr char kPlatform[] = "linux";
#endif

std::string StringOr(const base::DictValue& dict, std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? *value : std::string();
}

}  // namespace

Release::Release() = default;
Release::Release(const Release&) = default;
Release::Release(Release&&) = default;
Release& Release::operator=(const Release&) = default;
Release& Release::operator=(Release&&) = default;
Release::~Release() = default;

bool IsCompassVersion(std::string_view version) {
  if (version.size() != 13 || version[8] != '.') {
    return false;
  }
  for (size_t i = 0; i < version.size(); ++i) {
    if (i != 8 && !base::IsAsciiDigit(version[i])) {
      return false;
    }
  }
  return true;
}

std::optional<std::vector<Release>> ParseNotes(const base::Value& json) {
  const base::DictValue* dict = json.GetIfDict();
  const base::ListValue* list =
      dict ? dict->FindList("releases") : nullptr;
  if (!list) {
    return std::nullopt;
  }
  std::vector<Release> releases;
  for (const base::Value& value : *list) {
    const base::DictValue* entry = value.GetIfDict();
    if (!entry) {
      continue;
    }
    Release release;
    release.version = StringOr(*entry, "version");
    if (!IsCompassVersion(release.version)) {
      continue;
    }
    release.channel = StringOr(*entry, "channel");
    release.date = StringOr(*entry, "date");
    release.chromium = StringOr(*entry, "chromium");
    release.lead = StringOr(*entry, "lead");
    if (const base::ListValue* items = entry->FindList("items")) {
      for (const base::Value& item_value : *items) {
        const base::DictValue* item = item_value.GetIfDict();
        if (!item) {
          continue;
        }
        Item parsed{StringOr(*item, "title"), StringOr(*item, "text"),
                    StringOr(*item, "glyph")};
        if (!parsed.text.empty()) {
          release.items.push_back(std::move(parsed));
        }
      }
    }
    releases.push_back(std::move(release));
  }
  std::ranges::sort(releases, std::ranges::greater(), &Release::version);
  return releases;
}

std::vector<Release> ReleasesBetween(const std::vector<Release>& releases,
                                     std::string_view since,
                                     std::string_view until) {
  std::vector<Release> result;
  for (const Release& release : releases) {
    if (!until.empty() && release.version > until) {
      continue;
    }
    if (since.empty()) {
      result.push_back(release);
      break;  // Newest first: the first one is it.
    }
    if (release.version <= since) {
      break;
    }
    result.push_back(release);
  }
  return result;
}

const Release* NewestWithLead(const std::vector<Release>& releases) {
  for (const Release& release : releases) {
    if (!release.lead.empty()) {
      return &release;
    }
  }
  return nullptr;
}

GURL NotesUrl() {
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  if (command_line.HasSwitch(kNotesUrlSwitch)) {
    GURL url(command_line.GetSwitchValueASCII(kNotesUrlSwitch));
    if (url.is_valid()) {
      return url;
    }
  }
  return GURL(std::string(kSite) + kPlatform + ".json");
}

GURL ChangelogUrl() {
  return GURL(std::string(kSite) + kPlatform);
}

}  // namespace compass::whats_new
