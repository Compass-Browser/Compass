// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_WEBUI_SETTINGS_SETTINGS_CATALOG_H_
#define COMPASS_BROWSER_UI_WEBUI_SETTINGS_SETTINGS_CATALOG_H_

#include <string_view>

#include "base/containers/span.h"
#include "base/values.h"

class PrefService;
class Profile;

namespace compass::settings {

// A pref the settings window's panes, and Claude's god tools
// (docs/design/claude.md, "God mode"), may read and write. Local State's are
// browser-wide (docs/design/settings-window.md, "Prefs").
struct CatalogPref {
  const char* name;
  base::Value::Type type;
  bool local_state;
  // What it does, in English, for Claude (list_settings).
  const char* description;
  // Claude asks the user before changing it (privacy, security, passwords,
  // updates).
  bool risky = false;
  // Only Claude's god tools use it; the settings window has its own way.
  bool ai_only = false;
};

// Every pref in the catalog. Claude's own permissions (compass.claude.*'s
// switches, the key) are never in it: god mode can't widen itself.
base::span<const CatalogPref> Catalog();

// |name|'s entry, or null.
const CatalogPref* FindPref(std::string_view name);

// Whether |value| (of the pref's type) is one the pref takes.
bool IsValidValue(std::string_view name, const base::Value& value);

// Set only through their own methods (Safe Browsing's level).
bool IsReadOnly(std::string_view name);

// The service that holds |pref|: Local State or |profile|'s.
PrefService* ServiceFor(const CatalogPref& pref, Profile* profile);

// Sets |pref| to |value| (checked by the caller). The user's name also
// records when (compass::SetUserName()), for sync.
void SetPref(const CatalogPref& pref, Profile* profile, base::Value value);

}  // namespace compass::settings

#endif  // COMPASS_BROWSER_UI_WEBUI_SETTINGS_SETTINGS_CATALOG_H_
