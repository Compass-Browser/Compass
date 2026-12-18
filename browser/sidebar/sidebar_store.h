// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SIDEBAR_SIDEBAR_STORE_H_
#define COMPASS_BROWSER_SIDEBAR_SIDEBAR_STORE_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/files/important_file_writer.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"

namespace compass {

// Reads the JSON file at |path|, "Compass <name>.json". Compass was called
// Strata: if |path| doesn't exist but "Strata <name>.json" next to it does,
// that one is moved to |path| first. Blocking; for a file sequence.
std::optional<base::Value> ReadJsonFile(const base::FilePath& path);

// Keeps a profile's spaces in a JSON file (see sidebar_serializer.h). Loads it
// once, on a background sequence, then saves every change, coalesced. Nothing
// is written before the load finishes, so an early save can't drop saved
// entries. See docs/design/sidebar.md, slice d and "Today persistence", and
// docs/design/spaces.md.
class SidebarStore : public SpaceList::Observer,
                     public SpaceModel::Observer,
                     public base::ImportantFileWriter::DataSerializer {
 public:
  SidebarStore(const base::FilePath& path, SpaceList* list);
  SidebarStore(const SidebarStore&) = delete;
  SidebarStore& operator=(const SidebarStore&) = delete;
  // Writes pending changes.
  ~SidebarStore() override;

  // Reads the file into the list (see DeserializeSpaceList()). |done| runs
  // once it's in.
  void Load(base::OnceClosure done = base::DoNothing());

  // Writes pending changes now.
  void Flush();

  // SpaceList::Observer:
  void OnSpaceAdded(SpaceModel& space) override;
  void OnSpaceWillBeRemoved(SpaceModel& space) override;
  void OnSpaceMoved(const SpaceModel& space) override;
  void OnActiveSpaceChanged() override;
  void OnLinkRulesChanged() override;

  // SpaceModel::Observer:
  void OnNodeAdded(const SidebarNode& node) override;
  void OnNodeMoved(const SidebarNode& node,
                   const SidebarNode& old_parent,
                   size_t old_index) override;
  void OnNodeChanged(const SidebarNode& node) override;
  void OnNodeWillBeRemoved(const SidebarNode& node) override;
  void OnNodeWillMoveToSpace(const SidebarNode& node) override;
  void OnNodeLastActiveChanged(const SidebarNode& node) override;
  void OnSpaceChanged(const SpaceModel& space) override;
  void OnPinnedCollapsedChanged(const SpaceModel& space) override;
  void OnArchiveChanged(const SpaceModel& space) override;

  // base::ImportantFileWriter::DataSerializer:
  std::optional<std::string> SerializeData() override;

 private:
  void OnLoaded(base::OnceClosure done, std::optional<base::Value> data);
  void ScheduleSave();

  const raw_ref<SpaceList> list_;
  const scoped_refptr<base::SequencedTaskRunner> file_task_runner_;
  base::ImportantFileWriter writer_;
  // Set while loaded entries go into the model, which needn't be saved back.
  bool loading_ = false;
  bool loaded_ = false;
  // The model changed before the load finished.
  bool changed_before_load_ = false;

  base::WeakPtrFactory<SidebarStore> weak_factory_{this};
};

}  // namespace compass

#endif  // COMPASS_BROWSER_SIDEBAR_SIDEBAR_STORE_H_
