// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/bind.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/toolbar/toolbar_pref_names.h"
#include "chrome/browser/ui/views/controls/rich_hover_button.h"
#include "chrome/browser/ui/views/download/bubble/download_toolbar_ui_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button_menu_model.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/downloads_folder/folder_files.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/ui/views/downloads_bubble/downloads_bubble_hooks.h"
#include "compass/browser/ui/views/downloads_bubble/downloads_hover.h"
#include "compass/browser/ui/views/downloads_bubble/downloads_library_view.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/events/event_utils.h"
#include "ui/views/view_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/widget/widget.h"

namespace compass::downloads_bubble {
namespace {

class DownloadsBubbleBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow_blocking;
    ASSERT_TRUE(downloads_.CreateUniqueTempDir());
    ASSERT_TRUE(screenshots_.CreateUniqueTempDir());
    DownloadPrefs::FromBrowserContext(browser()->GetProfile())
        ->SetDownloadPath(downloads_.GetPath());
    downloads_folder::SetScreenshotFolderForTesting(screenshots_.GetPath());
  }

  void TearDownOnMainThread() override {
    downloads_folder::SetScreenshotFolderForTesting(base::FilePath());
    InProcessBrowserTest::TearDownOnMainThread();
  }

  void Write(const base::ScopedTempDir& dir, const char* name) {
    base::ScopedAllowBlockingForTesting allow_blocking;
    const base::FilePath path =
        dir.GetPath().Append(base::FilePath::FromUTF8Unsafe(name));
    ASSERT_TRUE(base::WriteFile(path, "x"));
    downloads_folder::MarkAsScreenCapture(path);
  }

  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  base::ScopedTempDir downloads_;
  base::ScopedTempDir screenshots_;
};

// Pinned, so it's there before anything is downloaded.
IN_PROC_BROWSER_TEST_F(DownloadsBubbleBrowserTest, ButtonIsPinned) {
  PinnedToolbarActions* actions =
      browser_view()->toolbar_button_provider()->GetPinnedToolbarActions();
  ASSERT_TRUE(actions);
  EXPECT_TRUE(actions->IsActionPinned(kActionShowDownloads));
}

// And it stays pinned: its menu has no Unpin, asking the model to unpin it
// does nothing, and a list saved or synced without it still shows it.
IN_PROC_BROWSER_TEST_F(DownloadsBubbleBrowserTest, ButtonStaysPinned) {
  PinnedToolbarActionsModel* model =
      PinnedToolbarActionsModel::Get(browser()->GetProfile());
  ASSERT_TRUE(model->Contains(kActionShowDownloads));

  PinnedActionToolbarButtonMenuModel menu(browser(), kActionShowDownloads);
  bool has_unpin = false;
  for (size_t i = 0; i < menu.GetItemCount(); ++i) {
    if (menu.GetElementIdentifierAt(i) == kPinnedActionToolbarUnpinElementId) {
      has_unpin = true;
      EXPECT_FALSE(menu.IsVisibleAt(i));
    }
  }
  EXPECT_TRUE(has_unpin);

  model->UpdatePinnedState(kActionShowDownloads, false);
  EXPECT_TRUE(model->Contains(kActionShowDownloads));

  browser()->GetProfile()->GetPrefs()->SetList(::prefs::kPinnedActions,
                                               base::ListValue());
  EXPECT_TRUE(model->Contains(kActionShowDownloads));
  PinnedToolbarActions* actions =
      browser_view()->toolbar_button_provider()->GetPinnedToolbarActions();
  EXPECT_TRUE(actions->IsActionPinned(kActionShowDownloads));

  // Other actions still unpin.
  model->UpdatePinnedState(kActionShowChromeLabs, true);
  ASSERT_TRUE(model->Contains(kActionShowChromeLabs));
  model->UpdatePinnedState(kActionShowChromeLabs, false);
  EXPECT_FALSE(model->Contains(kActionShowChromeLabs));
}

// With no recent downloads, the button opens the tabs on the folders.
IN_PROC_BROWSER_TEST_F(DownloadsBubbleBrowserTest,
                       ListsTheFoldersWithoutRecentDownloads) {
  Write(downloads_, "airdrop.pdf");
  Write(downloads_, "notes.txt");
  Write(screenshots_, "Screenshot 1.png");
  Write(screenshots_, "Screenshot 2.png");

  DownloadToolbarUIController::From(browser())->InvokeUI();
  DownloadsLibraryView* library = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    library = GetBubbleLibraryForTesting(browser_view());
    return library && library->folder_row_count_for_testing() == 2 &&
           library->screenshot_count_for_testing() == 2;
  }));
  EXPECT_EQ(DownloadsLibraryView::Tab::kDownloads, library->selected_tab());
  library->SelectTab(DownloadsLibraryView::Tab::kScreenshots);
  EXPECT_EQ(DownloadsLibraryView::Tab::kScreenshots, library->selected_tab());

  // It follows the folder while it's open.
  Write(downloads_, "new.zip");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return library->folder_row_count_for_testing() == 3; }));

  // Pressing the button again closes it.
  DownloadToolbarUIController::From(browser())->InvokeUI();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !GetBubbleLibraryForTesting(browser_view());
  }));
}

SidebarHeader* FindHeader(views::View* view) {
  if (auto* header = views::AsViewClass<SidebarHeader>(view)) {
    return header;
  }
  for (views::View* child : view->children()) {
    if (SidebarHeader* header = FindHeader(child)) {
      return header;
    }
  }
  return nullptr;
}

// Resting the pointer on the downloads button opens the bubble, and one
// opened that way closes once the pointer has gone (#23). Off in Settings,
// it doesn't.
IN_PROC_BROWSER_TEST_F(DownloadsBubbleBrowserTest, OpensOnHover) {
  // Layout animations end as they start, so the pinned button gets its
  // place without frames (headless).
  auto animation_mode = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_DISABLED);
  // The button in the sidebar header, not in site info (new profiles' way).
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      compass::prefs::kToolbarActionsInSiteInfo, false);
  SidebarHeader* header = FindHeader(browser_view());
  ASSERT_TRUE(header);
  downloads_bubble::DownloadsHoverOpener* hover =
      header->downloads_hover_for_testing();
  ASSERT_TRUE(hover);
  views::View* button = nullptr;
  // Laid out each time: headless, layout waits for a frame that may not come.
  ASSERT_TRUE(base::test::RunUntil([&] {
    // Shown, as after a download (the test profile's starts hidden).
    DownloadToolbarUIController::From(browser())->Show();
    browser_view()->GetWidget()->LayoutRootViewIfNecessary();
    PinnedToolbarActionsContainer* actions = header->GetPinnedToolbarActions();
    button = actions ? actions->GetButtonFor(kActionShowDownloads) : nullptr;
    return button && button->IsDrawn();
  }));
  gfx::Point cursor = button->GetBoundsInScreen().CenterPoint();
  hover->SetCursorPointForTesting(
      base::BindLambdaForTesting([&] { return cursor; }));
  auto move_over_button = [&] {
    ui::MouseEvent event(ui::EventType::kMouseMoved, gfx::Point(), gfx::Point(),
                         ui::EventTimeForNow(), 0, 0);
    ui::Event::DispatcherApi(&event).set_target(button);
    hover->OnMouseEvent(&event);
  };

  move_over_button();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return downloads_bubble::DownloadsHoverOpener::FindBubble(button); }));

  // Away from the button and the bubble: it closes.
  cursor = gfx::Point(-1000, -1000);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !downloads_bubble::DownloadsHoverOpener::FindBubble(button);
  }));

  // Off: resting on it does nothing.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      compass::prefs::kDownloadsOpenOnHover, false);
  cursor = button->GetBoundsInScreen().CenterPoint();
  move_over_button();
  base::RunLoop run_loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, run_loop.QuitClosure(),
      downloads_bubble::DownloadsHoverOpener::kOpenDelay * 2);
  run_loop.Run();
  EXPECT_FALSE(downloads_bubble::DownloadsHoverOpener::FindBubble(button));
}

// Upstream's full bubble gets the tabs: its title gives way to them, and its
// rows and footer move into the Downloads tab.
IN_PROC_BROWSER_TEST_F(DownloadsBubbleBrowserTest, ExtendsUpstreamsDialog) {
  Write(downloads_, "file.txt");
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  views::Widget widget;
  widget.Init(std::move(params));
  auto* dialog =
      widget.SetContentsView(std::make_unique<views::FlexLayoutView>());
  dialog->SetOrientation(views::LayoutOrientation::kVertical);
  auto* header = dialog->AddChildView(std::make_unique<views::FlexLayoutView>());
  auto* title = header->AddChildView(std::make_unique<views::Label>(u"Title"));
  auto* rows = dialog->AddChildView(std::make_unique<views::ScrollView>());
  rows->SetContents(std::make_unique<views::View>());
  // Upstream's footer: "Full download history", its arrow at 20.
  auto* footer = dialog->AddChildView(std::make_unique<views::View>());
  auto* history = footer->AddChildView(std::make_unique<RichHoverButton>(
      views::Button::PressedCallback(), ui::ImageModel(), u"History",
      std::u16string(),
      ui::ImageModel::FromVectorIcon(vector_icons::kOpenInNewFlippableIcon,
                                     ui::kColorIcon, 20)));

  ExtendDownloadDialog(dialog, rows, browser());
  // Drawn at 16, the width its row gives it, so Solar's square isn't cut off.
  EXPECT_EQ(16, history->GetActionIcon().GetVectorIcon().icon_size());
  // The footer's padding is the same on every side.
  const gfx::Insets padding = footer->GetInsets();
  EXPECT_EQ(gfx::Insets(padding.left()), padding);

  ASSERT_EQ(2u, dialog->children().size());
  EXPECT_FALSE(title->GetVisible());
  EXPECT_EQ(2u, header->children().size());
  auto* library = views::AsViewClass<DownloadsLibraryView>(dialog->children()[1]);
  ASSERT_TRUE(library);
  EXPECT_TRUE(library->Contains(rows));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return library->folder_row_count_for_testing() == 1; }));
  EXPECT_LT(DialogWidth(), library->GetPreferredSize().width());
}

}  // namespace
}  // namespace compass::downloads_bubble
