// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toast_look/toast_look.h"

#include <set>
#include <string_view>

#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/api/toast_registry.h"
#include "chrome/browser/ui/toasts/api/toast_specification.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/browser/ui/toasts/toast_service.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/browser/profiles/profile.h"
#include "components/tabs/public/tab_interface.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/find_bar/find_bar.h"
#include "compass/media/webkit/browser/webkit_player_pref.h"
#include "components/prefs/pref_service.h"
#include "ui/events/base_event_utils.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/test/button_test_api.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/widget/widget.h"

namespace compass::toasts {
namespace {

class ToastLookBrowserTest : public InProcessBrowserTest {
 protected:
  ToastController* controller() { return ToastController::From(browser()); }

  // Shows "Link copied" and waits for its widget to settle in place.
  gfx::Rect ShowToast() {
    EXPECT_TRUE(controller()->MaybeShowToast(ToastParams(ToastId::kLinkCopied)));
    views::Widget* widget = controller()->GetToastWidgetForTesting();
    EXPECT_TRUE(widget);
    ::toasts::ToastView* view = controller()->GetToastViewForTesting();
    EXPECT_TRUE(base::test::RunUntil([&] {
      return widget->GetWindowBoundsInScreen() ==
             view->GetDesiredWidgetBounds();
    }));
    return widget->GetWindowBoundsInScreen();
  }

  gfx::Rect Card() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->multi_contents_view()
        ->GetBoundsInScreen();
  }
};

// The pill (inside its shadow) sits kToastCardPadding in from the card's top
// and trailing edges.
IN_PROC_BROWSER_TEST_F(ToastLookBrowserTest, TopTrailingCornerOfTheCard) {
  const gfx::Rect toast = ShowToast();
  const gfx::Rect card = Card();
  const int shadow = views::BubbleBorder::kShadowBlur;
  EXPECT_EQ(toast.right() - shadow, card.right() - kToastCardPadding);
  EXPECT_EQ(toast.y() + shadow, card.y() + kToastCardPadding);
  EXPECT_GT(toast.x(), card.CenterPoint().x() - toast.width());
}

// With the find bar open in that corner, the toast goes under it.
IN_PROC_BROWSER_TEST_F(ToastLookBrowserTest, UnderTheFindBar) {
  chrome::ExecuteCommand(browser(), IDC_FIND);
  FindBar* bar = FindBar::From(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return bar->IsShowing(); }));
  const gfx::Rect toast = ShowToast();
  EXPECT_GE(toast.y(), bar->GetBoundsInScreen().bottom() -
                           views::BubbleBorder::kShadowBlur);
}

// A site moved to WebKit after a Widevine failure gets Compass's pill, whose
// "Turn Off" puts the site back on Widevine.
IN_PROC_BROWSER_TEST_F(ToastLookBrowserTest, WebKitPlayerPill) {
  const GURL site("https://video.example.com/film/1");
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  ASSERT_TRUE(webkit::MoveToWebKitPlayerAfterWidevineFailure(
      prefs, site, webkit::WidevineFailure::kKeysRestricted));
  webkit::NotifySiteMovedToWebKit(
      browser()->GetActiveTabInterface()->GetContents(), site);
  ASSERT_EQ(controller()->GetCurrentToastId(), ToastId::kCompassWebKitPlayer);

  ::toasts::ToastView* view = controller()->GetToastViewForTesting();
  ASSERT_TRUE(view && view->action_button_for_testing());
  views::test::ButtonTestApi(view->action_button_for_testing())
      .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(),
                                  gfx::Point(), ui::EventTimeForNow(), 0, 0));
  EXPECT_EQ(prefs->GetDict(prefs::kWebKitPlayerSites).FindBool("example.com"),
            std::optional<bool>(false));
  EXPECT_FALSE(webkit::IsWebKitPlayerOnFor(prefs, site));
}

// Every toast of Compass's (toast_id.h: from kCompassWebKitPlayer to the last
// one, so a new one too) has its own name and text, and can show. Upstream
// adds IDs next to them: a merge may drop one.
IN_PROC_BROWSER_TEST_F(ToastLookBrowserTest, CompassToastsAreRegistered) {
  const ToastRegistry* registry =
      ToastService::From(browser())->toast_registry();
  std::set<std::string_view> names;
  std::set<int> texts;
  constexpr int kFirst = static_cast<int>(ToastId::kCompassWebKitPlayer);
  constexpr int kLast = static_cast<int>(ToastId::kMaxValue);
  EXPECT_GE(kLast, static_cast<int>(ToastId::kCompassTextFromImageFailed));
  for (int id = kFirst; id <= kLast; ++id) {
    SCOPED_TRACE(id);
    const ToastId toast = static_cast<ToastId>(id);
    EXPECT_TRUE(GetToastName(toast).starts_with("Compass"));
    EXPECT_TRUE(names.insert(GetToastName(toast)).second);
    const ToastSpecification* specification =
        registry->GetToastSpecification(toast);
    ASSERT_TRUE(specification);
    EXPECT_TRUE(texts.insert(specification->body_string_id()).second);
  }

  // The one no other test shows.
  ASSERT_TRUE(controller()->MaybeShowToast(
      ToastParams(ToastId::kCompassTextFromImageFailed)));
  EXPECT_EQ(controller()->GetCurrentToastId(),
            ToastId::kCompassTextFromImageFailed);
  EXPECT_TRUE(controller()->GetToastViewForTesting());
}

}  // namespace
}  // namespace compass::toasts
