// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// RoomService without a rooms server: which profiles have one, what it
// refuses without sync, the mounts the personal chain brings and what the
// sidebar shows of them, mounts kept across a restart, join previews, the
// display name and the removed notices' text. Sharing and joining against a
// server are the Go server's e2e tests' (server/server/e2e_rooms_test.go)
// and RoomSync's (room_sync_unittest.cc).

#include "compass/browser/rooms/room_service.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/base64url.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "compass/browser/rooms/os_user_name.h"
#include "compass/browser/sync/compass_spaces_sync_bridge.h"
#include "compass/components/sync/protocol/compass_spaces_specifics.pb.h"
#include "compass/components/sync/rooms/room_client.h"
#include "compass/components/sync/rooms/room_crypto.h"
#include "compass/components/sync/rooms/room_invite_link.h"
#include "compass/strings/grit/compass_strings.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/l10n/l10n_util.h"

namespace compass::rooms {
namespace {

using ::testing::ElementsAre;
using ::testing::UnorderedElementsAre;

constexpr char kServer[] = "https://sync.example/v2";

// Fixed across PRE_ and the test.
constexpr char kSpaceRoot[] = "0f3c3a5e-8d4b-4e1a-9b7c-2d6e1f0a9b31";
constexpr char kFolderRoot[] = "6a1d2b3c-4e5f-4a6b-8c7d-9e0f1a2b3c4d";
constexpr char kEaselRoot[] = "b2c3d4e5-f6a7-4b8c-9d0e-1f2a3b4c5d6e";

std::string RoomIdText(const sync::rooms::RoomId& id) {
  std::string text;
  base::Base64UrlEncode(id, base::Base64UrlEncodePolicy::OMIT_PADDING, &text);
  return text;
}

// A room ID that's the same in PRE_ and the test: 16 bytes of |seed|.
std::string FixedRoomId(uint8_t seed) {
  sync::rooms::RoomId id;
  id.fill(seed);
  return RoomIdText(id);
}

sync_pb::CompassRoomMount MountOf(const std::string& room_id,
                                  const std::string& kind,
                                  const std::string& root,
                                  const std::string& role,
                                  uint32_t epoch = 1) {
  sync_pb::CompassRoomMount mount;
  mount.set_room_id(room_id);
  mount.set_server_url(kServer);
  mount.set_kind(kind);
  mount.set_root_uuid(root);
  mount.set_role(role);
  mount.set_name("Trip " + kind);
  sync::rooms::RoomKey key;
  key.fill(static_cast<uint8_t>(epoch));
  sync_pb::CompassRoomKey& entry = *mount.add_keys();
  entry.set_epoch(epoch);
  entry.set_key(std::string(key.begin(), key.end()));
  return mount;
}

std::set<uint32_t> EpochsOf(const sync_pb::CompassRoomMount& mount) {
  std::set<uint32_t> epochs;
  for (const sync_pb::CompassRoomKey& key : mount.keys()) {
    epochs.insert(key.epoch());
  }
  return epochs;
}

class CountingObserver : public RoomService::Observer {
 public:
  void OnRoomsChanged() override { ++changes; }
  int changes = 0;
};

class RoomServiceBrowserTest : public InProcessBrowserTest {
 protected:
  RoomService* service() { return RoomService::Get(browser()->GetProfile()); }

  // Waits for the mounts file: GetLocalMounts() is nullopt until then.
  std::vector<sync_pb::CompassRoomMount> LoadedMounts() {
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return service()->GetLocalMounts().has_value(); }));
    return service()->GetLocalMounts().value_or(
        std::vector<sync_pb::CompassRoomMount>());
  }

  std::string InviteLink(const std::string& name, const std::string& server) {
    sync::rooms::InviteLink link;
    link.server_url = server;
    link.room_id = sync::rooms::GenerateRoomId();
    link.invite_id = "inv1";
    link.invite_secret = sync::rooms::GenerateInviteSecret();
    link.epoch_key = sync::rooms::GenerateRoomKey();
    link.epoch = 1;
    link.name = name;
    link.kind = sync::rooms::RoomKind::kFolder;
    return sync::rooms::EncodeInviteLink(link).value_or("");
  }
};

// Regular profiles share; Incognito doesn't.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, OnlyRegularProfiles) {
  EXPECT_TRUE(service());
  Profile* incognito =
      browser()->GetProfile()->GetPrimaryOTRProfile(/*create_if_needed=*/true);
  EXPECT_FALSE(RoomService::GetIfExists(incognito));
}

// Without sync, sharing and joining say to turn it on; a bad link says so
// first.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, NeedsSync) {
  LoadedMounts();
  EXPECT_FALSE(service()->IsAvailable());

  base::test::TestFuture<const std::string&, const std::string&> shared;
  service()->Share("folder", kFolderRoot, shared.GetCallback());
  EXPECT_EQ(shared.Get<0>(), "");
  EXPECT_EQ(shared.Get<1>(),
            l10n_util::GetStringUTF8(IDS_COMPASS_ROOMS_SHARE_NEEDS_SYNC));

  base::test::TestFuture<const std::string&, const std::string&> bad;
  service()->Join("https://example.com/not-an-invite", "", bad.GetCallback());
  EXPECT_EQ(bad.Get<1>(),
            l10n_util::GetStringUTF8(IDS_COMPASS_ROOMS_INVITE_INVALID));

  base::test::TestFuture<const std::string&, const std::string&> joined;
  service()->Join(InviteLink("Trip", kServer), "", joined.GetCallback());
  EXPECT_EQ(joined.Get<0>(), "");
  EXPECT_EQ(joined.Get<1>(),
            l10n_util::GetStringUTF8(IDS_COMPASS_ROOMS_JOIN_NEEDS_SYNC));

  // Nothing was mounted by any of it.
  EXPECT_TRUE(LoadedMounts().empty());
}

// The personal chain brings mounts (the spaces bridge calls
// ApplyRemoteMounts(), then reads GetRoomRoots()): the sidebar marks their
// items shared, view-only for a viewer, and the bridge leaves them to the
// rooms.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, MountsFromTheChain) {
  LoadedMounts();
  CountingObserver observer;
  base::ScopedObservation<RoomService, RoomService::Observer> observation(
      &observer);
  observation.Observe(service());

  const std::string space_room = FixedRoomId(1);
  const std::string folder_room = FixedRoomId(2);
  const std::string easel_room = FixedRoomId(3);
  service()->ApplyRemoteMounts(
      {MountOf(space_room, "space", kSpaceRoot, sync::rooms::kRoleEditor),
       MountOf(folder_room, "folder", kFolderRoot, sync::rooms::kRoleViewer),
       MountOf(easel_room, "easel", kEaselRoot, sync::rooms::kRoleOwner),
       // Not a room ID: ignored.
       MountOf("not-a-room", "folder", kFolderRoot, sync::rooms::kRoleOwner)},
      {});
  EXPECT_GT(observer.changes, 0);

  EXPECT_EQ(LoadedMounts().size(), 3u);
  EXPECT_EQ(service()->FindRoomOf(kSpaceRoot), space_room);
  EXPECT_EQ(service()->FindRoomOf(kFolderRoot), folder_room);
  EXPECT_EQ(service()->FindRoomOf(kEaselRoot), easel_room);
  EXPECT_EQ(
      service()->FindRoomOf(base::Uuid::GenerateRandomV4().AsLowercaseString()),
      "");

  const std::map<std::string, SharedState> roots = service()->GetSharedRoots();
  ASSERT_EQ(roots.size(), 3u);
  EXPECT_TRUE(roots.at(kSpaceRoot).shared);
  EXPECT_FALSE(roots.at(kSpaceRoot).read_only);
  EXPECT_TRUE(roots.at(kFolderRoot).read_only);
  EXPECT_FALSE(roots.at(kEaselRoot).read_only);
  EXPECT_EQ(roots.at(kSpaceRoot).tooltip,
            l10n_util::GetStringUTF8(IDS_COMPASS_ROOMS_SHARED));
  EXPECT_EQ(roots.at(kFolderRoot).tooltip,
            l10n_util::GetStringFUTF8(
                IDS_COMPASS_ROOMS_VIEW_ONLY_TOOLTIP,
                l10n_util::GetStringUTF16(IDS_COMPASS_ROOMS_SHARED)));

  // A space's state is only for a shared space.
  EXPECT_TRUE(service()->GetSpaceState(kSpaceRoot).shared);
  EXPECT_FALSE(service()->GetSpaceState(kFolderRoot).shared);
  EXPECT_TRUE(service()->GetEaselState(kEaselRoot).shared);
  EXPECT_FALSE(
      service()
          ->GetEaselState(base::Uuid::GenerateRandomV4().AsLowercaseString())
          .shared);

  // What the personal chain leaves to the rooms; an easel's pinned tab is
  // this device's own.
  const sync::RoomRoots room_roots = service()->GetRoomRoots();
  EXPECT_THAT(room_roots.spaces, ElementsAre(kSpaceRoot));
  EXPECT_THAT(room_roots.easels, ElementsAre(kEaselRoot));
  EXPECT_THAT(room_roots.folders,
              UnorderedElementsAre(kFolderRoot, sync::RoomTabKey(easel_room)));

  // Left on another device: unshared here, no notice.
  service()->ApplyRemoteMounts({}, {folder_room});
  EXPECT_EQ(service()->FindRoomOf(kFolderRoot), "");
  EXPECT_FALSE(service()->GetSharedRoots().contains(kFolderRoot));
  EXPECT_TRUE(service()->GetRemovedNotices().empty());
  EXPECT_EQ(LoadedMounts().size(), 2u);
}

// A mount again: keys only grow, the rest is the latest, and a root
// already known stays when the update has none.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, MountUpdatesMerge) {
  LoadedMounts();
  const std::string room = FixedRoomId(4);
  service()->ApplyRemoteMounts(
      {MountOf(room, "folder", kFolderRoot, sync::rooms::kRoleEditor, 1)}, {});
  sync_pb::CompassRoomMount update =
      MountOf(room, "folder", "", sync::rooms::kRoleViewer, 2);
  service()->ApplyRemoteMounts({update}, {});

  std::vector<sync_pb::CompassRoomMount> mounts = LoadedMounts();
  ASSERT_EQ(mounts.size(), 1u);
  EXPECT_EQ(mounts[0].root_uuid(), kFolderRoot);
  EXPECT_EQ(mounts[0].role(), sync::rooms::kRoleViewer);
  EXPECT_THAT(EpochsOf(mounts[0]), ElementsAre(1u, 2u));
  EXPECT_TRUE(service()->GetSharedRoots().at(kFolderRoot).read_only);
}

// A joined room whose root isn't known yet isn't a shared item yet.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, NoRootNoSharedItem) {
  LoadedMounts();
  service()->ApplyRemoteMounts(
      {MountOf(FixedRoomId(5), "folder", "", sync::rooms::kRoleEditor)}, {});
  EXPECT_EQ(LoadedMounts().size(), 1u);
  EXPECT_TRUE(service()->GetSharedRoots().empty());
  EXPECT_TRUE(service()->GetRoomRoots().empty());
}

// Mounts are kept in the profile across a restart.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, PRE_MountsPersist) {
  LoadedMounts();
  service()->ApplyRemoteMounts(
      {MountOf(FixedRoomId(6), "space", kSpaceRoot, sync::rooms::kRoleViewer),
       MountOf(FixedRoomId(7), "easel", kEaselRoot, sync::rooms::kRoleOwner)},
      {});
  EXPECT_EQ(LoadedMounts().size(), 2u);
}

IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, MountsPersist) {
  std::vector<sync_pb::CompassRoomMount> mounts = LoadedMounts();
  ASSERT_EQ(mounts.size(), 2u);
  EXPECT_EQ(service()->FindRoomOf(kSpaceRoot), FixedRoomId(6));
  EXPECT_EQ(service()->FindRoomOf(kEaselRoot), FixedRoomId(7));
  EXPECT_TRUE(service()->GetSpaceState(kSpaceRoot).read_only);
  for (const sync_pb::CompassRoomMount& mount : mounts) {
    EXPECT_EQ(mount.server_url(), kServer);
    EXPECT_THAT(EpochsOf(mount), ElementsAre(1u));
  }
}

// The join page's preview: the link's name, kind and server, and whether
// it's joined already.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, PreviewsInvites) {
  LoadedMounts();
  EXPECT_FALSE(service()->PreviewJoin("https://compassbrowser.org/join#nope"));
  EXPECT_FALSE(service()->PreviewJoin(""));

  sync::rooms::InviteLink link;
  link.server_url = kServer;
  link.room_id = sync::rooms::GenerateRoomId();
  link.invite_id = "inv1";
  link.invite_secret = sync::rooms::GenerateInviteSecret();
  link.epoch_key = sync::rooms::GenerateRoomKey();
  link.epoch = 1;
  link.name = "Trip ✈️";
  link.kind = sync::rooms::RoomKind::kEasel;
  const std::string text = sync::rooms::EncodeInviteLink(link).value();

  std::optional<JoinPreview> preview = service()->PreviewJoin(text);
  ASSERT_TRUE(preview);
  EXPECT_EQ(preview->name, "Trip ✈️");
  EXPECT_EQ(preview->kind, "easel");
  EXPECT_EQ(preview->server, "sync.example");
  EXPECT_FALSE(preview->already_joined);

  // compass:// links read the same.
  const std::string deep =
      sync::rooms::kInviteDeepLinkPrefix +
      text.substr(std::string(sync::rooms::kInviteLinkPrefix).size());
  ASSERT_TRUE(service()->PreviewJoin(deep));

  service()->ApplyRemoteMounts({MountOf(RoomIdText(link.room_id), "easel",
                                        kEaselRoot, sync::rooms::kRoleEditor)},
                               {});
  EXPECT_TRUE(service()->PreviewJoin(text)->already_joined);
}

// "Your name for sharing": the computer's user name until set; trimmed and
// at most 200 characters.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, DisplayName) {
  EXPECT_EQ(service()->GetDisplayName(), GetOsUserFullName());
  service()->SetDisplayName("  Ada Lovelace \n");
  EXPECT_EQ(service()->GetDisplayName(), "Ada Lovelace");
  EXPECT_EQ(browser()->GetProfile()->GetPrefs()->GetString(kDisplayNamePref),
            "Ada Lovelace");
  service()->SetDisplayName(std::string(300, 'a'));
  EXPECT_EQ(service()->GetDisplayName(), std::string(200, 'a'));
  // Empty goes back to the computer's.
  service()->SetDisplayName("   ");
  EXPECT_EQ(service()->GetDisplayName(), GetOsUserFullName());
}

// What the sidebar says of a room the user was removed from, or that was
// deleted: by name when known, else by kind.
IN_PROC_BROWSER_TEST_F(RoomServiceBrowserTest, RemovedNoticeText) {
  EXPECT_EQ(RemovedNoticeText({"r", "Trip", "folder", /*deleted=*/true}),
            l10n_util::GetStringFUTF8(IDS_COMPASS_ROOMS_NOTICE_NAMED_DELETED,
                                      u"Trip"));
  EXPECT_EQ(RemovedNoticeText({"r", "Trip", "space", /*deleted=*/false}),
            l10n_util::GetStringFUTF8(IDS_COMPASS_ROOMS_NOTICE_NAMED_REMOVED,
                                      u"Trip"));
  const struct {
    const char* kind;
    bool deleted;
    int id;
  } kCases[] = {
      {"space", false, IDS_COMPASS_ROOMS_NOTICE_SPACE_REMOVED},
      {"space", true, IDS_COMPASS_ROOMS_NOTICE_SPACE_DELETED},
      {"easel", false, IDS_COMPASS_ROOMS_NOTICE_EASEL_REMOVED},
      {"easel", true, IDS_COMPASS_ROOMS_NOTICE_EASEL_DELETED},
      {"folder", false, IDS_COMPASS_ROOMS_NOTICE_FOLDER_REMOVED},
      {"folder", true, IDS_COMPASS_ROOMS_NOTICE_FOLDER_DELETED},
      // An unknown kind reads as a folder.
      {"board", true, IDS_COMPASS_ROOMS_NOTICE_FOLDER_DELETED},
  };
  for (const auto& c : kCases) {
    EXPECT_EQ(RemovedNoticeText({"r", "", c.kind, c.deleted}),
              l10n_util::GetStringUTF8(c.id))
        << c.kind << " " << c.deleted;
  }
  // All different, and none empty.
  std::set<std::string> texts;
  for (const auto& c : kCases) {
    texts.insert(RemovedNoticeText({"r", "", c.kind, c.deleted}));
  }
  EXPECT_EQ(texts.size(), 6u);
  EXPECT_FALSE(texts.contains(""));
}

}  // namespace
}  // namespace compass::rooms
