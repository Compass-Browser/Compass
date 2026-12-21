// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/settings/settings_window_handler.h"

#include <utility>

#include "base/apple/bundle_locations.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/browser_import/app_icon.h"
#import "compass/browser/ui/cocoa/app_icon_variants_mac.h"
#include "compass/browser/ui/cocoa/restore_app_icon.h"
#include "components/prefs/pref_service.h"
#include "skia/ext/skia_utils_mac.h"
#include "third_party/skia/include/core/SkBitmap.h"

namespace compass {
namespace {

using IconChoices = std::vector<sidebar::mojom::AppIconChoicePtr>;

// Startup and all profiles share one app bundle. Keep file operations ordered
// even if a settings window closes while a change is in flight.
base::SequencedTaskRunner& IconFileSequence() {
  static const base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>>
      runner(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE}));
  return **runner;
}

IconChoices ReadChoices() {
  IconChoices choices;
  // The fallback app.icns has an opaque white canvas around the rounded
  // icon. Use the original SVG for a transparent preview in both themes.
  choices.push_back(
      sidebar::mojom::AppIconChoice::New("", "/settings_window/compass.svg"));
  NSBundle* app = base::apple::OuterBundle();
  for (NSURL* url in app_icon::Variants(app)) {
    NSImage* image = app_icon::LoadVariant(app, url);
    if (!image.valid) {
      continue;
    }
    // Two pixels per CSS pixel for the 48px preview on Retina displays.
    image.size = NSMakeSize(96, 96);
    NSString* icon_id = url.lastPathComponent.stringByDeletingPathExtension;
    choices.push_back(sidebar::mojom::AppIconChoice::New(
        base::SysNSStringToUTF8(icon_id),
        browser_import::PngDataUrl(
            skia::NSImageToSkBitmap(image, /*is_opaque=*/false))));
  }
  return choices;
}

struct AppliedIcon {
  bool ok;
  NSImage* image;
};

AppliedIcon ApplyOnFileSequence(const std::string& id, bool restoring) {
  NSImage* image = nil;
  const bool ok =
      app_icon::Apply(base::apple::OuterBundle(), base::SysUTF8ToNSString(id),
                      restoring, &image);
  return {ok, image};
}

void OnIconApplied(const std::string& id,
                   base::OnceCallback<void(bool)> done,
                   AppliedIcon result) {
  if (result.ok && g_browser_process && g_browser_process->local_state()) {
    NSApp.applicationIconImage = result.image;
    auto* state = g_browser_process->local_state();
    state->SetString(prefs::kAppIcon, id);
    state->SetBoolean(prefs::kAppIconPreferGlass,
                      !id.empty() && app_icon::UseLiquidGlass());
  }
  if (done) {
    std::move(done).Run(result.ok);
  }
}

void ApplyChoice(const std::string& id,
                 bool restoring,
                 base::OnceCallback<void(bool)> done) {
  IconFileSequence().PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ApplyOnFileSequence, id, restoring),
      base::BindOnce(&OnIconApplied, id, std::move(done)));
}

}  // namespace

void RestoreAppIcon() {
  auto* state = g_browser_process->local_state();
  const std::string& id = state->GetString(prefs::kAppIcon);
  if (!id.empty()) {
    // An OS upgrade can change the artwork without replacing the app or
    // its Finder icon. Refresh the file once when the preferred set changes.
    const bool same_style = state->GetBoolean(prefs::kAppIconPreferGlass) ==
                            app_icon::UseLiquidGlass();
    ApplyChoice(id, /*restoring=*/same_style, {});
  }
}

void SettingsWindowHandler::GetAppIcons(GetAppIconsCallback callback) {
  IconFileSequence().PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ReadChoices),
      base::BindOnce(
          [](GetAppIconsCallback reply, IconChoices choices) {
            if (!g_browser_process || !g_browser_process->local_state()) {
              std::move(reply).Run({}, {});
              return;
            }
            std::move(reply).Run(
                std::move(choices),
                g_browser_process->local_state()->GetString(prefs::kAppIcon));
          },
          std::move(callback)));
}

void SettingsWindowHandler::SetAppIcon(const std::string& id,
                                       SetAppIconCallback callback) {
  CountChange();
  ApplyChoice(id, false, std::move(callback));
}

}  // namespace compass
