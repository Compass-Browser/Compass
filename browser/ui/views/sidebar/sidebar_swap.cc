// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/sidebar/sidebar_swap.h"

#include <memory>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/trace_event/trace_event.h"
#include "chrome/browser/extensions/browser_extension_window_controller.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/desktop_browser_window_capabilities.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "compass/browser/window_sync/space_directory.h"
#include "compass/browser/window_sync/space_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/web_modal/web_contents_modal_dialog_manager.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "compass/browser/ui/views/frame/browser_view_exchange.h"
#include "compass/browser/ui/views/sidebar/sidebar_header.h"
#include "compass/browser/ui/views/sidebar/sidebar_tint.h"
#include "compass/browser/ui/views/sidebar/compass_sidebar_view.h"
#include "compass/browser/ui/webui/sidebar/compass_sidebar_ui.h"
#include "compass/browser/window_sync/window_features.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/compositor_lock.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace compass {

namespace {

// The window never holds its last frame longer.
constexpr base::TimeDelta kMaxSwapWait = base::Milliseconds(750);
// A page still loading paints in place after this: the window doesn't wait
// for the network, as Arc's doesn't.
constexpr base::TimeDelta kMaxPagePaintWait = base::Milliseconds(200);
// A sidebar built hidden takes its tree in ~0.5 s in an optimized build, and
// the window doesn't change until it has.
constexpr base::TimeDelta kMaxTreeWait = base::Seconds(2);
base::TimeDelta g_max_tree_wait = kMaxTreeWait;
// Standby windows are built this long after a window settles, and the next
// one this long after the last (each is about 55 ms of the main thread).
constexpr base::TimeDelta kStandbyPrebuildDelay = base::Seconds(3);
constexpr base::TimeDelta kStandbyPrebuildRetry = base::Seconds(1);
base::TimeDelta g_standby_prebuild_delay = kStandbyPrebuildDelay;
bool g_standby_prebuild_pending = false;

bool g_installed = false;

CompassSidebarView* FindSidebar(views::View* view) {
  if (auto* sidebar = views::AsViewClass<CompassSidebarView>(view)) {
    return sidebar;
  }
  for (views::View* child : view->children()) {
    if (CompassSidebarView* sidebar = FindSidebar(child)) {
      return sidebar;
    }
  }
  return nullptr;
}

// |view|'s tints, in tree order.
void CollectTints(views::View* view, std::vector<SidebarTint*>& tints) {
  if (auto* tint = views::AsViewClass<SidebarTint>(view)) {
    tints.push_back(tint);
  }
  for (views::View* child : view->children()) {
    CollectTints(child, tints);
  }
}

std::vector<SidebarTint*> FindTints(views::View* view) {
  std::vector<SidebarTint*> tints;
  CollectTints(view, tints);
  return tints;
}

// A standby window comes back at the width the sidebar has now: a new window
// starts at it (CreateSwapWindow()), but the region keeps its own copy.
void MatchSidebarWidth(BrowserWindowInterface* from,
                       CompassSidebarView& sidebar) {
  const tabs::VerticalTabStripStateController* state =
      tabs::VerticalTabStripStateController::From(from);
  views::View* region = sidebar.parent();
  while (region && !views::IsViewClass<VerticalTabStripRegionView>(region)) {
    region = region->parent();
  }
  if (state && region) {
    views::AsViewClass<VerticalTabStripRegionView>(region)
        ->SetCompassSidebarUncollapsedWidth(state->GetUncollapsedWidth());
  }
}

// Watches a standby window (WindowFeatures::standby()), hidden and empty,
// which upstream doesn't know from any other window of its profile: a tab
// put in it (an extension's, a link opened in the profile's last window) or
// showing it wakes it as an ordinary window, with its own sidebar page, as
// a new window would have opened. Ends once it's no longer the standby
// window. Owns itself.
class StandbyWatch : public TabStripModelObserver,
                     public views::WidgetObserver,
                     public WindowFeatures::Observer {
 public:
  static void Start(BrowserWindowInterface* browser) {
    WindowFeatures* features = WindowFeatures::From(browser);
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
    if (!features || !features->standby() || !view || !view->GetWidget()) {
      return;
    }
    new StandbyWatch(browser, *features, *view->GetWidget());
  }

  StandbyWatch(const StandbyWatch&) = delete;
  StandbyWatch& operator=(const StandbyWatch&) = delete;
  ~StandbyWatch() override = default;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() == TabStripModelChange::kInserted) {
      Wake();
    }
  }

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override {
    if (visible) {
      Wake();
    }
  }
  void OnWidgetDestroying(views::Widget* widget) override { delete this; }

  // WindowFeatures::Observer: taken back by a switch
  // (WindowFeatures::ReturnFromStandby()).
  void OnSpaceSwitched() override {
    if (!features_->standby()) {
      delete this;
    }
  }

 private:
  StandbyWatch(BrowserWindowInterface* browser,
               WindowFeatures& features,
               views::Widget& widget)
      : browser_(browser), features_(&features) {
    // TabStripModelObserver stops observing as it goes.
    browser->GetTabStripModel()->AddObserver(this);
    widget_observation_.Observe(&widget);
    features_observation_.Observe(&features);
  }

  // After the change that woke it: its new bridge observes the same strip.
  void Wake() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&StandbyWatch::WakeNow, browser_->GetWeakPtr()));
    delete this;
  }

  static void WakeNow(base::WeakPtr<BrowserWindowInterface> browser) {
    WindowFeatures* features =
        browser ? WindowFeatures::From(browser.get()) : nullptr;
    // A switch took it back meanwhile, or it's closing.
    if (!features || !features->standby() ||
        browser->capabilities()->IsAttemptingToCloseBrowser()) {
      return;
    }
    features->WakeFromStandby();
    if (BrowserView* view =
            BrowserView::GetBrowserViewForBrowser(browser.get())) {
      if (CompassSidebarView* sidebar = FindSidebar(view)) {
        // Its page went with the swap.
        sidebar->LoadPage();
        sidebar->PreloadCommandBar();
      }
    }
    browser->GetWindow()->Show();
  }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<WindowFeatures> features_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<WindowFeatures, WindowFeatures::Observer>
      features_observation_{this};
};

// The new profile's window, built hidden, gives its view to the shown native
// window (docs/design/profiles-in-place.md). Its sidebar takes the old one's
// page, which slides to the new space as the switch starts and takes the new
// tree once it has the window, as within a profile; the shown window keeps
// its last frame until the page has painted in it. Owns itself.
class ExchangeTransition : public content::WebContentsObserver,
                           public ui::CompositorLockClient {
 public:
  ExchangeTransition(BrowserWindowInterface* old,
                     BrowserWindowInterface* window,
                     base::OnceClosure leave)
      : old_(old->GetWeakPtr()),
        window_(window->GetWeakPtr()),
        leave_(std::move(leave)) {}
  ExchangeTransition(const ExchangeTransition&) = delete;
  ExchangeTransition& operator=(const ExchangeTransition&) = delete;
  ~ExchangeTransition() override = default;

  void Start() {
    TRACE_EVENT0("browser", "Compass.ExchangeTransition.Start");
    timeout_.Start(FROM_HERE, g_max_tree_wait,
                   base::BindOnce(&ExchangeTransition::Exchange,
                                  base::Unretained(this)));
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(window_.get());
    BrowserView* old_view =
        old_ ? BrowserView::GetBrowserViewForBrowser(old_.get()) : nullptr;
    CompassSidebarView* sidebar = view ? FindSidebar(view) : nullptr;
    CompassSidebarView* old_sidebar = old_view ? FindSidebar(old_view) : nullptr;
    if (!sidebar) {
      Exchange();
      return;
    }
    if (old_) {
      MatchSidebarWidth(old_.get(), *sidebar);
    }
    takes_page_ = old_sidebar && old_sidebar->GetWebContents() &&
                  !sidebar->GetWebContents();
    if (!takes_page_) {
      // No page to take: the window loads its own, and changes once it has
      // its tree.
      sidebar->LoadPage();
    }
    // A hidden window's pages render as background ones do, slowly and
    // without frames; these render as if shown, so the window can change
    // sooner, and paint once it has. The page that moves goes hidden as it
    // leaves the old window, and would have no frame for the new one.
    tabs::TabInterface* tab = window_->GetActiveTabInterface();
    for (content::WebContents* contents :
         {takes_page_ ? old_sidebar->GetWebContents()
                      : sidebar->GetWebContents(),
          tab ? tab->GetContents() : nullptr}) {
      if (contents) {
        captures_.push_back(contents->IncrementCapturerCount(
            gfx::Size(), /*stay_hidden=*/true, /*stay_awake=*/false,
            /*is_activity=*/false));
      }
    }
    if (takes_page_) {
      // The page goes on sliding, in its own renderer, and takes the new
      // tree mid-slide as within a profile: the rest of the window needn't
      // wait for it.
      Exchange();
      return;
    }
    Observe(sidebar->GetWebContents());
    WaitForTree();
  }

  // content::WebContentsObserver:
  void PrimaryPageChanged(content::Page& page) override { WaitForTree(); }
  void WebContentsDestroyed() override { Exchange(); }

  // ui::CompositorLockClient:
  void CompositorLockTimedOut() override { Unlock(); }

 private:
  // Calls back once |contents| has painted: its first paint, or a frame with
  // what it shows now.
  class PaintWaiter : public content::WebContentsObserver {
   public:
    // A frame is enough for what has its content: the sidebar, which has its
    // tree, and a page that has loaded. A first paint made hidden may never
    // be reported. A page (|first_paint|) still loading waits for its first
    // paint or, failing that, a frame once it has loaded; a page waits at
    // most kMaxPagePaintWait.
    PaintWaiter(content::WebContents* contents,
                bool first_paint,
                base::OnceClosure painted)
        : painted_(std::move(painted)) {
      if (first_paint) {
        deadline_.Start(FROM_HERE, kMaxPagePaintWait,
                        base::BindOnce(&PaintWaiter::Painted,
                                       base::Unretained(this)));
      }
      if (first_paint && !contents->CompletedFirstVisuallyNonEmptyPaint() &&
          contents->IsLoading()) {
        Observe(contents);
        return;
      }
      WaitForFrame(contents);
    }

    void DidFirstVisuallyNonEmptyPaint() override { Painted(); }
    void DidStopLoading() override {
      content::WebContents* contents = web_contents();
      Observe(nullptr);
      WaitForFrame(contents);
    }
    void WebContentsDestroyed() override { Painted(); }

    bool waiting() const { return !painted_.is_null(); }

   private:
    void WaitForFrame(content::WebContents* contents) {
      contents->GetPrimaryMainFrame()->InsertVisualStateCallback(
          base::BindOnce(
              [](base::WeakPtr<PaintWaiter> waiter, bool) {
                if (waiter) {
                  waiter->Painted();
                }
              },
              weak_factory_.GetWeakPtr()));
    }

    void Painted() {
      deadline_.Stop();
      Observe(nullptr);
      if (painted_) {
        std::move(painted_).Run();
      }
    }

    base::OnceClosure painted_;
    base::OneShotTimer deadline_;
    base::WeakPtrFactory<PaintWaiter> weak_factory_{this};
  };

  void WaitForTree() {
    content::WebUI* web_ui = web_contents()->GetWebUI();
    CompassSidebarUI* ui =
        web_ui ? web_ui->GetController()->GetAs<CompassSidebarUI>() : nullptr;
    if (!ui) {
      return;
    }
    ui->RunWhenTreeShown(base::BindOnce(&ExchangeTransition::Exchange,
                                        weak_factory_.GetWeakPtr()));
  }

  void Exchange() {
    if (exchanged_) {
      return;
    }
    TRACE_EVENT0("browser", "Compass.ExchangeTransition.Exchange");
    exchanged_ = true;
    timeout_.Stop();
    Observe(nullptr);
    BrowserView* old_view =
        old_ ? BrowserView::GetBrowserViewForBrowser(old_.get()) : nullptr;
    BrowserView* view =
        window_ ? BrowserView::GetBrowserViewForBrowser(window_.get())
                : nullptr;
    // Not while either window closes (when quitting, for one).
    if (!old_view || !view || browser_shutdown::IsTryingToQuit() ||
        old_->capabilities()->IsAttemptingToCloseBrowser() ||
        window_->capabilities()->IsAttemptingToCloseBrowser()) {
      Finish();
      return;
    }
    BrowserViewExchange::Exchange(*old_view, *view);
    CompassSidebarView* old_sidebar = FindSidebar(old_view);
    if (CompassSidebarView* sidebar = FindSidebar(view);
        takes_page_ && sidebar && old_sidebar) {
      // Shown already, as the slide ended: it stays put, and shows the new
      // window's tree once it has it.
      sidebar->TakePageFrom(*old_sidebar);
    }
    // The tints (the region's and the frame's) go on from the old window's.
    std::vector<SidebarTint*> tints = FindTints(view);
    std::vector<SidebarTint*> old_tints = FindTints(old_view);
    for (size_t i = 0; i < tints.size() && i < old_tints.size(); ++i) {
      tints[i]->ContinueFrom(*old_tints[i]);
    }
    // And the header, whose extensions differ.
    SidebarHeader* header = SidebarHeader::From(window_.get());
    SidebarHeader* old_header = old_ ? SidebarHeader::From(old_.get()) : nullptr;
    if (header && old_header) {
      header->ContinueFrom(*old_header);
    }

    if (ui::Compositor* compositor = view->GetWidget()->GetCompositor()) {
      lock_ = compositor->GetCompositorLock(this, kMaxSwapWait);
    }
    CompassSidebarView* sidebar = FindSidebar(view);
    tabs::TabInterface* tab = window_->GetActiveTabInterface();
    for (auto [contents, first_paint] :
         {std::pair(sidebar ? sidebar->GetWebContents() : nullptr, false),
          std::pair(tab ? tab->GetContents() : nullptr, true)}) {
      if (contents) {
        waiters_.push_back(std::make_unique<PaintWaiter>(
            contents, first_paint,
            base::BindOnce(&ExchangeTransition::MaybeUnlock,
                           base::Unretained(this))));
      }
    }
    MaybeUnlock();
  }

  void MaybeUnlock() {
    for (const auto& waiter : waiters_) {
      if (waiter->waiting()) {
        return;
      }
    }
    Unlock();
  }

  void Unlock() {
    if (unlocked_) {
      return;
    }
    unlocked_ = true;
    lock_.reset();
    Finish();
  }

  void Finish() {
    TRACE_EVENT0("browser", "Compass.ExchangeTransition.Finish");
    // Tab-modal dialogs (JavaScript ones too) open in the leaving window
    // closed with it; it may stay now, hidden (WindowFeatures::standby()),
    // so they close as their tabs leave, which come back without them.
    if (old_) {
      TabStripModel* strip = old_->GetTabStripModel();
      for (int i = 0; i < strip->count(); ++i) {
        if (auto* dialogs = web_modal::WebContentsModalDialogManager::
                FromWebContents(strip->GetWebContentsAt(i))) {
          dialogs->CloseAllDialogs();
        }
      }
    }
    std::move(leave_).Run();
    // Kept for a switch back (WindowFeatures::LeaveForSwap()).
    if (old_) {
      StandbyWatch::Start(old_.get());
    }
    // And the other profiles' windows, ahead, if they have none.
    if (window_) {
      ScheduleStandbyPrebuild(window_.get());
    }
    // What the window put off so as not to slow the switch down.
    BrowserView* view =
        window_ ? BrowserView::GetBrowserViewForBrowser(window_.get())
                : nullptr;
    if (CompassSidebarView* sidebar = view ? FindSidebar(view) : nullptr) {
      sidebar->PreloadCommandBar();
    }
    delete this;
  }

  base::WeakPtr<BrowserWindowInterface> old_;
  base::WeakPtr<BrowserWindowInterface> window_;
  base::OnceClosure leave_;
  base::OneShotTimer timeout_;
  // The new window takes the old one's sidebar page.
  bool takes_page_ = false;
  bool exchanged_ = false;
  bool unlocked_ = false;
  std::unique_ptr<ui::CompositorLock> lock_;
  std::vector<std::unique_ptr<PaintWaiter>> waiters_;
  std::vector<base::ScopedClosureRunner> captures_;
  base::WeakPtrFactory<ExchangeTransition> weak_factory_{this};
};

// Whether a window is switching, swapping or pulling in a space with a swipe:
// building a window then would stall it.
bool AnyWindowSwitching() {
  bool switching = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        WindowFeatures* features = WindowFeatures::From(browser);
        switching = features && !features->is_parking_window() &&
                    !features->standby() &&
                    (features->is_switching() || features->preview_space());
        return !switching;
      });
  return switching;
}

void PostStandbyPrebuild(base::WeakPtr<BrowserWindowInterface> browser,
                         base::TimeDelta delay);

// Builds one missing standby window, then looks again for the next.
void PrebuildStandby(base::WeakPtr<BrowserWindowInterface> browser) {
  g_standby_prebuild_pending = false;
  if (!browser || browser_shutdown::IsTryingToQuit() ||
      browser->capabilities()->IsAttemptingToCloseBrowser()) {
    return;
  }
  WindowFeatures* features = WindowFeatures::From(browser.get());
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  if (!features || features->is_switching() || !directory) {
    return;
  }
  if (AnyWindowSwitching()) {
    PostStandbyPrebuild(browser, kStandbyPrebuildRetry);
    return;
  }
  for (const SpaceDirectory::Entry& entry : directory->GetSpaces()) {
    Profile* profile = entry.profile;
    if (profile == browser->GetProfile() ||
        SpaceService::Get(profile)->standby_window()) {
      continue;
    }
    if (BrowserWindowInterface* standby =
            BuildStandbyWindow(profile, browser.get())) {
      StandbyWatch::Start(standby);
      // The next one, if any, later.
      PostStandbyPrebuild(browser, kStandbyPrebuildRetry);
      return;
    }
  }
}

void PostStandbyPrebuild(base::WeakPtr<BrowserWindowInterface> browser,
                         base::TimeDelta delay) {
  if (g_standby_prebuild_pending) {
    return;
  }
  g_standby_prebuild_pending = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::BindOnce(&PrebuildStandby, std::move(browser)), delay);
}

}  // namespace

void ScheduleStandbyPrebuild(BrowserWindowInterface* browser) {
  PostStandbyPrebuild(browser->GetWeakPtr(), g_standby_prebuild_delay);
}

void SetStandbyPrebuildDelayForTesting(base::TimeDelta delay) {
  g_standby_prebuild_delay = delay;
}

void SetMaxTreeWaitForTesting(base::TimeDelta wait) {
  g_max_tree_wait = wait;
}

void InstallSwapPresenter() {
  if (g_installed) {
    return;
  }
  g_installed = true;
  // A standby window is hidden and empty: to extensions, not there.
  extensions::BrowserExtensionWindowController::SetCompassHiddenWindowPredicate(
      base::BindRepeating([](BrowserWindowInterface* browser) {
        WindowFeatures* features = WindowFeatures::From(browser);
        return features && features->standby();
      }));
  SetSwapPresenter(base::BindRepeating([](BrowserWindowInterface* old,
                                          BrowserWindowInterface* window,
                                          base::OnceClosure leave) {
    (new ExchangeTransition(old, window, std::move(leave)))->Start();
  }));
}

}  // namespace compass
