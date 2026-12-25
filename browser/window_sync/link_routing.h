// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WINDOW_SYNC_LINK_ROUTING_H_
#define COMPASS_BROWSER_WINDOW_SYNC_LINK_ROUTING_H_

#include <cstddef>
#include <string_view>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/window_sync/space_directory.h"

class GURL;
class Profile;

namespace compass {

// Link routing across profiles (docs/design/link-routing.md). A rule is kept
// by the profile whose space it names (its SpaceList, so it syncs with that
// profile's spaces), and a link from another app goes by the rules of every
// listed profile (SpaceDirectory). |profile| below is the profile the link or
// the user is in: the last used one, whose rules come first when two profiles
// have one for the same domain. The others follow in the switcher's order.
// Off the record, guest and system profiles have no rules.

// A rule, and the profile that keeps it.
struct ProfileLinkRule {
  LinkRule rule;
  raw_ptr<Profile> profile = nullptr;
  // Empty for a rule whose space no listed profile has any more. A space of
  // another profile's than |profile| comes from an older version, or a space
  // assigned to another profile there.
  SpaceDirectory::Entry space;
};

// Every rule: |profile|'s by domain, then the other profiles'.
std::vector<ProfileLinkRule> GetLinkRules(Profile* profile);

// A space a rule can name, and its place in the switcher (a space without a
// name goes by it).
struct LinkRuleSpace {
  SpaceDirectory::Entry entry;
  size_t index = 0;
};

// The spaces rules can name: |profile|'s, then the other profiles', each
// profile's together and in the switcher's order.
std::vector<LinkRuleSpace> GetLinkRuleSpaces(Profile* profile);

// Where |url| goes: the most specific rule's space among the rules whose
// space exists. An empty entry if there's none.
SpaceDirectory::Entry FindRoutedSpace(Profile* profile, const GURL& url);

// The space of the rule for exactly |domain| (normalized), or an empty entry.
SpaceDirectory::Entry FindLinkRuleSpace(Profile* profile,
                                        std::string_view domain);

// Makes |domain| (normalized) open in |space|, a listed space or one of
// |profile|'s: a rule of the space's profile, in place of any other profile's
// for the domain, so the domain has one rule. False if |domain| can't have
// one.
bool SetLinkRule(Profile* profile,
                 std::string_view domain,
                 const SpaceDirectory::Entry& space);

// Removes the rule for |domain| that names |space_id|, whichever profile has
// it.
void RemoveLinkRule(Profile* profile,
                    std::string_view domain,
                    const base::Uuid& space_id);

// |from|'s rules for |space|, which is becoming |to|'s |moved|
// (MoveSpaceToProfile()), go along. A domain |to| has a rule for keeps that
// one.
void MoveLinkRulesToProfile(Profile* from,
                            const SpaceModel& space,
                            Profile* to,
                            const SpaceModel& moved);

// How long links wait for profiles that are still loading (a cold start). A
// rule of one that takes longer doesn't count for them.
inline constexpr base::TimeDelta kLinkRulesTimeout = base::Seconds(5);

// Runs |callback| once it's known where |urls| go: when every listed profile's
// spaces are in, or as soon as |profile|'s are if its own rules for the links'
// exact hosts settle it; at the latest after kLinkRulesTimeout. Runs it now if
// it's known already, else in a task. Not at all if |profile| goes first.
void RunWhenLinkRulesKnown(Profile* profile,
                           std::vector<GURL> urls,
                           base::OnceClosure callback);

}  // namespace compass

#endif  // COMPASS_BROWSER_WINDOW_SYNC_LINK_ROUTING_H_
