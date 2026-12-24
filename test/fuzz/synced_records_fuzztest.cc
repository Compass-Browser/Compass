// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Records from the sync server and from a room's other members.

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/test/task_environment.h"
#include "base/uuid.h"
#include "compass/browser/easels/easel_store.h"
#include "compass/browser/rooms/room_model.h"
#include "compass/browser/sidebar/sidebar_node.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/sync/compass_spaces_sync_bridge.h"
#include "components/sync/model/data_type_store.h"
#include "components/sync/model/entity_change.h"
#include "components/sync/model/metadata_batch.h"
#include "components/sync/model/metadata_change_list.h"
#include "components/sync/protocol/entity_data.h"
#include "components/sync/protocol/entity_specifics.pb.h"
#include "components/sync/test/data_type_store_test_util.h"
#include "components/sync/test/mock_data_type_local_change_processor.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/fuzztest/src/fuzztest/fuzztest.h"
#include "url/gurl.h"

namespace compass {
namespace {

// Few IDs, so that records name each other: parents, cycles, a node that is
// its own parent.
constexpr int kIds = 6;

std::string Id(int i) {
  return base::StringPrintf("00000000-0000-4000-8000-%012d", i);
}

// kind, id, parent, space, section, type, url, text, number.
using Fields =
    std::tuple<int, int, int, int, int, int, std::string, std::string, double>;

sync_pb::CompassSpacesSpecifics Specifics(const Fields& fields) {
  const auto& [kind, id, parent, space, section, type, url, text, number] =
      fields;
  sync_pb::CompassSpacesSpecifics specifics;
  switch (kind) {
    case 0: {
      sync_pb::CompassSpace& entity = *specifics.mutable_space();
      entity.set_uuid(Id(id));
      entity.set_name(text);
      entity.set_icon(url);
      entity.set_color(type);
      entity.set_intensity(number);
      entity.set_translucency(number);
      break;
    }
    case 1: {
      sync_pb::CompassNode& entity = *specifics.mutable_node();
      entity.set_uuid(Id(id));
      entity.set_parent_uuid(Id(parent));
      entity.set_space_uuid(Id(space));
      entity.set_section(section);
      entity.set_type(type);
      entity.set_url(url);
      entity.set_saved_url(url);
      entity.set_title(text);
      entity.add_split_shares(static_cast<float>(number));
      entity.set_split_layout(type);
      break;
    }
    case 2: {
      sync_pb::CompassEasel& entity = *specifics.mutable_easel();
      entity.set_uuid(Id(id));
      entity.set_title(text);
      break;
    }
    case 3: {
      sync_pb::CompassEaselObject& entity = *specifics.mutable_easel_object();
      entity.set_uuid(Id(id));
      entity.set_easel_uuid(Id(parent));
      entity.set_x(number);
      entity.set_width(number);
      switch (type) {
        case 0:
          entity.mutable_text()->set_text(text);
          break;
        case 1:
          entity.mutable_shape()->set_kind(section);
          entity.mutable_shape()->add_points(number);
          break;
        case 2:
          entity.mutable_link()->set_url(url);
          break;
        default:
          entity.mutable_capture()->set_url(url);
          entity.mutable_capture()->set_image_asset(text);
          entity.mutable_capture()->set_region_width(number);
      }
      break;
    }
    default: {
      sync_pb::CompassEaselAsset& entity = *specifics.mutable_easel_asset();
      entity.set_sha256(easels::Sha256Hex(text));
      entity.set_uuid(easels::AssetUuid(entity.sha256()));
      entity.set_mime_type(url);
      entity.set_data(text);
    }
  }
  return specifics;
}

std::string KeyOf(const sync_pb::CompassSpacesSpecifics& specifics) {
  if (specifics.has_space()) {
    return specifics.space().uuid();
  }
  if (specifics.has_node()) {
    return specifics.node().uuid();
  }
  if (specifics.has_easel()) {
    return specifics.easel().uuid();
  }
  if (specifics.has_easel_object()) {
    return specifics.easel_object().uuid();
  }
  return specifics.easel_asset().uuid();
}

auto RecordDomain() {
  return fuzztest::VectorOf(
             fuzztest::TupleOf(
                 fuzztest::InRange(0, 4), fuzztest::InRange(0, kIds - 1),
                 fuzztest::InRange(0, kIds - 1), fuzztest::InRange(0, kIds - 1),
                 fuzztest::InRange(-1, 4), fuzztest::InRange(-1, 6),
                 fuzztest::OneOf(
                     fuzztest::ElementOf<std::string>(
                         {"https://example.com/", "javascript:alert(1)",
                          "chrome://settings/", "file:///etc/passwd",
                          "compass://easel/" + Id(1), "data:text/html,a", ""}),
                     fuzztest::Arbitrary<std::string>()),
                 fuzztest::Arbitrary<std::string>(),
                 fuzztest::Arbitrary<double>()))
      .WithMaxSize(12);
}

void CheckShareable(const SidebarNode& parent) {
  for (const auto& child : parent.children()) {
    EXPECT_EQ(&parent, child->parent());
    if (child->type() == SidebarNode::Type::kTab && !child->url().is_empty()) {
      EXPECT_TRUE(rooms::IsShareableUrl(child->url())) << child->url();
    }
    CheckShareable(*child);
  }
}

class SyncedRecordsFuzzTest {
 protected:
  base::test::TaskEnvironment task_environment_;
};

rooms::Records ToRecords(const std::vector<Fields>& fields,
                         std::set<std::string>& keys) {
  rooms::Records records;
  for (const Fields& entry : fields) {
    sync_pb::CompassSpacesSpecifics specifics = Specifics(entry);
    std::string key = KeyOf(specifics);
    keys.insert(key);
    records[key] = std::move(specifics);
  }
  return records;
}

// Whatever members write, a shared item only gets addresses members may
// share, stays a tree, and can lose any of its records again.
void ApplyToRoom(rooms::RoomModel& model,
                 SpaceList& list,
                 const std::vector<Fields>& first,
                 const std::vector<Fields>& second) {
  std::set<std::string> keys;
  const rooms::Records records = ToRecords(first, keys);
  model.Apply(records, keys, {});
  std::set<std::string> more;
  rooms::Records next = ToRecords(second, more);
  rooms::Records gone;
  for (const auto& [key, specifics] : records) {
    if (!next.contains(key)) {
      gone[key] = specifics;
    }
  }
  model.Apply(next, more, gone);
  (void)model.GetEasels();
  (void)model.GetLocal(next);
  for (const auto& space : list.spaces()) {
    CheckShareable(*space->pinned_root());
  }
}

class RoomFuzzTest : public SyncedRecordsFuzzTest {
 public:
  void Folder(const std::vector<Fields>& first,
              const std::vector<Fields>& second) {
    SpaceList list;
    auto model = rooms::CreateFolderRoomModel(
        &list, nullptr, Id(0),
        base::BindRepeating([] { return rooms::Placement(); }));
    ApplyToRoom(*model, list, first, second);
  }

  void Space(const std::vector<Fields>& first,
             const std::vector<Fields>& second) {
    SpaceList list;
    auto model = rooms::CreateSpaceRoomModel(&list, nullptr, Id(0));
    ApplyToRoom(*model, list, first, second);
  }
};
FUZZ_TEST_F(RoomFuzzTest, Folder).WithDomains(RecordDomain(), RecordDomain());
FUZZ_TEST_F(RoomFuzzTest, Space).WithDomains(RecordDomain(), RecordDomain());

class EaselFuzzTest : public SyncedRecordsFuzzTest {
 public:
  EaselFuzzTest() {
    CHECK(dir_.CreateUniqueTempDir());
    store_ = std::make_unique<easels::EaselStore>(dir_.GetPath());
    base::RunLoop loop;
    store_->WhenLoaded(loop.QuitClosure());
    loop.Run();
  }

  // Images are kept only under their own hash, within the size limit.
  void ApplyRemote(const std::vector<Fields>& fields,
                   const std::set<int>& deleted) {
    easels::EaselStore::Entities entities;
    for (const Fields& entry : fields) {
      sync_pb::CompassSpacesSpecifics specifics = Specifics(entry);
      if (specifics.has_easel()) {
        entities.easels.push_back(specifics.easel());
      } else if (specifics.has_easel_object()) {
        entities.objects.push_back(specifics.easel_object());
        (void)easels::NormalizeObject(specifics.easel_object());
      } else if (specifics.has_easel_asset()) {
        entities.assets.push_back(specifics.easel_asset());
      }
    }
    store_->ApplyRemote(std::move(entities), {});
    for (int i = 0; i < kIds; ++i) {
      (void)store_->ObjectsOf(Id(i));
      (void)store_->IsCaptureMadeHere(Id(i));
    }
    std::set<std::string> all;
    for (int i : deleted) {
      all.insert(Id(i));
    }
    store_->ApplyRemote({}, all);
    // The next input starts with an empty store.
    for (int i = 0; i < kIds; ++i) {
      all.insert(Id(i));
    }
    for (const Fields& entry : fields) {
      all.insert(KeyOf(Specifics(entry)));
    }
    store_->ApplyRemote({}, all);
    EXPECT_TRUE(store_->Easels().empty());
    task_environment_.RunUntilIdle();
  }

  // Any bytes: fields of the wrong kind, huge numbers, long strokes.
  void Normalize(const std::string& bytes) {
    sync_pb::CompassEaselObject object;
    if (!object.ParseFromString(bytes)) {
      return;
    }
    const auto normal = easels::NormalizeObject(std::move(object));
    if (normal.has_value()) {
      EXPECT_LE(normal->shape().points_size(),
                static_cast<int>(easels::kMaxFreehandPoints * 2));
      EXPECT_TRUE(easels::NormalizeObject(*normal).has_value());
    }
  }

 private:
  base::ScopedTempDir dir_;
  std::unique_ptr<easels::EaselStore> store_;
};
FUZZ_TEST_F(EaselFuzzTest, ApplyRemote)
    .WithDomains(RecordDomain(),
                 fuzztest::SetOf(fuzztest::InRange(0, kIds - 1)));
FUZZ_TEST_F(EaselFuzzTest, Normalize);

// Deletes and moves as the window does.
class BridgeDelegate : public sync::CompassSpacesSyncBridge::Delegate {
 public:
  explicit BridgeDelegate(SpaceList* list) : list_(list) {}

  void DeleteSpace(SpaceModel& space) override {
    if (list_->spaces().size() > 1) {
      list_->RemoveSpace(space);
    }
  }
  void MoveEntry(SidebarNode* node,
                 SpaceModel& target,
                 SidebarNode* parent,
                 size_t index) override {
    SpaceModel* source = list_->favorites().Contains(node)
                             ? &list_->favorites()
                             : list_->FindSpaceOf(node);
    source->MoveToSpace(node, target, parent, index);
  }

 private:
  const raw_ptr<SpaceList> list_;
};

// The user's own spaces, from their sync server.
class SpacesBridgeFuzzTest : public SyncedRecordsFuzzTest {
 public:
  void Merge(const std::vector<Fields>& first,
             const std::vector<Fields>& second) {
    testing::NiceMock<syncer::MockDataTypeLocalChangeProcessor> processor;
    std::unique_ptr<syncer::DataTypeStore> store =
        syncer::DataTypeStoreTestUtil::CreateInMemoryStoreForTest(
            syncer::COMPASS_SPACES);
    SpaceList list;
    BridgeDelegate delegate(&list);
    bool tracking = false;
    ON_CALL(processor, IsTrackingMetadata()).WillByDefault([&] {
      return tracking;
    });
    {
      sync::CompassSpacesSyncBridge bridge(
          processor.CreateForwardingProcessor(),
          syncer::DataTypeStoreTestUtil::FactoryForForwardingStore(store.get()),
          &list, &delegate);
      bridge.OnModelLoaded();
      task_environment_.RunUntilIdle();
      tracking = true;
      (void)bridge.MergeFullSyncData(bridge.CreateMetadataChangeList(),
                                     Changes(first, /*add=*/true));
      task_environment_.RunUntilIdle();
      (void)bridge.ApplyIncrementalSyncChanges(
          bridge.CreateMetadataChangeList(), Changes(second, /*add=*/false));
      task_environment_.RunUntilIdle();
      EXPECT_FALSE(list.spaces().empty());
    }
    store.reset();
    task_environment_.RunUntilIdle();
  }

 private:
  static syncer::EntityChangeList Changes(const std::vector<Fields>& fields,
                                          bool add) {
    std::map<std::string, sync_pb::CompassSpacesSpecifics> last;
    for (const Fields& entry : fields) {
      sync_pb::CompassSpacesSpecifics specifics = Specifics(entry);
      std::string key = KeyOf(specifics);
      last[key] = std::move(specifics);
    }
    syncer::EntityChangeList changes;
    for (auto& [key, specifics] : last) {
      syncer::EntityData data;
      *data.specifics.mutable_compass_spaces() = std::move(specifics);
      data.name = key;
      changes.push_back(
          add ? syncer::EntityChange::CreateAdd(key, std::move(data))
              : syncer::EntityChange::CreateUpdate(key, std::move(data)));
    }
    return changes;
  }
};
FUZZ_TEST_F(SpacesBridgeFuzzTest, Merge)
    .WithDomains(RecordDomain(), RecordDomain());

}  // namespace
}  // namespace compass
