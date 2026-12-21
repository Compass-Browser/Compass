// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/claude/claude_god.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/extensions/webstore_install_with_prompt.h"
#include "chrome/browser/profiles/profile.h"
#include "compass/browser/claude/claude_prefs.h"
#include "compass/browser/ui/webui/settings/settings_catalog.h"
#include "components/crx_file/id_util.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/service_worker_context.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/extension_util.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/browser/webstore_install_result.h"
#include "extensions/common/extension.h"
#include "extensions/common/extension_set.h"
#include "extensions/common/manifest.h"
#include "extensions/common/manifest_handlers/background_info.h"
#include "extensions/common/permissions/permission_message.h"
#include "extensions/common/permissions/permissions_data.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "ui/gfx/native_ui_types.h"
#include "url/origin.h"

namespace compass::claude {

namespace {

const char* TypeName(base::Value::Type type) {
  switch (type) {
    case base::Value::Type::BOOLEAN:
      return "boolean";
    case base::Value::Type::INTEGER:
      return "integer";
    case base::Value::Type::STRING:
      return "string";
    default:
      return "other";
  }
}

std::string Json(const base::Value& value) {
  return base::WriteJson(value).value_or("null");
}

// The user's extensions: not the browser's own (component) ones.
const extensions::Extension* UserExtension(Profile* profile,
                                           const std::string& id) {
  if (!profile) {
    return nullptr;
  }
  const extensions::Extension* extension =
      extensions::ExtensionRegistry::Get(profile)->GetInstalledExtension(id);
  if (!extension ||
      extensions::Manifest::IsComponentLocation(extension->location())) {
    return nullptr;
  }
  return extension;
}

}  // namespace

bool GodModeOn(Profile* profile) {
  return profile && profile->GetPrefs()->GetBoolean(prefs::kGodMode);
}

bool GodAlwaysAllowed(Profile* profile, const std::string& key) {
  return profile && !key.empty() &&
         std::ranges::contains(
             profile->GetPrefs()->GetList(prefs::kGodModeAlwaysAllowed),
             base::Value(key));
}

void RememberGodApproval(Profile* profile, const std::string& key) {
  if (!profile || key.empty() || GodAlwaysAllowed(profile, key)) {
    return;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kGodModeAlwaysAllowed);
  update->Append(key);
}

ClaudeGod::ClaudeGod(ProfileGetter profile) : profile_(std::move(profile)) {}

ClaudeGod::~ClaudeGod() = default;

// Settings --------------------------------------------------------------------

base::ListValue ClaudeGod::ListSettings(const std::string& query) {
  base::ListValue list;
  Profile* profile = profile_.Run();
  if (!profile) {
    return list;
  }
  const std::string wanted = base::ToLowerASCII(query);
  for (const settings::CatalogPref& entry : settings::Catalog()) {
    const PrefService::Preference* pref =
        settings::ServiceFor(entry, profile)->FindPreference(entry.name);
    if (!pref) {
      continue;
    }
    if (!wanted.empty() &&
        base::ToLowerASCII(entry.name).find(wanted) == std::string::npos &&
        base::ToLowerASCII(entry.description).find(wanted) ==
            std::string::npos) {
      continue;
    }
    const bool enforced = pref->IsManaged() || pref->IsExtensionControlled() ||
                          !pref->IsUserModifiable();
    base::DictValue dict;
    dict.Set("name", entry.name);
    dict.Set("description", entry.description);
    dict.Set("type", TypeName(entry.type));
    dict.Set("value", pref->GetValue()->Clone());
    if (enforced) {
      dict.Set("enforced", true);
    }
    if (settings::IsReadOnly(entry.name)) {
      dict.Set("read_only", true);
    }
    if (entry.risky) {
      dict.Set("asks_first", true);
    }
    if (entry.local_state) {
      dict.Set("every_profile", true);
    }
    list.Append(std::move(dict));
  }
  return list;
}

base::expected<bool, std::string> ClaudeGod::CheckSetting(
    const std::string& name,
    const base::Value& value) {
  Profile* profile = profile_.Run();
  const settings::CatalogPref* entry = settings::FindPref(name);
  if (!entry) {
    if (name.starts_with("compass.claude.") ||
        name.starts_with("compass.ai_providers.")) {
      return base::unexpected(
          "Claude's own permissions and keys are the user's to change, in "
          "Compass settings (Claude).");
    }
    return base::unexpected(base::StrCat(
        {"There's no setting named ", name, ". list_settings gives them."}));
  }
  if (!profile) {
    return base::unexpected("No profile to change it in.");
  }
  if (settings::IsReadOnly(name)) {
    return base::unexpected(
        "Safe Browsing's level is the user's to change, in Settings › "
        "Privacy.");
  }
  if (value.type() != entry->type) {
    return base::unexpected(base::StrCat(
        {name, " takes a ", TypeName(entry->type), ", not ", Json(value),
         "."}));
  }
  const PrefService::Preference* pref =
      settings::ServiceFor(*entry, profile)->FindPreference(name);
  if (!pref) {
    return base::unexpected(name + " isn't available in this build.");
  }
  if (pref->IsManaged() || pref->IsExtensionControlled() ||
      !pref->IsUserModifiable()) {
    return base::unexpected(name +
                            " is set by a policy or an extension: it can't "
                            "be changed here.");
  }
  if (!settings::IsValidValue(name, value)) {
    return base::unexpected(base::StrCat(
        {name, " doesn't take ", Json(value), ": ", entry->description}));
  }
  return entry->risky;
}

base::expected<SettingChange, std::string> ClaudeGod::SetSetting(
    const std::string& name,
    base::Value value) {
  // Checked again: the user may have changed something while asked.
  base::expected<bool, std::string> checked = CheckSetting(name, value);
  if (!checked.has_value()) {
    return base::unexpected(checked.error());
  }
  Profile* profile = profile_.Run();
  PrefService* service =
      settings::ServiceFor(*settings::FindPref(name), profile);
  SettingChange change;
  change.name = name;
  change.before = service->GetValue(name).Clone();
  change.after = value.Clone();
  settings::SetPref(*settings::FindPref(name), profile, std::move(value));
  return change;
}

bool ClaudeGod::UndoSetting(const SettingChange& change) {
  Profile* profile = profile_.Run();
  const settings::CatalogPref* entry = settings::FindPref(change.name);
  if (!profile || !entry) {
    return false;
  }
  PrefService* service = settings::ServiceFor(*entry, profile);
  const PrefService::Preference* pref = service->FindPreference(change.name);
  if (!pref || !pref->IsUserModifiable() || *pref->GetValue() != change.after) {
    // Changed again since: Undo would lose that.
    return false;
  }
  settings::SetPref(*entry, profile, change.before.Clone());
  return true;
}

// Extensions ------------------------------------------------------------------

base::ListValue ClaudeGod::ListExtensions() {
  base::ListValue list;
  Profile* profile = profile_.Run();
  if (!profile) {
    return list;
  }
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile);
  for (const scoped_refptr<const extensions::Extension>& extension :
       registry->GenerateInstalledExtensionsSet()) {
    if (extensions::Manifest::IsComponentLocation(extension->location())) {
      continue;
    }
    base::ListValue permissions;
    for (const extensions::PermissionMessage& message :
         extension->permissions_data()->GetPermissionMessages()) {
      permissions.Append(base::UTF16ToUTF8(message.message()));
    }
    base::ListValue hosts;
    for (const std::string& host : extension->permissions_data()
                                       ->active_permissions()
                                       .effective_hosts()
                                       .ToStringVector()) {
      hosts.Append(host);
    }
    list.Append(
        base::DictValue()
            .Set("id", extension->id())
            .Set("name", extension->name())
            .Set("version", extension->VersionString())
            .Set("enabled", registry->enabled_extensions().Contains(
                                extension->id()))
            .Set("unpacked", extensions::Manifest::IsUnpackedLocation(
                                 extension->location()))
            .Set("manifest_version", extension->manifest_version())
            .Set("service_worker",
                 extensions::BackgroundInfo::IsServiceWorkerBased(
                     extension.get()))
            .Set("is_app", extension->is_app())
            .Set("permissions", std::move(permissions))
            .Set("host_permissions", std::move(hosts))
            .Set("folder", extension->path().AsUTF8Unsafe()));
  }
  return list;
}

std::optional<ExtensionInfo> ClaudeGod::FindExtension(const std::string& id) {
  Profile* profile = profile_.Run();
  const extensions::Extension* extension = UserExtension(profile, id);
  if (!extension) {
    return std::nullopt;
  }
  ExtensionInfo info;
  info.id = extension->id();
  info.name = extension->name();
  info.version = extension->VersionString();
  info.enabled = extensions::ExtensionRegistry::Get(profile)
                     ->enabled_extensions()
                     .Contains(id);
  info.unpacked =
      extensions::Manifest::IsUnpackedLocation(extension->location());
  info.path = extension->path();
  return info;
}

base::expected<void, std::string> ClaudeGod::SetExtensionEnabled(
    const std::string& id,
    bool enabled) {
  Profile* profile = profile_.Run();
  const extensions::Extension* extension = UserExtension(profile, id);
  if (!extension) {
    return base::unexpected("No such extension.");
  }
  extensions::ManagementPolicy* policy =
      extensions::ExtensionSystem::Get(profile)->management_policy();
  std::u16string error;
  if (!policy->UserMayModifySettings(extension, &error) ||
      (enabled ? policy->MustRemainDisabled(extension, nullptr)
               : policy->MustRemainEnabled(extension, &error))) {
    return base::unexpected(
        error.empty() ? std::string("A policy keeps it as it is.")
                      : base::UTF16ToUTF8(error));
  }
  extensions::ExtensionRegistrar* registrar =
      extensions::ExtensionRegistrar::Get(profile);
  if (enabled) {
    registrar->EnableExtension(id);
  } else {
    registrar->DisableExtension(
        id, {extensions::disable_reason::DISABLE_USER_ACTION});
  }
  const bool now = extensions::ExtensionRegistry::Get(profile)
                       ->enabled_extensions()
                       .Contains(id);
  if (now != enabled) {
    return base::unexpected(
        enabled ? "It stayed off: it may be blocked, or need the user to "
                  "accept new permissions in chrome://extensions."
                : "It stayed on.");
  }
  return base::ok();
}

base::expected<void, std::string> ClaudeGod::UninstallExtension(
    const std::string& id) {
  Profile* profile = profile_.Run();
  const extensions::Extension* extension = UserExtension(profile, id);
  if (!extension) {
    return base::unexpected("No such extension.");
  }
  std::u16string error;
  if (extensions::ExtensionSystem::Get(profile)
          ->management_policy()
          ->MustRemainInstalled(extension, &error)) {
    return base::unexpected(
        error.empty() ? std::string("A policy keeps it installed.")
                      : base::UTF16ToUTF8(error));
  }
  if (!extensions::ExtensionRegistrar::Get(profile)->UninstallExtension(
          id, extensions::UNINSTALL_REASON_USER_INITIATED, &error)) {
    return base::unexpected(error.empty() ? std::string("It couldn't be removed.")
                                          : base::UTF16ToUTF8(error));
  }
  return base::ok();
}

base::expected<void, std::string> ClaudeGod::ReloadExtension(
    const std::string& id) {
  Profile* profile = profile_.Run();
  if (!UserExtension(profile, id)) {
    return base::unexpected("No such extension.");
  }
  extensions::ExtensionRegistrar::Get(profile)->ReloadExtension(id);
  return base::ok();
}

void ClaudeGod::InstallExtension(const std::string& id,
                                 content::WebContents* tab,
                                 DoneCallback callback) {
  Profile* profile = profile_.Run();
  if (!profile) {
    std::move(callback).Run(base::unexpected("No profile to install it in."));
    return;
  }
  if (!crx_file::id_util::IdIsValid(id)) {
    std::move(callback).Run(base::unexpected(
        "That isn't an extension id: 32 letters from a to p, the end of its "
        "Web Store URL."));
    return;
  }
  if (UserExtension(profile, id)) {
    std::move(callback).Run(base::unexpected("It's installed already."));
    return;
  }
  gfx::NativeWindow parent =
      tab ? tab->GetTopLevelNativeWindow() : gfx::NativeWindow();
  auto installer = base::MakeRefCounted<extensions::WebstoreInstallWithPrompt>(
      id, profile, parent,
      base::BindOnce(
          [](DoneCallback callback, bool success, const std::string& error,
             extensions::webstore_install::Result result) {
            std::move(callback).Run(
                success ? base::expected<std::string, std::string>(
                              "Installed.")
                        : base::unexpected(
                              result ==
                                      extensions::webstore_install::USER_CANCELLED
                                  ? std::string("The user cancelled it.")
                                  : base::StrCat({"It wasn't installed: ",
                                                  error})));
          },
          std::move(callback)));
  installer->BeginInstall();
}

std::vector<ExtensionTarget> ClaudeGod::ListTargets(const std::string& id) {
  std::vector<ExtensionTarget> targets;
  Profile* profile = profile_.Run();
  const extensions::Extension* extension = UserExtension(profile, id);
  if (!extension) {
    return targets;
  }
  const bool worker_based =
      extensions::BackgroundInfo::IsServiceWorkerBased(extension);
  for (const scoped_refptr<content::DevToolsAgentHost>& host :
       content::DevToolsAgentHost::GetOrCreateAll()) {
    const GURL url = host->GetURL();
    if (!url.SchemeIs("chrome-extension") || url.host() != id ||
        host->GetBrowserContext() != profile) {
      continue;
    }
    ExtensionTarget target;
    target.id = host->GetId();
    target.url = url.spec();
    target.title = host->GetTitle();
    target.host = host;
    const std::string type = host->GetType();
    if (type == content::DevToolsAgentHost::kTypeServiceWorker) {
      target.type = "service_worker";
    } else if (type == "background_page") {
      // Upstream says so of offscreen documents too: a worker-based
      // extension has no background page.
      target.type = worker_based ? "offscreen" : "background_page";
    } else if (type == content::DevToolsAgentHost::kTypePage ||
               type == content::DevToolsAgentHost::kTypeFrame) {
      target.type = "page";
    } else {
      target.type = type;
    }
    targets.push_back(std::move(target));
  }
  return targets;
}

void ClaudeGod::StartWorker(const std::string& id,
                            base::OnceCallback<void(bool)> callback) {
  Profile* profile = profile_.Run();
  const extensions::Extension* extension = UserExtension(profile, id);
  if (!extension ||
      !extensions::ExtensionRegistry::Get(profile)->enabled_extensions().Contains(
          id) ||
      !extensions::BackgroundInfo::IsServiceWorkerBased(extension)) {
    std::move(callback).Run(false);
    return;
  }
  content::StoragePartition* partition =
      extensions::util::GetStoragePartitionForExtensionId(id, profile);
  content::ServiceWorkerContext* context =
      partition ? partition->GetServiceWorkerContext() : nullptr;
  if (!context) {
    std::move(callback).Run(false);
    return;
  }
  auto [started, failed] = base::SplitOnceCallback(std::move(callback));
  const GURL scope = extension->url();
  context->StartWorkerForScope(
      scope, blink::StorageKey::CreateFirstParty(url::Origin::Create(scope)),
      base::BindOnce(
          [](base::OnceCallback<void(bool)> done, int64_t,
             content::ChildProcessId, int, const blink::ServiceWorkerToken&) {
            std::move(done).Run(true);
          },
          std::move(started)),
      base::BindOnce(
          [](base::OnceCallback<void(bool)> done,
             content::StatusCodeResponse) { std::move(done).Run(false); },
          std::move(failed)));
}

}  // namespace compass::claude
