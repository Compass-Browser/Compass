// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/claude_prefs.h"

#include <string>

#include "base/uuid.h"
#include "base/values.h"
#include "compass/browser/claude/ai_provider.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace compass::claude::prefs {

namespace {

constexpr char kModeKey[] = "mode";
constexpr char kValuesKey[] = "values";

const base::DictValue* SpaceEntry(const PrefService& prefs,
                                  const base::Uuid& space) {
  return space.is_valid()
             ? prefs.GetDict(kSpaces).FindDict(space.AsLowercaseString())
             : nullptr;
}

}  // namespace

namespace {

// The settings each provider has its own of (ProviderPref()).
constexpr const char* kPerProvider[] = {
    kApiKey,
    kApiKeyHint,
    kBaseUrl,
    kModel,
    kNameLinkFoldersModel,
    kTidyTodayModel,
    kShortTabTitlesModel,
    kCommandBarAskModel,
};

}  // namespace

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterStringPref(kApiKey, std::string());
  registry->RegisterStringPref(kApiKeyHint, std::string());
  registry->RegisterStringPref(kBaseUrl, std::string());
  registry->RegisterIntegerPref(kAuthStyle, 0);
  registry->RegisterIntegerPref(kBackend, 0);
  registry->RegisterStringPref(kClaudeCodePath, std::string());
  // claude_api.h's kDefaultModel; this target stays free of the client's
  // dependencies, as upstream's prefs registration reaches it.
  registry->RegisterStringPref(kModel, "claude-opus-5-5");
  registry->RegisterBooleanPref(kBrowserScope, false);
  registry->RegisterBooleanPref(kAcceptTokenRisks, false);
  registry->RegisterBooleanPref(kMcpEnabled, false);
  registry->RegisterListPref(kMcpAllowedClients);
  registry->RegisterBooleanPref(kMemoryEnabled, true);
  registry->RegisterBooleanPref(kMemorySave, true);
  registry->RegisterIntegerPref(kFilesAccess,
                                static_cast<int>(FilesAccess::kOff));
  registry->RegisterStringPref(kFilesFolder, std::string());
  registry->RegisterBooleanPref(kClaudeCodeOwnTools, false);
  registry->RegisterBooleanPref(kDevTools, false);
  registry->RegisterBooleanPref(kBoosts, false);
  registry->RegisterBooleanPref(kPlugins, false);
  registry->RegisterBooleanPref(kGodMode, false);
  registry->RegisterListPref(kGodModeAlwaysAllowed);
  registry->RegisterDictionaryPref(kSpaces);
  registry->RegisterStringPref(kCacheLevelUrl, std::string());
  registry->RegisterIntegerPref(kCacheLevel, 0);
  registry->RegisterBooleanPref(kNameLinkFolders, false);
  // claude_quick.h's kDefaultQuickModel.
  registry->RegisterStringPref(kNameLinkFoldersModel, "claude-haiku-5-5");
  registry->RegisterBooleanPref(kTidyToday, false);
  registry->RegisterStringPref(kTidyTodayModel, "claude-haiku-5-5");
  registry->RegisterBooleanPref(kShortTabTitles, false);
  registry->RegisterStringPref(kShortTabTitlesModel, "claude-haiku-5-5");
  registry->RegisterBooleanPref(kCommandBarAsk, false);
  registry->RegisterStringPref(kCommandBarAskModel, kDefaultAskModel);
  registry->RegisterBooleanPref(kSidebarOnDevice, false);

  registry->RegisterStringPref(kChatGPTSession, std::string());
  registry->RegisterStringPref(kChatGPTEmail, std::string());
  registry->RegisterStringPref(kChatGPTHostId, std::string());
  registry->RegisterStringPref(kChatGPTClientId, std::string());

  // Other AI providers (docs/design/ai-providers.md): Anthropic's settings
  // above keep their names; another provider's key, base URL and models
  // have its id after them (ProviderPref()).
  registry->RegisterStringPref(kProvider,
                               std::string(ProviderId(AIProvider::kAnthropic)));
  for (AIProvider provider : kAllProviders) {
    if (provider == AIProvider::kAnthropic) {
      continue;
    }
    registry->RegisterStringPref(ProviderPref(kApiKey, provider),
                                 std::string());
    registry->RegisterStringPref(ProviderPref(kApiKeyHint, provider),
                                 std::string());
    registry->RegisterStringPref(ProviderPref(kBaseUrl, provider),
                                 std::string());
    registry->RegisterStringPref(ProviderPref(kModel, provider),
                                 std::string(DefaultChatModel(provider)));
    const std::string quick(DefaultQuickModel(provider));
    for (const char* feature_model :
         {kNameLinkFoldersModel, kTidyTodayModel, kShortTabTitlesModel}) {
      registry->RegisterStringPref(ProviderPref(feature_model, provider),
                                   quick);
    }
    registry->RegisterStringPref(ProviderPref(kCommandBarAskModel, provider),
                                 std::string(DefaultAskModel(provider)));
    // The names before, only to move their values (MigrateProviderPrefs()).
    for (const char* base : kPerProvider) {
      registry->RegisterStringPref(LegacyProviderPref(base, provider),
                                   std::string());
    }
  }
}

bool BrowserScopeOn(const PrefService& prefs) {
  return GroupOn(prefs, kBrowserScope);
}

bool GroupOn(const PrefService& prefs, const char* pref) {
  return prefs.GetBoolean(pref) || prefs.GetBoolean(kGodMode);
}

SpaceMode GetSpaceMode(const PrefService& prefs, const base::Uuid& space) {
  const base::DictValue* entry = SpaceEntry(prefs, space);
  if (!entry) {
    return SpaceMode::kProfile;
  }
  switch (entry->FindInt(kModeKey).value_or(0)) {
    case static_cast<int>(SpaceMode::kOwn):
      return SpaceMode::kOwn;
    case static_cast<int>(SpaceMode::kOff):
      return SpaceMode::kOff;
    default:
      return SpaceMode::kProfile;
  }
}

void SetSpaceMode(PrefService* prefs, const base::Uuid& space, SpaceMode mode) {
  if (!space.is_valid() || GetSpaceMode(*prefs, space) == mode) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, kSpaces);
  const std::string id = space.AsLowercaseString();
  if (mode == SpaceMode::kProfile) {
    update->Remove(id);
    return;
  }
  base::DictValue* entry = update->EnsureDict(id);
  entry->Set(kModeKey, static_cast<int>(mode));
  if (mode == SpaceMode::kOwn && !entry->FindDict(kValuesKey)) {
    base::DictValue values;
    for (const char* pref : kSpacePrefs) {
      // Not a path: the names have dots.
      values.Set(pref, prefs->GetValue(pref).Clone());
    }
    entry->Set(kValuesKey, std::move(values));
  }
}

const base::Value& GetSpaceValue(const PrefService& prefs,
                                 const base::Uuid& space,
                                 const char* pref) {
  const base::Value& profile = prefs.GetValue(pref);
  if (const base::DictValue* entry = SpaceEntry(prefs, space)) {
    if (const base::DictValue* values = entry->FindDict(kValuesKey)) {
      const base::Value* own = values->Find(pref);
      if (own && own->type() == profile.type()) {
        return *own;
      }
    }
  }
  return profile;
}

void SetSpaceValue(PrefService* prefs,
                   const base::Uuid& space,
                   const char* pref,
                   base::Value value) {
  if (GetSpaceMode(*prefs, space) != SpaceMode::kOwn) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, kSpaces);
  update->EnsureDict(space.AsLowercaseString())
      ->EnsureDict(kValuesKey)
      ->Set(pref, std::move(value));
}

void MoveSpace(PrefService* from,
               const base::Uuid& space,
               PrefService* to,
               const base::Uuid& to_space) {
  const base::DictValue* entry = SpaceEntry(*from, space);
  if (!entry || !to_space.is_valid()) {
    return;
  }
  base::DictValue moved = entry->Clone();
  ScopedDictPrefUpdate(to, kSpaces)
      ->Set(to_space.AsLowercaseString(), std::move(moved));
  ScopedDictPrefUpdate(from, kSpaces)->Remove(space.AsLowercaseString());
}

bool AiOnIn(const PrefService& prefs, const base::Uuid& space) {
  return GetSpaceMode(prefs, space) != SpaceMode::kOff;
}

bool SwitchOnIn(const PrefService& prefs,
                const base::Uuid& space,
                const char* pref) {
  return AiOnIn(prefs, space) && GetSpaceValue(prefs, space, pref).GetBool();
}

bool GroupOnIn(const PrefService& prefs,
               const base::Uuid& space,
               const char* pref) {
  return SwitchOnIn(prefs, space, pref) || SwitchOnIn(prefs, space, kGodMode);
}

bool BrowserScopeOnIn(const PrefService& prefs, const base::Uuid& space) {
  return GroupOnIn(prefs, space, kBrowserScope);
}

FilesAccess FilesAccessIn(const PrefService& prefs, const base::Uuid& space) {
  if (!AiOnIn(prefs, space)) {
    return FilesAccess::kOff;
  }
  switch (GetSpaceValue(prefs, space, kFilesAccess).GetInt()) {
    case static_cast<int>(FilesAccess::kSave):
      return FilesAccess::kSave;
    case static_cast<int>(FilesAccess::kFolder):
      return FilesAccess::kFolder;
    default:
      return FilesAccess::kOff;
  }
}

bool GroupOnAnywhere(const PrefService& prefs, const char* pref) {
  if (GroupOn(prefs, pref)) {
    return true;
  }
  for (const auto [id, entry] : prefs.GetDict(kSpaces)) {
    if (GroupOnIn(prefs, base::Uuid::ParseLowercase(id), pref)) {
      return true;
    }
  }
  return false;
}

void MigrateProviderPrefs(PrefService* prefs) {
  for (AIProvider provider : kAllProviders) {
    if (provider == AIProvider::kAnthropic) {
      continue;
    }
    for (const char* base : kPerProvider) {
      const std::string legacy = LegacyProviderPref(base, provider);
      const base::Value* value = prefs->GetUserPrefValue(legacy);
      if (!value) {
        continue;
      }
      const std::string current = ProviderPref(base, provider);
      if (prefs->FindPreference(current)->IsDefaultValue()) {
        prefs->SetString(current, value->GetString());
      }
      prefs->ClearPref(legacy);
    }
  }
  // The old names stored the other providers' values inside Anthropic's
  // setting, making it a dictionary its string pref ignores. What's left of
  // one goes: Anthropic's own value was already replaced.
  for (const char* base : kPerProvider) {
    // A user value of another type is there but read as the default (a
    // string equal to the default goes too, which changes nothing).
    if (prefs->FindPreference(base)->HasUserSetting() &&
        prefs->GetValue(base) == *prefs->GetDefaultPrefValue(base)) {
      prefs->ClearPref(base);
    }
  }
}

}  // namespace compass::claude::prefs
