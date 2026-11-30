// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/toast_look/toast_look.h"

#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/toasts/api/toast_id.h"
#include "chrome/browser/ui/toasts/toast_controller.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/ui/views/find_bar/find_bar.h"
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

}  // namespace
}  // namespace compass::toasts
