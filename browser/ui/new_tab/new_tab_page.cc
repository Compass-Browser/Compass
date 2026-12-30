// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/new_tab/new_tab_page.h"

#include <algorithm>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/ui/views/command_bar/command_bar.h"
#include "compass/browser/ui/views/frame/content_frame.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_service.h"
#include "components/url_formatter/url_fixer.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/common/manifest.h"
#include "extensions/common/manifest_handlers/chrome_url_overrides_handler.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace compass {

namespace {

// Pictures bigger than this aren't copied.
constexpr int64_t kMaxImageBytes = 32 * 1024 * 1024;

constexpr base::FilePath::StringViewType kImageExtensions[] = {
    FILE_PATH_LITERAL(".jpg"),  FILE_PATH_LITERAL(".jpeg"),
    FILE_PATH_LITERAL(".png"),  FILE_PATH_LITERAL(".webp"),
    FILE_PATH_LITERAL(".gif"),  FILE_PATH_LITERAL(".avif")};

// The file the start page's picture is kept in: a new name for each, so the
// page's URL for it changes too. |source| has one of kImageExtensions.
base::FilePath NewImageFileName(const base::FilePath& source) {
  return base::FilePath::FromASCII(
      "Compass Start Page " +
      base::NumberToString(base::Time::Now().InMillisecondsSinceUnixEpoch()) +
      base::ToLowerASCII(
          base::FilePath(source.FinalExtension()).MaybeAsASCII()));
}

bool CopyImage(const base::FilePath& source,
               const base::FilePath& target,
               const base::FilePath& previous) {
  std::optional<int64_t> size = base::GetFileSize(source);
  if (!size || *size <= 0 || *size > kMaxImageBytes ||
      !base::CopyFile(source, target)) {
    return false;
  }
  if (!previous.empty() && previous != target) {
    base::DeleteFile(previous);
  }
  return true;
}

// The page of the extension the user chose (prefs::kNewTabExtension), while
// it's on.
std::optional<GURL> GetNewTabExtensionURL(Profile* profile) {
  const std::string& id =
      profile->GetPrefs()->GetString(prefs::kNewTabExtension);
  for (const NewTabExtension& extension : GetNewTabExtensions(profile)) {
    if (extension.id == id) {
      return extension.url;
    }
  }
  return std::nullopt;
}

}  // namespace

prefs::NewTabPage GetNewTabPage(Profile* profile) {
  const PrefService* prefs = profile->GetPrefs();
  if (!prefs->GetBoolean(prefs::kNewTabOpensTab)) {
    return prefs::NewTabPage::kEmpty;
  }
  switch (static_cast<prefs::NewTabPage>(prefs->GetInteger(prefs::kNewTabPage))) {
    case prefs::NewTabPage::kImage:
      return GetNewTabImagePath(profile).empty() ? prefs::NewTabPage::kEmpty
                                                 : prefs::NewTabPage::kImage;
    case prefs::NewTabPage::kWebsite:
      return FixupNewTabURL(prefs->GetString(prefs::kNewTabURL))
                 ? prefs::NewTabPage::kWebsite
                 : prefs::NewTabPage::kEmpty;
    case prefs::NewTabPage::kExtension:
      return GetNewTabExtensionURL(profile) ? prefs::NewTabPage::kExtension
                                            : prefs::NewTabPage::kEmpty;
    case prefs::NewTabPage::kEmpty:
      break;
  }
  return prefs::NewTabPage::kEmpty;
}

std::vector<NewTabExtension> GetNewTabExtensions(Profile* profile) {
  std::vector<NewTabExtension> found;
  if (profile->IsOffTheRecord()) {
    return found;
  }
  for (const scoped_refptr<const extensions::Extension>& extension :
       extensions::ExtensionRegistry::Get(profile)->enabled_extensions()) {
    if (extensions::Manifest::IsComponentLocation(extension->location())) {
      continue;
    }
    const extensions::URLOverrides::URLOverrideMap& overrides =
        extensions::URLOverrides::GetChromeURLOverrides(extension.get());
    if (auto it = overrides.find(chrome::kChromeUINewTabHost);
        it != overrides.end()) {
      found.push_back({extension->id(), extension->name(), it->second});
    }
  }
  std::ranges::sort(found, [](const auto& a, const auto& b) {
    return base::CompareCaseInsensitiveASCII(a.name, b.name) < 0;
  });
  return found;
}

bool OpenStartPage(BrowserWindowInterface* browser) {
  Profile* profile = browser->GetProfile();
  if (!profile->GetPrefs()->GetBoolean(prefs::kNewTabOpensTab)) {
    return false;
  }
  WindowFeatures* features = WindowFeatures::From(browser);
  if (!features || !features->has_tab_strip_bridge() ||
      features->is_parking_window()) {
    return false;
  }
  std::optional<GURL> url;
  switch (GetNewTabPage(profile)) {
    case prefs::NewTabPage::kWebsite:
      url = FixupNewTabURL(profile->GetPrefs()->GetString(prefs::kNewTabURL));
      break;
    case prefs::NewTabPage::kExtension:
      url = GetNewTabExtensionURL(profile);
      break;
    case prefs::NewTabPage::kEmpty:
    case prefs::NewTabPage::kImage:
      break;
  }
  if (url) {
    // A new foreground tab is a new Today entry (TabStripBridge).
    NavigateParams params(browser, *url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    params.window_action = NavigateParams::WindowAction::kShowWindow;
    Navigate(&params);
    return true;
  }
  if (!features->tab_strip_bridge().OpenNewTabEntry()) {
    return false;
  }
  // What's typed or picked loads in the new tab.
  if (CommandBar* bar = CommandBar::From(browser)) {
    bar->Show(command_bar::mojom::Mode::kCurrentEntry,
              HasToolbarInCard(BrowserView::GetBrowserViewForBrowser(browser)));
  }
  return true;
}

base::FilePath GetNewTabImagePath(Profile* profile) {
  const std::string& name = profile->GetPrefs()->GetString(prefs::kNewTabImage);
  if (name.empty()) {
    return base::FilePath();
  }
  const base::FilePath file = base::FilePath::FromUTF8Unsafe(name);
  // Only a file name, in the profile's folder.
  if (file.BaseName() != file || file.ReferencesParent() ||
      !IsNewTabImageFile(file)) {
    return base::FilePath();
  }
  return profile->GetPath().Append(file);
}

bool IsNewTabImageFile(const base::FilePath& path) {
  const base::FilePath::StringType extension =
      base::ToLowerASCII(path.FinalExtension());
  for (base::FilePath::StringViewType allowed : kImageExtensions) {
    if (extension == allowed) {
      return true;
    }
  }
  return false;
}

void SetNewTabImage(Profile* profile,
                    const base::FilePath& source,
                    base::OnceCallback<void(bool)> done) {
  if (!IsNewTabImageFile(source)) {
    std::move(done).Run(false);
    return;
  }
  const base::FilePath target =
      profile->GetPath().Append(NewImageFileName(source));
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&CopyImage, source, target, GetNewTabImagePath(profile)),
      base::BindOnce(
          [](base::WeakPtr<Profile> profile, const base::FilePath& target,
             base::OnceCallback<void(bool)> done, bool copied) {
            if (copied && profile) {
              PrefService* prefs = profile->GetPrefs();
              prefs->SetString(prefs::kNewTabImage,
                               target.BaseName().AsUTF8Unsafe());
              prefs->SetInteger(prefs::kNewTabPage,
                                static_cast<int>(prefs::NewTabPage::kImage));
            }
            std::move(done).Run(copied && profile);
          },
          profile->GetWeakPtr(), target, std::move(done)));
}

std::optional<GURL> FixupNewTabURL(std::string_view text) {
  const std::string trimmed(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (trimmed.empty()) {
    return std::nullopt;
  }
  GURL url = url_formatter::FixupURL(trimmed, std::string());
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::nullopt;
  }
  // A bare host goes over https, as the address field would try first.
  if (url.SchemeIs(url::kHttpScheme) &&
      !base::StartsWith(trimmed, "http://",
                        base::CompareCase::INSENSITIVE_ASCII)) {
    GURL::Replacements https;
    https.SetSchemeStr(url::kHttpsScheme);
    url = url.ReplaceComponents(https);
  }
  return url;
}

}  // namespace compass
