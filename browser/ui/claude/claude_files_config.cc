// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/claude/claude_files_config.h"

#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/claude/ai_provider.h"
#include "compass/browser/claude/claude_code.h"
#include "compass/browser/claude/claude_prefs.h"
#include "components/prefs/pref_service.h"

namespace compass::claude {

FilesConfig GetFilesConfig(Profile* profile) {
  return GetFilesConfig(profile, base::Uuid());
}

FilesConfig GetFilesConfig(Profile* profile, const base::Uuid& space) {
  const PrefService* prefs = profile->GetPrefs();
  FilesConfig config;
  config.access = prefs::FilesAccessIn(*prefs, space);
  if (config.access == prefs::FilesAccess::kOff) {
    // God mode (docs/design/claude.md, "God mode"): "Save files", each
    // still asking.
    if (!prefs::SwitchOnIn(*prefs, space, prefs::kGodMode)) {
      return config;
    }
    config.access = prefs::FilesAccess::kSave;
  }
  config.folder =
      base::FilePath::FromUTF8Unsafe(prefs->GetString(prefs::kFilesFolder));
  if (config.access == prefs::FilesAccess::kSave && config.folder.empty()) {
    config.folder = DefaultSaveFolder(profile);
  }
  return config;
}

base::FilePath DefaultSaveFolder(Profile* profile) {
  return DownloadPrefs::FromBrowserContext(profile)->DownloadPath();
}

bool ClaudeCodeOwnToolsOn(Profile* profile, const base::Uuid& space) {
  const PrefService* prefs = profile->GetPrefs();
  // Claude Code mode is Anthropic's only (docs/design/ai-providers.md).
  if (prefs::CurrentProvider(*prefs) != AIProvider::kAnthropic ||
      prefs->GetInteger(prefs::kBackend) !=
          static_cast<int>(Backend::kClaudeCode) ||
      !prefs->GetBoolean(prefs::kClaudeCodeOwnTools)) {
    return false;
  }
  const FilesConfig config = GetFilesConfig(profile, space);
  return config.access == prefs::FilesAccess::kFolder &&
         !config.folder.empty();
}

}  // namespace compass::claude
