// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/window_sync/move_entry_to_profile.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/leave_page.h"
#include "compass/browser/window_sync/live_tab_registry.h"
#include "compass/browser/window_sync/space_service.h"
#include "compass/browser/window_sync/tab_strip_bridge.h"
#include "compass/browser/window_sync/window_features.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/constants.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace compass {

namespace {

// The tab entries under |node| (itself included), depth first.
void CollectTabNodes(SidebarNode* node, std::vector<SidebarNode*>& nodes) {
  if (node->type() == SidebarNode::Type::kTab) {
    nodes.push_back(node);
  }
  for (const auto& child : node->children()) {
    CollectTabNodes(child.get(), nodes);
  }
}

// Opens the unloaded |node| of |space|, one of |profile|'s, in the background:
// in a window showing |space|, else in the parking window.
void OpenInBackground(Profile* profile, SpaceModel& space, SidebarNode* node) {
  if (BrowserWindowInterface* window =
          FindLastActiveWindowShowing(profile, space)) {
    WindowFeatures::From(window)->tab_strip_bridge().OpenNodeInBackground(
        node);
    return;
  }
  SpaceService* service = SpaceService::Get(profile);
  BrowserWindowInterface* parking = service->GetOrCreateParkingWindow();
  if (!parking) {
    return;
  }
  content::WebContents::CreateParams params(profile);
  params.initially_hidden = true;
  std::unique_ptr<content::WebContents> contents =
      content::WebContents::Create(params);
  content::WebContents* page = contents.get();
  // Not by Navigate(), which gives a window like this one a single tab.
  parking->GetTabStripModel()->AppendWebContents(std::move(contents),
                                                 /*foreground=*/false);
  service->registry().Register(tabs::TabInterface::GetFromContents(page),
                               node);
  content::NavigationController::LoadURLParams load(
      node->url().is_valid() ? node->url()
                             : GURL(chrome::kChromeUINewTabURL));
  load.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  page->GetController().LoadURLWithParams(load);
}

// Moves one entry, once the pages that ask before closing have, then goes.
class EntryMove {
 public:
  EntryMove(Profile* from,
            const SidebarNode& entry,
            const SpaceDirectory::Entry& target)
      : from_(from->GetWeakPtr()),
        entry_id_(entry.id()),
        to_(target.profile->GetWeakPtr()),
        space_id_(target.space->id()) {}
  EntryMove(const EntryMove&) = delete;
  EntryMove& operator=(const EntryMove&) = delete;

  // Asks the next page that isn't closing yet, or moves the entry.
  void Continue() {
    SpaceModel* source = nullptr;
    SidebarNode* entry = FindEntry(&source);
    if (!entry || !FindTarget()) {
      Stay();
      return;
    }
    LiveTabRegistry& registry = SpaceService::Get(from_.get())->registry();
    std::vector<SidebarNode*> nodes;
    CollectTabNodes(entry, nodes);
    for (SidebarNode* node : nodes) {
      tabs::TabInterface* tab = registry.GetTab(node);
      // A tab parked out of sight has nowhere to ask.
      if (!tab || std::ranges::contains(free_, node->id()) ||
          !GetBridge(tab)) {
        continue;
      }
      // Answers here at once if there's nothing to ask.
      asking_ = true;
      LeavePage(tab->GetContents(),
                base::BindOnce(&EntryMove::OnAnswer,
                               weak_factory_.GetWeakPtr(), node->id()));
      if (asking_) {
        return;
      }
    }
    Move(*source, entry);
    delete this;
  }

 private:
  ~EntryMove() = default;

  // The bridge of |tab|'s window, or null if that's not one the user sees.
  static TabStripBridge* GetBridge(tabs::TabInterface* tab) {
    BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
    WindowFeatures* features = window ? WindowFeatures::From(window) : nullptr;
    return features && !features->swapped_away() &&
                   features->has_tab_strip_bridge()
               ? &features->tab_strip_bridge()
               : nullptr;
  }

  SidebarNode* FindEntry(SpaceModel** source) const {
    if (!from_) {
      return nullptr;
    }
    for (const auto& space :
         SpaceService::Get(from_.get())->space_list().spaces()) {
      if (SidebarNode* entry = space->FindById(entry_id_)) {
        *source = space.get();
        return entry;
      }
    }
    return nullptr;
  }

  SpaceModel* FindTarget() const {
    return to_ ? SpaceService::Get(to_.get())->space_list().FindSpace(space_id_)
               : nullptr;
  }

  void OnAnswer(const base::Uuid& node_id, LeaveAnswer answer) {
    asking_ = false;
    if (answer == LeaveAnswer::kFree) {
      free_.push_back(node_id);
      return;
    }
    if (answer == LeaveAnswer::kLeaving) {
      // Its tab closes on its own; the entry must outlast it.
      SpaceModel* source = nullptr;
      SidebarNode* entry = FindEntry(&source);
      SidebarNode* node = entry ? source->FindById(node_id) : nullptr;
      tabs::TabInterface* tab =
          node ? SpaceService::Get(from_.get())->registry().GetTab(node)
               : nullptr;
      if (TabStripBridge* bridge = tab ? GetBridge(tab) : nullptr) {
        leaving_.push_back(tab->GetHandle());
        closed_.push_back(node_id);
        bridge->DisownClosingTab(tab);
      }
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(answer == LeaveAnswer::kLeaving
                                      ? &EntryMove::Continue
                                      : &EntryMove::Stay,
                                  weak_factory_.GetWeakPtr()));
  }

  // The user kept one of the pages: nothing moves. The others open again where
  // they were.
  void Stay() {
    SpaceModel* source = nullptr;
    if (FindEntry(&source)) {
      OpenAll(from_.get(), *source, closed_);
    }
    delete this;
  }

  void Move(SpaceModel& source, SidebarNode* entry) {
    SpaceModel& target = *FindTarget();
    // A divider is Pinned's, also one from a folder in Today.
    SidebarNode* root = source.pinned_root()->Contains(entry) ||
                                entry->type() == SidebarNode::Type::kDivider
                            ? target.pinned_root()
                            : target.today_root();
    if (!source.CanMoveToSpace(entry, target, root)) {
      return;
    }
    LiveTabRegistry& registry = SpaceService::Get(from_.get())->registry();
    std::vector<SidebarNode*> nodes;
    CollectTabNodes(entry, nodes);
    std::vector<tabs::TabHandle> closing;
    std::vector<base::Uuid> open = closed_;
    for (SidebarNode* node : nodes) {
      if (tabs::TabInterface* tab = registry.GetTab(node)) {
        closing.push_back(tab->GetHandle());
        open.push_back(node->id());
      }
    }
    // The windows that show one show another tab, as for a move within the
    // profile.
    std::vector<tabs::TabHandle> all = closing;
    all.insert(all.end(), leaving_.begin(), leaving_.end());
    ShowTabsOtherThan(all);
    for (const tabs::TabHandle& handle : closing) {
      tabs::TabInterface* tab = handle.Get();
      if (TabStripBridge* bridge = GetBridge(tab)) {
        bridge->DisownClosingTab(tab);
      } else {
        registry.Unregister(tab);
      }
    }
    const bool is_folder = entry->type() == SidebarNode::Type::kFolder;
    source.MoveToSpace(entry, target, root, root->children().size());
    if (!is_folder) {
      OpenAll(to_.get(), target, open);
    }
    for (const tabs::TabHandle& handle : closing) {
      tabs::TabInterface* tab = handle.Get();
      BrowserWindowInterface* window =
          tab ? tab->GetBrowserWindowInterface() : nullptr;
      if (window) {
        TabStripModel* strip = window->GetTabStripModel();
        strip->CloseWebContentsAt(strip->GetIndexOfTab(tab), CLOSE_NONE);
      }
    }
  }

  static void OpenAll(Profile* profile,
                      SpaceModel& space,
                      const std::vector<base::Uuid>& ids) {
    for (const base::Uuid& id : ids) {
      if (SidebarNode* node = space.FindById(id)) {
        OpenInBackground(profile, space, node);
      }
    }
  }

  const base::WeakPtr<Profile> from_;
  const base::Uuid entry_id_;
  const base::WeakPtr<Profile> to_;
  const base::Uuid space_id_;

  bool asking_ = false;
  // Tab entries whose page had nothing to ask.
  std::vector<base::Uuid> free_;
  // Those whose page agreed, and their tabs, which are closing.
  std::vector<base::Uuid> closed_;
  std::vector<tabs::TabHandle> leaving_;

  base::WeakPtrFactory<EntryMove> weak_factory_{this};
};

}  // namespace

bool CanReopenInProfile(const GURL& url, Profile* profile) {
  if (url.SchemeIs(extensions::kExtensionScheme)) {
    return extensions::ExtensionRegistry::Get(profile)
        ->enabled_extensions()
        .Contains(std::string(url.host()));
  }
  return !url.SchemeIsBlob() && !url.SchemeIsFileSystem() &&
         easels::EaselUuidFromUrl(url.spec()).empty();
}

bool CanMoveEntryToProfile(const SidebarNode& entry, Profile* profile) {
  switch (entry.type()) {
    case SidebarNode::Type::kTab:
      return CanReopenInProfile(entry.url(), profile);
    case SidebarNode::Type::kSplit:
      return std::ranges::all_of(entry.children(), [&](const auto& pane) {
        return CanMoveEntryToProfile(*pane, profile);
      });
    case SidebarNode::Type::kFolder:
    case SidebarNode::Type::kDivider:
      return true;
    case SidebarNode::Type::kRoot:
      return false;
  }
}

void MoveEntryToProfile(Profile* from,
                        const SidebarNode& entry,
                        const SpaceDirectory::Entry& target) {
  if (!target.space || target.profile == from ||
      !SpaceDirectory::IsListable(from) ||
      !SpaceDirectory::IsListable(target.profile) ||
      !CanMoveEntryToProfile(entry, target.profile)) {
    return;
  }
  // Deletes itself.
  (new EntryMove(from, entry, target))->Continue();
}

}  // namespace compass
