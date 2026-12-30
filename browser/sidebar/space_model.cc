// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/space_model.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/check_op.h"
#include "base/notreached.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/sidebar_serializer.h"
#include "compass/browser/sidebar/split_layout.h"
#include "url/gurl.h"

namespace compass {

namespace {

// KeepEmptyFolders alive.
int g_keep_empty_folders = 0;

using Type = SidebarNode::Type;

bool IsPane(const SidebarNode* node) {
  return node->type() == Type::kTab && node->parent() &&
         node->parent()->type() == Type::kSplit;
}

SidebarNode* FindIn(SidebarNode* node, const base::Uuid& id) {
  if (node->id() == id) {
    return node;
  }
  for (const auto& child : node->children()) {
    if (SidebarNode* found = FindIn(child.get(), id)) {
      return found;
    }
  }
  return nullptr;
}

// Appends the tabs under |node| to |tabs|: the node itself, or a split's
// panes.
void CollectTabs(SidebarNode* node, std::vector<SidebarNode*>& tabs) {
  if (node->type() == Type::kTab) {
    tabs.push_back(node);
  }
  for (const auto& child : node->children()) {
    CollectTabs(child.get(), tabs);
  }
}

bool ContainsLiveFolder(const SidebarNode* node) {
  if (node->is_live_folder()) {
    return true;
  }
  return std::ranges::any_of(node->children(), [](const auto& child) {
    return ContainsLiveFolder(child.get());
  });
}

bool InLiveFolder(const SidebarNode* node) {
  return node->parent() && node->parent()->is_live_folder();
}

// The entries under |node|: tabs and splits, in folders too.
void CollectEntries(SidebarNode* node, std::vector<SidebarNode*>& entries) {
  for (const auto& child : node->children()) {
    if (child->type() == Type::kFolder) {
      CollectEntries(child.get(), entries);
    } else if (child->type() != Type::kDivider) {
      entries.push_back(child.get());
    }
  }
}

}  // namespace

SpaceColor GetNodeColor(const SidebarNode& node) {
  return node.custom_color()
             ? SpaceColor::FromSkColor(static_cast<SkColor>(*node.custom_color()))
             : FolderColorToSpaceColor(node.color());
}

bool CanHaveNodeLook(const SidebarNode& node) {
  return node.type() == Type::kDivider ||
         (node.type() == Type::kFolder && !node.is_live_folder());
}

int GetSpaceColorIndex(SpaceColor color) {
  for (size_t i = 0; i < kSpaceColorPalette.size(); ++i) {
    if (kSpaceColorPalette[i].color == color) {
      return static_cast<int>(i) + 1;
    }
  }
  return 0;
}

int GetNearestSpaceColorIndex(uint32_t rgb) {
  const int red = (rgb >> 16) & 0xFF;
  const int green = (rgb >> 8) & 0xFF;
  const int blue = rgb & 0xFF;
  int best = 0;
  int best_distance = std::numeric_limits<int>::max();
  for (size_t i = 0; i < kSpaceColorPalette.size(); ++i) {
    const std::optional<SkColor> tint = kSpaceColorPalette[i].color.tint();
    if (!tint) {
      continue;
    }
    const int dr = static_cast<int>(SkColorGetR(*tint)) - red;
    const int dg = static_cast<int>(SkColorGetG(*tint)) - green;
    const int db = static_cast<int>(SkColorGetB(*tint)) - blue;
    const int distance = dr * dr + dg * dg + db * db;
    if (distance < best_distance) {
      best_distance = distance;
      best = static_cast<int>(i) + 1;
    }
  }
  return best;
}

ArchivedEntry::ArchivedEntry() = default;
ArchivedEntry::ArchivedEntry(const ArchivedEntry&) = default;
ArchivedEntry::ArchivedEntry(ArchivedEntry&&) = default;
ArchivedEntry& ArchivedEntry::operator=(const ArchivedEntry&) = default;
ArchivedEntry& ArchivedEntry::operator=(ArchivedEntry&&) = default;
ArchivedEntry::~ArchivedEntry() = default;

SpaceModel::KeepEmptyFolders::KeepEmptyFolders() {
  ++g_keep_empty_folders;
}

SpaceModel::KeepEmptyFolders::~KeepEmptyFolders() {
  --g_keep_empty_folders;
}

SpaceModel::SpaceModel(Kind kind)
    : kind_(kind),
      id_(base::Uuid::GenerateRandomV4()),
      pinned_root_(
          std::make_unique<SidebarNode>(Type::kRoot, std::u16string(), GURL())),
      today_root_(std::make_unique<SidebarNode>(Type::kRoot,
                                                std::u16string(),
                                                GURL())) {}

SpaceModel::~SpaceModel() = default;

void SpaceModel::SetName(std::u16string name) {
  if (name_ == name) {
    return;
  }
  name_ = std::move(name);
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetColor(SpaceColor color) {
  if (color_ == color) {
    return;
  }
  color_ = color;
  // Grey isn't tinted, so it has no gradient.
  if (color_.is_grey()) {
    gradient_.clear();
  }
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetGradient(std::vector<SpaceColor> gradient) {
  std::erase_if(gradient, [](SpaceColor color) { return color.is_grey(); });
  if (color_.is_grey()) {
    gradient.clear();
  }
  if (gradient.size() > kMaxSpaceGradientColors - 1) {
    gradient.resize(kMaxSpaceGradientColors - 1);
  }
  if (gradient_ == gradient) {
    return;
  }
  gradient_ = std::move(gradient);
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetIntensity(double intensity) {
  if (std::isnan(intensity)) {
    return;
  }
  intensity = std::clamp(intensity, 0.0, 1.0);
  if (intensity_ == intensity) {
    return;
  }
  intensity_ = intensity;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetGrain(double grain) {
  if (std::isnan(grain)) {
    return;
  }
  grain = std::clamp(grain, 0.0, 1.0);
  if (grain_ == grain) {
    return;
  }
  grain_ = grain;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetTranslucency(double translucency) {
  if (std::isnan(translucency)) {
    return;
  }
  translucency = std::clamp(translucency, 0.0, 1.0);
  if (translucency_ == translucency) {
    return;
  }
  translucency_ = translucency;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetAppearance(SpaceAppearance appearance) {
  if (appearance_ == appearance) {
    return;
  }
  appearance_ = appearance;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetIcon(SpaceIcon icon) {
  if (icon_ == icon) {
    return;
  }
  icon_ = std::move(icon);
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetArchiveAfter(base::TimeDelta archive_after) {
  CHECK(!archive_after.is_negative());
  if (archive_after_ == archive_after) {
    return;
  }
  archive_after_ = archive_after;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetSynced(bool synced) {
  if (synced_ == synced) {
    return;
  }
  synced_ = synced;
  for (Observer& observer : observers_) {
    observer.OnSpaceChanged(*this);
  }
}

void SpaceModel::SetPinnedCollapsed(bool collapsed) {
  if (pinned_collapsed_ == collapsed) {
    return;
  }
  pinned_collapsed_ = collapsed;
  for (Observer& observer : observers_) {
    observer.OnPinnedCollapsedChanged(*this);
  }
}

void SpaceModel::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void SpaceModel::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

SidebarNode* SpaceModel::AddFolder(SidebarNode* parent,
                                   size_t index,
                                   std::u16string title,
                                   const base::Uuid& id) {
  return AddNode(parent, index,
                 std::make_unique<SidebarNode>(Type::kFolder, std::move(title),
                                               GURL(), id));
}

SidebarNode* SpaceModel::AddTab(SidebarNode* parent,
                                size_t index,
                                const GURL& url,
                                std::u16string title,
                                const base::Uuid& id) {
  return AddNode(
      parent, index,
      std::make_unique<SidebarNode>(Type::kTab, std::move(title), url, id));
}

SidebarNode* SpaceModel::AddSplit(SidebarNode* parent,
                                  size_t index,
                                  const base::Uuid& id) {
  return AddNode(parent, index,
                 std::make_unique<SidebarNode>(Type::kSplit, std::u16string(),
                                               GURL(), id));
}

SidebarNode* SpaceModel::AddDivider(SidebarNode* parent,
                                    size_t index,
                                    std::u16string title,
                                    const base::Uuid& id) {
  return AddNode(parent, index,
                 std::make_unique<SidebarNode>(Type::kDivider,
                                               std::move(title), GURL(), id));
}

bool SpaceModel::CanAddLiveFolder(const SidebarNode* parent) const {
  return parent && kind_ == Kind::kSpace && pinned_root_->Contains(parent) &&
         CanContain(parent, Type::kFolder);
}

SidebarNode* SpaceModel::AddLiveFolder(SidebarNode* parent,
                                       size_t index,
                                       std::u16string title,
                                       LiveSource source,
                                       const base::Uuid& id) {
  CHECK(CanAddLiveFolder(parent));
  CHECK(!source.plugin_id.empty());
  auto folder =
      std::make_unique<SidebarNode>(Type::kFolder, std::move(title), GURL(), id);
  folder->live_source_ = std::move(source);
  return AddNode(parent, index, std::move(folder));
}

void SpaceModel::SetLiveSource(SidebarNode* folder, LiveSource source) {
  CHECK(folder->is_live_folder());
  CHECK(!source.plugin_id.empty());
  if (folder->live_source_ == source) {
    return;
  }
  folder->live_source_ = std::move(source);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::ConvertToPlainFolder(SidebarNode* folder) {
  CHECK(folder->is_live_folder());
  folder->live_source_.reset();
  folder->live_refreshed_ = base::Time();
  for (const auto& child : folder->children()) {
    child->live_item_key_.clear();
    child->unseen_ = false;
    for (auto& observer : observers_) {
      observer.OnNodeChanged(*child);
    }
  }
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::ReplaceLiveItems(
    SidebarNode* folder,
    const std::vector<LiveItem>& items,
    base::Time now,
    base::FunctionRef<bool(const SidebarNode&)> is_open) {
  CHECK(folder->is_live_folder());
  CHECK(Contains(folder));
  const bool first_refresh = folder->live_refreshed_.is_null();
  std::set<std::string_view> keys;
  size_t index = 0;
  for (const LiveItem& item : items) {
    if (item.key.empty() || !keys.insert(item.key).second) {
      continue;
    }
    auto match = std::ranges::find(folder->children(), item.key,
                                   [](const auto& child) -> const std::string& {
                                     return child->live_item_key();
                                   });
    if (match == folder->children().end()) {
      auto tab = std::make_unique<SidebarNode>(Type::kTab, item.title, item.url);
      tab->live_item_key_ = item.key;
      tab->unseen_ = !first_refresh;
      AddNode(folder, index++, std::move(tab));
      continue;
    }
    SidebarNode* tab = match->get();
    if (folder->GetIndexOf(tab) != index) {
      MoveNode(tab, folder, index);
    }
    ++index;
    bool changed = false;
    if (tab->saved_url_ != item.url || tab->saved_title_ != item.title) {
      tab->saved_url_ = item.url;
      tab->saved_title_ = item.title;
      changed = true;
    }
    if (!is_open(*tab) && (tab->url_ != item.url || tab->title_ != item.title)) {
      tab->url_ = item.url;
      tab->title_ = item.title;
      changed = true;
    }
    if (changed) {
      for (auto& observer : observers_) {
        observer.OnNodeChanged(*tab);
      }
    }
  }
  // What's left after |index| matched no item. Removing closes live tabs,
  // which mustn't change the folder, but go by ID to be safe.
  std::vector<base::Uuid> vanished;
  for (size_t i = index; i < folder->children().size(); ++i) {
    if (!is_open(*folder->children()[i])) {
      vanished.push_back(folder->children()[i]->id());
    }
  }
  for (const base::Uuid& id : vanished) {
    if (SidebarNode* tab = FindIn(folder, id); tab && tab != folder) {
      Remove(tab);
    }
  }
  folder->live_refreshed_ = now;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

SidebarNode* SpaceModel::AddLiveItem(SidebarNode* folder,
                                     size_t index,
                                     const LiveItem& item,
                                     const base::Uuid& id) {
  CHECK(folder->is_live_folder());
  CHECK(!item.key.empty());
  auto tab = std::make_unique<SidebarNode>(Type::kTab, item.title, item.url, id);
  tab->live_item_key_ = item.key;
  return AddNode(folder, index, std::move(tab));
}

void SpaceModel::SetLiveRefreshed(SidebarNode* folder, base::Time refreshed) {
  CHECK(folder->is_live_folder());
  if (folder->live_refreshed_ == refreshed) {
    return;
  }
  folder->live_refreshed_ = refreshed;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::SetUnseen(SidebarNode* tab, bool unseen) {
  CHECK_EQ(tab->type(), Type::kTab);
  CHECK(!unseen || tab->is_live_item());
  if (tab->unseen_ == unseen) {
    return;
  }
  tab->unseen_ = unseen;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::MarkAllSeen(SidebarNode* folder) {
  CHECK(folder->is_live_folder());
  for (const auto& child : folder->children()) {
    SetUnseen(child.get(), false);
  }
}

void SpaceModel::RemovePinnedSection() {
  CHECK_EQ(kind_, Kind::kSpace);
  has_pinned_ = false;
  std::vector<SidebarNode*> live_folders;
  auto collect = [&live_folders](auto& self, SidebarNode* node) -> void {
    if (node->is_live_folder()) {
      live_folders.push_back(node);
    }
    for (const auto& child : node->children()) {
      self(self, child.get());
    }
  };
  collect(collect, pinned_root_.get());
  for (SidebarNode* folder : live_folders) {
    ConvertToPlainFolder(folder);
  }
  for (size_t index = 0; !pinned_root_->children().empty(); ++index) {
    MoveNode(pinned_root_->children().front().get(), today_root_.get(), index);
  }
}

bool SpaceModel::CanMove(const SidebarNode* node,
                         const SidebarNode* new_parent) const {
  if (!node || !new_parent || node->type() == Type::kRoot ||
      node->Contains(new_parent)) {
    return false;
  }
  // Nothing moves into a live folder, nor around in one: a refresh decides
  // its entries and their order.
  if (new_parent->is_live_folder()) {
    return false;
  }
  if (ContainsLiveFolder(node) && !pinned_root_->Contains(new_parent)) {
    return false;
  }
  return node->parent() == new_parent ||
         CanContain(new_parent, node->type());
}

void SpaceModel::Move(SidebarNode* node, SidebarNode* new_parent,
                      size_t index) {
  CHECK(CanMove(node, new_parent));
  MoveNode(node, new_parent, index);
}

void SpaceModel::MoveNode(SidebarNode* node,
                          SidebarNode* new_parent,
                          size_t index) {
  SidebarNode* old_parent = node->parent();
  const size_t old_index = old_parent->GetIndexOf(node);
  new_parent->Add(old_parent->Remove(node), index);
  UpdateSavedUrls(node);
  UpdateLiveItems(node);
  for (auto& observer : observers_) {
    observer.OnNodeMoved(*node, *old_parent, old_index);
  }
  PlainTabTreesOutsideToday(node);
  const bool into_tab_tree = new_parent->tab_tree_;
  const base::Uuid new_parent_id = new_parent->id();
  if (old_parent != new_parent) {
    // May reshape |new_parent| (a tab tree left with only its head gives
    // way to it), so it's found again after.
    OnEntryLeft(old_parent);
  }
  if (into_tab_tree) {
    if (SidebarNode* tree = FindById(new_parent_id)) {
      NormalizeTabTree(tree, /*left=*/false);
    }
  }
}

bool SpaceModel::CanMoveToSpace(const SidebarNode* node,
                                const SpaceModel& target,
                                const SidebarNode* new_parent) const {
  if (!node || !new_parent || &target == this || !Contains(node) ||
      node->type() == Type::kRoot || !target.Contains(new_parent) ||
      new_parent->is_live_folder()) {
    return false;
  }
  if (ContainsLiveFolder(node) &&
      !(target.kind_ == Kind::kSpace &&
        target.pinned_root_->Contains(new_parent))) {
    return false;
  }
  return target.CanContain(new_parent, node->type());
}

void SpaceModel::MoveToSpace(SidebarNode* node,
                             SpaceModel& target,
                             SidebarNode* new_parent,
                             size_t index,
                             const base::Uuid& favorite_space) {
  CHECK(CanMoveToSpace(node, target, new_parent));
  for (auto& observer : observers_) {
    observer.OnNodeWillMoveToSpace(*node);
  }
  SidebarNode* parent = node->parent();
  std::unique_ptr<SidebarNode> moving = parent->Remove(node);
  // Before it's added, so observers see it where it belongs. AddNode() clears
  // it outside Favorites.
  moving->favorite_space_ = favorite_space;
  SidebarNode* moved = target.AddNode(new_parent, index, std::move(moving));
  target.PlainTabTreesOutsideToday(moved);
  OnEntryLeft(parent);
}

bool SpaceModel::CanSplit(const SidebarNode* target,
                          const SidebarNode* tab) const {
  if (!target || !tab || tab->type() != Type::kTab ||
      kind_ == Kind::kFavorites) {
    return false;
  }
  if (IsPane(target)) {
    target = target->parent();
  }
  // A live folder's entries stay single tabs.
  if (target->Contains(tab) || InLiveFolder(target)) {
    return false;
  }
  switch (target->type()) {
    case Type::kTab:
      return true;
    case Type::kSplit:
      return target->children().size() < kMaxSplitPanes;
    case Type::kRoot:
    case Type::kFolder:
    case Type::kDivider:
      return false;
  }
  NOTREACHED();
}

SidebarNode* SpaceModel::Split(SidebarNode* target, SidebarNode* tab) {
  CHECK(CanSplit(target, tab));
  if (IsPane(target)) {
    target = target->parent();
  }
  if (target->type() == Type::kSplit) {
    Move(tab, target, target->children().size());
    return target;
  }
  SidebarNode* parent = target->parent();
  SidebarNode* split = AddNode(
      parent, parent->GetIndexOf(target),
      std::make_unique<SidebarNode>(Type::kSplit, std::u16string(), GURL()));
  Move(target, split, 0);
  Move(tab, split, 1);
  return split;
}

void SpaceModel::Unsplit(SidebarNode* split) {
  CHECK_EQ(split->type(), Type::kSplit);
  // Each pane goes in front of the split, in order; when one is left,
  // NormalizeSplit() moves it out after them and removes the split.
  SidebarNode* parent = split->parent();
  size_t index = parent->GetIndexOf(split);
  while (split->children().size() > 2) {
    Move(split->children()[0].get(), parent, index++);
  }
  // The split goes with this one: don't touch it after.
  Move(split->children()[0].get(), parent, index);
}

void SpaceModel::SetSplitLayout(SidebarNode* split,
                                SidebarNode::SplitLayout layout,
                                std::vector<double> shares) {
  CHECK_EQ(split->type(), Type::kSplit);
  shares = NormalizeSplitShares(layout, std::move(shares));
  if (split->split_layout_ == layout && split->split_shares_ == shares) {
    return;
  }
  split->split_layout_ = layout;
  split->split_shares_ = std::move(shares);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*split);
  }
}

void SpaceModel::Remove(SidebarNode* node) {
  CHECK(node);
  CHECK_NE(node->type(), Type::kRoot);
  for (auto& observer : observers_) {
    observer.OnNodeWillBeRemoved(*node);
  }
  SidebarNode* parent = node->parent();
  parent->Remove(node);
  OnEntryLeft(parent);
}

void SpaceModel::SetTitle(SidebarNode* node, std::u16string title) {
  CHECK_NE(node->type(), Type::kRoot);
  if (node->title_ != title && !node->short_title_.empty()) {
    // Claude's short title was for the old one.
    SetShortTitle(node, std::u16string());
  }
  node->title_ = std::move(title);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*node);
  }
}

void SpaceModel::SetShortTitle(SidebarNode* tab, std::u16string short_title) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->short_title_ == short_title) {
    return;
  }
  tab->short_title_ = std::move(short_title);
  for (auto& observer : observers_) {
    observer.OnNodeShortTitleChanged(*tab);
  }
}

void SpaceModel::SetFolderName(SidebarNode* folder,
                               std::u16string name,
                               SidebarNode::NameSource source) {
  CHECK_EQ(folder->type(), Type::kFolder);
  if (folder->title_ == name && folder->name_source_ == source) {
    return;
  }
  if (source == SidebarNode::NameSource::kClaude) {
    // Claude's names follow one another; Undo Name goes back to the one
    // before the first.
    if (folder->name_source_ != SidebarNode::NameSource::kClaude) {
      folder->name_before_claude_ = folder->title_;
    }
  } else {
    folder->name_before_claude_.clear();
  }
  folder->title_ = std::move(name);
  folder->name_source_ = source;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::SetNameSource(SidebarNode* folder,
                               SidebarNode::NameSource source) {
  CHECK_EQ(folder->type(), Type::kFolder);
  if (folder->name_source_ == source) {
    return;
  }
  folder->name_source_ = source;
  if (source != SidebarNode::NameSource::kClaude) {
    folder->name_before_claude_.clear();
  }
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::SetNameBeforeClaude(SidebarNode* folder,
                                     std::u16string name) {
  CHECK_EQ(folder->type(), Type::kFolder);
  if (folder->name_source_ == SidebarNode::NameSource::kClaude) {
    folder->name_before_claude_ = std::move(name);
  }
}

bool SpaceModel::UndoFolderName(SidebarNode* folder) {
  if (folder->type() != Type::kFolder ||
      folder->name_source_ != SidebarNode::NameSource::kClaude ||
      folder->name_before_claude_.empty()) {
    return false;
  }
  std::u16string before = folder->name_before_claude_;
  SetFolderName(folder, std::move(before), SidebarNode::NameSource::kUser);
  return true;
}

void SpaceModel::MarkLinkFolder(SidebarNode* folder) {
  CHECK_EQ(folder->type(), Type::kFolder);
  folder->link_folder_here_ = true;
  SetNameSource(folder, SidebarNode::NameSource::kOpener);
}

SpaceModel::TidyGroup::TidyGroup() = default;
SpaceModel::TidyGroup::TidyGroup(std::u16string name,
                                 std::vector<base::Uuid> entries)
    : name(std::move(name)), entries(std::move(entries)) {}
SpaceModel::TidyGroup::TidyGroup(TidyGroup&&) = default;
SpaceModel::TidyGroup& SpaceModel::TidyGroup::operator=(TidyGroup&&) =
    default;
SpaceModel::TidyGroup::~TidyGroup() = default;

SpaceModel::TodayTidy::TodayTidy() = default;
SpaceModel::TodayTidy::TodayTidy(TodayTidy&&) = default;
SpaceModel::TodayTidy& SpaceModel::TodayTidy::operator=(TodayTidy&&) =
    default;
SpaceModel::TodayTidy::~TodayTidy() = default;

bool SpaceModel::IsLooseTodayEntry(const SidebarNode* node) const {
  return node && node->parent() == today_root_.get() &&
         (node->type() == Type::kTab || node->type() == Type::kSplit);
}

SpaceModel::TodayTidy SpaceModel::TidyToday(std::vector<TidyGroup> groups) {
  TodayTidy tidy;
  SidebarNode* today = today_root_.get();
  for (const auto& entry : today->children()) {
    tidy.before.push_back(entry->id());
  }
  std::set<base::Uuid> taken;
  for (TidyGroup& group : groups) {
    std::vector<SidebarNode*> entries;
    for (const base::Uuid& id : group.entries) {
      SidebarNode* node = FindById(id);
      if (IsLooseTodayEntry(node) && !taken.contains(id)) {
        taken.insert(id);
        entries.push_back(node);
      }
    }
    if (entries.size() < 2 || group.name.empty()) {
      continue;
    }
    std::ranges::sort(entries, [today](const SidebarNode* a,
                                       const SidebarNode* b) {
      return today->GetIndexOf(a) < today->GetIndexOf(b);
    });
    SidebarNode* folder = AddFolder(today, today->GetIndexOf(entries[0]),
                                    kTidyFolderPlaceholder);
    SetFolderName(folder, std::move(group.name),
                  SidebarNode::NameSource::kClaude);
    for (size_t i = 0; i < entries.size(); ++i) {
      Move(entries[i], folder, i);
    }
    tidy.folders.push_back(folder->id());
  }
  return tidy;
}

bool SpaceModel::UndoTidy(const TodayTidy& tidy) {
  SidebarNode* today = today_root_.get();
  std::vector<SidebarNode*> folders;
  for (const base::Uuid& id : tidy.folders) {
    SidebarNode* folder = FindById(id);
    if (folder && folder->type() == Type::kFolder &&
        folder->parent() == today) {
      folders.push_back(folder);
    }
  }
  if (folders.empty()) {
    return false;
  }
  {
    // The folders go once they're emptied, by hand below.
    KeepEmptyFolders keep;
    for (SidebarNode* folder : folders) {
      while (!folder->children().empty()) {
        Move(folder->children().front().get(), today,
             today->GetIndexOf(folder));
      }
      Remove(folder);
    }
  }
  // Today's order: what came since on top, where new entries go, then the
  // entries from before in their order.
  const std::set<base::Uuid> before(tidy.before.begin(), tidy.before.end());
  std::vector<SidebarNode*> order;
  for (const auto& entry : today->children()) {
    if (!before.contains(entry->id())) {
      order.push_back(entry.get());
    }
  }
  for (const base::Uuid& id : tidy.before) {
    SidebarNode* node = FindById(id);
    if (node && node->parent() == today) {
      order.push_back(node);
    }
  }
  for (size_t i = 0; i < order.size(); ++i) {
    if (today->GetIndexOf(order[i]) != i) {
      Move(order[i], today, i);
    }
  }
  return true;
}

void SpaceModel::SetCustomTitle(SidebarNode* tab, std::u16string title) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->custom_title_ == title) {
    return;
  }
  tab->custom_title_ = std::move(title);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::SetUrl(SidebarNode* tab, const GURL& url) {
  CHECK_EQ(tab->type(), Type::kTab);
  tab->url_ = url;
  // A pinned tab added before it had a page takes its first one.
  if (tab->saved_url_.is_empty() && pinned_root_->Contains(tab)) {
    tab->saved_url_ = url;
    tab->saved_title_ = tab->title_;
  }
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::SetSavedUrl(SidebarNode* tab,
                             const GURL& url,
                             std::u16string title) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->saved_url_ == url && tab->saved_title_ == title) {
    return;
  }
  tab->saved_url_ = url;
  tab->saved_title_ = std::move(title);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::UpdateSavedUrls(SidebarNode* node) {
  if (node->type() == Type::kTab) {
    if (kind_ != Kind::kFavorites) {
      node->favorite_space_ = base::Uuid();
    }
    if (!pinned_root_->Contains(node)) {
      node->saved_url_ = GURL();
      node->saved_title_.clear();
    } else if (node->saved_url_.is_empty()) {
      node->saved_url_ = node->url_;
      node->saved_title_ = node->title_;
    }
  }
  for (const auto& child : node->children()) {
    UpdateSavedUrls(child.get());
  }
}

void SpaceModel::UpdateLiveItems(SidebarNode* node) {
  if (node->type() == Type::kTab && !InLiveFolder(node)) {
    node->live_item_key_.clear();
    node->unseen_ = false;
  }
  for (const auto& child : node->children()) {
    UpdateLiveItems(child.get());
  }
}

SidebarNode* SpaceModel::AddTabTree(SidebarNode* entry, std::u16string title) {
  CHECK(entry->type() == Type::kTab || entry->type() == Type::kSplit);
  CHECK(today_root_->Contains(entry));
  SidebarNode* parent = entry->parent();
  CHECK_NE(parent->type(), Type::kSplit);
  auto tree = std::make_unique<SidebarNode>(Type::kFolder, std::move(title),
                                            GURL());
  tree->tab_tree_ = true;
  // Named after its page, as a link folder: a client that shows it as a
  // folder may let Claude rename it.
  tree->name_source_ = SidebarNode::NameSource::kOpener;
  SidebarNode* added =
      AddNode(parent, parent->GetIndexOf(entry), std::move(tree));
  Move(entry, added, 0);
  return added;
}

void SpaceModel::SetTabTree(SidebarNode* folder, bool tab_tree) {
  CHECK_EQ(folder->type(), Type::kFolder);
  if (folder->tab_tree_ == tab_tree) {
    return;
  }
  folder->tab_tree_ = tab_tree;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

// static
SidebarNode* SpaceModel::GetTabTreeHeadedBy(const SidebarNode* entry) {
  SidebarNode* parent = entry ? entry->parent() : nullptr;
  if (!parent || parent->type() != Type::kFolder || !parent->tab_tree_ ||
      parent->children()[0].get() != entry) {
    return nullptr;
  }
  return parent;
}

bool SpaceModel::FlattenTabTree(SidebarNode* tree) {
  if (!tree || tree->type() != Type::kFolder || !tree->tab_tree_ ||
      !tree->parent()) {
    return false;
  }
  // Depth first: a nested tree's entries in its place, its head first.
  std::vector<SidebarNode*> entries;
  const auto collect = [&entries](const auto& self, SidebarNode* folder) -> void {
    for (const auto& child : folder->children()) {
      if (child->type() == Type::kFolder && child->tab_tree_) {
        self(self, child.get());
      } else {
        entries.push_back(child.get());
      }
    }
  };
  collect(collect, tree);
  SidebarNode* parent = tree->parent();
  {
    // The trees aren't reshaped, nor removed, as their entries leave.
    KeepEmptyFolders keep;
    for (SidebarNode* entry : entries) {
      Move(entry, parent, parent->GetIndexOf(tree));
    }
  }
  Remove(tree);
  return true;
}

void SpaceModel::SetCollapsed(SidebarNode* folder, bool collapsed) {
  CHECK_EQ(folder->type(), Type::kFolder);
  if (folder->collapsed_ == collapsed) {
    return;
  }
  folder->collapsed_ = collapsed;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*folder);
  }
}

void SpaceModel::SetFolderColor(SidebarNode* folder, int color) {
  CHECK_EQ(folder->type(), Type::kFolder);
  SetNodeColor(folder, IsFolderColor(color) ? FolderColorToSpaceColor(color)
                                            : SpaceColor());
}

void SpaceModel::SetNodeColor(SidebarNode* node, SpaceColor color) {
  CHECK(node->type() == Type::kFolder || node->type() == Type::kDivider);
  int palette = kFolderColorNone;
  std::optional<uint32_t> custom;
  if (!color.is_grey()) {
    palette = GetSpaceColorIndex(color);
    if (!palette) {
      custom = *color.tint() & 0xFFFFFF;
      palette = GetNearestSpaceColorIndex(*custom);
    }
  }
  if (node->color_ == palette && node->custom_color_ == custom) {
    return;
  }
  node->color_ = palette;
  node->custom_color_ = custom;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*node);
  }
}

void SpaceModel::SetNodeIcon(SidebarNode* node, SpaceIcon icon) {
  CHECK(node->type() == Type::kFolder || node->type() == Type::kDivider);
  if (node->icon_ == icon) {
    return;
  }
  node->icon_ = std::move(icon);
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*node);
  }
}

void SpaceModel::SetMuted(SidebarNode* tab, bool muted) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->muted_ == muted) {
    return;
  }
  tab->muted_ = muted;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::SetKeepActive(SidebarNode* tab, bool keep_active) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->keep_active_ == keep_active) {
    return;
  }
  tab->keep_active_ = keep_active;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*tab);
  }
}

void SpaceModel::SetFavoriteSpace(SidebarNode* favorite,
                                  const base::Uuid& space_id) {
  CHECK_EQ(kind_, Kind::kFavorites);
  CHECK_EQ(favorite->type(), Type::kTab);
  if (favorite->favorite_space_ == space_id) {
    return;
  }
  favorite->favorite_space_ = space_id;
  for (auto& observer : observers_) {
    observer.OnNodeChanged(*favorite);
  }
}

void SpaceModel::SetLastActive(SidebarNode* tab, base::Time time) {
  CHECK_EQ(tab->type(), Type::kTab);
  if (tab->last_active_ == time) {
    return;
  }
  tab->last_active_ = time;
  for (auto& observer : observers_) {
    observer.OnNodeLastActiveChanged(*tab);
  }
}

void SpaceModel::Archive(SidebarNode* entry, base::Time now) {
  CHECK(entry);
  CHECK(today_root_->Contains(entry));
  // Folders aren't archived; their entries are, one by one.
  CHECK(entry->type() == Type::kTab || entry->type() == Type::kSplit);
  CHECK_NE(entry->parent()->type(), Type::kSplit);
  std::vector<SidebarNode*> tabs;
  CollectTabs(entry, tabs);
  ArchivedEntry archived;
  archived.archived_at = now;
  for (const SidebarNode* tab : tabs) {
    if (IsRestorableURL(tab->url())) {
      archived.tabs.push_back({tab->title(), tab->url(), tab->id()});
    }
  }
  // The entry keeps its identity: a split's, or the tab's when only one tab
  // is left.
  archived.id = archived.tabs.size() == 1 ? archived.tabs[0].id : entry->id();
  Remove(entry);
  if (archived.tabs.empty()) {
    return;
  }
  std::erase_if(archive_, [&archived](const ArchivedEntry& existing) {
    return existing.id == archived.id;
  });
  archive_.insert(archive_.begin(), std::move(archived));
  if (archive_.size() > kMaxArchivedEntries) {
    archive_.resize(kMaxArchivedEntries);
  }
  NotifyArchiveChanged();
}

size_t SpaceModel::ArchiveIdleEntries(
    base::Time now,
    base::FunctionRef<bool(const SidebarNode&)> keep) {
  if (archive_after_.is_zero()) {
    return 0;
  }
  std::vector<base::Uuid> idle;
  std::vector<SidebarNode*> entries;
  CollectEntries(today_root_.get(), entries);
  for (SidebarNode* entry : entries) {
    std::vector<SidebarNode*> tabs;
    CollectTabs(entry, tabs);
    base::Time last_active;
    for (SidebarNode* tab : tabs) {
      if (tab->last_active().is_null()) {
        SetLastActive(tab, now);
      }
      last_active = std::max(last_active, tab->last_active());
    }
    if (!tabs.empty() && now - last_active >= archive_after_ &&
        !keep(*entry)) {
      idle.push_back(entry->id());
    }
  }
  // Archiving closes live tabs, which can change Today, so go by ID.
  size_t archived = 0;
  for (const base::Uuid& id : idle) {
    SidebarNode* entry = FindIn(today_root_.get(), id);
    if (entry && (entry->type() == Type::kTab ||
                  entry->type() == Type::kSplit) &&
        entry->parent()->type() != Type::kSplit) {
      Archive(entry, now);
      ++archived;
    }
  }
  return archived;
}

SidebarNode* SpaceModel::Unarchive(const base::Uuid& id, size_t index) {
  auto it = std::ranges::find(archive_, id, &ArchivedEntry::id);
  if (it == archive_.end()) {
    return nullptr;
  }
  const ArchivedEntry archived = std::move(*it);
  archive_.erase(it);
  index = std::min(index, today_root_->children().size());
  std::vector<SidebarNode*> panes;
  for (const ArchivedEntry::Tab& tab : archived.tabs) {
    if (panes.size() == kMaxSplitPanes) {
      break;
    }
    panes.push_back(
        AddTab(today_root_.get(), index + panes.size(), tab.url, tab.title));
  }
  for (size_t i = 1; i < panes.size(); ++i) {
    Split(panes[0], panes[i]);
  }
  NotifyArchiveChanged();
  if (panes.empty()) {
    return nullptr;
  }
  return panes.size() == 1 ? panes[0] : panes[0]->parent();
}

const ArchivedEntry* SpaceModel::FindArchived(const base::Uuid& id) const {
  auto it = std::ranges::find(archive_, id, &ArchivedEntry::id);
  return it == archive_.end() ? nullptr : &*it;
}

void SpaceModel::PutArchived(ArchivedEntry entry) {
  std::erase_if(archive_, [&entry](const ArchivedEntry& existing) {
    return existing.id == entry.id;
  });
  if (!entry.tabs.empty()) {
    auto it = std::ranges::find_if(archive_, [&entry](const ArchivedEntry& e) {
      return e.archived_at < entry.archived_at;
    });
    archive_.insert(it, std::move(entry));
    if (archive_.size() > kMaxArchivedEntries) {
      archive_.resize(kMaxArchivedEntries);
    }
  }
  NotifyArchiveChanged();
}

void SpaceModel::RemoveArchived(const base::Uuid& id) {
  if (std::erase_if(archive_, [&id](const ArchivedEntry& entry) {
        return entry.id == id;
      })) {
    NotifyArchiveChanged();
  }
}

void SpaceModel::ClearArchive() {
  if (archive_.empty()) {
    return;
  }
  archive_.clear();
  NotifyArchiveChanged();
}

void SpaceModel::AddArchived(ArchivedEntry entry) {
  if (archive_.size() >= kMaxArchivedEntries || entry.tabs.empty()) {
    return;
  }
  archive_.push_back(std::move(entry));
  NotifyArchiveChanged();
}

void SpaceModel::NotifyArchiveChanged() {
  for (auto& observer : observers_) {
    observer.OnArchiveChanged(*this);
  }
}

SidebarNode* SpaceModel::FindById(const base::Uuid& id) {
  if (SidebarNode* found = FindIn(pinned_root_.get(), id)) {
    return found;
  }
  return FindIn(today_root_.get(), id);
}

bool SpaceModel::Contains(const SidebarNode* node) const {
  return pinned_root_->Contains(node) || today_root_->Contains(node);
}

bool SpaceModel::CanContain(const SidebarNode* parent, Type type) const {
  if (kind_ == Kind::kFavorites) {
    return parent == pinned_root_.get() && type == Type::kTab;
  }
  if (!has_pinned_ && pinned_root_->Contains(parent)) {
    return false;
  }
  switch (parent->type()) {
    case Type::kRoot:
      return type != Type::kRoot;
    case Type::kFolder:
      if (parent->is_live_folder()) {
        return type == Type::kTab;
      }
      // Dividers don't head a tab tree, nor go under a head.
      if (parent->tab_tree() && type == Type::kDivider) {
        return false;
      }
      return type != Type::kRoot;
    case Type::kSplit:
      return type == Type::kTab &&
             parent->children().size() < kMaxSplitPanes;
    case Type::kTab:
    case Type::kDivider:
      return false;
  }
  NOTREACHED();
}

void SpaceModel::NormalizeSplit(SidebarNode* split) {
  CHECK_EQ(split->type(), Type::kSplit);
  if (split->children().empty()) {
    Remove(split);
  } else if (split->children().size() == 1) {
    // Moving the last pane out empties the split, and Move() removes it.
    SidebarNode* parent = split->parent();
    Move(split->children()[0].get(), parent, parent->GetIndexOf(split));
  }
}

bool SpaceModel::CloseIfEmptyTodayFolder(SidebarNode* parent) {
  // Remove() goes on up the parents.
  if (g_keep_empty_folders == 0 && parent->type() == Type::kFolder &&
      parent->CountEntries() == 0 && today_root_->Contains(parent)) {
    Remove(parent);
    return true;
  }
  return false;
}

void SpaceModel::OnEntryLeft(SidebarNode* parent) {
  if (parent->type() == Type::kSplit) {
    NormalizeSplit(parent);
  } else if (!CloseIfEmptyTodayFolder(parent)) {
    NormalizeTabTree(parent, /*left=*/true);
  }
}

void SpaceModel::NormalizeTabTree(SidebarNode* folder, bool left) {
  if (g_keep_empty_folders != 0 || folder->type() != Type::kFolder ||
      !folder->tab_tree_ || folder->children().empty()) {
    return;
  }
  if (!today_root_->Contains(folder)) {
    SetTabTree(folder, false);
    return;
  }
  SidebarNode* head = folder->children()[0].get();
  if (head->type() == Type::kFolder || head->type() == Type::kDivider) {
    if (!head->tab_tree_) {
      // Nothing to head it.
      SetTabTree(folder, false);
      return;
    }
    // A tab tree heading this one (its head closed, say): its entries take
    // its place, its own head first. It's removed with its last entry,
    // and isn't reshaped as they leave.
    head->tab_tree_ = false;
    const size_t count = head->children().size();
    for (size_t i = 0; i < count; ++i) {
      MoveNode(head->children()[0].get(), folder, i);
    }
    return;
  }
  if (left && folder->children().size() == 1) {
    // Only its head is left: it takes the tree's place, which closes as it
    // empties.
    SidebarNode* parent = folder->parent();
    MoveNode(head, parent, parent->GetIndexOf(folder));
  }
}

void SpaceModel::PlainTabTreesOutsideToday(SidebarNode* node) {
  if (g_keep_empty_folders != 0 || node->type() != Type::kFolder ||
      today_root_->Contains(node)) {
    return;
  }
  SetTabTree(node, false);
  for (const auto& child : node->children()) {
    PlainTabTreesOutsideToday(child.get());
  }
}

SidebarNode* SpaceModel::AddNode(SidebarNode* parent,
                                 size_t index,
                                 std::unique_ptr<SidebarNode> node) {
  CHECK(parent);
  CHECK(CanContain(parent, node->type()));
  // Only ReplaceLiveItems() and AddLiveItem() add to a live folder.
  CHECK(!parent->is_live_folder() || node->is_live_item());
  // Live folders only in Pinned (a subtree from another space, say).
  CHECK(!ContainsLiveFolder(node.get()) ||
        (kind_ == Kind::kSpace && pinned_root_->Contains(parent)));
  SidebarNode* added = parent->Add(std::move(node), index);
  UpdateSavedUrls(added);
  UpdateLiveItems(added);
  for (auto& observer : observers_) {
    observer.OnNodeAdded(*added);
  }
  // A folder that goes in first leaves a tab tree nothing to head it.
  if (index == 0 && added->type() == Type::kFolder && !added->tab_tree_) {
    NormalizeTabTree(parent, /*left=*/false);
  }
  return added;
}

}  // namespace compass
