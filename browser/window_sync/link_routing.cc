// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/link_routing.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/space_service.h"
#include "url/gurl.h"

namespace compass {

namespace {

// The profiles whose rules count, |profile| first.
std::vector<Profile*> GetRuleProfiles(Profile* profile) {
  if (!profile || !SpaceDirectory::IsListable(profile)) {
    return {};
  }
  std::vector<Profile*> profiles = {profile};
  if (SpaceDirectory* directory = SpaceDirectory::Get()) {
    for (const SpaceDirectory::Entry& entry : directory->GetSpaces()) {
      if (!std::ranges::contains(profiles, entry.profile.get())) {
        profiles.push_back(entry.profile);
      }
    }
  }
  return profiles;
}

SpaceList& GetSpaceList(Profile* profile) {
  return SpaceService::Get(profile)->space_list();
}

// The space a rule of |profile| names.
SpaceDirectory::Entry FindSpace(Profile* profile, const base::Uuid& id) {
  if (SpaceModel* space = GetSpaceList(profile).FindSpace(id)) {
    return {profile, space};
  }
  SpaceDirectory* directory = SpaceDirectory::Get();
  return directory ? directory->FindSpace(id) : SpaceDirectory::Entry();
}

// Whether FindRoutedSpace(|profile|, |url|) can't change any more: every
// listed profile is in, or no other can have a better rule.
bool IsRouteKnown(Profile* profile, const GURL& url) {
  if (!SpaceService::Get(profile)->loaded()) {
    return false;
  }
  SpaceDirectory* directory = SpaceDirectory::Get();
  if (!directory || directory->IsLoaded()) {
    return true;
  }
  const std::optional<LinkRule> rule =
      GetSpaceList(profile).link_rules().Match(url);
  return rule && GetSpaceList(profile).FindSpace(rule->space_id) &&
         NormalizeLinkRuleDomain(url.host()) == rule->domain;
}

bool AreRoutesKnown(Profile* profile, const std::vector<GURL>& urls) {
  return std::ranges::all_of(
      urls, [&](const GURL& url) { return IsRouteKnown(profile, url); });
}

// Waits for the profiles, then runs the callback and goes.
class LinkRulesWaiter : public SpaceDirectory::Observer {
 public:
  LinkRulesWaiter(Profile* profile,
                  std::vector<GURL> urls,
                  base::OnceClosure callback)
      : profile_(profile->GetWeakPtr()),
        urls_(std::move(urls)),
        callback_(std::move(callback)) {
    if (SpaceDirectory* directory = SpaceDirectory::Get()) {
      directory->AddObserver(this);
    }
    // The directory says when its listed profiles are in; this one may not be
    // listed.
    SpaceService::Get(profile)->RunWhenLoaded(base::BindOnce(
        &LinkRulesWaiter::Check, weak_factory_.GetWeakPtr()));
    timeout_.Start(FROM_HERE, kLinkRulesTimeout,
                   base::BindOnce(&LinkRulesWaiter::Finish,
                                  base::Unretained(this)));
  }

  // SpaceDirectory::Observer:
  void OnDirectoryChanged() override { Check(); }

 private:
  ~LinkRulesWaiter() override = default;

  void Check() {
    if (!finishing_ && (!profile_ || AreRoutesKnown(profile_.get(), urls_))) {
      // In a task: the spaces may be changing.
      finishing_ = true;
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&LinkRulesWaiter::Finish,
                                    weak_factory_.GetWeakPtr()));
    }
  }

  void Finish() {
    // It goes with the profile manager, at shutdown.
    if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
      directory->RemoveObserver(this);
    }
    base::OnceClosure callback = std::move(callback_);
    const bool run = !!profile_;
    delete this;
    if (run) {
      std::move(callback).Run();
    }
  }

  const base::WeakPtr<Profile> profile_;
  const std::vector<GURL> urls_;
  base::OnceClosure callback_;
  base::OneShotTimer timeout_;
  bool finishing_ = false;
  base::WeakPtrFactory<LinkRulesWaiter> weak_factory_{this};
};

}  // namespace

std::vector<ProfileLinkRule> GetLinkRules(Profile* profile) {
  std::vector<ProfileLinkRule> rules;
  for (Profile* keeper : GetRuleProfiles(profile)) {
    for (LinkRule& rule : GetSpaceList(keeper).link_rules().rules()) {
      const SpaceDirectory::Entry space = FindSpace(keeper, rule.space_id);
      rules.push_back({std::move(rule), keeper, space});
    }
  }
  return rules;
}

std::vector<LinkRuleSpace> GetLinkRuleSpaces(Profile* profile) {
  std::vector<LinkRuleSpace> all;
  SpaceDirectory* directory = SpaceDirectory::Get();
  if (directory && directory->IsListed(profile)) {
    for (const SpaceDirectory::Entry& entry : directory->GetSpaces()) {
      all.push_back({entry, all.size()});
    }
  } else if (SpaceDirectory::IsListable(profile)) {
    for (const auto& space : GetSpaceList(profile).spaces()) {
      all.push_back({{profile, space.get()}, all.size()});
    }
  }
  std::vector<LinkRuleSpace> spaces;
  for (Profile* keeper : GetRuleProfiles(profile)) {
    std::ranges::copy_if(all, std::back_inserter(spaces),
                         [&](const LinkRuleSpace& space) {
                           return space.entry.profile == keeper;
                         });
  }
  return spaces;
}

SpaceDirectory::Entry FindRoutedSpace(Profile* profile, const GURL& url) {
  SpaceDirectory::Entry found;
  size_t found_length = 0;
  for (Profile* keeper : GetRuleProfiles(profile)) {
    // Every match is the host or a parent domain of it, so the longest is the
    // most specific. At a tie the first profile's stays.
    for (const LinkRule& rule :
         GetSpaceList(keeper).link_rules().MatchAll(url)) {
      if (rule.domain.size() <= found_length) {
        break;
      }
      if (const SpaceDirectory::Entry entry = FindSpace(keeper, rule.space_id);
          entry.space) {
        found = entry;
        found_length = rule.domain.size();
        break;
      }
    }
  }
  return found;
}

SpaceDirectory::Entry FindLinkRuleSpace(Profile* profile,
                                        std::string_view domain) {
  for (Profile* keeper : GetRuleProfiles(profile)) {
    const base::Uuid* id = GetSpaceList(keeper).link_rules().Find(domain);
    if (const SpaceDirectory::Entry entry =
            id ? FindSpace(keeper, *id) : SpaceDirectory::Entry();
        entry.space) {
      return entry;
    }
  }
  return {};
}

bool SetLinkRule(Profile* profile,
                 std::string_view domain,
                 const SpaceDirectory::Entry& space) {
  if (!space.space || !SpaceDirectory::IsListable(space.profile) ||
      NormalizeLinkRuleDomain(domain) != domain) {
    return false;
  }
  GetSpaceList(space.profile).SetLinkRule(domain, space.space->id());
  for (Profile* keeper : GetRuleProfiles(profile)) {
    if (keeper != space.profile) {
      GetSpaceList(keeper).RemoveLinkRule(domain);
    }
  }
  return true;
}

void RemoveLinkRule(Profile* profile,
                    std::string_view domain,
                    const base::Uuid& space_id) {
  for (Profile* keeper : GetRuleProfiles(profile)) {
    const base::Uuid* id = GetSpaceList(keeper).link_rules().Find(domain);
    if (id && *id == space_id) {
      GetSpaceList(keeper).RemoveLinkRule(domain);
    }
  }
}

void MoveLinkRulesToProfile(Profile* from,
                            const SpaceModel& space,
                            Profile* to,
                            const SpaceModel& moved) {
  SpaceList& source = GetSpaceList(from);
  SpaceList& target = GetSpaceList(to);
  for (const LinkRule& rule : source.link_rules().rules()) {
    if (rule.space_id != space.id()) {
      continue;
    }
    source.RemoveLinkRule(rule.domain);
    // One whose space is gone gives way.
    const base::Uuid* existing = target.link_rules().Find(rule.domain);
    if (!existing || !target.FindSpace(*existing)) {
      target.SetLinkRule(rule.domain, moved.id());
    }
  }
}

void RunWhenLinkRulesKnown(Profile* profile,
                           std::vector<GURL> urls,
                           base::OnceClosure callback) {
  if (!SpaceDirectory::IsListable(profile) || AreRoutesKnown(profile, urls)) {
    std::move(callback).Run();
    return;
  }
  // Deletes itself.
  new LinkRulesWaiter(profile, std::move(urls), std::move(callback));
}

}  // namespace compass
