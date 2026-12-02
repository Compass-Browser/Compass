// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_UI_CLAUDE_CLAUDE_GOD_H_
#define COMPASS_BROWSER_UI_CLAUDE_CLAUDE_GOD_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "compass/browser/claude/claude_tools.h"

class Profile;

namespace compass::claude {

// Whether god mode is on in |profile| (prefs::kGodMode).
bool GodModeOn(Profile* profile);

// God mode's "Don't ask again" (prefs::kGodModeAlwaysAllowed): whether the
// user answered it for |key| (ApprovalRequest::remember_key), and to
// remember that they did.
bool GodAlwaysAllowed(Profile* profile, const std::string& key);
void RememberGodApproval(Profile* profile, const std::string& key);

// God mode's settings and extensions for the god tools (GodDelegate;
// docs/design/claude.md, "God mode"), in the profile |profile| gives at each
// call: the chat's, or the one an MCP call acts in.
class ClaudeGod : public GodDelegate {
 public:
  using ProfileGetter = base::RepeatingCallback<Profile*()>;

  explicit ClaudeGod(ProfileGetter profile);
  ClaudeGod(const ClaudeGod&) = delete;
  ClaudeGod& operator=(const ClaudeGod&) = delete;
  ~ClaudeGod() override;

  // GodDelegate:
  base::ListValue ListSettings(const std::string& query) override;
  base::expected<bool, std::string> CheckSetting(
      const std::string& name,
      const base::Value& value) override;
  base::expected<SettingChange, std::string> SetSetting(
      const std::string& name,
      base::Value value) override;
  bool UndoSetting(const SettingChange& change) override;
  base::ListValue ListExtensions() override;
  std::optional<ExtensionInfo> FindExtension(const std::string& id) override;
  base::expected<void, std::string> SetExtensionEnabled(const std::string& id,
                                                        bool enabled) override;
  base::expected<void, std::string> UninstallExtension(
      const std::string& id) override;
  base::expected<void, std::string> ReloadExtension(
      const std::string& id) override;
  void InstallExtension(const std::string& id,
                        content::WebContents* tab,
                        DoneCallback callback) override;
  std::vector<ExtensionTarget> ListTargets(const std::string& id) override;
  void StartWorker(const std::string& id,
                   base::OnceCallback<void(bool)> callback) override;

 private:
  ProfileGetter profile_;
  base::WeakPtrFactory<ClaudeGod> weak_factory_{this};
};

}  // namespace compass::claude

#endif  // COMPASS_BROWSER_UI_CLAUDE_CLAUDE_GOD_H_
