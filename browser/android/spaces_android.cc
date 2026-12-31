// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/android/spaces_android.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/android/tab_android.h"
#include "chrome/browser/flags/android/chrome_session_state.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sync/glue/synced_tab_delegate_android.h"
#include "chrome/browser/sync/session_sync_service_factory.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router.h"
#include "chrome/browser/sync/sessions/sync_sessions_web_contents_router_factory.h"
#include "chrome/browser/sync/sync_service_factory.h"
#include "chrome/browser/ui/android/tab_model/tab_model.h"
#include "chrome/browser/ui/android/tab_model/tab_model_list.h"
#include "compass/browser/android/unsynced_tabs.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/prefs/compass_prefs.h"
#include "compass/browser/sidebar/pin_toggle.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/sidebar_store.h"
#include "compass/browser/sidebar/split_layout.h"
#include "compass/browser/ui/easels/easel_titles.h"
#include "compass/browser/window_sync/space_directory.h"
#include "components/prefs/pref_service.h"
#include "components/sync/service/sync_service.h"
#include "components/sync_sessions/open_tabs_ui_delegate.h"
#include "components/sync_sessions/session_sync_service.h"
#include "components/sync_sessions/synced_session.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "url/gurl.h"

namespace compass {

namespace {

// The folders of a space's pinned tree, depth first, for the share target's picker: each one's
// ID, title and depth (0: in the root). Live folders fill themselves and aren't offered.
void AppendFolders(const SidebarNode& root, int depth, base::ListValue& folders) {
  for (const auto& child : root.children()) {
    if (child->type() != SidebarNode::Type::kFolder || child->is_live_folder()) {
      continue;
    }
    base::DictValue dict;
    dict.Set("id", child->id().AsLowercaseString());
    dict.Set("title", base::UTF16ToUTF8(child->display_title()));
    dict.Set("depth", depth);
    folders.Append(std::move(dict));
    AppendFolders(*child, depth + 1, folders);
  }
}

// Chrome for Android's new tab page, which Compass's start page replaces.
bool IsNewTabPage(const GURL& url) {
  return (url.SchemeIs("chrome-native") || url.SchemeIs("chrome")) &&
         url.GetHost() == "newtab";
}

// The desktop's file (window_sync/space_service.cc): the same profile layout.
constexpr base::FilePath::CharType kStoreFileName[] =
    FILE_PATH_LITERAL("Compass Sidebar.json");

const char kUserDataKey[] = "compass_spaces_android";

// The archiver's first run after the spaces load (restored tabs have taken
// their entries by then), and how often it runs after that: the desktop's
// (window_sync/space_service.cc).
constexpr base::TimeDelta kFirstArchiveDelay = base::Seconds(30);
constexpr base::TimeDelta kArchiveInterval = base::Minutes(10);

// How many closed tabs' archived entries are kept for undo.
constexpr size_t kMaxUndoableArchives = 50;
// How many tab trees closed with their head are kept for undo.
constexpr size_t kMaxUndoableTrees = 20;

// Whether Chrome's tab |tab_id| is playing sound: the archiver keeps its
// entry, as the desktop's does.
bool IsAudible(int tab_id) {
  for (TabModel* model : TabModelList::models()) {
    if (model->IsOffTheRecord()) {
      continue;
    }
    for (int i = 0; i < model->GetTabCount(); ++i) {
      TabAndroid* tab = model->GetTabAt(i);
      if (tab && tab->GetAndroidId() == tab_id) {
        content::WebContents* contents = tab->GetContents();
        return contents && contents->IsCurrentlyAudible();
      }
    }
  }
  return false;
}

// A Today entry: a tab or split under Today (maybe in a folder), not a
// split's pane.
bool IsTodayEntry(const SpaceModel& space, const SidebarNode& node) {
  return space.today_root() && space.today_root()->Contains(&node) &&
         &node != space.today_root() &&
         (node.type() == SidebarNode::Type::kTab ||
          node.type() == SidebarNode::Type::kSplit) &&
         node.parent()->type() != SidebarNode::Type::kSplit;
}

// Dividers are Pinned's; one goes into Today only with its folder
// (docs/design/sidebar.md, "Dividers").
bool IsDividerForToday(const SidebarNode& node,
                       const SidebarNode& parent,
                       const SpaceModel& target) {
  return node.type() == SidebarNode::Type::kDivider &&
         &parent == target.today_root();
}

}  // namespace

// static
SpacesAndroid* SpacesAndroid::Get(Profile* profile) {
  auto* spaces =
      static_cast<SpacesAndroid*>(profile->GetUserData(kUserDataKey));
  if (!spaces) {
    auto owned = std::make_unique<SpacesAndroid>(profile);
    spaces = owned.get();
    profile->SetUserData(kUserDataKey, std::move(owned));
    // A profile with spaces is in the switcher's list, as the desktop lists
    // a window's profile (window_features.cc); once stored, so the directory
    // finds this one (docs/design/android.md, "Profiles").
    if (SpaceDirectory::IsListable(profile)) {
      if (SpaceDirectory* directory = SpaceDirectory::Get()) {
        directory->List(profile);
      }
    }
  }
  return spaces;
}

// static
SpacesAndroid* SpacesAndroid::GetIfExists(Profile* profile) {
  return static_cast<SpacesAndroid*>(profile->GetUserData(kUserDataKey));
}

SpacesAndroid::SpacesAndroid(Profile* profile) : profile_(profile) {
  SetUnsyncedTabCheck([](Profile* tab_profile, int tab_id) {
    SpacesAndroid* spaces = GetIfExists(tab_profile);
    return spaces && spaces->KeepFromSessionSync(tab_id);
  });
  // "Separate favorites for each space" (docs/design/sidebar.md, "Favorites
  // per space").
  auto update_favorites = [](SpacesAndroid* spaces) {
    spaces->list_.SetFavoritesPerSpace(
        spaces->profile_->GetPrefs()->GetBoolean(prefs::kFavoritesPerSpace));
  };
  favorites_pref_.Init(profile->GetPrefs());
  favorites_pref_.Add(
      prefs::kFavoritesPerSpace,
      base::BindRepeating(update_favorites, base::Unretained(this)));
  update_favorites(this);
  list_.AddObserver(this);
  list_.favorites().AddObserver(this);
  for (const auto& space : list_.spaces()) {
    space->AddObserver(this);
  }
  store_ = std::make_unique<SidebarStore>(
      profile->GetPath().Append(kStoreFileName), &list_);
  store_->Load(base::BindOnce(&SpacesAndroid::OnLoaded,
                              weak_factory_.GetWeakPtr()));
  // Every profile's spaces are in the browser-wide list, as on the desktop
  // (docs/design/android.md, "Profiles").
  if (SpaceDirectory::IsListable(profile)) {
    if (SpaceDirectory* directory = SpaceDirectory::Get()) {
      directory->OnServiceCreated(profile, this);
    }
  }
}

SpacesAndroid::~SpacesAndroid() {
  if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
    directory->OnServiceDestroyed(this);
  }
  easel_titles_.reset();
  sync_attachment_.reset();
  store_.reset();
  for (const auto& space : list_.spaces()) {
    space->RemoveObserver(this);
  }
  list_.favorites().RemoveObserver(this);
  list_.RemoveObserver(this);
}

void SpacesAndroid::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SpacesAndroid::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

SpaceModel& SpacesAndroid::SpaceOrActive(const base::Uuid& space_id) const {
  SpaceModel* space = space_id.is_valid() ? list_.FindSpace(space_id) : nullptr;
  return space ? *space : list_.active_space();
}

bool SpacesAndroid::RowIsDirectory() const {
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  if (!directory || !directory->IsLoaded()) {
    return false;
  }
  return std::ranges::any_of(
      directory->GetSpaces(), [this](const SpaceDirectory::Entry& entry) {
        return entry.profile == profile_;
      });
}

void SpacesAndroid::MoveSpace(const base::Uuid& space_id, size_t index) {
  if (!RowIsDirectory()) {
    if (SpaceModel* space = list_.FindSpace(space_id)) {
      list_.MoveSpace(*space, index);
    }
    return;
  }
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  const SpaceDirectory::Entry entry = directory->FindSpace(space_id);
  if (!entry.space) {
    return;
  }
  directory->MoveSpace(*entry.space, index);
  // Its profile's list follows. Every listed profile's row shows the move,
  // even when no list's order changed (a space went past another
  // profile's).
  std::set<Profile*> profiles;
  for (const SpaceDirectory::Entry& listed : directory->GetSpaces()) {
    profiles.insert(listed.profile.get());
  }
  for (Profile* profile : profiles) {
    if (SpacesAndroid* spaces = GetIfExists(profile)) {
      spaces->PullOrderFromDirectory();
      spaces->Changed();
    }
  }
}

void SpacesAndroid::PullOrderFromDirectory() {
  if (syncing_order_ || !RowIsDirectory()) {
    return;
  }
  std::vector<SpaceModel*> order;
  for (const SpaceDirectory::Entry& entry :
       SpaceDirectory::GetIfExists()->GetSpaces()) {
    if (entry.profile == profile_) {
      order.push_back(entry.space);
    }
  }
  if (order.size() != list_.spaces().size()) {
    return;
  }
  base::AutoReset<bool> syncing(&syncing_order_, true);
  for (size_t i = 0; i < order.size(); ++i) {
    if (list_.spaces()[i].get() != order[i]) {
      // It's further down: the slots before i hold order[0..i).
      list_.MoveSpace(*order[i], i);
    }
  }
}

void SpacesAndroid::PushOrderToDirectory() {
  if (syncing_order_ || !RowIsDirectory()) {
    return;
  }
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  std::vector<const SpaceModel*> order;
  for (const SpaceDirectory::Entry& entry : directory->GetSpaces()) {
    if (entry.profile == profile_) {
      order.push_back(entry.space);
    }
  }
  std::vector<const SpaceModel*> list;
  for (const auto& space : list_.spaces()) {
    list.push_back(space.get());
  }
  if (order.size() != list.size() || order == list) {
    return;
  }
  base::AutoReset<bool> syncing(&syncing_order_, true);
  for (size_t i = 1; i < list.size(); ++i) {
    directory->PlaceAfter(*list[i], *list[i - 1]);
  }
}

std::string SpacesAndroid::Snapshot(const base::Uuid& space_id) const {
  const SpaceModel& shown = SpaceOrActive(space_id);
  base::DictValue snapshot;
  snapshot.Set("loaded", loaded_);
  snapshot.Set("active", shown.id().AsLowercaseString());
  base::ListValue spaces;
  // Every profile's spaces, in the browser-wide order (the space directory),
  // each with its profile; this profile's alone while the directory isn't in
  // or has no other profile (docs/design/android.md, "Profiles").
  std::vector<std::pair<const SpaceModel*, Profile*>> listed;
  if (RowIsDirectory()) {
    for (const SpaceDirectory::Entry& entry :
         SpaceDirectory::GetIfExists()->GetSpaces()) {
      listed.emplace_back(entry.space.get(), entry.profile.get());
    }
  } else {
    for (const auto& space : list_.spaces()) {
      listed.emplace_back(space.get(), profile_.get());
    }
  }
  std::set<const Profile*> profiles;
  for (const auto& [space, profile] : listed) {
    profiles.insert(profile);
  }
  snapshot.Set("profile_count", static_cast<int>(profiles.size()));
  for (const auto& [space, profile] : listed) {
    base::DictValue dict;
    dict.Set("own", profile == profile_);
    dict.Set("profile", base::UTF16ToUTF8(SpaceDirectory::GetProfileName(profile)));
    dict.Set("profile_dir", profile->GetPath().BaseName().AsUTF8Unsafe());
    dict.Set("id", space->id().AsLowercaseString());
    dict.Set("name", base::UTF16ToUTF8(space->name()));
    std::string tint;
    if (std::optional<SkColor> color = space->color().tint()) {
      tint = base::StringPrintf("#%02x%02x%02x", SkColorGetR(*color),
                                SkColorGetG(*color), SkColorGetB(*color));
    }
    dict.Set("tint", tint);
    // The whole theme (docs/design/spaces.md, "Theme editor"): the color
    // then the gradient, intensity, grain and mode.
    base::ListValue colors;
    if (!tint.empty()) {
      colors.Append(tint);
      for (const SpaceColor& stop : space->gradient()) {
        if (std::optional<SkColor> c = stop.tint()) {
          colors.Append(base::StringPrintf("#%02x%02x%02x", SkColorGetR(*c),
                                           SkColorGetG(*c), SkColorGetB(*c)));
        }
      }
    }
    dict.Set("colors", std::move(colors));
    dict.Set("intensity", space->intensity());
    dict.Set("grain", space->grain());
    dict.Set("appearance",
             space->appearance() == SpaceAppearance::kLight  ? 1
             : space->appearance() == SpaceAppearance::kDark ? 2
                                                             : 0);
    dict.Set("emoji", space->icon().kind() == SpaceIcon::Kind::kEmoji
                          ? space->icon().value()
                          : std::string());
    // A glyph of SpaceSymbols.kt's (ui/space_glyphs/space_glyphs.json); one this
    // version doesn't know shows the initial.
    dict.Set("symbol", space->icon().kind() == SpaceIcon::Kind::kSymbol
                           ? space->icon().value()
                           : std::string());
    // Where the share target can pin to (Pin to Compass's picker).
    dict.Set("pinned_id", space->pinned_root()->id().AsLowercaseString());
    base::ListValue folders;
    AppendFolders(*space->pinned_root(), 0, folders);
    dict.Set("folders", std::move(folders));
    // Off: it stays on this device only (docs/design/sync.md, "Spaces that
    // don't sync").
    dict.Set("synced", space->synced());
    spaces.Append(std::move(dict));
  }
  snapshot.Set("spaces", std::move(spaces));
  snapshot.Set("favorites",
               SnapshotSection(*list_.favorites().pinned_root(), &shown));
  snapshot.Set("favorites_per_space", list_.favorites_per_space());
  snapshot.Set("pinned", SnapshotSection(*shown.pinned_root()));
  snapshot.Set("today", SnapshotSection(*shown.today_root()));
  // The roots' IDs, for drops (MoveNodeTo()).
  snapshot.Set("pinned_id", shown.pinned_root()->id().AsLowercaseString());
  snapshot.Set("today_id", shown.today_root()->id().AsLowercaseString());
  snapshot.Set("favorites_id",
               list_.favorites().pinned_root()->id().AsLowercaseString());
  base::ListValue archive;
  for (const ArchivedEntry& entry : shown.archive()) {
    std::u16string title;
    for (const ArchivedEntry::Tab& tab : entry.tabs) {
      if (!title.empty()) {
        title += u" \u00b7 ";
      }
      title += tab.title.empty() ? base::UTF8ToUTF16(tab.url.spec()) : tab.title;
    }
    base::DictValue dict;
    dict.Set("id", entry.id.AsLowercaseString());
    dict.Set("title", base::UTF16ToUTF8(title));
    dict.Set("url", entry.tabs.empty() ? std::string()
                                       : entry.tabs[0].url.spec());
    dict.Set("archived_at",
             entry.archived_at.InMillisecondsFSinceUnixEpochIgnoringNull());
    archive.Append(std::move(dict));
  }
  snapshot.Set("archive", std::move(archive));
  snapshot.Set("archive_after_hours",
               static_cast<int>(shown.archive_after().InHours()));
  return base::WriteJson(snapshot).value_or("{}");
}

base::ListValue SpacesAndroid::SnapshotSection(
    const SidebarNode& root,
    const SpaceModel* favorites_of) const {
  base::ListValue nodes;
  for (const auto& child : root.children()) {
    const SidebarNode& node = *child;
    if (favorites_of && !list_.ShowsFavorite(*favorites_of, node)) {
      continue;
    }
    base::DictValue dict;
    if (favorites_of && list_.GetFavoriteSpace(node)) {
      dict.Set("only_here", true);
    } else if (favorites_of && node.favorite_space().is_valid() &&
               !list_.FindSpace(node.favorite_space())) {
      dict.Set("space_gone", true);
    }
    dict.Set("id", node.id().AsLowercaseString());
    switch (node.type()) {
      case SidebarNode::Type::kFolder:
        dict.Set("type", "folder");
        dict.Set("collapsed", node.collapsed());
        // A tab tree (docs/design/sidebar.md, "Tree-style tabs"): drawn as
        // its first entry, with the rest under it.
        if (node.tab_tree()) {
          dict.Set("tab_tree", true);
        }
        // A live folder (docs/design/live-folders.md): its plugin.
        if (node.is_live_folder()) {
          dict.Set("live", node.live_source()->plugin_id);
        }
        // Claude's name (docs/design/ai-sidebar.md): Undo Name goes back to
        // the one before, when it's known.
        if (node.name_source() == SidebarNode::NameSource::kClaude) {
          dict.Set("claude_name", true);
          if (!node.name_before_claude().empty()) {
            dict.Set("can_undo_name", true);
          }
        }
        break;
      case SidebarNode::Type::kSplit: {
        dict.Set("type", "split");
        // Its layout (docs/design/sidebar.md, "Split layouts"): as chosen,
        // as it shows (a grid of two is a row), and its panes' sizes for
        // the latter (GetSplitFractions()).
        dict.Set("layout", static_cast<int>(node.split_layout()));
        dict.Set("shown_layout", static_cast<int>(GetSplitLayout(node)));
        base::ListValue fractions;
        for (double fraction : GetSplitFractions(node)) {
          fractions.Append(fraction);
        }
        dict.Set("fractions", std::move(fractions));
        break;
      }
      case SidebarNode::Type::kDivider:
        dict.Set("type", "divider");
        break;
      default:
        dict.Set("type", "tab");
        if (node.unseen()) {
          dict.Set("unseen", true);
        }
        // Claude's short title, which the row shows (display only); the
        // user's own name wins.
        if (!node.short_title().empty() && node.custom_title().empty()) {
          dict.Set("short_title", base::UTF16ToUTF8(node.short_title()));
        }
        break;
    }
    // A folder's or divider's color and icon (docs/design/sidebar.md, "Icon
    // and color"); none is left out.
    if (CanHaveNodeLook(node)) {
      if (std::optional<SkColor> color = GetNodeColor(node).tint()) {
        dict.Set("color", base::StringPrintf(
                              "#%02x%02x%02x", SkColorGetR(*color),
                              SkColorGetG(*color), SkColorGetB(*color)));
      }
      if (node.icon().kind() == SpaceIcon::Kind::kEmoji) {
        dict.Set("emoji", node.icon().value());
      } else if (node.icon().kind() == SpaceIcon::Kind::kSymbol) {
        dict.Set("symbol", node.icon().value());
      }
    }
    dict.Set("title", base::UTF16ToUTF8(node.display_title()));
    dict.Set("url", node.url().spec());
    dict.Set("tab", TabFor(node.id()));
    if (node.saved_url().is_valid()) {
      dict.Set("saved_url", node.saved_url().spec());
    }
    if (!node.children().empty()) {
      dict.Set("children", SnapshotSection(node));
    }
    nodes.Append(std::move(dict));
  }
  return nodes;
}

void SpacesAndroid::TabOpened(int tab_id,
                              const GURL& url,
                              const std::u16string& title,
                              bool restored,
                              const base::Uuid& space_id,
                              int opener_tab_id,
                              const void* window) {
  if (tabs_.contains(tab_id)) {
    return;
  }
  if (IsNewTabPage(url) || (url.is_empty() && opener_tab_id != -1)) {
    // No page yet: an entry once it has one (TabUpdated()), with its
    // opener's folder if it's a link.
    empty_tabs_.insert(tab_id);
    if (opener_tab_id != -1) {
      link_openers_[tab_id] = {opener_tab_id, window, space_id};
    }
    return;
  }
  if (!loaded_) {
    pending_tabs_.push_back({tab_id, url, title, space_id});
    return;
  }
  SpaceModel& space = SpaceOrActive(space_id);
  if (restored) {
    if (SidebarNode* node = FindUnopenedEntry(url, space)) {
      tabs_[tab_id] = node->id();
      Changed();
      return;
    }
  }
  SidebarNode* node = nullptr;
  // A link from a page in the sidebar gathers with it in a Today folder.
  auto opener = tabs_.find(opener_tab_id);
  if (!restored && opener != tabs_.end()) {
    if (SidebarNode* opener_node = FindNode(opener->second)) {
      std::unique_ptr<LinkFolders>& folders = link_folders_[window];
      if (!folders) {
        folders = std::make_unique<LinkFolders>();
      }
      node = folders->AddLink(space, *opener_node, url, title);
    }
  }
  // New tabs go at the top of Today, as on the desktop.
  if (!node) {
    node = space.AddTab(space.today_root(), 0, url, title);
  }
  if (node) {
    tabs_[tab_id] = node->id();
  }
  Changed();
}

void SpacesAndroid::TabOpenedForNode(int tab_id, const base::Uuid& node_id) {
  if (!FindNode(node_id)) {
    return;
  }
  empty_tabs_.erase(tab_id);
  tabs_[tab_id] = node_id;
  Changed();
}

void SpacesAndroid::TabUpdated(int tab_id,
                               const GURL& url,
                               const std::u16string& title) {
  for (PendingTab& pending : pending_tabs_) {
    if (pending.id == tab_id) {
      pending.url = url;
      pending.title = title;
    }
  }
  if (empty_tabs_.contains(tab_id)) {
    // The start page's tab (or a link's, before its page) went somewhere:
    // now it's an entry.
    if (IsNewTabPage(url) || url.is_empty()) {
      return;
    }
    empty_tabs_.erase(tab_id);
    int opener_tab_id = -1;
    const void* window = nullptr;
    base::Uuid space_id;
    if (auto link = link_openers_.find(tab_id); link != link_openers_.end()) {
      opener_tab_id = link->second.opener_tab_id;
      window = link->second.window.get();
      space_id = link->second.space_id;
      link_openers_.erase(link);
    }
    TabOpened(tab_id, url, title, /*restored=*/false, space_id, opener_tab_id,
              window);
    return;
  }
  auto it = tabs_.find(tab_id);
  if (it == tabs_.end()) {
    return;
  }
  SidebarNode* node = FindNode(it->second);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space) {
    return;
  }
  if (url.is_valid() && node->url() != url) {
    space->SetUrl(node, url);
  }
  if (!title.empty() && node->title() != title) {
    space->SetTitle(node, title);
  }
}

void SpacesAndroid::RunWhenLoaded(base::OnceClosure callback) {
  if (loaded_) {
    std::move(callback).Run();
  } else {
    on_loaded_.push_back(std::move(callback));
  }
}

void SpacesAndroid::TransferTab(const base::Uuid& from, const base::Uuid& to) {
  if (TabFor(to) != -1) {
    return;
  }
  for (auto& [tab_id, node_id] : tabs_) {
    if (node_id == from) {
      node_id = to;
      Changed();
      return;
    }
  }
}

void SpacesAndroid::TabSelected(int tab_id, const void* window) {
  current_tab_ = tab_id;
  const base::Time now = base::Time::Now();
  auto stamp = [&](int id) {
    auto it = tabs_.find(id);
    if (it == tabs_.end()) {
      return;
    }
    SidebarNode* node = FindNode(it->second);
    if (SpaceModel* space = SpaceOf(node)) {
      space->SetLastActive(node, now);
    }
  };
  // The one the window leaves: its clock starts now.
  auto shown = shown_tabs_.find(window);
  if (shown != shown_tabs_.end() && shown->second != tab_id) {
    stamp(shown->second);
  }
  shown_tabs_[window] = tab_id;
  stamp(tab_id);
  if (const SidebarNode* node = FindNode(NodeFor(tab_id))) {
    if (const SpaceModel* space = list_.FindOnlySpaceShowing(*node)) {
      last_active_nodes_[space->id()] = node->id();
    }
  }
}

const SidebarNode* SpacesAndroid::LastActiveEntry(const SpaceModel& space,
                                                  const void* window,
                                                  bool open_only) const {
  auto shown_elsewhere = [&](int tab_id) {
    return std::ranges::any_of(shown_tabs_, [&](const auto& shown) {
      return shown.first != window && shown.second == tab_id;
    });
  };
  auto last = last_active_nodes_.find(space.id());
  const SidebarNode* session = nullptr;
  const SidebarNode* used = nullptr;
  const SidebarNode* open = nullptr;
  auto look = [&](auto& self, const SidebarNode& parent,
                  bool favorites = false) -> void {
    for (const auto& child : parent.children()) {
      // Only its own: the others are in every space.
      if (favorites && list_.GetFavoriteSpace(*child) != &space) {
        continue;
      }
      if (child->type() != SidebarNode::Type::kTab) {
        self(self, *child);
        continue;
      }
      const int tab_id = TabFor(child->id());
      if (tab_id == -1 ? open_only : shown_elsewhere(tab_id)) {
        continue;
      }
      if (last != last_active_nodes_.end() && last->second == child->id()) {
        session = child.get();
      }
      if (!child->last_active().is_null() &&
          (!used || child->last_active() > used->last_active())) {
        used = child.get();
      }
      if (tab_id != -1 && !open) {
        open = child.get();
      }
    }
  };
  look(look, *list_.favorites().pinned_root(), /*favorites=*/true);
  look(look, *space.pinned_root());
  look(look, *space.today_root());
  return session ? session : used ? used : open;
}

void SpacesAndroid::WindowClosed(const void* window) {
  link_folders_.erase(window);
  std::erase_if(link_openers_,
                [&](const auto& link) { return link.second.window == window; });
  auto shown = shown_tabs_.find(window);
  if (shown == shown_tabs_.end()) {
    return;
  }
  auto it = tabs_.find(shown->second);
  shown_tabs_.erase(shown);
  if (it == tabs_.end()) {
    return;
  }
  SidebarNode* node = FindNode(it->second);
  if (SpaceModel* space = SpaceOf(node)) {
    space->SetLastActive(node, base::Time::Now());
  }
}

std::vector<int> SpacesAndroid::ReleaseTabsOf(const SpaceModel& space,
                                              bool favorites_move) {
  std::vector<int> released;
  for (auto it = tabs_.begin(); it != tabs_.end();) {
    SidebarNode* node = FindNode(it->second);
    if (node && (list_.FindSpaceOf(node) == &space ||
                 (favorites_move && node->favorite_space() == space.id()))) {
      released.push_back(it->first);
      it = tabs_.erase(it);
    } else {
      ++it;
    }
  }
  if (!released.empty()) {
    Changed();
  }
  return released;
}

void SpacesAndroid::TabClosed(int tab_id) {
  empty_tabs_.erase(tab_id);
  link_openers_.erase(tab_id);
  std::erase_if(pending_tabs_,
                [&](const PendingTab& pending) { return pending.id == tab_id; });
  auto it = tabs_.find(tab_id);
  if (it == tabs_.end()) {
    return;
  }
  base::Uuid node_id = it->second;
  tabs_.erase(it);
  SidebarNode* node = FindNode(node_id);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space) {
    Changed();
    return;
  }
  // A tab tree's head (docs/design/sidebar.md, "Tree-style tabs"): the tabs
  // under it close too.
  if (SidebarNode* tree = SpaceModel::GetTabTreeHeadedBy(node)) {
    CloseTabTree(*space, tree, tab_id);
    Changed();
    return;
  }
  // A Today entry goes to the archive with its tab, as on iOS; a split's
  // pane just goes.
  if (IsTodayEntry(*space, *node)) {
    space->Archive(node, base::Time::Now());
    if (space->FindArchived(node_id)) {
      archived_closed_tabs_[tab_id] = node_id;
      if (archived_closed_tabs_.size() > kMaxUndoableArchives) {
        // Tab IDs only grow: the smallest is the oldest.
        archived_closed_tabs_.erase(archived_closed_tabs_.begin());
      }
    }
    Changed();
    return;
  }
  if (space->today_root() && space->today_root()->Contains(node)) {
    space->Remove(node);
    Changed();
    return;
  }
  // A pinned tab or favorite goes back to its pinned URL, unloaded.
  if (node->saved_url().is_valid() && node->url() != node->saved_url()) {
    space->SetUrl(node, node->saved_url());
  }
  Changed();
}

void SpacesAndroid::TabClosureUndone(int tab_id,
                                     const GURL& url,
                                     const std::u16string& title,
                                     const base::Uuid& space_id) {
  if (UndoClosedTree(tab_id)) {
    return;
  }
  auto it = archived_closed_tabs_.find(tab_id);
  if (it != archived_closed_tabs_.end()) {
    const base::Uuid entry_id = it->second;
    archived_closed_tabs_.erase(it);
    for (const auto& space : list_.spaces()) {
      if (!space->FindArchived(entry_id)) {
        continue;
      }
      SidebarNode* node = space->Unarchive(entry_id, 0);
      if (node && node->type() == SidebarNode::Type::kTab) {
        empty_tabs_.erase(tab_id);
        tabs_[tab_id] = node->id();
        Changed();
        return;
      }
      break;
    }
  }
  // Its entry is gone (it wasn't worth archiving, or sync dropped it): a new
  // one, at the top of Today.
  TabOpened(tab_id, url, title, /*restored=*/false, space_id);
}

void SpacesAndroid::CloseTabTree(SpaceModel& space,
                                 SidebarNode* tree,
                                 int head_tab_id) {
  ClosedTree closed;
  closed.space_id = space.id();
  // Its entries, head first, each before those under it; by ID, as archiving
  // reshapes the tree.
  std::vector<base::Uuid> ids;
  auto collect = [&](auto& self, const SidebarNode& folder,
                     int parent) -> void {
    int head = -1;
    for (size_t i = 0; i < folder.children().size(); ++i) {
      const SidebarNode& child = *folder.children()[i];
      const int under =
          folder.tab_tree() && i > 0 && head >= 0 ? head : parent;
      if (child.type() == SidebarNode::Type::kFolder) {
        self(self, child, under);
        continue;
      }
      ClosedTree::Entry entry;
      entry.parent = under;
      if (child.type() == SidebarNode::Type::kSplit) {
        for (size_t pane = 0; pane < child.children().size(); ++pane) {
          if (int tab = TabFor(child.children()[pane]->id()); tab != -1) {
            entry.tabs.emplace_back(tab, pane);
          }
        }
      } else if (int tab = TabFor(child.id()); tab != -1) {
        entry.tabs.emplace_back(tab, 0);
      }
      if (folder.tab_tree() && i == 0) {
        head = static_cast<int>(closed.entries.size());
      }
      closed.entries.push_back(std::move(entry));
      ids.push_back(child.id());
    }
  };
  collect(collect, *tree, -1);
  // The head's tab is closing, already without a node.
  if (!closed.entries.empty() && head_tab_id != -1) {
    closed.entries[0].tabs.emplace_back(head_tab_id, 0);
  }

  std::map<int, base::Uuid> before = tabs_;
  const base::Time now = base::Time::Now();
  // Last first, so a tree keeps its head until it goes.
  for (size_t i = ids.size(); i-- > 0;) {
    SidebarNode* node = space.FindById(ids[i]);
    if (!node || !IsTodayEntry(space, *node)) {
      continue;
    }
    const base::Uuid front =
        space.archive().empty() ? base::Uuid() : space.archive().front().id;
    space.Archive(node, now);
    if (!space.archive().empty() && space.archive().front().id != front) {
      closed.entries[i].archived_id = space.archive().front().id;
    }
  }
  closed_trees_.push_back(std::move(closed));
  if (closed_trees_.size() > kMaxUndoableTrees) {
    closed_trees_.erase(closed_trees_.begin());
  }

  // The other open tabs close, after the head's.
  std::vector<int> let_go;
  for (const auto& [tab_id, id] : before) {
    if (!tabs_.contains(tab_id)) {
      let_go.push_back(tab_id);
    }
  }
  if (!let_go.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<SpacesAndroid> self,
                          std::vector<int> tab_ids) {
                         if (!self) {
                           return;
                         }
                         for (Observer& observer : self->observers_) {
                           observer.OnTabsArchived(tab_ids);
                         }
                       },
                       weak_factory_.GetWeakPtr(), std::move(let_go)));
  }
}

std::vector<int> SpacesAndroid::CloseTabTreeOf(const base::Uuid& head_id) {
  SidebarNode* node = FindNode(head_id);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space || !IsTodayEntry(*space, *node)) {
    return {};
  }
  SidebarNode* tree = SpaceModel::GetTabTreeHeadedBy(node);
  if (!tree) {
    return {};
  }
  std::vector<int> tabs;
  auto collect = [&](auto& self, const SidebarNode& parent) -> void {
    for (const auto& child : parent.children()) {
      if (child->type() == SidebarNode::Type::kTab) {
        if (int tab = TabFor(child->id()); tab != -1) {
          tabs.push_back(tab);
        }
      } else {
        self(self, *child);
      }
    }
  };
  collect(collect, *tree);
  // The head's tab is still here: it's recorded with its entry.
  CloseTabTree(*space, tree, /*head_tab_id=*/-1);
  Changed();
  return tabs;
}

std::vector<int> SpacesAndroid::CloseTabTreeOfTab(int tab_id) {
  auto it = tabs_.find(tab_id);
  if (it == tabs_.end()) {
    return {};
  }
  // A split's pane: the split heads the tree.
  SidebarNode* node = FindNode(it->second);
  if (node && node->parent() &&
      node->parent()->type() == SidebarNode::Type::kSplit) {
    node = node->parent();
  }
  return node ? CloseTabTreeOf(node->id()) : std::vector<int>();
}

bool SpacesAndroid::UndoClosedTree(int tab_id) {
  auto closed = std::ranges::find_if(closed_trees_, [&](const ClosedTree& t) {
    if (t.restored) {
      return t.restored_tabs.contains(tab_id);
    }
    return std::ranges::any_of(t.entries, [&](const ClosedTree::Entry& e) {
      return std::ranges::any_of(
          e.tabs, [&](const auto& tab) { return tab.first == tab_id; });
    });
  });
  if (closed == closed_trees_.end()) {
    return false;
  }
  SpaceModel* space = list_.FindSpace(closed->space_id);
  if (!space || !space->today_root()) {
    closed_trees_.erase(closed);
    return false;
  }
  if (!closed->restored) {
    closed->restored = true;
    const size_t count = closed->entries.size();
    // Each entry's restored node, and the tree it heads once something goes
    // under it.
    std::vector<base::Uuid> restored(count);
    std::vector<base::Uuid> trees(count);
    size_t top = 0;
    for (size_t i = 0; i < count; ++i) {
      const ClosedTree::Entry& entry = closed->entries[i];
      SidebarNode* node = entry.archived_id.is_valid()
                              ? space->Unarchive(entry.archived_id, top)
                              : nullptr;
      if (!node) {
        continue;
      }
      // Under the nearest entry above it that came back.
      int parent = entry.parent;
      while (parent >= 0 && !restored[parent].is_valid()) {
        parent = closed->entries[parent].parent;
      }
      SidebarNode* head =
          parent >= 0 ? space->FindById(restored[parent]) : nullptr;
      if (!head) {
        ++top;
      } else {
        SidebarNode* tree =
            trees[parent].is_valid() ? space->FindById(trees[parent]) : nullptr;
        if (!tree) {
          tree = space->AddTabTree(head, GetLinkFolderTitle(*head));
          trees[parent] = tree->id();
        }
        space->Move(node, tree, tree->children().size());
      }
      restored[i] = node->id();
      for (const auto& [tab, pane] : entry.tabs) {
        const SidebarNode* tab_node =
            node->type() == SidebarNode::Type::kSplit
                ? (pane < node->children().size()
                       ? node->children()[pane].get()
                       : nullptr)
                : node;
        if (tab_node) {
          closed->restored_tabs[tab] = tab_node->id();
        }
      }
    }
  }
  auto it = closed->restored_tabs.find(tab_id);
  if (it == closed->restored_tabs.end()) {
    return false;
  }
  const base::Uuid node_id = it->second;
  closed->restored_tabs.erase(it);
  if (closed->restored_tabs.empty()) {
    closed_trees_.erase(closed);
  }
  if (!FindNode(node_id) || TabFor(node_id) != -1) {
    return false;
  }
  empty_tabs_.erase(tab_id);
  tabs_[tab_id] = node_id;
  Changed();
  return true;
}

void SpacesAndroid::ArchiveNode(const base::Uuid& node_id, bool close_tree) {
  SidebarNode* node = FindNode(node_id);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space || !IsTodayEntry(*space, *node)) {
    return;
  }
  if (SidebarNode* tree = SpaceModel::GetTabTreeHeadedBy(node);
      tree && close_tree) {
    CloseTabTree(*space, tree, /*head_tab_id=*/-1);
    Changed();
    return;
  }
  std::map<int, base::Uuid> before = tabs_;
  space->Archive(node, base::Time::Now());
  std::vector<int> let_go;
  for (const auto& [tab_id, id] : before) {
    if (!tabs_.contains(tab_id)) {
      let_go.push_back(tab_id);
    }
  }
  if (!let_go.empty()) {
    for (Observer& observer : observers_) {
      observer.OnTabsArchived(let_go);
    }
  }
  Changed();
}

SidebarNode* SpacesAndroid::RestoreArchived(const base::Uuid& entry_id) {
  for (const auto& space : list_.spaces()) {
    if (!space->FindArchived(entry_id)) {
      continue;
    }
    SidebarNode* node = space->Unarchive(entry_id, 0);
    Changed();
    if (node && node->type() == SidebarNode::Type::kSplit) {
      return node->children().empty() ? nullptr
                                       : node->children().front().get();
    }
    return node;
  }
  return nullptr;
}

void SpacesAndroid::RemoveArchived(const base::Uuid& entry_id) {
  for (const auto& space : list_.spaces()) {
    if (space->FindArchived(entry_id)) {
      space->RemoveArchived(entry_id);
      Changed();
      return;
    }
  }
}

void SpacesAndroid::SetArchiveAfter(const base::Uuid& space_id, int hours) {
  if (SpaceModel* space = list_.FindSpace(space_id)) {
    space->SetArchiveAfter(base::Hours(std::max(hours, 0)));
  }
}

bool SpacesAndroid::IsPlayingSound(const SidebarNode& entry) const {
  if (int tab_id = TabFor(entry.id()); tab_id != -1 && IsAudible(tab_id)) {
    return true;
  }
  for (const auto& child : entry.children()) {
    if (int tab_id = TabFor(child->id()); tab_id != -1 && IsAudible(tab_id)) {
      return true;
    }
  }
  return false;
}

bool SpacesAndroid::IsShown(const SidebarNode& entry) {
  for (const auto& [window, tab_id] : shown_tabs_) {
    auto it = tabs_.find(tab_id);
    if (it == tabs_.end()) {
      continue;
    }
    if (const SidebarNode* node = FindNode(it->second);
        node && entry.Contains(node)) {
      return true;
    }
  }
  return false;
}

void SpacesAndroid::ArchiveIdleEntries() {
  if (!loaded_) {
    return;
  }
  std::map<int, base::Uuid> before = tabs_;
  const base::Time now = base::Time::Now();
  size_t archived = 0;
  for (const auto& space : list_.spaces()) {
    archived += space->ArchiveIdleEntries(
        now, [&](const SidebarNode& entry) {
          return IsShown(entry) || IsPlayingSound(entry);
        });
  }
  if (!archived) {
    return;
  }
  // The archived entries' open tabs close (OnNodeWillBeRemoved() let them
  // go).
  std::vector<int> closed;
  for (const auto& [tab_id, id] : before) {
    if (!tabs_.contains(tab_id)) {
      closed.push_back(tab_id);
    }
  }
  if (!closed.empty()) {
    for (Observer& observer : observers_) {
      observer.OnTabsArchived(closed);
    }
  }
  Changed();
}

void SpacesAndroid::UseCurrentPageAsSavedUrl(const base::Uuid& node_id) {
  SidebarNode* node = FindNode(node_id);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space || node->type() != SidebarNode::Type::kTab ||
      !node->saved_url().is_valid() || !node->url().is_valid()) {
    return;
  }
  space->SetSavedUrl(node, node->url(), node->title());
}

void SpacesAndroid::Pin(int tab_id, bool favorite) {
  auto it = tabs_.find(tab_id);
  if (it == tabs_.end()) {
    return;
  }
  SidebarNode* node = FindNode(it->second);
  SpaceModel* space = SpaceOf(node);
  if (!node || !space) {
    return;
  }
  MoveNode(node->id(), space->id(),
           favorite ? Section::kFavorites : Section::kPinned);
}

bool SpacesAndroid::TogglePin(int tab_id) {
  auto it = tabs_.find(tab_id);
  if (it == tabs_.end()) {
    return false;
  }
  SidebarNode* node = FindNode(it->second);
  SpaceModel* space = SpaceOf(node);
  return space && TogglePinned(*space, node);
}

void SpacesAndroid::MoveNode(const base::Uuid& node_id,
                             const base::Uuid& space_id,
                             Section section) {
  SidebarNode* node = FindNode(node_id);
  SpaceModel* from = SpaceOf(node);
  if (!node || !from) {
    return;
  }
  SpaceModel* target = section == Section::kFavorites
                           ? &list_.favorites()
                           : list_.FindSpace(space_id);
  if (!target) {
    return;
  }
  // The favorites have no Today.
  SidebarNode* parent = section == Section::kToday && target->today_root()
                            ? target->today_root()
                            : target->pinned_root();
  if (IsDividerForToday(*node, *parent, *target)) {
    return;
  }
  size_t index = parent == target->today_root() ? 0 : parent->children().size();
  if (target == from) {
    if (from->CanMove(node, parent)) {
      from->Move(node, parent, index);
    }
  } else if (from->CanMoveToSpace(node, *target, parent)) {
    from->MoveToSpace(node, *target, parent, index,
                      NewFavoriteSpace(*target, *from));
  }
}

base::Uuid SpacesAndroid::NewFavoriteSpace(const SpaceModel& target,
                                           const SpaceModel& from) const {
  return &target == &list_.favorites() ? list_.GetNewFavoriteSpace(from)
                                       : base::Uuid();
}

bool SpacesAndroid::KeepFromSessionSync(int tab_id) {
  bool keep = true;
  if (const SidebarNode* node = FindNode(NodeFor(tab_id))) {
    keep = list_.StaysOnThisDevice(*node);
  } else {
    for (TabModel* model : TabModelList::models()) {
      for (int i = 0; i < model->GetTabCount(); ++i) {
        TabAndroid* tab = model->GetTabAt(i);
        if (tab && tab->GetAndroidId() == tab_id) {
          keep = StaysOnThisDevice(*tab, *model);
        }
      }
    }
  }
  if (keep) {
    kept_from_sync_.insert(tab_id);
    // Only session sync asks, so this doesn't create the sync service.
    if (!sync_observation_.IsObserving() && !profile_->ShutdownStarted()) {
      if (syncer::SyncService* service =
              SyncServiceFactory::GetForProfile(profile_)) {
        sync_observation_.Observe(service);
      }
    }
  }
  return keep;
}

void SpacesAndroid::OnSyncCycleCompleted(syncer::SyncService* service) {
  sync_sessions::SessionSyncService* session_sync =
      SessionSyncServiceFactory::GetForProfile(profile_);
  sync_sessions::OpenTabsUIDelegate* synced_tabs =
      session_sync ? session_sync->GetOpenTabsUIDelegate() : nullptr;
  const sync_sessions::SyncedSession* session = nullptr;
  if (!synced_tabs || !synced_tabs->GetLocalSession(&session)) {
    return;
  }
  for (int tab_id : kept_from_sync_) {
    const SidebarNode* node = FindNode(NodeFor(tab_id));
    const sessions::SessionTab* synced_tab = nullptr;
    if (node && list_.StaysOnThisDevice(*node) &&
        synced_tabs->GetForeignTab(
            session->GetSessionTag(),
            SyncedTabDelegateAndroid::SessionIdFromAndroidId(tab_id),
            &synced_tab)) {
      sync_sessions::SyncSessionsWebContentsRouterFactory::GetForProfile(
          profile_)
          ->NotifyTabModified(nullptr, /*page_load_completed=*/false);
      return;
    }
  }
}

void SpacesAndroid::OnSyncShutdown(syncer::SyncService* service) {
  sync_observation_.Reset();
}

bool SpacesAndroid::StaysOnThisDevice(TabAndroid& tab, const TabModel& model) {
  const SidebarNode* node = FindNode(NodeFor(tab.GetAndroidId()));
  if (!node &&
      model.activity_type() != chrome::android::ActivityType::kTabbed) {
    // A Little Window's, or an app's custom tab: never in the sidebar.
    return false;
  }
  if (!node && loaded_ &&
      model.GetTabModelType() == TabModel::TabModelType::kHeadless) {
    // A closed window's: the entry it gets as its window opens.
    node = FindUnopenedEntry(tab.GetURL(), list_.active_space());
  }
  return !node || list_.StaysOnThisDevice(*node);
}

void SpacesAndroid::UpdateSessionSync() {
  std::set<int> kept;
  std::vector<content::WebContents*> back;
  for (TabModel* model : TabModelList::models()) {
    if (model->GetProfile() != profile_) {
      continue;
    }
    for (int i = 0; i < model->GetTabCount(); ++i) {
      TabAndroid* tab = model->GetTabAt(i);
      if (!tab) {
        continue;
      }
      if (StaysOnThisDevice(*tab, *model)) {
        kept.insert(tab->GetAndroidId());
      } else if (kept_from_sync_.contains(tab->GetAndroidId()) &&
                 tab->GetContents()) {
        back.push_back(tab->GetContents());
      }
    }
  }
  if (kept == kept_from_sync_) {
    return;
  }
  kept_from_sync_ = std::move(kept);
  // Null off the record; does nothing while sessions don't sync.
  sync_sessions::SyncSessionsWebContentsRouter* router =
      sync_sessions::SyncSessionsWebContentsRouterFactory::GetForProfile(
          profile_);
  if (!router) {
    return;
  }
  for (content::WebContents* contents : back) {
    router->NotifyTabModified(contents, /*page_load_completed=*/false);
  }
  // It goes through the windows: finds the tabs left out, and reads the
  // unloaded ones that are back.
  router->NotifyTabModified(nullptr, /*page_load_completed=*/false);
}

void SpacesAndroid::SetFavoriteSpace(const base::Uuid& node_id,
                                     const base::Uuid& space_id) {
  if (SidebarNode* node = list_.favorites().FindById(node_id)) {
    list_.favorites().SetFavoriteSpace(node, space_id);
  }
}

bool SpacesAndroid::MoveNodeTo(const base::Uuid& node_id,
                               const base::Uuid& parent_id,
                               const base::Uuid& before_id) {
  SidebarNode* node = FindNode(node_id);
  SidebarNode* parent = FindNode(parent_id);
  if (!parent) {
    // A root: the pinned tree or Today of a space, or the favorites'.
    for (const auto& space : list_.spaces()) {
      if (space->pinned_root()->id() == parent_id) {
        parent = space->pinned_root();
      } else if (space->today_root() &&
                 space->today_root()->id() == parent_id) {
        parent = space->today_root();
      }
    }
    if (list_.favorites().pinned_root()->id() == parent_id) {
      parent = list_.favorites().pinned_root();
    }
  }
  SpaceModel* from = SpaceOf(node);
  SpaceModel* target = SpaceOf(parent);
  if (!node || !parent || !from || !target || node == parent ||
      node->Contains(parent) || IsDividerForToday(*node, *parent, *target)) {
    return false;
  }
  size_t index = parent->children().size();
  for (size_t i = 0; i < parent->children().size(); ++i) {
    if (parent->children()[i]->id() == before_id) {
      index = i;
      break;
    }
  }
  if (from == target) {
    if (!from->CanMove(node, parent)) {
      return false;
    }
    // Counted after |node| has left its parent (SpaceModel::Move()).
    if (node->parent() == parent && parent->GetIndexOf(node) < index) {
      --index;
    }
    from->Move(node, parent, index);
    return true;
  }
  if (!from->CanMoveToSpace(node, *target, parent)) {
    return false;
  }
  from->MoveToSpace(node, *target, parent, index,
                    NewFavoriteSpace(*target, *from));
  return true;
}

int SpacesAndroid::TabFor(const base::Uuid& node_id) const {
  for (const auto& [tab_id, id] : tabs_) {
    if (id == node_id) {
      return tab_id;
    }
  }
  return -1;
}

base::Uuid SpacesAndroid::NodeFor(int tab_id) const {
  auto it = tabs_.find(tab_id);
  return it != tabs_.end() ? it->second : base::Uuid();
}

SidebarNode* SpacesAndroid::FindNode(const base::Uuid& id) {
  if (SidebarNode* node = list_.favorites().FindById(id)) {
    return node;
  }
  for (const auto& space : list_.spaces()) {
    if (SidebarNode* node = space->FindById(id)) {
      return node;
    }
  }
  return nullptr;
}

SpaceModel* SpacesAndroid::SpaceOf(const SidebarNode* node) {
  if (!node) {
    return nullptr;
  }
  if (list_.favorites().Contains(node)) {
    return &list_.favorites();
  }
  return list_.FindSpaceOf(node);
}

SidebarNode* SpacesAndroid::FindUnopenedEntry(const GURL& url,
                                              const SpaceModel& space) {
  SidebarNode* found = nullptr;
  auto search = [&](auto& self, const SidebarNode& parent,
                    const SpaceModel* favorites_of = nullptr) -> void {
    for (const auto& child : parent.children()) {
      if (found) {
        return;
      }
      if (favorites_of && !list_.ShowsFavorite(*favorites_of, *child)) {
        continue;
      }
      if (child->type() == SidebarNode::Type::kTab && child->url() == url &&
          TabFor(child->id()) == -1) {
        found = child.get();
        return;
      }
      self(self, *child);
    }
  };
  search(search, *list_.favorites().pinned_root(), &space);
  search(search, *space.pinned_root());
  // The other spaces'.
  search(search, *list_.favorites().pinned_root());
  for (const auto& other : list_.spaces()) {
    search(search, *other->pinned_root());
  }
  search(search, *space.today_root());
  for (const auto& other : list_.spaces()) {
    search(search, *other->today_root());
  }
  return found;
}

void SpacesAndroid::OnLoaded() {
  loaded_ = true;
  std::vector<PendingTab> pending;
  pending.swap(pending_tabs_);
  for (const PendingTab& tab : pending) {
    TabOpened(tab.id, tab.url, tab.title, /*restored=*/true, tab.space_id);
  }
  first_archive_timer_.Start(FROM_HERE, kFirstArchiveDelay, this,
                             &SpacesAndroid::ArchiveIdleEntries);
  archive_timer_.Start(FROM_HERE, kArchiveInterval, this,
                       &SpacesAndroid::ArchiveIdleEntries);
  if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
    directory->OnServiceLoaded(this);
  }
  if (easels::EaselStore* easels = easels::EaselStore::Get(profile_)) {
    easel_titles_ = std::make_unique<easels::EaselTitleFollower>(
        easels, base::BindRepeating(
                    [](SpacesAndroid* spaces) {
                      std::vector<SpaceModel*> models;
                      for (const auto& space : spaces->list().spaces()) {
                        models.push_back(space.get());
                      }
                      models.push_back(&spaces->list().favorites());
                      return models;
                    },
                    base::Unretained(this)));
  }
  std::vector<base::OnceClosure> callbacks;
  callbacks.swap(on_loaded_);
  for (base::OnceClosure& callback : callbacks) {
    std::move(callback).Run();
  }
  Changed();
}

void SpacesAndroid::Changed() {
  if (notify_pending_) {
    return;
  }
  notify_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SpacesAndroid::NotifyChanged,
                                weak_factory_.GetWeakPtr()));
}

void SpacesAndroid::NotifyChanged() {
  notify_pending_ = false;
  UpdateSessionSync();
  for (Observer& observer : observers_) {
    observer.OnSpacesChanged();
  }
}

void SpacesAndroid::OnSpaceAdded(SpaceModel& space) {
  space.AddObserver(this);
  Changed();
}

void SpacesAndroid::OnSpaceWillBeRemoved(SpaceModel& space) {
  space.RemoveObserver(this);
  last_active_nodes_.erase(space.id());
  Changed();
}

void SpacesAndroid::OnSpaceUpdated(const SpaceModel& space) {
  Changed();
}

void SpacesAndroid::OnSpaceMoved(const SpaceModel& space) {
  PushOrderToDirectory();
  Changed();
}

void SpacesAndroid::OnActiveSpaceChanged() {
  Changed();
}

void SpacesAndroid::OnFavoritesPerSpaceChanged() {
  Changed();
}

void SpacesAndroid::OnNodeAdded(const SidebarNode& node) {
  Changed();
}

void SpacesAndroid::OnNodeMoved(const SidebarNode& node,
                                const SidebarNode& old_parent,
                                size_t old_index) {
  Changed();
}

void SpacesAndroid::OnNodeChanged(const SidebarNode& node) {
  Changed();
}

void SpacesAndroid::OnNodeShortTitleChanged(const SidebarNode& node) {
  Changed();
}

void SpacesAndroid::OnNodeWillBeRemoved(const SidebarNode& node) {
  // Its tabs (and those of its subtree) no longer show a node.
  std::erase_if(tabs_, [&](const auto& entry) {
    for (const SidebarNode* n = FindNode(entry.second); n; n = n->parent()) {
      if (n == &node) {
        return true;
      }
    }
    return false;
  });
  Changed();
}

void SpacesAndroid::OnSpaceChanged(const SpaceModel& space) {
  Changed();
}

void SpacesAndroid::OnArchiveChanged(const SpaceModel& space) {
  Changed();
}

}  // namespace compass
