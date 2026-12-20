// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/onboarding/onboarding.h"

#include <memory>
#include <string>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/first_run/first_run.h"
#include "chrome/browser/profiles/profile.h"
#include "ui/base/base_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/webui/welcome/welcome_ui.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/mojom/ui_base_types.mojom-shared.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/webview/web_dialog_view.h"
#include "ui/views/widget/widget.h"
#include "ui/web_dialogs/web_dialog_delegate.h"

namespace compass::onboarding {
namespace {

// The dialog's size: the page's card with room around it.
constexpr gfx::Size kDialogSize(600, 640);

bool g_considered = false;
std::optional<bool> g_first_run_for_testing;

// The open dialog's page, for tests.
base::WeakPtr<content::WebContents>& DialogContents() {
  static base::NoDestructor<base::WeakPtr<content::WebContents>> contents;
  return *contents;
}

// compass://welcome in a dialog over its window, modal to it. Closing it
// any way (the page's Finish(), Escape) marks the onboarding done. Deletes
// itself when the dialog closes (WebDialogDelegate's default).
class OnboardingDialog : public ui::WebDialogDelegate {
 public:
  OnboardingDialog() {
    set_dialog_content_url(WelcomeUrl());
    set_dialog_modal_type(ui::mojom::ModalType::kWindow);
    set_dialog_size(kDialogSize);
    set_show_dialog_title(false);
    set_can_resize(false);
    // The page's Finish() closes its contents, which closes the dialog.
    set_can_close(true);
    RegisterOnDialogClosedCallback(base::BindOnce([](const std::string&) {
      g_browser_process->local_state()->SetBoolean(prefs::kOnboardingDone,
                                                   true);
    }));
  }
};

}  // namespace

void MaybeOpenOnboarding(BrowserWindowInterface* browser) {
  if (g_considered) {
    return;
  }
  WindowFeatures* features = WindowFeatures::From(browser);
  if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      browser->GetProfile()->IsOffTheRecord() || !features ||
      features->is_parking_window()) {
    return;
  }
  // The first window the user sees decides.
  g_considered = true;
  // When Compass was first used, for anniversaries (once ever).
  EnsureFirstUseTime(*g_browser_process->local_state());
  const bool forced = base::CommandLine::ForCurrentProcess()->HasSwitch(
      kForceOnboardingSwitch);
  if (!forced &&
      (!g_first_run_for_testing.value_or(first_run::IsChromeFirstRun()) ||
       g_browser_process->local_state()->GetBoolean(
           prefs::kOnboardingDone))) {
    return;
  }
  views::Widget* parent = views::Widget::GetWidgetForNativeWindow(
      browser->GetWindow()->GetNativeWindow());
  if (!parent) {
    return;
  }
  gfx::NativeWindow dialog = chrome::ShowWebDialog(
      parent->GetNativeView(), browser->GetProfile(), new OnboardingDialog());
  // Its page, for tests: the dialog's widget delegate is its WebDialogView
  // (ShowWebDialogWithParams()).
  views::Widget* widget = views::Widget::GetWidgetForNativeWindow(dialog);
  if (widget && widget->widget_delegate()) {
    auto* view = static_cast<views::WebDialogView*>(
        widget->widget_delegate()->AsDialogDelegate());
    if (content::WebContents* contents = view->web_contents()) {
      DialogContents() = contents->GetWeakPtr();
    }
  }
}

content::WebContents* GetOnboardingDialogContentsForTesting() {
  return DialogContents().get();
}

void SetFirstRunForOnboardingForTesting(std::optional<bool> first_run) {
  g_considered = false;
  g_first_run_for_testing = first_run;
}

}  // namespace compass::onboarding
