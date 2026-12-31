// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_ANDROID_SPACES_BRIDGE_H_
#define COMPASS_BROWSER_ANDROID_SPACES_BRIDGE_H_

#include <jni.h>

#include <string>
#include <vector>

#include "base/android/scoped_java_ref.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "compass/browser/android/spaces_android.h"

class Profile;

namespace compass {

// The native half of it.cipi1965.compass.spaces.SpacesBridge: one per Java
// object, for one profile's SpacesAndroid. Owned by the Java object
// (destroy()).
class SpacesBridge : public SpacesAndroid::Observer {
 public:
  SpacesBridge(JNIEnv* env,
               const base::android::JavaRef<jobject>& java_object,
               Profile* profile);
  SpacesBridge(const SpacesBridge&) = delete;
  SpacesBridge& operator=(const SpacesBridge&) = delete;
  ~SpacesBridge() override;

  void Destroy(JNIEnv* env);
  std::string Snapshot(JNIEnv* env);
  // The space this window shows, and showing one without making it the
  // list's active space (the start page follows its window's).
  std::string ShownSpace(JNIEnv* env);
  void ShowSpace(JNIEnv* env, const std::string& space_id);
  void SetActiveSpace(JNIEnv* env, const std::string& space_id);
  std::string AddSpace(JNIEnv* env, const std::u16string& name);
  // Its name and emoji (empty: none; a symbol icon stays unless an emoji
  // replaces it).
  void EditSpace(JNIEnv* env,
                 const std::string& space_id,
                 const std::u16string& name,
                 const std::string& emoji);
  // Its icon (docs/design/spaces.md, "Space icons"): |kind| "emoji" or
  // "symbol" with |value|, anything else for none. An invalid one is ignored.
  void SetSpaceIcon(JNIEnv* env,
                    const std::string& space_id,
                    const std::string& kind,
                    const std::string& value);
  // Whether it syncs, or stays on this device only (docs/design/sync.md,
  // "Spaces that don't sync").
  void SetSpaceSynced(JNIEnv* env, const std::string& space_id, bool synced);
  // Whether only the space this window shows has the favorite |node_id|, or
  // every space (docs/design/sidebar.md, "Favorites per space").
  void SetFavoriteOnlyHere(JNIEnv* env,
                           const std::string& node_id,
                           bool only_here);
  // The space |tab_id|'s entry is in, or the only one that shows it; empty for
  // a favorite in every space, or without an entry.
  std::string SpaceOfTab(JNIEnv* env, int32_t tab_id);
  // SpacesAndroid::LastActiveEntry() of the space this window shows: the
  // entry's ID, or empty.
  std::string LastActiveEntry(JNIEnv* env, bool open_only);
  // Its theme (docs/design/spaces.md, "Theme editor"): |colors| the color
  // then the gradient, "#rrggbb" separated by commas, empty for grey;
  // |appearance| 0 automatic, 1 light, 2 dark.
  void SetSpaceTheme(JNIEnv* env,
                     const std::string& space_id,
                     const std::string& colors,
                     double intensity,
                     double grain,
                     int32_t appearance);
  // Returns its open tabs, which the window closes.
  std::vector<int32_t> RemoveSpace(JNIEnv* env, const std::string& space_id);
  // Drag and drop in the row of spaces: SpacesAndroid::MoveSpace().
  void MoveSpace(JNIEnv* env, const std::string& space_id, int32_t index);
  // Moves |space_id| to the profile in |profile_dir|, as the desktop's
  // MoveSpaceToProfile() (docs/design/spaces.md, "Assigning a profile"): a
  // space of that profile takes its place with its ID, theme, entries and
  // archive. Returns the space's open tabs, which can't change profile, for
  // the window to close; its entries stay. Nothing for the window's last
  // space, or a profile that isn't loaded.
  std::vector<int32_t> MoveSpaceToProfile(JNIEnv* env,
                                          const std::string& space_id,
                                          const std::string& profile_dir);
  void Pin(JNIEnv* env, int32_t tab_id, bool favorite);
  // Ctrl+D (SpacesAndroid::TogglePin()).
  bool TogglePin(JNIEnv* env, int32_t tab_id);
  // |section|: "pinned", "today" or "favorites" (SpacesAndroid::MoveNode()).
  void MoveNode(JNIEnv* env,
                const std::string& node_id,
                const std::string& space_id,
                const std::string& section);
  // Drag and drop: SpacesAndroid::MoveNodeTo().
  bool MoveNodeTo(JNIEnv* env,
                  const std::string& node_id,
                  const std::string& parent_id,
                  const std::string& before_id);
  void RemoveNode(JNIEnv* env, const std::string& node_id);

  // Splits (docs/design/android.md, "Splits"): |tab_id| (a tab entry) and
  // |target_id| (a tab, a split or a pane) become a split, or |tab_id| joins
  // |target_id|'s split (SpaceModel::Split()). Returns the split's ID, or
  // empty if they can't.
  std::string Split(JNIEnv* env,
                    const std::string& target_id,
                    const std::string& tab_id);
  // Puts a split's panes in its place (|split_id|: the split or a pane).
  void Unsplit(JNIEnv* env, const std::string& split_id);
  void SetCollapsed(JNIEnv* env, const std::string& folder_id, bool collapsed);
  // Lays out a split (|split_id|: the split or a pane) as |layout|
  // (SidebarNode::SplitLayout's value) at |share_tenths|, its panes' sizes
  // in tenths of a percent (SidebarNode::split_shares()); none for equal
  // sizes. docs/design/sidebar.md, "Split layouts".
  void SetSplitLayout(JNIEnv* env,
                      const std::string& split_id,
                      int32_t layout,
                      const std::vector<int32_t>& share_tenths);
  // Renames a folder, as the user (docs/design/ai-sidebar.md: Claude never
  // names it again), or a divider, whose title can be empty; nothing if the
  // name doesn't change.
  void RenameFolder(JNIEnv* env,
                    const std::string& folder_id,
                    const std::u16string& name);
  // Undo Name: a folder Claude named gets its name from before back.
  void UndoFolderName(JNIEnv* env, const std::string& folder_id);
  // A folder's or divider's color and icon (docs/design/sidebar.md, "Icon and
  // color"): "#rrggbb", or empty for none; |kind| "emoji" or "symbol" with
  // |value|, or empty for none.
  void SetNodeColor(JNIEnv* env,
                    const std::string& node_id,
                    const std::string& color);
  void SetNodeIcon(JNIEnv* env,
                   const std::string& node_id,
                   const std::string& kind,
                   const std::string& value);
  // New Divider (docs/design/sidebar.md, "Dividers"), at the end of the
  // shown space's pinned entries; |title| can be empty.
  void AddDivider(JNIEnv* env, const std::u16string& title);
  int32_t TabFor(JNIEnv* env, const std::string& node_id);
  // |opener_tab_id|: the page a link opened in the background came from, or
  // -1 (SpacesAndroid::TabOpened(), link folders).
  void TabOpened(JNIEnv* env,
                 int32_t tab_id,
                 const std::string& url,
                 const std::u16string& title,
                 bool restored,
                 int32_t opener_tab_id);
  void TabOpenedForNode(JNIEnv* env,
                        int32_t tab_id,
                        const std::string& node_id);
  void TabUpdated(JNIEnv* env,
                  int32_t tab_id,
                  const std::string& url,
                  const std::u16string& title);
  void TabSelected(JNIEnv* env, int32_t tab_id);
  void TabClosed(JNIEnv* env, int32_t tab_id);
  void TabClosureUndone(JNIEnv* env,
                        int32_t tab_id,
                        const std::string& url,
                        const std::u16string& title);

  // The archive (docs/design/android.md, P1).
  // With |close_tree|, a tab tree's head takes the entries under it along.
  void ArchiveNode(JNIEnv* env, const std::string& node_id, bool close_tree);
  // SpacesAndroid::CloseTabTreeOf() and CloseTabTreeOfTab(): the tabs to
  // close, with undo, for a tab tree's head.
  std::vector<int32_t> CloseTabTree(JNIEnv* env, const std::string& node_id);
  std::vector<int32_t> CloseTabTreeOfTab(JNIEnv* env, int32_t tab_id);
  // Returns the restored entry's tab node ID (empty if none), which the
  // shell opens.
  std::string RestoreArchived(JNIEnv* env, const std::string& entry_id);
  void RemoveArchived(JNIEnv* env, const std::string& entry_id);
  // This window's space's archive and delay.
  void ClearArchive(JNIEnv* env);
  void SetArchiveAfter(JNIEnv* env, int32_t hours);

  // Pinned URL (docs/design/android.md, P2): the pinned tab's or favorite's
  // page becomes its pinned URL; and its pinned URL, where "Back to Pinned
  // URL" goes (an unloaded entry's page is set to it here).
  void UseCurrentPageAsSavedUrl(JNIEnv* env, const std::string& node_id);
  std::string BackToSavedUrl(JNIEnv* env, const std::string& node_id);

  // Link routing (docs/design/link-routing.md; android.md, "Links routed to
  // spaces"): this profile's rules.
  std::string LinkRuleSpace(JNIEnv* env, const std::string& url);
  std::string NormalizeLinkDomain(JNIEnv* env, const std::string& input);
  std::string LinkRuleFor(JNIEnv* env, const std::string& domain);
  bool SetLinkRule(JNIEnv* env,
                   const std::string& domain,
                   const std::string& space_id);
  void RemoveLinkRule(JNIEnv* env, const std::string& domain);
  std::string LinkRules(JNIEnv* env);

  // SpacesAndroid::Observer:
  void OnSpacesChanged() override;
  void OnTabsArchived(const std::vector<int>& tab_ids) override;

 private:
  base::android::ScopedJavaGlobalRef<jobject> java_object_;
  raw_ptr<SpacesAndroid> spaces_;
  // The space this window shows (SpacesAndroid::SpaceOrActive()): set when
  // the window switches spaces, and taken from the list's active space until
  // then, or once its space is gone.
  base::Uuid space_id_;
  base::ScopedObservation<SpacesAndroid, SpacesAndroid::Observer>
      observation_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_ANDROID_SPACES_BRIDGE_H_
