// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/tab_strip_bridge.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/base64.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/closed_entries.h"
#include "compass/browser/sidebar/link_folders.h"
#include "compass/browser/sidebar/sidebar_serializer.h"
#include "compass/browser/sidebar/split_layout.h"
#include "compass/browser/window_sync/empty_tab.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/move_tab.h"
#include "compass/browser/window_sync/restored_tab_matcher.h"
#include "compass/browser/window_sync/undo_close.h"
#include "compass/browser/window_sync/window_features.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/strings/grit/components_strings.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/codec/jpeg_codec.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/range/range.h"

namespace compass {

namespace {

// How long a resize of two panes pauses before the entry gets its sizes.
constexpr base::TimeDelta kSplitResizePause = base::Milliseconds(400);

// The upstream visual data that shows |split| (docs/design/sidebar.md,
// "Split layouts"). Upstream knows a row or a column, and the ratio of two
// panes; a grid is a row to it, which MultiContentsView (patches/) draws as
// the entry says, as it does the sizes of more than two panes
// (SplitPanesSource).
split_tabs::SplitTabVisualData VisualDataFor(const SidebarNode& split) {
  const bool stacked =
      GetSplitLayout(split) == SidebarNode::SplitLayout::kStacked;
  split_tabs::SplitTabVisualData visual(
      stacked ? split_tabs::SplitTabLayout::kStacked
              : split_tabs::SplitTabLayout::kSideBySide);
  if (split.children().size() == 2u) {
    visual.set_split_ratio(GetSplitFractions(split)[0]);
  }
  return visual;
}

// The layout |visual| shows |split| in. Upstream's row under a grid stays a
// grid.
SidebarNode::SplitLayout LayoutFromVisualData(
    const SidebarNode& split,
    const split_tabs::SplitTabVisualData& visual) {
  if (visual.split_layout() == split_tabs::SplitTabLayout::kStacked) {
    return SidebarNode::SplitLayout::kStacked;
  }
  return GetSplitLayout(split) == SidebarNode::SplitLayout::kGrid
             ? SidebarNode::SplitLayout::kGrid
             : SidebarNode::SplitLayout::kSideBySide;
}

// The pane sizes |visual| gives |split|: upstream's ratio for two panes;
// more keep theirs while the layout stays (two always do: their ratio is
// the same whichever way they're laid out).
std::vector<double> SharesFromVisualData(
    const SidebarNode& split,
    const split_tabs::SplitTabVisualData& visual) {
  if (split.children().size() == 2u) {
    const double ratio = visual.split_ratio();
    if (std::abs(ratio - 0.5) < 0.001) {
      return {};
    }
    return SplitSharesFromFractions({ratio, 1 - ratio});
  }
  return LayoutFromVisualData(split, visual) == split.split_layout()
             ? split.split_shares()
             : std::vector<double>();
}

// How long an upstream tab group lives before it becomes a folder.
constexpr base::TimeDelta kConvertGroupsDelay = base::Milliseconds(500);

// How long a tab that's leaving may take to hand over its last frame.
constexpr base::TimeDelta kSnapshotTimeout = base::Seconds(1);

// JPEG keeps a full-window screenshot small enough to pass to the page.
constexpr int kSnapshotJpegQuality = 80;

std::string EncodeSnapshot(const SkBitmap& bitmap) {
  std::optional<std::vector<uint8_t>> jpeg =
      gfx::JPEGCodec::Encode(bitmap, kSnapshotJpegQuality);
  if (!jpeg) {
    return std::string();
  }
  return "data:image/jpeg;base64," + base::Base64Encode(*jpeg);
}

// The page |contents| shows. A restored tab that hasn't loaded has no
// document yet, only its restored history.
GURL GetTabURL(content::WebContents* contents) {
  const GURL& url = contents->GetLastCommittedURL();
  if (!url.is_empty()) {
    return url;
  }
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  return entry && !entry->IsInitialEntry() ? entry->GetURL() : GURL();
}

// Whether |contents| was restored (session restore, reopening a closed tab)
// and hasn't navigated since.
bool IsRestoredTab(content::WebContents* contents) {
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  return entry && entry->IsRestored();
}

// Appends the live tabs under |node| to |tabs|, depth first.
void CollectLiveTabs(const TabStripBridge& bridge,
                     const SidebarNode* node,
                     std::vector<tabs::TabInterface*>& tabs) {
  if (tabs::TabInterface* tab = bridge.GetTab(node)) {
    tabs.push_back(tab);
  }
  for (const auto& child : node->children()) {
    CollectLiveTabs(bridge, child.get(), tabs);
  }
}

// Appends the splits under |node| to |splits|.
void CollectSplits(const SidebarNode* node,
                   std::vector<const SidebarNode*>& splits) {
  for (const auto& child : node->children()) {
    if (child->type() == SidebarNode::Type::kSplit) {
      splits.push_back(child.get());
    } else {
      CollectSplits(child.get(), splits);
    }
  }
}

// Counts the live tabs under |node| that come before |target|, depth first.
// Returns true once |target| is reached.
bool CountLiveTabsBefore(const TabStripBridge& bridge,
                         const SidebarNode* node,
                         const SidebarNode* target,
                         int& count) {
  if (node == target) {
    return true;
  }
  if (bridge.GetTab(node)) {
    ++count;
  }
  for (const auto& child : node->children()) {
    if (CountLiveTabsBefore(bridge, child.get(), target, count)) {
      return true;
    }
  }
  return false;
}

}  // namespace

TabStripBridge::TabStripBridge(BrowserWindowInterface* browser,
                               SpaceModel* space_model,
                               SpaceModel* favorites,
                               LiveTabRegistry* registry,
                               RestoredTabMatcher* restored_tab_matcher,
                               ClosedEntries* closed_entries,
                               bool mirrors_tabs)
    : browser_(browser),
      tab_strip_model_(mirrors_tabs ? browser->GetTabStripModel() : nullptr),
      space_model_(space_model),
      favorites_(favorites),
      registry_(registry),
      restored_tab_matcher_(restored_tab_matcher),
      closed_entries_(closed_entries),
      mirrors_tabs_(mirrors_tabs) {
  CHECK(space_model_);
  CHECK(favorites_);
  CHECK(registry_);
  CHECK(restored_tab_matcher_);
  if (!mirrors_tabs_) {
    return;
  }
  CHECK(tab_strip_model_);
  for (int i = 0; i < tab_strip_model_->count(); ++i) {
    AddNodeForTab(tab_strip_model_->GetTabAtIndex(i), i);
  }
  tab_strip_model_->AddObserver(this);
  space_model_->AddObserver(this);
  favorites_->AddObserver(this);
  registry_->AddObserver(this);
  did_become_active_subscription_ =
      browser_->RegisterDidBecomeActive(base::BindRepeating(
          &TabStripBridge::OnWindowBecameActive, base::Unretained(this)));
}

TabStripBridge::~TabStripBridge() {
  if (!mirrors_tabs_) {
    return;
  }
  registry_->RemoveObserver(this);
  favorites_->RemoveObserver(this);
  space_model_->RemoveObserver(this);
  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
  }
}

tabs::TabInterface* TabStripBridge::GetTab(const SidebarNode* node) const {
  tabs::TabInterface* tab = registry_->GetTab(node);
  return tab && tab->GetBrowserWindowInterface() == browser_ ? tab : nullptr;
}

SidebarNode* TabStripBridge::GetNode(const tabs::TabInterface* tab) const {
  return registry_->GetNode(tab);
}

tabs::TabInterface* TabStripBridge::OpenNodeInBackground(
    SidebarNode* tab_node) {
  CHECK_EQ(tab_node->type(), SidebarNode::Type::kTab);
  return OpenTabNode(tab_node, /*foreground=*/false);
}

tabs::TabInterface* TabStripBridge::ReopenNode(
    SidebarNode* tab_node,
    std::optional<SessionID> history) {
  CHECK_EQ(tab_node->type(), SidebarNode::Type::kTab);
  if (history && tab_strip_model_ && !registry_->GetTab(tab_node)) {
    sessions::TabRestoreService* service =
        TabRestoreServiceFactory::GetForProfile(browser_->GetProfile());
    sessions::LiveTabContext* context = BrowserLiveTabContext::From(browser_);
    if (service && context) {
      // Restored here, whatever window it closed in, and given to the node
      // (AddNodeForTab()), not to the first entry with its URL.
      base::AutoReset<raw_ptr<SidebarNode>> adopting(&adopting_node_,
                                                     tab_node);
      service->RestoreEntryById(context, *history,
                                WindowOpenDisposition::kNewForegroundTab);
    }
  }
  // Restored, it's there; a pane brings the rest of its split.
  return OpenNode(tab_node);
}

tabs::TabInterface* TabStripBridge::OpenNode(SidebarNode* tab_node) {
  CHECK_EQ(tab_node->type(), SidebarNode::Type::kTab);
  tabs::TabInterface* tab = OpenTabNode(tab_node, /*foreground=*/true);
  SidebarNode* split = tab_node->parent();
  if (!tab || split->type() != SidebarNode::Type::kSplit) {
    return tab;
  }
  // Panes can go while tabs open, so go by ID.
  std::vector<base::Uuid> panes;
  for (const auto& pane : split->children()) {
    if (pane.get() != tab_node && !GetTab(pane.get())) {
      panes.push_back(pane->id());
    }
  }
  for (const base::Uuid& id : panes) {
    if (SidebarNode* pane = FindNode(id)) {
      OpenTabNode(pane, /*foreground=*/false);
    }
  }
  if (!panes.empty()) {
    ScheduleSyncStripOrder();
  }
  return GetTab(tab_node);
}

tabs::TabInterface* TabStripBridge::OpenTabNode(SidebarNode* tab_node,
                                                bool foreground) {
  if (tabs::TabInterface* tab = GetTab(tab_node)) {
    return tab;
  }
  if (!tab_strip_model_) {
    return nullptr;
  }
  // The node's place in the strip: the live tabs before it, depth first.
  int index = 0;
  for (const SidebarNode* root : GetRoots()) {
    if (CountLiveTabsBefore(*this, root, tab_node, index)) {
      break;
    }
  }

  // Live in another window: move it here, the way tab dragging does. That
  // window's bridge keeps the node, and AddNodeForTab() finds it.
  if (tabs::TabInterface* tab = registry_->GetTab(tab_node)) {
    BrowserWindowInterface* source = tab->GetBrowserWindowInterface();
    if (!source) {
      return nullptr;
    }
    // Leave the other window showing the tab, as a placeholder. The parking
    // window shows nothing.
    WindowFeatures* source_features = WindowFeatures::From(source);
    if (source_features && !source_features->is_parking_window()) {
      source_features->tab_strip_bridge().PrepareToLoseTab(tab);
    }
    MoveTabToWindow(
        source, source->GetTabStripModel()->GetIndexOfTab(tab), browser_, index,
        foreground ? AddTabTypes::ADD_ACTIVE : AddTabTypes::ADD_NONE);
    return GetTab(tab_node);
  }

  const GURL url = tab_node->url().is_valid()
                       ? tab_node->url()
                       : GURL(chrome::kChromeUINewTabURL);
  NavigateParams params(browser_, url, ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  params.disposition = foreground ? WindowOpenDisposition::kNewForegroundTab
                                  : WindowOpenDisposition::kNewBackgroundTab;
  params.tabstrip_index = index;
  base::AutoReset<raw_ptr<SidebarNode>> adopting(&adopting_node_, tab_node);
  Navigate(&params);
  return GetTab(tab_node);
}

tabs::TabInterface* TabStripBridge::OpenNewTabEntry() {
  if (!tab_strip_model_ || !mirrors_tabs_) {
    return nullptr;
  }
  NavigateParams params(browser_, GURL(chrome::kChromeUINewTabURL),
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  base::AutoReset<bool> opening(&opening_new_tab_entry_, true);
  Navigate(&params);
  tabs::TabInterface* tab = browser_->GetActiveTabInterface();
  return tab && GetNode(tab) ? tab : nullptr;
}

SidebarNode* TabStripBridge::GetPlaceholderNode(
    const tabs::TabInterface* tab) const {
  if (!tab) {
    return nullptr;
  }
  auto it = placeholders_.find(tab->GetHandle());
  return it == placeholders_.end() ? nullptr : FindNode(it->second);
}

SidebarNode* TabStripBridge::GetShownNode(const tabs::TabInterface* tab) const {
  SidebarNode* node = GetNode(tab);
  return node ? node : GetPlaceholderNode(tab);
}

void TabStripBridge::PrepareToLoseTab(tabs::TabInterface* tab) {
  if (!tab_strip_model_ || tab_strip_model_->GetActiveTab() != tab) {
    return;
  }
  if (SidebarNode* node = GetNode(tab)) {
    CaptureSnapshot(tab, node->id());
    // Just before the tab, so it ends up where the tab was.
    InsertPlaceholder(node, tab_strip_model_->GetIndexOfTab(tab));
  }
}

void TabStripBridge::GetSnapshot(
    const tabs::TabInterface* placeholder,
    base::OnceCallback<void(const std::string&)> callback) {
  auto placeholder_it = placeholder
                            ? placeholders_.find(placeholder->GetHandle())
                            : placeholders_.end();
  if (placeholder_it == placeholders_.end()) {
    std::move(callback).Run(std::string());
    return;
  }
  auto it = snapshots_.find(placeholder_it->second);
  if (it == snapshots_.end()) {
    std::move(callback).Run(std::string());
  } else if (it->second.data_url) {
    std::move(callback).Run(*it->second.data_url);
  } else {
    it->second.waiters.push_back(std::move(callback));
  }
}

void TabStripBridge::HandOffTabsTo(TabStripBridge& target) {
  CHECK(tab_strip_model_);
  CHECK(target.tab_strip_model_);
  base::AutoReset<bool> handing_off(&handing_off_, true);
  // One pass, front to back, so the target sees them in strip order. Closing
  // a placeholder is synchronous (it has no unload handlers); the bound only
  // guards against one that isn't.
  for (int pass = tab_strip_model_->count();
       pass > 0 && !tab_strip_model_->empty(); --pass) {
    tabs::TabInterface* tab = tab_strip_model_->GetTabAtIndex(0);
    if (IsPlaceholder(tab) || (IsEmptyTab(tab) && !GetNode(tab))) {
      tab_strip_model_->CloseWebContentsAt(0, CLOSE_NONE);
      continue;
    }
    std::unique_ptr<tabs::TabModel> detached =
        tab_strip_model_->DetachTabAtForInsertion(0);
    target.tab_strip_model_->InsertDetachedTabAt(
        target.tab_strip_model_->count(), std::move(detached),
        AddTabTypes::ADD_NONE);
  }
}

std::unique_ptr<tabs::TabModel> TabStripBridge::ReleaseTab(
    tabs::TabInterface* tab) {
  if (!tab_strip_model_) {
    return nullptr;
  }
  const int index = tab_strip_model_->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return nullptr;
  }
  SidebarNode* node = GetNode(tab);
  std::unique_ptr<tabs::TabModel> detached;
  {
    // The strip's removal isn't mirrored (no placeholder, the node stays
    // for now): the node is handled below.
    base::AutoReset<bool> releasing(&releasing_, true);
    base::AutoReset<bool> updating(&updating_, true);
    detached = tab_strip_model_->DetachTabAtForInsertion(index);
  }
  // It goes to a little window.
  ForgetTabInSession(browser_, tab);
  seen_.erase(tab->GetHandle());
  if (!node) {
    return detached;
  }
  registry_->Unregister(tab);
  if (favorites_->Contains(node)) {
    GoBackToSavedUrl(*favorites_, node);
  } else if (!space_model_->Contains(node)) {
    // Another space's tab, passing through while the window switches.
  } else if (IsPinned(node)) {
    GoBackToSavedUrl(*space_model_, node);
  } else {
    base::AutoReset<bool> updating(&updating_, true);
    space_model_->Remove(node);
  }
  return detached;
}

void TabStripBridge::DisownClosingTab(tabs::TabInterface* tab) {
  // The page it shows: a navigation reaches the node up to 200 ms late.
  UpdateNode(tab);
  registry_->Unregister(tab);
  disowned_.insert(tab->GetHandle());
}

void TabStripBridge::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (change.type() == TabStripModelChange::kMoved) {
    SaveShownTabInSession(browser_);
  }
  if (selection.active_tab_changed()) {
    // Auto-archive counts from when an entry was last on screen: the one the
    // window leaves was shown until now. A new tab gets its node, and a time,
    // below. Favorites get one too: Ctrl+Tab's recent order goes by it.
    const base::Time now = base::Time::Now();
    for (const tabs::TabInterface* tab :
         {selection.old_tab.get(), selection.new_tab.get()}) {
      SidebarNode* node = tab ? GetShownNode(tab) : nullptr;
      if (!node) {
        continue;
      }
      if (space_model_->Contains(node)) {
        space_model_->SetLastActive(node, now);
      } else if (favorites_->Contains(node)) {
        favorites_->SetLastActive(node, now);
      }
    }
  }
  if (selection.active_tab_changed() && selection.new_tab) {
    // Using any other tab dismisses this window's placeholders.
    if (!placeholders_.empty() && !IsPlaceholder(selection.new_tab)) {
      ScheduleClosePlaceholders();
    }
    // And its empty tab.
    // A New Tab entry is a tab like any other here.
    if (IsEmptyTab(selection.old_tab.get()) &&
        (!IsEmptyTab(selection.new_tab.get()) || opening_new_tab_entry_ ||
         GetNode(selection.new_tab))) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&TabStripBridge::CloseHiddenEmptyTabs,
                                    weak_factory_.GetWeakPtr()));
    }
  }
  if (change.type() == TabStripModelChange::kRemoved) {
    for (const auto& removed : change.GetRemove()->contents) {
      // A tab closing for a step ClosedEntries recorded: its history goes
      // with the step.
      if (auto it = closing_for_step_.find(removed.tab->GetHandle());
          it != closing_for_step_.end()) {
        if (removed.session_id && closed_entries_) {
          closed_entries_->SetHistory(it->second, removed.session_id->id());
        }
        closing_for_step_.erase(it);
      }
      // A released tab leaves its window as a closed one would: the window
      // stays.
      last_removal_closed_tab_ =
          (TabRemoveReasonUtils::WillDeleteTab(removed.remove_reason) ||
           releasing_) &&
          !handing_off_ &&
          !(IsEmptyTab(removed.tab) && !GetNode(removed.tab));
    }
  }
  if (updating_) {
    return;
  }
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const auto& inserted : change.GetInsert()->contents) {
        AddNodeForTab(inserted.tab, inserted.index);
      }
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& removed : change.GetRemove()->contents) {
        const bool will_delete =
            TabRemoveReasonUtils::WillDeleteTab(removed.remove_reason);
        // The shown tab left without PrepareToLoseTab(): keep showing it.
        // The strip can't change while it notifies, so the placeholder
        // follows in a task; the screenshot request can't wait.
        SidebarNode* node = GetNode(removed.tab);
        if (!will_delete && !handing_off_ && node &&
            removed.tab == selection.old_tab) {
          CaptureSnapshot(removed.tab, node->id());
          base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE,
              base::BindOnce(&TabStripBridge::InsertPlaceholderAfterMove,
                             weak_factory_.GetWeakPtr(), node->id(),
                             removed.index));
        }
        RemoveNodeForTab(removed.tab, will_delete,
                         /*shown=*/removed.tab == selection.old_tab,
                         removed.session_id);
      }
      break;
    case TabStripModelChange::kMoved:
      MoveNodeForTab(change.GetMove()->tab, change.GetMove()->to_index);
      break;
    case TabStripModelChange::kReplaced:
      UpdateNode(change.GetReplace()->tab);
      break;
    case TabStripModelChange::kSelectionOnly:
      break;
  }
}

void TabStripBridge::OnTabChangedAt(tabs::TabInterface* tab,
                                    TabChangeType change_type) {
  // Titles and URLs arrive with kAll; kLoadingOnly fires every frame.
  if (change_type != TabChangeType::kAll) {
    return;
  }
  // An empty tab that navigated to a page (upstream opens some pages in
  // place of a new tab page): it gets its entry now.
  if (!updating_ && tab_strip_model_ && !GetNode(tab) &&
      !IsPlaceholder(tab) && !IsEmptyTab(tab) &&
      !disowned_.contains(tab->GetHandle())) {
    const int index = tab_strip_model_->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      AddNodeForTab(tab, index);
    }
    return;
  }
  UpdateNode(tab);
}

void TabStripBridge::OnTabStripModelDestroyed(TabStripModel* tab_strip_model) {
  tab_strip_model_ = nullptr;
}

void TabStripBridge::OnSplitTabChanged(const SplitTabChange& change) {
  if (updating_ || !tab_strip_model_) {
    return;
  }
  switch (change.type) {
    case SplitTabChange::Type::kAdded: {
      const SplitTabChange::AddedChange* added = change.GetAddedChange();
      // A split moving in from another window is a model split already.
      if (added->reason() != SplitTabChange::SplitTabAddReason::
                                 kInsertedFromAnotherTabstrip &&
          added->tabs().size() >= 2u) {
        std::vector<tabs::TabInterface*> members;
        for (const auto& [tab, index] : added->tabs()) {
          members.push_back(tab);
        }
        MirrorUpstreamSplit(members);
      }
      break;
    }
    case SplitTabChange::Type::kContentsChanged: {
      // A pane replaced by another tab.
      const SplitTabChange::ContentsChange* contents =
          change.GetContentsChange();
      if (contents->new_tabs().size() >= 2u) {
        std::vector<tabs::TabInterface*> members;
        for (const auto& [tab, index] : contents->new_tabs()) {
          members.push_back(tab);
        }
        MirrorUpstreamSplit(members);
      }
      break;
    }
    case SplitTabChange::Type::kRemoved: {
      const SplitTabChange::RemovedChange* removed = change.GetRemovedChange();
      if (removed->reason() !=
          SplitTabChange::SplitTabRemoveReason::kSplitTabRemoved) {
        break;
      }
      // It also ends when one of its tabs closes, before the tab goes: wait
      // and see which.
      std::vector<tabs::TabHandle> handles;
      for (const auto& [tab, index] : removed->tabs()) {
        handles.push_back(tab->GetHandle());
      }
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&TabStripBridge::OnUpstreamSplitRemoved,
                                    weak_factory_.GetWeakPtr(),
                                    std::move(handles)));
      break;
    }
    case SplitTabChange::Type::kVisualsChanged:
      // A resize in progress once it pauses: upstream doesn't say when it
      // ends if the last ratio was the final one.
      if (change.GetVisualsChange()->is_intermediate()) {
        split_visuals_timer_.Start(
            FROM_HERE, kSplitResizePause,
            base::BindOnce(&TabStripBridge::MirrorUpstreamVisuals,
                           base::Unretained(this), change.split_id,
                           /*layout=*/false));
      } else {
        split_visuals_timer_.Stop();
        MirrorUpstreamVisuals(
            change.split_id,
            change.GetVisualsChange()->reason() ==
                SplitTabChange::SplitVisualChangeReason::kLayoutUpdated);
      }
      break;
  }
}

void TabStripBridge::TabGroupedStateChanged(
    TabStripModel* tab_strip_model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabInterface* tab,
    int index) {
  if (!updating_ && new_group) {
    ScheduleConvertGroups();
  }
}

void TabStripBridge::OnTabGroupChanged(const TabGroupChange& change) {
  if (!updating_) {
    ScheduleConvertGroups();
  }
}

void TabStripBridge::ScheduleConvertGroups() {
  if (convert_groups_scheduled_) {
    return;
  }
  convert_groups_scheduled_ = true;
  // A moment later, so whoever made the group (an extension, say) can name
  // it first.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&TabStripBridge::ConvertGroups,
                     weak_factory_.GetWeakPtr()),
      kConvertGroupsDelay);
}

void TabStripBridge::ConvertGroups() {
  convert_groups_scheduled_ = false;
  if (!tab_strip_model_ || !tab_strip_model_->SupportsTabGroups()) {
    return;
  }
  SidebarNode* today = space_model_->today_root();
  base::AutoReset<bool> updating(&updating_, true);
  for (const tab_groups::TabGroupId& group_id :
       tab_strip_model_->group_model()->ListTabGroups()) {
    const TabGroup* group =
        tab_strip_model_->group_model()->GetTabGroup(group_id);
    const gfx::Range range = group->ListTabs();
    std::vector<int> indices;
    // Its Today entries, a split once, in strip order. Pinned entries stay
    // pinned; they only leave the group.
    std::vector<SidebarNode*> entries;
    for (size_t i = range.start(); i < range.end(); ++i) {
      indices.push_back(static_cast<int>(i));
      SidebarNode* node = GetNode(tab_strip_model_->GetTabAtIndex(i));
      if (!node || !today->Contains(node)) {
        continue;
      }
      if (node->parent()->type() == SidebarNode::Type::kSplit) {
        node = node->parent();
      }
      if (!std::ranges::contains(entries, node)) {
        entries.push_back(node);
      }
    }
    if (!entries.empty()) {
      // Where its first entry is, at the top level of Today.
      const SidebarNode* place = entries[0];
      while (place->parent() != today) {
        place = place->parent();
      }
      const std::u16string& title = group->visual_data()->title();
      SidebarNode* folder = space_model_->AddFolder(
          today, today->GetIndexOf(place),
          title.empty()
              ? l10n_util::GetStringUTF16(IDS_COMPASS_TAB_GROUP_FOLDER_NAME)
              : title);
      for (SidebarNode* entry : entries) {
        space_model_->Move(entry, folder, folder->children().size());
      }
      space_model_->SetCollapsed(folder, group->visual_data()->is_collapsed());
    }
    tab_strip_model_->RemoveFromGroup(indices);
  }
  ScheduleSyncStripOrder();
}

SidebarNode* TabStripBridge::GetModelSplit(
    const std::vector<tabs::TabInterface*>& members) const {
  if (members.size() < 2u) {
    return nullptr;
  }
  SidebarNode* split = nullptr;
  std::set<const SidebarNode*> nodes;
  for (const tabs::TabInterface* tab : members) {
    SidebarNode* node = GetNode(tab);
    if (!node || node->parent()->type() != SidebarNode::Type::kSplit ||
        (split && node->parent() != split)) {
      return nullptr;
    }
    split = node->parent();
    nodes.insert(node);
  }
  // Every pane, each once.
  return nodes.size() == members.size() &&
                 split->children().size() == members.size()
             ? split
             : nullptr;
}

void TabStripBridge::MirrorUpstreamSplit(
    const std::vector<tabs::TabInterface*>& members) {
  // Whatever the model can't hold goes back to how the model has it.
  ScheduleSyncStripOrder();
  if (GetModelSplit(members)) {
    return;
  }
  std::vector<SidebarNode*> nodes;
  for (tabs::TabInterface* tab : members) {
    SidebarNode* node = GetNode(tab);
    if (!node || !space_model_->Contains(node) ||
        std::ranges::find(nodes, node) != nodes.end()) {
      return;
    }
    nodes.push_back(node);
  }
  base::AutoReset<bool> updating(&updating_, true);
  for (SidebarNode* node : nodes) {
    if (node->parent()->type() == SidebarNode::Type::kSplit) {
      space_model_->Unsplit(node->parent());
    }
  }
  // The first takes the others, in strip order.
  SidebarNode* split = nullptr;
  for (size_t i = 1; i < nodes.size(); ++i) {
    if (space_model_->CanSplit(nodes[0], nodes[i])) {
      split = space_model_->Split(nodes[0], nodes[i]);
    }
  }
  // Its layout and sizes from upstream's (a link dragged to the bottom of
  // the page stacks).
  const std::optional<split_tabs::SplitTabId> split_id = members[0]->GetSplit();
  if (split && split_id) {
    const split_tabs::SplitTabVisualData& visual =
        *tab_strip_model_->GetSplitData(*split_id)->visual_data();
    space_model_->SetSplitLayout(split, LayoutFromVisualData(*split, visual),
                                 SharesFromVisualData(*split, visual));
  }
}

void TabStripBridge::MirrorUpstreamVisuals(split_tabs::SplitTabId split_id,
                                           bool layout) {
  if (!tab_strip_model_ || !tab_strip_model_->ContainsSplit(split_id)) {
    return;
  }
  split_tabs::SplitTabData* data = tab_strip_model_->GetSplitData(split_id);
  SidebarNode* split = GetModelSplit(data->ListTabs());
  if (!split) {
    return;
  }
  const split_tabs::SplitTabVisualData& visual = *data->visual_data();
  base::AutoReset<bool> updating(&updating_, true);
  // Upstream's layout only when its toggle changed it: the window draws the
  // entry's, which upstream's may not follow (see OnNodeChanged()).
  if (layout) {
    space_model_->SetSplitLayout(split, LayoutFromVisualData(*split, visual),
                                 SharesFromVisualData(*split, visual));
  } else if (split->children().size() == 2u) {
    space_model_->SetSplitLayout(split, split->split_layout(),
                                 SharesFromVisualData(*split, visual));
  }
  if (WindowFeatures* features = WindowFeatures::From(browser_)) {
    features->NotifySplitLayoutChanged();
  }
}

void TabStripBridge::OnNodeChanged(const SidebarNode& node) {
  if (node.type() != SidebarNode::Type::kSplit || !tab_strip_model_) {
    return;
  }
  // Whatever changed it, this window draws it anew: splits of more than
  // two tabs and grids come from the entry.
  if (WindowFeatures* features = WindowFeatures::From(browser_)) {
    features->NotifySplitLayoutChanged();
  }
  if (updating_ || node.children().empty()) {
    return;
  }
  tabs::TabInterface* first = GetTab(node.children()[0].get());
  const std::optional<split_tabs::SplitTabId> split_id =
      first ? first->GetSplit() : std::nullopt;
  if (!split_id || !tab_strip_model_->ContainsSplit(*split_id) ||
      GetModelSplit(tab_strip_model_->GetSplitData(*split_id)->ListTabs()) !=
          &node) {
    return;
  }
  const split_tabs::SplitTabVisualData visual = VisualDataFor(node);
  const split_tabs::SplitTabVisualData current =
      *tab_strip_model_->GetSplitData(*split_id)->visual_data();
  base::AutoReset<bool> updating(&updating_, true);
  // Not the layout: MultiContentsView draws the entry's (patches/), and
  // UpdateSplitLayout() has the browser view name the split's tabs in a tab
  // strip the sidebar hides. A split made again takes it (VisualDataFor()).
  if (current.split_ratio() != visual.split_ratio()) {
    tab_strip_model_->UpdateSplitRatio(*split_id, visual.split_ratio());
  }
}

void TabStripBridge::OnUpstreamSplitRemoved(
    std::vector<tabs::TabHandle> handles) {
  if (!tab_strip_model_ || handles.size() < 2u) {
    return;
  }
  std::vector<tabs::TabInterface*> members;
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    // One closed or left: the model has it already. A split of three or
    // more keeps the others, which split again.
    if (!tab || tab_strip_model_->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
      ScheduleSyncStripOrder();
      return;
    }
    members.push_back(tab);
  }
  // Split again (the bridge mirrored a changed model split).
  if (members[0]->GetSplit() &&
      std::ranges::all_of(members, [&](const tabs::TabInterface* tab) {
        return tab->GetSplit() == members[0]->GetSplit();
      })) {
    return;
  }
  if (SidebarNode* split = GetModelSplit(members)) {
    base::AutoReset<bool> updating(&updating_, true);
    space_model_->Unsplit(split);
  }
}

void TabStripBridge::RemoveUnmirroredSplits() {
  for (const split_tabs::SplitTabId& split_id :
       tab_strip_model_->ListSplits()) {
    const std::vector<tabs::TabInterface*> members =
        tab_strip_model_->GetSplitData(split_id)->ListTabs();
    if (!GetModelSplit(members)) {
      tab_strip_model_->RemoveSplit(split_id);
    }
  }
}

void TabStripBridge::CreateMirroredSplits() {
  std::vector<const SidebarNode*> splits;
  CollectSplits(space_model_->pinned_root(), splits);
  CollectSplits(space_model_->today_root(), splits);
  for (const SidebarNode* split : splits) {
    if (split->children().size() < 2u) {
      continue;
    }
    std::vector<tabs::TabInterface*> members;
    std::vector<int> indices;
    for (const auto& pane : split->children()) {
      tabs::TabInterface* tab = GetTab(pane.get());
      if (!tab) {
        break;
      }
      members.push_back(tab);
      indices.push_back(tab_strip_model_->GetIndexOfTab(tab));
    }
    // Every pane live here, and not split already.
    if (members.size() != split->children().size() ||
        std::ranges::any_of(members, [](const tabs::TabInterface* tab) {
          return tab->GetSplit().has_value();
        })) {
      continue;
    }
    // The strip has them next to each other by now (SyncStripOrder()).
    std::ranges::sort(indices);
    if (indices.back() - indices.front() !=
        static_cast<int>(indices.size()) - 1) {
      continue;
    }
    tab_strip_model_->AddToNewSplit(indices, VisualDataFor(*split),
                                    split_tabs::SplitTabCreatedSource::
                                        kTabContextMenu);
  }
}

void TabStripBridge::OnNodeAdded(const SidebarNode& node) {
  // A live entry that moved between the space and the favorites.
  if (!updating_ && GetTab(&node)) {
    ScheduleSyncStripOrder();
  }
}

void TabStripBridge::OnNodeMoved(const SidebarNode& node,
                                 const SidebarNode& old_parent,
                                 size_t old_index) {
  if (!updating_) {
    ScheduleSyncStripOrder();
  }
}

void TabStripBridge::OnNodeWillMoveToSpace(const SidebarNode& node) {
  // Its tabs keep the node, and MoveEntryToSpace() moves them out. Placeholders
  // for it have nothing left to bring back here.
  if (!placeholders_.empty()) {
    ScheduleClosePlaceholders();
  }
}

void TabStripBridge::OnNodeWillBeRemoved(const SidebarNode& node) {
  std::vector<tabs::TabInterface*> live_tabs;
  CollectLiveTabs(*this, &node, live_tabs);
  std::vector<tabs::TabHandle> to_close;
  for (tabs::TabInterface* tab : live_tabs) {
    // Removed for a step ClosedEntries recorded (the sidebar's Delete, Clear
    // Today, Cmd+Shift+Z): the tab's history goes with the step.
    SidebarNode* tab_node = registry_->GetNode(tab);
    if (closed_entries_ && tab_node &&
        closed_entries_->TakeExpectedClose(tab_node->id())) {
      closed_entries_->SetOpen(
          tab_node->id(),
          tab_strip_model_ && tab_strip_model_->GetActiveTab() == tab);
      closing_for_step_[tab->GetHandle()] = tab_node->id();
    }
    registry_->Unregister(tab);
    to_close.push_back(tab->GetHandle());
  }
  if (!placeholders_.empty()) {
    // Placeholders for this subtree have nothing left to bring back.
    ScheduleClosePlaceholders();
  }
  if (updating_ || to_close.empty()) {
    return;
  }
  // The model may be changed while the strip notifies, so close in a task.
  // Unload handlers can still keep a tab open; it then has no node.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<TabStripBridge> bridge,
             std::vector<tabs::TabHandle> handles) {
            if (!bridge || !bridge->tab_strip_model_) {
              return;
            }
            for (const tabs::TabHandle& handle : handles) {
              const int index =
                  bridge->tab_strip_model_->GetIndexOfTab(handle.Get());
              if (index != TabStripModel::kNoTab) {
                bridge->tab_strip_model_->CloseWebContentsAt(
                    index, CLOSE_CREATE_HISTORICAL_TAB);
              }
            }
          },
          weak_factory_.GetWeakPtr(), std::move(to_close)));
}

void TabStripBridge::OnNodeLiveChanged(const SidebarNode& node, bool live) {
  // A tab here took over another node (RestoredTabMatcher): its place in the
  // strip follows the new node.
  if (live && !updating_ && GetTab(&node)) {
    ScheduleSyncStripOrder();
  }
}

void TabStripBridge::AddNodeForTab(tabs::TabInterface* tab, int index) {
  if (placeholder_node_) {
    placeholders_[tab->GetHandle()] = placeholder_node_->id();
    placeholder_node_ = nullptr;
    return;
  }
  // Another bridge's placeholder, left from before the window switched
  // spaces. It's about to close.
  if (tab->GetContents()->GetLastCommittedURL() == GURL(kPlaceholderURL)) {
    return;
  }
  // A tab may land before the pinned block (or between a split's panes);
  // put it back in the tree's order afterwards.
  ScheduleSyncStripOrder();
  if (GetNode(tab)) {
    // Moved here from another window, with its node.
    return;
  }
  if (adopting_node_) {
    registry_->Register(tab, adopting_node_);
    adopting_node_ = nullptr;
    return;
  }
  // Not an entry until it shows a page, unless New Tab opened it as one.
  const bool new_tab_entry = opening_new_tab_entry_ && IsEmptyTab(tab);
  if (IsEmptyTab(tab) && !new_tab_entry) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  const GURL url = new_tab_entry ? GURL() : GetTabURL(contents);
  const bool restored = IsRestoredTab(contents);
  const bool wait = restored && restored_tab_matcher_->IsWaiting();
  base::AutoReset<bool> updating(&updating_, true);
  if (new_tab_entry) {
    SidebarNode* node = space_model_->AddTab(
        space_model_->today_root(), GetTodayIndexAfter(index, nullptr), url,
        l10n_util::GetStringUTF16(IDS_NEW_TAB_TITLE));
    registry_->Register(tab, node);
    return;
  }
  if (restored && !wait) {
    if (SidebarNode* entry = restored_tab_matcher_->FindEntry(url)) {
      registry_->Register(tab, entry);
      return;
    }
  }
  SidebarNode* parent = space_model_->today_root();
  size_t parent_index = 0;
  if (!restored && GetLinkFolderPlace(tab, index, parent, parent_index)) {
    // The strip follows the tree.
    ScheduleSyncStripOrder();
  } else {
    parent_index = GetTodayIndexAfter(index, nullptr);
  }
  SidebarNode* node =
      space_model_->AddTab(parent, parent_index, url, contents->GetTitle());
  registry_->Register(tab, node);
  if (wait) {
    restored_tab_matcher_->AddUnmatched(node);
  }
}

bool TabStripBridge::GetLinkFolderPlace(tabs::TabInterface* tab,
                                        int index,
                                        SidebarNode*& folder,
                                        size_t& folder_index) {
  if (index == tab_strip_model_->active_index()) {
    return false;
  }
  content::NavigationEntry* entry =
      tab->GetContents()->GetController().GetPendingEntry();
  if (!entry) {
    entry = tab->GetContents()->GetController().GetLastCommittedEntry();
  }
  if (!entry || !ui::PageTransitionCoreTypeIs(entry->GetTransitionType(),
                                              ui::PAGE_TRANSITION_LINK)) {
    return false;
  }
  tabs::TabInterface* opener = tab_strip_model_->GetOpenerOfTabAt(index);
  SidebarNode* opener_node = opener ? GetNode(opener) : nullptr;
  if (!opener_node) {
    return false;
  }
  // A split's pane opens next to its split.
  SidebarNode* opener_entry = opener_node;
  if (opener_entry->parent()->type() == SidebarNode::Type::kSplit) {
    opener_entry = opener_entry->parent();
  }
  SidebarNode* today = space_model_->today_root();

  // After the tab before it in the strip, if that's in the folder already
  // (an earlier link of the same opener), else after the opener.
  const auto place_after_previous = [&](SidebarNode* in, size_t fallback) {
    folder = in;
    folder_index = fallback;
    SidebarNode* previous =
        index > 0 ? GetNode(tab_strip_model_->GetTabAtIndex(index - 1))
                  : nullptr;
    while (previous && previous->parent() != in &&
           previous->parent() != today) {
      previous = previous->parent();
    }
    if (previous && previous->parent() == in) {
      folder_index = in->GetIndexOf(previous) + 1;
    }
  };

  base::AutoReset<bool> updating(&updating_, true);
  // "Tabs opened from a page: Flat list" (#45): beside the opener, after its
  // earlier links, at its level.
  if (today->Contains(opener_entry) &&
      tab_strip_model_->profile()->GetPrefs()->GetInteger(
          prefs::kTabsFromPage) ==
          static_cast<int>(prefs::TabsFromPage::kFlatList)) {
    SidebarNode* parent = opener_entry->parent();
    place_after_previous(parent, parent->GetIndexOf(opener_entry) + 1);
    return true;
  }
  if (today->Contains(opener_entry)) {
    // Tree-style tabs (docs/design/sidebar.md): under the opener, in the tab
    // tree it heads, made in its place if it heads none. An opener that's
    // itself under another tab gets its own tree there.
    SidebarNode* tree = SpaceModel::GetTabTreeHeadedBy(opener_entry);
    if (!tree) {
      tree = space_model_->AddTabTree(opener_entry,
                                      GetLinkFolderTitle(*opener_entry));
    }
    // The new tab shows.
    space_model_->SetCollapsed(tree, false);
    place_after_previous(tree, 1);
    return true;
  }
  // Pinned entries and favorites stay put; their links gather in a folder
  // at the top of Today.
  auto it = link_folders_.find(opener_node->id());
  SidebarNode* existing =
      it != link_folders_.end() ? space_model_->FindById(it->second) : nullptr;
  if (!existing || !today->Contains(existing) ||
      existing->type() != SidebarNode::Type::kFolder) {
    existing = space_model_->AddFolder(today, 0,
                                       GetLinkFolderTitle(*opener_entry));
    space_model_->MarkLinkFolder(existing);
    link_folders_[opener_node->id()] = existing->id();
  }
  place_after_previous(existing, existing->children().size());
  return true;
}

void TabStripBridge::MoveNodeForTab(tabs::TabInterface* tab, int to_index) {
  SidebarNode* node = GetNode(tab);
  if (!node) {
    return;
  }
  SidebarNode* today = space_model_->today_root();
  if (node->parent()->type() == SidebarNode::Type::kSplit && !tab->GetSplit()) {
    // Moved out of its split, which upstream then ended: separate them here
    // too, and go on with the move.
    base::AutoReset<bool> updating(&updating_, true);
    space_model_->Unsplit(node->parent());
  }
  if (node->parent() != today) {
    // Pinned entries, folders' and splits' tabs keep their place; undo the
    // move.
    ScheduleSyncStripOrder();
    return;
  }
  {
    base::AutoReset<bool> updating(&updating_, true);
    space_model_->Move(node, today, GetTodayIndexAfter(to_index, node));
  }
  // The strip may have put the tab before the pinned block.
  ScheduleSyncStripOrder();
}

void TabStripBridge::RemoveNodeForTab(tabs::TabInterface* tab,
                                      bool will_delete,
                                      bool shown,
                                      std::optional<SessionID> history) {
  seen_.erase(tab->GetHandle());
  disowned_.erase(tab->GetHandle());
  auto placeholder = placeholders_.find(tab->GetHandle());
  if (placeholder != placeholders_.end()) {
    const base::Uuid node_id = placeholder->second;
    placeholders_.erase(placeholder);
    DropSnapshot(node_id);
    return;
  }
  SidebarNode* node = GetNode(tab);
  if (!node || !will_delete) {
    return;
  }
  registry_->Unregister(tab);
  // Tabs close with their window when it's the last one, or when quitting
  // (other windows hand theirs off first). Today keeps them, unloaded, like
  // Pinned does.
  const bool window_closing =
      tab_strip_model_ && tab_strip_model_->closing_all() &&
      browser_->GetType() == BrowserWindowInterface::TYPE_NORMAL;
  if (favorites_->Contains(node)) {
    // A favorite stays, unloaded.
    if (!window_closing) {
      RecordClose(*favorites_, *node, shown, history);
      GoBackToSavedUrl(*favorites_, node);
    }
    return;
  }
  if (!space_model_->Contains(node)) {
    // Another space's tab, passing through while the window switches.
    return;
  }
  if (IsPinned(node)) {
    // Closed by the user, it goes back to its pinned URL. Closed with its
    // window, it keeps its page, so that a restored tab finds it
    // (RestoredTabMatcher matches by URL).
    if (!window_closing) {
      RecordClose(*space_model_, *node, shown, history);
      GoBackToSavedUrl(*space_model_, node);
    }
    return;
  }
  if (window_closing) {
    if (IsRestorableURL(node->url())) {
      return;
    }
  } else {
    SidebarNode* tree = SpaceModel::GetTabTreeHeadedBy(node);
    // Part of a bigger close (Clear, its folder deleted): that one takes
    // care of the tree.
    if (tree && closed_entries_ &&
        closed_entries_->TakeExpectedClose(node->id())) {
      closed_entries_->ExpectClose(node->id());
      tree = nullptr;
    }
    if (tree) {
      CloseTabTree(tree, *node, shown, history);
      return;
    }
    RecordClose(*space_model_, *node, shown, history);
  }
  base::AutoReset<bool> updating(&updating_, true);
  space_model_->Remove(node);
}

void TabStripBridge::CloseTabTree(SidebarNode* tree,
                                  const SidebarNode& head,
                                  bool shown,
                                  std::optional<SessionID> history) {
  // Not |updating_|: the tree's other tabs here close as it goes
  // (OnNodeWillBeRemoved()). The head's is closing, already without a node.
  if (!closed_entries_) {
    space_model_->Remove(tree);
    return;
  }
  // One step: Cmd+Z brings the tree back whole.
  ClosedEntries::ScopedStep step(*closed_entries_);
  closed_entries_->RecordRemoval(*space_model_, *tree);
  // The other live tabs close as the tree goes (here and in other windows).
  ExpectLiveTabsToClose(*registry_, *tree, *closed_entries_);
  closed_entries_->SetOpen(head.id(), shown);
  if (history) {
    closed_entries_->SetHistory(head.id(), history->id());
  }
  space_model_->Remove(tree);
}

void TabStripBridge::RecordClose(SpaceModel& model,
                                 const SidebarNode& node,
                                 bool shown,
                                 std::optional<SessionID> history) {
  if (!closed_entries_) {
    return;
  }
  if (!closed_entries_->TakeExpectedClose(node.id())) {
    if (IsPinned(&node)) {
      closed_entries_->RecordUnload(model, node);
    } else {
      closed_entries_->RecordRemoval(model, node);
    }
  }
  closed_entries_->SetOpen(node.id(), shown);
  if (history) {
    closed_entries_->SetHistory(node.id(), history->id());
  }
}

void TabStripBridge::GoBackToSavedUrl(SpaceModel& model, SidebarNode* node) {
  if (node->saved_url().is_empty() || node->url() == node->saved_url()) {
    return;
  }
  base::AutoReset<bool> updating(&updating_, true);
  model.SetUrl(node, node->saved_url());
  model.SetTitle(node, node->saved_title());
}

bool TabStripBridge::IsPinned(const SidebarNode* node) const {
  return space_model_->pinned_root()->Contains(node) ||
         favorites_->Contains(node);
}

std::array<const SidebarNode*, 3> TabStripBridge::GetRoots() const {
  return {favorites_->pinned_root(), space_model_->pinned_root(),
          space_model_->today_root()};
}

SidebarNode* TabStripBridge::FindNode(const base::Uuid& id) const {
  SidebarNode* node = space_model_->FindById(id);
  return node ? node : favorites_->FindById(id);
}

void TabStripBridge::UpdateNode(tabs::TabInterface* tab) {
  SidebarNode* node = GetNode(tab);
  if (!node) {
    return;
  }
  // A New Tab entry keeps its title and no URL until it shows a page.
  if (IsEmptyTab(tab)) {
    return;
  }
  SpaceModel* model = favorites_->Contains(node) ? favorites_.get()
                                                  : space_model_.get();
  if (!model->Contains(node)) {
    return;
  }
  content::WebContents* contents = tab->GetContents();
  const GURL url = GetTabURL(contents);
  const std::u16string& title = contents->GetTitle();
  auto [seen, first] = seen_.try_emplace(tab->GetHandle());
  const bool url_changed = first || seen->second.url != url;
  const bool title_changed = first || seen->second.title != title;
  seen->second.url = url;
  seen->second.title = title;
  if (url_changed && !url.is_empty() && node->url() != url) {
    model->SetUrl(node, url);
  }
  if (title_changed && node->title() != title) {
    model->SetTitle(node, title);
  }
}

SidebarNode* TabStripBridge::GetTodayEntryAt(int index) const {
  if (index < 0 || index >= tab_strip_model_->count()) {
    return nullptr;
  }
  SidebarNode* node = GetNode(tab_strip_model_->GetTabAtIndex(index));
  const SidebarNode* today = space_model_->today_root();
  while (node && node->parent() != today) {
    node = node->parent();
  }
  return node;
}

size_t TabStripBridge::GetTodayIndexAfter(int index,
                                          const SidebarNode* moving) const {
  const SidebarNode* today = space_model_->today_root();
  const SidebarNode* previous = GetTodayEntryAt(index - 1);
  if (!previous || previous == moving) {
    return 0;
  }
  size_t result = today->GetIndexOf(previous) + 1;
  if (moving && moving->parent() == today &&
      today->GetIndexOf(moving) < result) {
    --result;
  }
  return result;
}

void TabStripBridge::SyncStripOrder() {
  if (!tab_strip_model_) {
    return;
  }
  std::vector<tabs::TabInterface*> order;
  for (const SidebarNode* root : GetRoots()) {
    CollectLiveTabs(*this, root, order);
  }

  base::AutoReset<bool> updating(&updating_, true);
  // Every upstream split left is a model split, whose tabs are next to each
  // other in |order|: it moves whole, so no move lands inside one.
  RemoveUnmirroredSplits();
  // A split of more than two tabs in another order than the model's ends,
  // and is made again below in the model's (see the loop).
  for (const split_tabs::SplitTabId& split_id :
       tab_strip_model_->ListSplits()) {
    const std::vector<tabs::TabInterface*> members =
        tab_strip_model_->GetSplitData(split_id)->ListTabs();
    if (members.size() <= 2u) {
      continue;
    }
    auto first = std::ranges::find(order, members[0]);
    if (first == order.end() ||
        static_cast<size_t>(order.end() - first) < members.size() ||
        !std::equal(members.begin(), members.end(), first)) {
      tab_strip_model_->RemoveSplit(split_id);
    }
  }
  for (size_t i = 0; i < order.size(); ++i) {
    const int from = tab_strip_model_->GetIndexOfTab(order[i]);
    if (std::optional<split_tabs::SplitTabId> split = order[i]->GetSplit()) {
      const size_t count =
          tab_strip_model_->GetSplitData(*split)->ListTabs().size();
      const int first = tab_strip_model_->GetIndexOfTab(
          tab_strip_model_->GetSplitData(*split)->ListTabs()[0]);
      if (first != static_cast<int>(i)) {
        tab_strip_model_->MoveSplitTo(*split, i, /*pinned=*/false,
                                      /*group_id=*/std::nullopt);
      }
      // Its tabs in the model's order. Upstream reverses a split for any
      // move inside it, so only two tabs are put right that way; larger
      // splits in another order ended above.
      if (count == 2u && tab_strip_model_->GetTabAtIndex(i) != order[i]) {
        tab_strip_model_->ReverseTabsInSplit(*split);
      }
      i += count - 1;
      continue;
    }
    if (from != static_cast<int>(i)) {
      tab_strip_model_->MoveWebContentsAt(from, i,
                                          /*select_after_move=*/false);
    }
  }
  CreateMirroredSplits();
}

TabStripBridge::Snapshot::Snapshot() = default;
TabStripBridge::Snapshot::Snapshot(Snapshot&&) = default;
TabStripBridge::Snapshot& TabStripBridge::Snapshot::operator=(Snapshot&&) =
    default;
TabStripBridge::Snapshot::~Snapshot() = default;

void TabStripBridge::CaptureSnapshot(tabs::TabInterface* tab,
                                     const base::Uuid& node_id) {
  DropSnapshot(node_id);
  snapshots_[node_id];
  content::RenderWidgetHostView* view =
      tab->GetContents()->GetRenderWidgetHostView();
  if (!view) {
    OnSnapshotReady(node_id, std::string());
    return;
  }
  // The request goes out now, for the frame the tab shows here; the result
  // comes back after the tab has moved.
  view->CopyFromSurface(
      gfx::Rect(), gfx::Size(), kSnapshotTimeout,
      base::BindOnce(
          [](base::WeakPtr<TabStripBridge> bridge, base::Uuid node_id,
             const content::CopyFromSurfaceResult& result) {
            if (!bridge) {
              return;
            }
            if (!result.has_value() || result->bitmap.drawsNothing()) {
              bridge->OnSnapshotReady(node_id, std::string());
              return;
            }
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::TaskPriority::USER_VISIBLE},
                base::BindOnce(&EncodeSnapshot, result->bitmap),
                base::BindOnce(&TabStripBridge::OnSnapshotReady, bridge,
                               node_id));
          },
          weak_factory_.GetWeakPtr(), node_id));
}

void TabStripBridge::OnSnapshotReady(const base::Uuid& node_id,
                                     std::string data_url) {
  auto it = snapshots_.find(node_id);
  if (it == snapshots_.end()) {
    // Its placeholder closed in the meantime.
    return;
  }
  it->second.data_url = std::move(data_url);
  for (auto& waiter : std::exchange(it->second.waiters, {})) {
    std::move(waiter).Run(*it->second.data_url);
  }
}

void TabStripBridge::DropSnapshot(const base::Uuid& node_id) {
  auto it = snapshots_.find(node_id);
  if (it == snapshots_.end()) {
    return;
  }
  std::vector<base::OnceCallback<void(const std::string&)>> waiters =
      std::move(it->second.waiters);
  snapshots_.erase(it);
  for (auto& waiter : waiters) {
    std::move(waiter).Run(std::string());
  }
}

void TabStripBridge::OnWindowBecameActive(BrowserWindowInterface* browser) {
  if (tab_strip_model_ &&
      GetPlaceholderNode(tab_strip_model_->GetActiveTab())) {
    // Not from inside the activation notification.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TabStripBridge::BringBackShownPlaceholder,
                                  weak_factory_.GetWeakPtr()));
  }
}

void TabStripBridge::BringBackShownPlaceholder() {
  if (!tab_strip_model_ || !browser_->IsActive()) {
    return;
  }
  SidebarNode* node = GetPlaceholderNode(tab_strip_model_->GetActiveTab());
  if (!node) {
    return;
  }
  if (tabs::TabInterface* tab = OpenNode(node)) {
    tab_strip_model_->ActivateTabAt(tab_strip_model_->GetIndexOfTab(tab));
  }
}

bool TabStripBridge::IsPlaceholder(const tabs::TabInterface* tab) const {
  return tab && placeholders_.contains(tab->GetHandle());
}

void TabStripBridge::InsertPlaceholder(SidebarNode* node, int index) {
  if (!node || !tab_strip_model_) {
    return;
  }
  NavigateParams params(browser_, GURL(kPlaceholderURL),
                        ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.tabstrip_index = std::min(index, tab_strip_model_->count());
  base::AutoReset<raw_ptr<SidebarNode>> placeholder(&placeholder_node_, node);
  Navigate(&params);
}

void TabStripBridge::InsertPlaceholderAfterMove(const base::Uuid& node_id,
                                                int index) {
  SidebarNode* node = FindNode(node_id);
  // An empty window is closing (its last tab left); a node that's back here
  // needs no placeholder.
  if (!tab_strip_model_ || tab_strip_model_->empty() || !node || GetTab(node)) {
    DropSnapshot(node_id);
    return;
  }
  InsertPlaceholder(node, index);
}

void TabStripBridge::ClosePlaceholders() {
  if (!tab_strip_model_) {
    return;
  }
  std::vector<tabs::TabHandle> to_close;
  for (const auto& [handle, node_id] : placeholders_) {
    tabs::TabInterface* tab = handle.Get();
    if (tab && (tab != tab_strip_model_->GetActiveTab() ||
                !FindNode(node_id))) {
      to_close.push_back(handle);
    }
  }
  for (const tabs::TabHandle& handle : to_close) {
    const int index = tab_strip_model_->GetIndexOfTab(handle.Get());
    if (index != TabStripModel::kNoTab) {
      tab_strip_model_->CloseWebContentsAt(index, CLOSE_NONE);
    }
  }
}

bool TabStripBridge::KeepWindowWithNoTabs() {
  if (!tab_strip_model_ || !tab_strip_model_->empty()) {
    return false;
  }
  // Both upstream observers of the empty strip ask.
  if (keeping_window_) {
    return true;
  }
  if (!last_removal_closed_tab_) {
    return false;
  }
  keeping_window_ = true;
  // The strip can't change while it notifies.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&TabStripBridge::OpenEmptyTabIfStillEmpty,
                                weak_factory_.GetWeakPtr()));
  return true;
}

void TabStripBridge::OpenEmptyTabIfStillEmpty() {
  keeping_window_ = false;
  if (tab_strip_model_ && tab_strip_model_->empty()) {
    KeepWindowInSession(browser_);
    OpenEmptyTab(browser_);
  }
}

void TabStripBridge::CloseHiddenEmptyTabs() {
  if (!tab_strip_model_) {
    return;
  }
  for (int i = tab_strip_model_->count() - 1; i >= 0; --i) {
    tabs::TabInterface* tab = tab_strip_model_->GetTabAtIndex(i);
    // An entry with no URL opens on chrome://newtab too; it stays.
    if (i != tab_strip_model_->active_index() && IsEmptyTab(tab) &&
        !GetNode(tab)) {
      tab_strip_model_->CloseWebContentsAt(i, CLOSE_NONE);
    }
  }
}

void TabStripBridge::ScheduleClosePlaceholders() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&TabStripBridge::ClosePlaceholders,
                                weak_factory_.GetWeakPtr()));
}

void TabStripBridge::ScheduleSyncStripOrder() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&TabStripBridge::SyncStripOrder,
                                weak_factory_.GetWeakPtr()));
}

}  // namespace compass
