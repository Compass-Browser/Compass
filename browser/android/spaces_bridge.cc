// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/android/spaces_bridge.h"

#include "base/files/file_path.h"
#include "base/json/json_writer.h"
#include "base/values.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "compass/browser/sidebar/link_rules.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/window_sync/space_directory.h"
#include "url/gurl.h"
#include "url/url_constants.h"

// Must come after the class declaration.
#include "compass/android/jni_headers/SpacesBridge_jni.h"

namespace compass {

SpacesBridge::SpacesBridge(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& java_object,
    Profile* profile)
    : java_object_(env, java_object), spaces_(SpacesAndroid::Get(profile)) {
  observation_.Observe(spaces_.get());
}

SpacesBridge::~SpacesBridge() {
  spaces_->WindowClosed(this);
}

void SpacesBridge::Destroy(JNIEnv* env) {
  delete this;
}

std::string SpacesBridge::Snapshot(JNIEnv* env) {
  if (spaces_->loaded()) {
    // Adopts the list's active space until this window picks one, and again
    // once its space is gone (removed here, or by sync).
    space_id_ = spaces_->SpaceOrActive(space_id_).id();
  }
  return spaces_->Snapshot(space_id_);
}

std::string SpacesBridge::ShownSpace(JNIEnv* env) {
  return spaces_->loaded() ? spaces_->SpaceOrActive(space_id_)
                                 .id()
                                 .AsLowercaseString()
                           : std::string();
}

void SpacesBridge::ShowSpace(JNIEnv* env, const std::string& space_id) {
  base::Uuid id = base::Uuid::ParseLowercase(space_id);
  if (id.is_valid()) {
    space_id_ = id;
  }
}

void SpacesBridge::SetActiveSpace(JNIEnv* env, const std::string& space_id) {
  if (SpaceModel* space =
          spaces_->list().FindSpace(base::Uuid::ParseLowercase(space_id))) {
    space_id_ = space->id();
    // The list's active space is the last one a window showed.
    spaces_->list().SetActiveSpace(*space);
  }
}

std::string SpacesBridge::AddSpace(JNIEnv* env, const std::u16string& name) {
  SpaceList& list = spaces_->list();
  SpaceModel* space = list.AddSpace(list.spaces().size(), name);
  if (!space) {
    return std::string();
  }
  space_id_ = space->id();
  list.SetActiveSpace(*space);
  return space->id().AsLowercaseString();
}

void SpacesBridge::EditSpace(JNIEnv* env,
                             const std::string& space_id,
                             const std::u16string& name,
                             const std::string& emoji) {
  SpaceModel* space =
      spaces_->list().FindSpace(base::Uuid::ParseLowercase(space_id));
  if (!space) {
    return;
  }
  if (!name.empty() && name != space->name()) {
    space->SetName(name);
  }
  // Android edits emoji only: an empty field clears an emoji, but leaves a
  // symbol picked on another device.
  const SpaceIcon& current = space->icon();
  if (emoji.empty()) {
    if (current.kind() == SpaceIcon::Kind::kEmoji) {
      space->SetIcon(SpaceIcon());
    }
  } else if (std::optional<SpaceIcon> icon = SpaceIcon::Emoji(emoji);
             icon && *icon != current) {
    space->SetIcon(*icon);
  }
}

namespace {

// "emoji" or "symbol" and its value, or none; nullopt if it isn't one.
std::optional<SpaceIcon> ParseIcon(const std::string& kind,
                                   const std::string& value) {
  return kind == "emoji"    ? SpaceIcon::Emoji(value)
         : kind == "symbol" ? SpaceIcon::Symbol(value)
                            : SpaceIcon();
}

// The space |node| is in, or the favorites.
SpaceModel* ModelOf(SpaceList& list, const SidebarNode* node) {
  return list.favorites().Contains(node) ? &list.favorites()
                                         : list.FindSpaceOf(node);
}

}  // namespace

void SpacesBridge::SetSpaceIcon(JNIEnv* env,
                                const std::string& space_id,
                                const std::string& kind,
                                const std::string& value) {
  SpaceModel* space =
      spaces_->list().FindSpace(base::Uuid::ParseLowercase(space_id));
  if (!space) {
    return;
  }
  std::optional<SpaceIcon> icon = ParseIcon(kind, value);
  if (icon && *icon != space->icon()) {
    space->SetIcon(*icon);
  }
}

void SpacesBridge::SetSpaceSynced(JNIEnv* env,
                                  const std::string& space_id,
                                  bool synced) {
  if (SpaceModel* space =
          spaces_->list().FindSpace(base::Uuid::ParseLowercase(space_id))) {
    space->SetSynced(synced);
  }
}

void SpacesBridge::SetFavoriteOnlyHere(JNIEnv* env,
                                       const std::string& node_id,
                                       bool only_here) {
  spaces_->SetFavoriteSpace(
      base::Uuid::ParseLowercase(node_id),
      only_here ? spaces_->SpaceOrActive(space_id_).id() : base::Uuid());
}

std::string SpacesBridge::SpaceOfTab(JNIEnv* env, int32_t tab_id) {
  const SidebarNode* node = spaces_->FindNode(spaces_->NodeFor(tab_id));
  const SpaceModel* space =
      node ? spaces_->list().FindOnlySpaceShowing(*node) : nullptr;
  return space ? space->id().AsLowercaseString() : std::string();
}

std::string SpacesBridge::LastActiveEntry(JNIEnv* env, bool open_only) {
  if (!spaces_->loaded()) {
    return std::string();
  }
  const SidebarNode* node = spaces_->LastActiveEntry(
      spaces_->SpaceOrActive(space_id_), this, open_only);
  return node ? node->id().AsLowercaseString() : std::string();
}

namespace {

// "#rrggbb", or grey for anything else.
SpaceColor ParseColor(std::string_view hex) {
  uint32_t rgb = 0;
  if (hex.size() == 7 && hex[0] == '#' &&
      base::HexStringToUInt(hex.substr(1), &rgb)) {
    return SpaceColor::FromRGB((rgb >> 16) & 0xff, (rgb >> 8) & 0xff,
                               rgb & 0xff);
  }
  return SpaceColor();
}

}  // namespace

void SpacesBridge::SetSpaceTheme(JNIEnv* env,
                                 const std::string& space_id,
                                 const std::string& colors,
                                 double intensity,
                                 double grain,
                                 int32_t appearance) {
  SpaceModel* space =
      spaces_->list().FindSpace(base::Uuid::ParseLowercase(space_id));
  if (!space) {
    return;
  }
  std::vector<SpaceColor> parsed;
  for (std::string_view hex : base::SplitStringPiece(
           colors, ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    SpaceColor color = ParseColor(hex);
    if (!color.is_grey() && parsed.size() < kMaxSpaceGradientColors) {
      parsed.push_back(color);
    }
  }
  SpaceColor color = parsed.empty() ? SpaceColor() : parsed.front();
  std::vector<SpaceColor> gradient;
  if (parsed.size() > 1) {
    gradient.assign(parsed.begin() + 1, parsed.end());
  }
  // The color first: turning a space grey drops its gradient, and a
  // gradient needs a color.
  if (color != space->color()) {
    space->SetColor(color);
  }
  if (gradient != space->gradient()) {
    space->SetGradient(std::move(gradient));
  }
  if (intensity != space->intensity()) {
    space->SetIntensity(intensity);
  }
  if (grain != space->grain()) {
    space->SetGrain(grain);
  }
  SpaceAppearance mode = appearance == 1   ? SpaceAppearance::kLight
                         : appearance == 2 ? SpaceAppearance::kDark
                                           : SpaceAppearance::kAuto;
  if (mode != space->appearance()) {
    space->SetAppearance(mode);
  }
}

namespace {

// Whether |list|'s |space| may go: not the last space of all. A profile's
// last space may, when another profile has spaces (issue #47).
bool CanRemove(const SpaceList& list) {
  if (list.spaces().size() > 1) {
    return true;
  }
  SpaceDirectory* directory = SpaceDirectory::GetIfExists();
  return directory && directory->GetSpaces().size() > 1;
}

// Removes |space| from |profile|'s |list|, as the desktop's
// RemoveSpaceFromProfile(): a profile's last space can't go from its list,
// so the profile leaves the switcher instead, with a fresh space in place of
// |space| for when a window of it opens again.
void RemoveFromProfile(Profile* profile, SpaceList& list, SpaceModel& space) {
  if (list.spaces().size() < 2) {
    if (SpaceDirectory* directory = SpaceDirectory::GetIfExists()) {
      directory->Unlist(profile);
    }
    list.AddSpace(list.spaces().size(), DefaultSpaceName());
  }
  list.RemoveSpace(space);
}

}  // namespace

std::vector<int32_t> SpacesBridge::RemoveSpace(JNIEnv* env,
                                               const std::string& space_id) {
  SpaceList& list = spaces_->list();
  SpaceModel* space = list.FindSpace(base::Uuid::ParseLowercase(space_id));
  if (!space || !CanRemove(list)) {
    return {};
  }
  const std::vector<int> tabs = spaces_->ReleaseTabsOf(*space);
  // Its favorites stay, and so do their tabs.
  list.ReleaseFavoritesOf(*space);
  RemoveFromProfile(spaces_->profile(), list, *space);
  return std::vector<int32_t>(tabs.begin(), tabs.end());
}

void SpacesBridge::MoveSpace(JNIEnv* env,
                             const std::string& space_id,
                             int32_t index) {
  if (index >= 0) {
    spaces_->MoveSpace(base::Uuid::ParseLowercase(space_id),
                       static_cast<size_t>(index));
  }
}

std::vector<int32_t> SpacesBridge::MoveSpaceToProfile(
    JNIEnv* env,
    const std::string& space_id,
    const std::string& profile_dir) {
  ProfileManager* profile_manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  SpaceDirectory* directory = SpaceDirectory::Get();
  const base::FilePath name = base::FilePath::FromASCII(profile_dir);
  if (!profile_manager || !directory || profile_dir.empty() ||
      name.BaseName() != name || name.ReferencesParent()) {
    return {};
  }
  Profile* to = profile_manager->GetProfileByPath(
      profile_manager->user_data_dir().Append(name));
  SpaceList& source_list = spaces_->list();
  SpaceModel* space =
      source_list.FindSpace(base::Uuid::ParseLowercase(space_id));
  // A profile's last space may go too: it lives on in |to| (issue #47).
  if (!to || !SpaceDirectory::IsListable(to) || !space) {
    return {};
  }
  SpacesAndroid* target = SpacesAndroid::Get(to);
  if (target == spaces_.get() || !target->loaded()) {
    return {};
  }
  directory->List(to);

  // 1. Its copy in |to|: the same ID, so sync sees the same space leave one
  // profile's account and come into the other's (docs/design/sync.md,
  // "Profiles").
  SpaceList& target_list = target->list();
  const bool same_id = !target_list.FindSpace(space->id());
  SpaceModel& moved = *target_list.AddSpace(
      target_list.spaces().size(), space->name(),
      same_id ? std::optional<base::Uuid>(space->id()) : std::nullopt);
  moved.SetColor(space->color());
  moved.SetGradient(space->gradient());
  moved.SetIntensity(space->intensity());
  moved.SetGrain(space->grain());
  moved.SetAppearance(space->appearance());
  moved.SetIcon(space->icon());
  moved.SetArchiveAfter(space->archive_after());
  moved.SetSynced(space->synced());
  for (const ArchivedEntry& entry : space->archive()) {
    moved.AddArchived(entry);
  }
  if (!same_id) {
    directory->PlaceAfter(moved, *space);
  }

  // 2. Its tabs can't change profile: they forget their entries, which stay,
  // and the window closes them.
  std::vector<int> tabs =
      spaces_->ReleaseTabsOf(*space, /*favorites_move=*/true);

  // 3. The entries move: the same nodes, as between spaces of a profile.
  for (auto [from_root, to_root] :
       {std::pair(space->pinned_root(), moved.pinned_root()),
        std::pair(space->today_root(), moved.today_root())}) {
    while (!from_root->children().empty()) {
      space->MoveToSpace(from_root->children().front().get(), moved, to_root,
                         to_root->children().size());
    }
  }
  // With the favorites only it shows, also with the setting off.
  SpaceModel& favorites = source_list.favorites();
  std::vector<SidebarNode*> own_favorites;
  for (const auto& favorite : favorites.pinned_root()->children()) {
    if (favorite->favorite_space() == space->id()) {
      own_favorites.push_back(favorite.get());
    }
  }
  for (SidebarNode* favorite : own_favorites) {
    SidebarNode* root = target_list.favorites().pinned_root();
    favorites.MoveToSpace(favorite, target_list.favorites(), root,
                          root->children().size(), moved.id());
  }
  RemoveFromProfile(spaces_->profile(), source_list, *space);
  return std::vector<int32_t>(tabs.begin(), tabs.end());
}

void SpacesBridge::Pin(JNIEnv* env, int32_t tab_id, bool favorite) {
  spaces_->Pin(tab_id, favorite);
}

bool SpacesBridge::TogglePin(JNIEnv* env, int32_t tab_id) {
  return spaces_->TogglePin(tab_id);
}

void SpacesBridge::MoveNode(JNIEnv* env,
                            const std::string& node_id,
                            const std::string& space_id,
                            const std::string& section) {
  SpacesAndroid::Section where = section == "favorites"
                                     ? SpacesAndroid::Section::kFavorites
                                 : section == "today"
                                     ? SpacesAndroid::Section::kToday
                                     : SpacesAndroid::Section::kPinned;
  // Within this window's space unless another is named.
  base::Uuid space = space_id.empty() ? spaces_->SpaceOrActive(space_id_).id()
                                      : base::Uuid::ParseLowercase(space_id);
  spaces_->MoveNode(base::Uuid::ParseLowercase(node_id), space, where);
}

bool SpacesBridge::MoveNodeTo(JNIEnv* env,
                              const std::string& node_id,
                              const std::string& parent_id,
                              const std::string& before_id) {
  return spaces_->MoveNodeTo(base::Uuid::ParseLowercase(node_id),
                             base::Uuid::ParseLowercase(parent_id),
                             base::Uuid::ParseLowercase(before_id));
}

std::string SpacesBridge::Split(JNIEnv* env,
                                const std::string& target_id,
                                const std::string& tab_id) {
  SidebarNode* target = spaces_->FindNode(base::Uuid::ParseLowercase(target_id));
  SidebarNode* tab = spaces_->FindNode(base::Uuid::ParseLowercase(tab_id));
  SpaceModel* space = target ? spaces_->list().FindSpaceOf(target) : nullptr;
  if (!space || !tab || !space->Contains(tab) || !space->CanSplit(target, tab)) {
    return std::string();
  }
  return space->Split(target, tab)->id().AsLowercaseString();
}

void SpacesBridge::Unsplit(JNIEnv* env, const std::string& split_id) {
  SidebarNode* split = spaces_->FindNode(base::Uuid::ParseLowercase(split_id));
  if (split && split->type() != SidebarNode::Type::kSplit) {
    split = split->parent();
  }
  if (!split || split->type() != SidebarNode::Type::kSplit) {
    return;
  }
  SpaceModel* space = spaces_->list().FindSpaceOf(split);
  if (space) {
    space->Unsplit(split);
  }
}

void SpacesBridge::SetSplitLayout(JNIEnv* env,
                                  const std::string& split_id,
                                  int32_t layout,
                                  const std::vector<int32_t>& share_tenths) {
  SidebarNode* split = spaces_->FindNode(base::Uuid::ParseLowercase(split_id));
  if (split && split->type() != SidebarNode::Type::kSplit) {
    split = split->parent();
  }
  if (!split || split->type() != SidebarNode::Type::kSplit || layout < 0 ||
      layout > static_cast<int32_t>(SidebarNode::SplitLayout::kGrid)) {
    return;
  }
  std::vector<double> shares;
  for (int32_t tenths : share_tenths) {
    shares.push_back(tenths / 10.0);
  }
  if (SpaceModel* space = spaces_->list().FindSpaceOf(split)) {
    space->SetSplitLayout(split, static_cast<SidebarNode::SplitLayout>(layout),
                          std::move(shares));
  }
}

void SpacesBridge::RemoveNode(JNIEnv* env, const std::string& node_id) {
  SidebarNode* node = spaces_->FindNode(base::Uuid::ParseLowercase(node_id));
  if (!node) {
    return;
  }
  SpaceList& list = spaces_->list();
  SpaceModel* space = list.favorites().Contains(node) ? &list.favorites()
                                                       : list.FindSpaceOf(node);
  if (space) {
    space->Remove(node);
  }
}

void SpacesBridge::SetCollapsed(JNIEnv* env,
                                const std::string& folder_id,
                                bool collapsed) {
  SidebarNode* node =
      spaces_->FindNode(base::Uuid::ParseLowercase(folder_id));
  if (!node || node->type() != SidebarNode::Type::kFolder) {
    return;
  }
  if (SpaceModel* space = spaces_->list().FindSpaceOf(node)) {
    space->SetCollapsed(node, collapsed);
  }
}

void SpacesBridge::RenameFolder(JNIEnv* env,
                                const std::string& folder_id,
                                const std::u16string& name) {
  SidebarNode* node =
      spaces_->FindNode(base::Uuid::ParseLowercase(folder_id));
  std::u16string trimmed(
      base::TrimWhitespace(name, base::TrimPositions::TRIM_ALL));
  if (!node || trimmed == node->title()) {
    return;
  }
  SpaceModel* space = spaces_->list().FindSpaceOf(node);
  if (!space) {
    return;
  }
  if (node->type() == SidebarNode::Type::kDivider) {
    space->SetTitle(node, std::move(trimmed));
  } else if (node->type() == SidebarNode::Type::kFolder && !trimmed.empty()) {
    space->SetFolderName(node, std::move(trimmed),
                         SidebarNode::NameSource::kUser);
  }
}

void SpacesBridge::UndoFolderName(JNIEnv* env, const std::string& folder_id) {
  SidebarNode* node =
      spaces_->FindNode(base::Uuid::ParseLowercase(folder_id));
  if (!node || node->type() != SidebarNode::Type::kFolder) {
    return;
  }
  if (SpaceModel* space = spaces_->list().FindSpaceOf(node)) {
    space->UndoFolderName(node);
  }
}

void SpacesBridge::SetNodeColor(JNIEnv* env,
                                const std::string& node_id,
                                const std::string& color) {
  SidebarNode* node = spaces_->FindNode(base::Uuid::ParseLowercase(node_id));
  if (!node || !CanHaveNodeLook(*node)) {
    return;
  }
  if (SpaceModel* space = ModelOf(spaces_->list(), node)) {
    space->SetNodeColor(node, ParseColor(color));
  }
}

void SpacesBridge::SetNodeIcon(JNIEnv* env,
                               const std::string& node_id,
                               const std::string& kind,
                               const std::string& value) {
  SidebarNode* node = spaces_->FindNode(base::Uuid::ParseLowercase(node_id));
  if (!node || !CanHaveNodeLook(*node)) {
    return;
  }
  std::optional<SpaceIcon> icon = ParseIcon(kind, value);
  SpaceModel* space = ModelOf(spaces_->list(), node);
  if (icon && space) {
    space->SetNodeIcon(node, *icon);
  }
}

void SpacesBridge::AddDivider(JNIEnv* env, const std::u16string& title) {
  if (!spaces_->loaded()) {
    return;
  }
  SpaceModel& space = spaces_->SpaceOrActive(space_id_);
  SidebarNode* pinned = space.pinned_root();
  space.AddDivider(pinned, pinned->children().size(),
                   std::u16string(base::TrimWhitespace(
                       title, base::TrimPositions::TRIM_ALL)));
}

int32_t SpacesBridge::TabFor(JNIEnv* env, const std::string& node_id) {
  return spaces_->TabFor(base::Uuid::ParseLowercase(node_id));
}

void SpacesBridge::TabOpened(JNIEnv* env,
                             int32_t tab_id,
                             const std::string& url,
                             const std::u16string& title,
                             bool restored,
                             int32_t opener_tab_id) {
  spaces_->TabOpened(tab_id, GURL(url), title, restored, space_id_,
                     opener_tab_id, this);
}

void SpacesBridge::TabOpenedForNode(JNIEnv* env,
                                    int32_t tab_id,
                                    const std::string& node_id) {
  spaces_->TabOpenedForNode(tab_id, base::Uuid::ParseLowercase(node_id));
}

void SpacesBridge::TabUpdated(JNIEnv* env,
                              int32_t tab_id,
                              const std::string& url,
                              const std::u16string& title) {
  spaces_->TabUpdated(tab_id, GURL(url), title);
}

void SpacesBridge::TabSelected(JNIEnv* env, int32_t tab_id) {
  spaces_->TabSelected(tab_id, this);
}

void SpacesBridge::TabClosed(JNIEnv* env, int32_t tab_id) {
  spaces_->TabClosed(tab_id);
}

void SpacesBridge::TabClosureUndone(JNIEnv* env,
                                    int32_t tab_id,
                                    const std::string& url,
                                    const std::u16string& title) {
  spaces_->TabClosureUndone(tab_id, GURL(url), title, space_id_);
}

void SpacesBridge::ArchiveNode(JNIEnv* env,
                               const std::string& node_id,
                               bool close_tree) {
  spaces_->ArchiveNode(base::Uuid::ParseLowercase(node_id), close_tree);
}

std::vector<int32_t> SpacesBridge::CloseTabTree(JNIEnv* env,
                                               const std::string& node_id) {
  std::vector<int> tabs =
      spaces_->CloseTabTreeOf(base::Uuid::ParseLowercase(node_id));
  return std::vector<int32_t>(tabs.begin(), tabs.end());
}

std::vector<int32_t> SpacesBridge::CloseTabTreeOfTab(JNIEnv* env,
                                                    int32_t tab_id) {
  std::vector<int> tabs = spaces_->CloseTabTreeOfTab(tab_id);
  return std::vector<int32_t>(tabs.begin(), tabs.end());
}

std::string SpacesBridge::RestoreArchived(JNIEnv* env,
                                          const std::string& entry_id) {
  SidebarNode* node =
      spaces_->RestoreArchived(base::Uuid::ParseLowercase(entry_id));
  return node ? node->id().AsLowercaseString() : std::string();
}

void SpacesBridge::RemoveArchived(JNIEnv* env, const std::string& entry_id) {
  spaces_->RemoveArchived(base::Uuid::ParseLowercase(entry_id));
}

void SpacesBridge::ClearArchive(JNIEnv* env) {
  if (spaces_->loaded()) {
    spaces_->SpaceOrActive(space_id_).ClearArchive();
  }
}

void SpacesBridge::SetArchiveAfter(JNIEnv* env, int32_t hours) {
  if (spaces_->loaded()) {
    spaces_->SetArchiveAfter(spaces_->SpaceOrActive(space_id_).id(), hours);
  }
}

void SpacesBridge::UseCurrentPageAsSavedUrl(JNIEnv* env,
                                            const std::string& node_id) {
  spaces_->UseCurrentPageAsSavedUrl(base::Uuid::ParseLowercase(node_id));
}

std::string SpacesBridge::BackToSavedUrl(JNIEnv* env,
                                         const std::string& node_id) {
  SidebarNode* node = spaces_->FindNode(base::Uuid::ParseLowercase(node_id));
  if (!node || !node->saved_url().is_valid() ||
      // Sync's and rooms' too: it would run in the page the tab shows.
      node->saved_url().SchemeIs(url::kJavaScriptScheme)) {
    return std::string();
  }
  // With no tab, the entry itself goes back; an open tab is loaded there by
  // the shell, and its entry follows.
  if (spaces_->TabFor(node->id()) == -1 && node->url() != node->saved_url()) {
    SpaceList& list = spaces_->list();
    SpaceModel* space = list.favorites().Contains(node)
                            ? &list.favorites()
                            : list.FindSpaceOf(node);
    if (space) {
      space->SetUrl(node, node->saved_url());
      if (!node->saved_title().empty()) {
        space->SetTitle(node, node->saved_title());
      }
    }
  }
  return node->saved_url().spec();
}

// The space |url|'s rule names, if it has one and the space is in this
// profile: what a link from another app opens in.
std::string SpacesBridge::LinkRuleSpace(JNIEnv* env, const std::string& url) {
  if (!spaces_->loaded()) {
    return std::string();
  }
  SpaceList& list = spaces_->list();
  std::optional<LinkRule> rule = list.link_rules().Match(GURL(url));
  // A rule whose space is gone routes nothing.
  if (!rule || !list.FindSpace(rule->space_id)) {
    return std::string();
  }
  return rule->space_id.AsLowercaseString();
}

std::string SpacesBridge::NormalizeLinkDomain(JNIEnv* env,
                                              const std::string& input) {
  return NormalizeLinkRuleDomain(input).value_or(std::string());
}

std::string SpacesBridge::LinkRuleFor(JNIEnv* env, const std::string& domain) {
  const base::Uuid* space = spaces_->list().link_rules().Find(domain);
  return space ? space->AsLowercaseString() : std::string();
}

bool SpacesBridge::SetLinkRule(JNIEnv* env,
                               const std::string& domain,
                               const std::string& space_id) {
  SpaceList& list = spaces_->list();
  SpaceModel* space = list.FindSpace(base::Uuid::ParseLowercase(space_id));
  // Rules name only spaces (never incognito, which isn't one here).
  return space && list.SetLinkRule(domain, space->id());
}

void SpacesBridge::RemoveLinkRule(JNIEnv* env, const std::string& domain) {
  spaces_->list().RemoveLinkRule(domain);
}

// [{"domain", "space"}], by domain (Settings' Sites in Spaces; the space's
// name and look come from the snapshot, and a missing one is "deleted").
std::string SpacesBridge::LinkRules(JNIEnv* env) {
  base::ListValue rules;
  for (const LinkRule& rule : spaces_->list().link_rules().rules()) {
    rules.Append(base::DictValue()
                     .Set("domain", rule.domain)
                     .Set("space", rule.space_id.AsLowercaseString()));
  }
  std::string json;
  base::JSONWriter::Write(rules, &json);
  return json;
}

void SpacesBridge::OnSpacesChanged() {
  Java_SpacesBridge_onChanged(jni_zero::AttachCurrentThread(),
                              java_object_);
}

void SpacesBridge::OnTabsArchived(const std::vector<int>& tab_ids) {
  JNIEnv* env = jni_zero::AttachCurrentThread();
  for (int tab_id : tab_ids) {
    Java_SpacesBridge_onTabArchived(env, java_object_, tab_id);
  }
}

static int64_t JNI_SpacesBridge_Init(
    JNIEnv* env,
    const base::android::JavaRef<jobject>& caller,
    Profile* profile) {
  return reinterpret_cast<int64_t>(new SpacesBridge(env, caller, profile));
}

}  // namespace compass

DEFINE_JNI(SpacesBridge)
