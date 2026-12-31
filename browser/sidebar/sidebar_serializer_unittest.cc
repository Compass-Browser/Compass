// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/sidebar_serializer.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "base/json/json_reader.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "compass/browser/sidebar/space_list.h"
#include "compass/browser/sidebar/space_model.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace compass {
namespace {

using Type = SidebarNode::Type;

// |parent|'s subtree as text: tabs by title, "Folder{...}", "[pane|pane]".
std::string Describe(const SidebarNode* parent) {
  std::string result;
  for (const auto& child : parent->children()) {
    if (!result.empty()) {
      result += ",";
    }
    switch (child->type()) {
      case Type::kTab:
        result += base::UTF16ToUTF8(child->title());
        break;
      case Type::kFolder:
        result += base::UTF16ToUTF8(child->title()) + "{" +
                  Describe(child.get()) + "}";
        break;
      case Type::kSplit: {
        std::string panes = Describe(child.get());
        std::replace(panes.begin(), panes.end(), ',', '|');
        result += "[" + panes + "]";
        break;
      }
      case Type::kDivider:
      case Type::kRoot:
        break;
    }
  }
  return result;
}

TEST(SidebarSerializerTest, RoundTripsThePinnedTree) {
  SpaceModel model;
  SidebarNode* pinned = model.pinned_root();
  SidebarNode* work = model.AddFolder(pinned, 0, u"Work");
  model.AddTab(work, 0, GURL("https://mail.test/"), u"Mail");
  SidebarNode* inner = model.AddFolder(work, 1, u"Docs");
  model.AddTab(inner, 0, GURL("https://docs.test/"), u"Doc");
  SidebarNode* a = model.AddTab(pinned, 1, GURL("https://a.test/"), u"A");
  SidebarNode* b = model.AddTab(pinned, 2, GURL("https://b.test/"), u"B");
  model.Split(a, b);

  SpaceModel restored;
  EXPECT_EQ(DeserializeSpace(SerializeSpace(model), restored), 2u);

  EXPECT_EQ(Describe(restored.pinned_root()), "Work{Mail,Docs{Doc}},[A|B]");
  EXPECT_EQ(restored.pinned_root()->children()[0]->children()[0]->url(),
            GURL("https://mail.test/"));
  EXPECT_TRUE(restored.today_root()->children().empty());
}

TEST(SidebarSerializerTest, RoundTripsFolderCollapseState) {
  SpaceModel model;
  SidebarNode* work = model.AddFolder(model.pinned_root(), 0, u"Work");
  SidebarNode* docs = model.AddFolder(work, 0, u"Docs");
  model.AddFolder(model.pinned_root(), 1, u"Play");
  model.SetCollapsed(docs, true);
  model.SetCollapsed(work, true);

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  ASSERT_EQ(Describe(restored.pinned_root()), "Work{Docs{}},Play{}");
  const SidebarNode* restored_work = restored.pinned_root()->children()[0].get();
  EXPECT_TRUE(restored_work->collapsed());
  EXPECT_TRUE(restored_work->children()[0]->collapsed());
  EXPECT_FALSE(restored.pinned_root()->children()[1]->collapsed());
}

// Folder colors (#35): kept, none not written, an unknown index dropped.
TEST(SidebarSerializerTest, RoundTripsFolderColors) {
  SpaceModel model;
  SidebarNode* work = model.AddFolder(model.pinned_root(), 0, u"Work");
  model.AddFolder(model.pinned_root(), 1, u"Play");
  model.SetFolderColor(work, 5);

  base::DictValue saved = SerializeSpace(model);
  SpaceModel restored;
  DeserializeSpace(saved, restored);
  EXPECT_EQ(restored.pinned_root()->children()[0]->color(), 5);
  EXPECT_EQ(restored.pinned_root()->children()[1]->color(), kFolderColorNone);

  // A color this version doesn't know is none.
  base::DictValue* work_dict =
      saved.FindList("pinned")->front().GetIfDict();
  ASSERT_TRUE(work_dict);
  work_dict->Set("color", 42);
  SpaceModel unknown;
  DeserializeSpace(saved, unknown);
  EXPECT_EQ(unknown.pinned_root()->children()[0]->color(), kFolderColorNone);
}

// Colors off the palette and icons, of folders and dividers
// (docs/design/sidebar.md, "Icon and color" and "Dividers"). Older versions
// read "color", the palette's closest.
TEST(SidebarSerializerTest, RoundTripsIconsCustomColorsAndDividers) {
  SpaceModel model;
  SidebarNode* work = model.AddFolder(model.pinned_root(), 0, u"Work");
  model.SetNodeColor(work, SpaceColor::FromRGB(0xE1, 0x1D, 0x74));
  model.SetNodeIcon(work, *SpaceIcon::Emoji("\U0001F34B"));
  SidebarNode* line = model.AddDivider(model.pinned_root(), 1, u"");
  SidebarNode* titled = model.AddDivider(work, 0, u"Later");
  model.SetNodeColor(titled, SpaceColor::kGreen);
  model.SetNodeIcon(titled, *SpaceIcon::Symbol("rocket"));

  base::DictValue saved = SerializeSpace(model);
  const base::DictValue* saved_work =
      saved.FindList("pinned")->front().GetIfDict();
  ASSERT_TRUE(saved_work);
  EXPECT_EQ(saved_work->FindInt("color"), work->color());
  EXPECT_TRUE(IsFolderColor(work->color()));

  SpaceModel restored;
  DeserializeSpace(saved, restored);
  const auto& entries = restored.pinned_root()->children();
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0]->custom_color(), 0xE11D74u);
  EXPECT_EQ(entries[0]->color(), work->color());
  EXPECT_EQ(entries[0]->icon(), work->icon());
  EXPECT_EQ(entries[1]->type(), SidebarNode::Type::kDivider);
  EXPECT_EQ(entries[1]->id(), line->id());
  EXPECT_EQ(entries[1]->title(), u"");
  EXPECT_TRUE(entries[1]->icon().is_none());
  ASSERT_EQ(entries[0]->children().size(), 1u);
  const SidebarNode& inside = *entries[0]->children()[0];
  EXPECT_EQ(inside.type(), SidebarNode::Type::kDivider);
  EXPECT_EQ(inside.title(), u"Later");
  EXPECT_EQ(GetNodeColor(inside), SpaceColor::kGreen);
  EXPECT_FALSE(inside.custom_color());
  EXPECT_EQ(inside.icon(), titled->icon());
}

TEST(SidebarSerializerTest, RoundTripsCustomTitles) {
  SpaceModel model;
  SidebarNode* pinned = model.pinned_root();
  SidebarNode* mail =
      model.AddTab(pinned, 0, GURL("https://mail.test/"), u"Mail (3)");
  SidebarNode* a = model.AddTab(pinned, 1, GURL("https://a.test/"), u"A");
  SidebarNode* b = model.AddTab(pinned, 2, GURL("https://b.test/"), u"B");
  model.Split(a, b);
  model.SetCustomTitle(mail, u"Inbox");
  model.SetCustomTitle(b, u"Bee");

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  ASSERT_EQ(Describe(restored.pinned_root()), "Mail (3),[A|B]");
  const auto& entries = restored.pinned_root()->children();
  EXPECT_EQ(entries[0]->custom_title(), u"Inbox");
  EXPECT_TRUE(entries[1]->children()[0]->custom_title().empty());
  EXPECT_EQ(entries[1]->children()[1]->custom_title(), u"Bee");
}

TEST(SidebarSerializerTest, RoundTripsMutedTabs) {
  SpaceModel model;
  SidebarNode* a =
      model.AddTab(model.pinned_root(), 0, GURL("https://a.test/"), u"A");
  model.AddTab(model.pinned_root(), 1, GURL("https://b.test/"), u"B");
  SidebarNode* c =
      model.AddTab(model.today_root(), 0, GURL("https://c.test/"), u"C");
  model.SetMuted(a, true);
  model.SetMuted(c, true);

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  const auto& pinned = restored.pinned_root()->children();
  ASSERT_EQ(pinned.size(), 2u);
  EXPECT_TRUE(pinned[0]->muted());
  EXPECT_FALSE(pinned[1]->muted());
  ASSERT_EQ(restored.today_root()->children().size(), 1u);
  EXPECT_TRUE(restored.today_root()->children()[0]->muted());
}

// A folded Pinned stays folded (docs/design/sidebar.md, "Folding Pinned
// away").
TEST(SidebarSerializerTest, RoundTripsAFoldedPinned) {
  SpaceList list;
  list.AddSpace(1, u"Two");
  list.spaces()[1]->SetPinnedCollapsed(true);
  SpaceList restored;
  DeserializeSpaceList(SerializeSpaceList(list), restored);
  ASSERT_EQ(restored.spaces().size(), 2u);
  EXPECT_FALSE(restored.spaces()[0]->pinned_collapsed());
  EXPECT_TRUE(restored.spaces()[1]->pinned_collapsed());
}

// "Keep Tab Active" is saved (docs/design/sidebar.md, "Hibernating").
TEST(SidebarSerializerTest, RoundTripsTabsKeptActive) {
  SpaceModel model;
  SidebarNode* a =
      model.AddTab(model.pinned_root(), 0, GURL("https://a.test/"), u"A");
  model.AddTab(model.today_root(), 0, GURL("https://b.test/"), u"B");
  model.SetKeepActive(a, true);

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  ASSERT_EQ(restored.pinned_root()->children().size(), 1u);
  EXPECT_TRUE(restored.pinned_root()->children()[0]->keep_active());
  ASSERT_EQ(restored.today_root()->children().size(), 1u);
  EXPECT_FALSE(restored.today_root()->children()[0]->keep_active());
}

TEST(SidebarSerializerTest, RoundTripsSplitLayouts) {
  SpaceModel model;
  auto tab = [&model](const char* host) {
    return model.AddTab(model.pinned_root(),
                        model.pinned_root()->children().size(),
                        GURL(std::string("https://") + host + ".test/"), u"T");
  };
  SidebarNode* plain = model.Split(tab("a"), tab("b"));
  SidebarNode* stacked = model.Split(tab("c"), tab("d"));
  model.SetSplitLayout(stacked, SidebarNode::SplitLayout::kStacked, {70, 30});
  SidebarNode* grid = model.Split(tab("e"), tab("f"));
  model.Split(grid, tab("g"));
  model.SetSplitLayout(grid, SidebarNode::SplitLayout::kGrid, {40, 60});
  ASSERT_EQ(plain, model.pinned_root()->children()[0].get());

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  const auto& pinned = restored.pinned_root()->children();
  ASSERT_EQ(pinned.size(), 3u);
  EXPECT_EQ(pinned[0]->split_layout(), SidebarNode::SplitLayout::kSideBySide);
  EXPECT_TRUE(pinned[0]->split_shares().empty());
  EXPECT_EQ(pinned[1]->split_layout(), SidebarNode::SplitLayout::kStacked);
  EXPECT_EQ(pinned[1]->split_shares(), std::vector<double>({70, 30}));
  EXPECT_EQ(pinned[2]->split_layout(), SidebarNode::SplitLayout::kGrid);
  EXPECT_EQ(pinned[2]->split_shares(), std::vector<double>({40, 60}));
}

TEST(SidebarSerializerTest, RoundTripsTodayFolders) {
  SpaceModel model;
  SidebarNode* trip = model.AddFolder(model.today_root(), 0, u"Trip");
  model.AddTab(trip, 0, GURL("https://map.test/"), u"Map");
  // A new tab page isn't saved, but its folder is.
  SidebarNode* empty = model.AddFolder(model.today_root(), 1, u"Later");
  model.AddTab(empty, 0, GURL("chrome://newtab/"), u"New Tab");
  model.SetCollapsed(trip, true);

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  EXPECT_EQ(Describe(restored.today_root()), "Trip{Map},Later{}");
  EXPECT_TRUE(restored.today_root()->children()[0]->collapsed());
}

TEST(SidebarSerializerTest, RoundTripsTabTrees) {
  SpaceModel model;
  SidebarNode* today = model.today_root();
  SidebarNode* news = model.AddTab(today, 0, GURL("https://news.test/"),
                                   u"News");
  SidebarNode* tree = model.AddTabTree(news, u"News");
  SidebarNode* story = model.AddTab(tree, 1, GURL("https://story.test/"),
                                    u"Story");
  model.AddTab(model.AddTabTree(story, u"Story"), 1,
               GURL("https://more.test/"), u"More");
  model.SetCollapsed(tree, true);
  // One whose head isn't saved (a new tab page): the next entry heads it.
  SidebarNode* blank = model.AddTab(today, 1, GURL("chrome://newtab/"),
                                    u"New Tab");
  model.AddTab(model.AddTabTree(blank, u"Blank"), 1,
               GURL("https://other.test/"), u"Other");

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  EXPECT_EQ(Describe(restored.today_root()),
            "News{News,Story{Story,More}},Blank{Other}");
  const SidebarNode* restored_tree = restored.today_root()->children()[0].get();
  EXPECT_TRUE(restored_tree->tab_tree());
  EXPECT_TRUE(restored_tree->collapsed());
  EXPECT_TRUE(restored_tree->children()[1]->tab_tree());
  EXPECT_TRUE(restored.today_root()->children()[1]->tab_tree());
}

// Where a folder's name came from (docs/design/ai-sidebar.md), and the name
// Undo Name goes back to. Whether this device made it isn't saved.
TEST(SidebarSerializerTest, RoundTripsNameSources) {
  SpaceModel model;
  SidebarNode* today = model.today_root();
  SidebarNode* opener = model.AddFolder(today, 0, u"Rust Book");
  model.MarkLinkFolder(opener);
  SidebarNode* claude = model.AddFolder(today, 1, u"Docs");
  model.MarkLinkFolder(claude);
  model.SetFolderName(claude, u"Rust Async", SidebarNode::NameSource::kClaude);
  SidebarNode* user = model.AddFolder(today, 2, u"Mine");
  for (SidebarNode* folder : {opener, claude, user}) {
    model.AddTab(folder, 0, GURL("https://a.test/"), u"A");
  }

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  const auto& folders = restored.today_root()->children();
  ASSERT_EQ(folders.size(), 3u);
  EXPECT_EQ(folders[0]->name_source(), SidebarNode::NameSource::kOpener);
  EXPECT_FALSE(folders[0]->link_folder_here());
  EXPECT_EQ(folders[1]->title(), u"Rust Async");
  EXPECT_EQ(folders[1]->name_source(), SidebarNode::NameSource::kClaude);
  EXPECT_EQ(folders[1]->name_before_claude(), u"Docs");
  EXPECT_EQ(folders[2]->name_source(), SidebarNode::NameSource::kUser);

  // A file from before has none: the user's.
  base::DictValue file = SerializeSpace(model);
  base::DictValue* folder =
      file.FindList("today")->front().GetIfDict();
  ASSERT_TRUE(folder);
  folder->Remove("name_source");
  SpaceModel older;
  DeserializeSpace(file, older);
  EXPECT_EQ(older.today_root()->children()[0]->name_source(),
            SidebarNode::NameSource::kUser);
}

TEST(SidebarSerializerTest, SavesTodayWithoutNewTabPages) {
  SpaceModel model;
  SidebarNode* today = model.today_root();
  model.AddTab(today, 0, GURL("https://t.test/"), u"T");
  model.AddTab(today, 1, GURL("chrome://newtab/"), u"New Tab");
  SidebarNode* a = model.AddTab(today, 2, GURL("https://a.test/"), u"A");
  SidebarNode* b = model.AddTab(today, 3, GURL("https://b.test/"), u"B");
  model.Split(a, b);
  SidebarNode* c = model.AddTab(today, 3, GURL("https://c.test/"), u"C");
  SidebarNode* blank = model.AddTab(today, 4, GURL("about:blank"), u"Blank");
  model.Split(c, blank);

  SpaceModel restored;
  EXPECT_EQ(DeserializeSpace(SerializeSpace(model), restored), 3u);

  // A split left with one pane is just that pane.
  EXPECT_EQ(Describe(restored.today_root()), "T,[A|B],C");
  EXPECT_TRUE(restored.pinned_root()->children().empty());
}

TEST(SidebarSerializerTest, InsertsAheadOfExistingEntries) {
  SpaceModel source;
  source.AddTab(source.pinned_root(), 0, GURL("https://a.test/"), u"A");
  source.AddTab(source.today_root(), 0, GURL("https://b.test/"), u"B");
  SpaceModel model;
  model.AddTab(model.pinned_root(), 0, GURL("https://x.test/"), u"X");
  model.AddTab(model.today_root(), 0, GURL("https://y.test/"), u"Y");

  DeserializeSpace(SerializeSpace(source), model);

  EXPECT_EQ(Describe(model.pinned_root()), "A,X");
  EXPECT_EQ(Describe(model.today_root()), "B,Y");
}

TEST(SidebarSerializerTest, KeepsNodeIds) {
  SpaceModel model;
  SidebarNode* pinned = model.pinned_root();
  SidebarNode* folder = model.AddFolder(pinned, 0, u"F");
  SidebarNode* tab = model.AddTab(folder, 0, GURL("https://t.test/"), u"T");
  SidebarNode* a = model.AddTab(pinned, 1, GURL("https://a.test/"), u"A");
  SidebarNode* b = model.AddTab(pinned, 2, GURL("https://b.test/"), u"B");
  SidebarNode* split = model.Split(a, b);

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  for (const SidebarNode* node : {folder, tab, a, b, split}) {
    const SidebarNode* found = restored.FindById(node->id());
    ASSERT_TRUE(found) << base::UTF16ToUTF8(node->title());
    EXPECT_EQ(found->type(), node->type());
    EXPECT_EQ(found->title(), node->title());
  }
}

TEST(SidebarSerializerTest, GivesFreshIdsWhenMissingOrTaken) {
  const base::Uuid id = base::Uuid::GenerateRandomV4();
  const std::string json = R"({"version": 1, "pinned": [
      {"id": ")" + id.AsLowercaseString() + R"(", "type": "tab", "title": "A",
       "url": "https://a.test/"},
      {"id": ")" + id.AsLowercaseString() + R"(", "type": "tab", "title": "B",
       "url": "https://b.test/"},
      {"id": "not a uuid", "type": "tab", "title": "C",
       "url": "https://c.test/"},
      {"type": "folder", "title": "D"}]})";
  std::optional<base::Value> data =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  ASSERT_TRUE(data && data->is_dict());
  SpaceModel model;

  EXPECT_EQ(DeserializeSpace(data->GetDict(), model), 4u);

  const auto& entries = model.pinned_root()->children();
  EXPECT_EQ(entries[0]->id(), id);
  EXPECT_NE(entries[1]->id(), id);
  for (const auto& entry : entries) {
    EXPECT_TRUE(entry->id().is_valid());
  }
}

TEST(SidebarSerializerTest, SkipsWhatTheModelCantHold) {
  std::optional<base::Value> data =
      base::JSONReader::Read(R"({
    "version": 1,
    "pinned": [
      {"type": "tab", "title": "Kept", "url": "https://k.test/"},
      {"type": "space-station"},
      "not a node",
      {"type": "split", "children": [
        {"type": "folder", "title": "No folders in splits"},
        {"type": "tab", "title": "Only"}
      ]}
    ],
    "today": [
      {"type": "tab", "title": "T", "url": "https://t.test/"}
    ]
  })",
                             base::JSON_PARSE_RFC);
  ASSERT_TRUE(data && data->is_dict());
  SpaceModel model;

  EXPECT_EQ(DeserializeSpace(data->GetDict(), model), 3u);

  // A split left with one pane is just that pane.
  EXPECT_EQ(Describe(model.pinned_root()), "Kept,Only");
  EXPECT_EQ(Describe(model.today_root()), "T");
}

TEST(SidebarSerializerTest, IgnoresOtherVersions) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 3, "pinned": [{"type": "tab", "title": "A"}]})",
      base::JSON_PARSE_RFC);
  SpaceList list;

  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 0u);
  EXPECT_EQ(list.spaces().size(), 1u);
  EXPECT_TRUE(list.active_space().pinned_root()->children().empty());
}

// Names of |list|'s spaces, with the active one in brackets.
std::string Names(const SpaceList& list) {
  std::string names;
  for (const auto& space : list.spaces()) {
    std::string name = base::UTF16ToUTF8(space->name());
    if (space.get() == &list.active_space()) {
      name = "[" + name + "]";
    }
    names += (names.empty() ? "" : ",") + name;
  }
  return names;
}

TEST(SidebarSerializerTest, RoundTripsTheSpaceList) {
  SpaceList list;
  list.active_space().SetName(u"Home");
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  work->AddTab(work->pinned_root(), 0, GURL("https://w.test/"), u"W");
  play->AddTab(play->today_root(), 0, GURL("https://p.test/"), u"P");
  work->SetColor(SpaceColor::kGreen);
  play->SetColor(SpaceColor::kPink);
  list.SetActiveSpace(*work);

  SpaceList restored;
  EXPECT_EQ(DeserializeSpaceList(SerializeSpaceList(list), restored), 3u);

  EXPECT_EQ(Names(restored), "Home,[Work],Play");
  // The active space took over the saved one's identity.
  EXPECT_EQ(restored.active_space().id(), work->id());
  EXPECT_EQ(Describe(restored.active_space().pinned_root()), "W");
  EXPECT_EQ(Describe(restored.FindSpace(play->id())->today_root()), "P");
  EXPECT_EQ(restored.active_space().color(), SpaceColor::kGreen);
  EXPECT_EQ(restored.FindSpace(play->id())->color(), SpaceColor::kPink);
  EXPECT_EQ(restored.spaces()[0]->color(), SpaceColor::kGrey);
}

TEST(SidebarSerializerTest, RoundTripsFavorites) {
  SpaceList list;
  SpaceModel& favorites = list.favorites();
  favorites.AddTab(favorites.pinned_root(), 0, GURL("https://a.test/"), u"A");
  favorites.AddTab(favorites.pinned_root(), 1, GURL("https://b.test/"), u"B");

  SpaceList restored;
  // Loaded ahead of one added before the load.
  restored.favorites().AddTab(restored.favorites().pinned_root(), 0,
                              GURL("https://early.test/"), u"Early");
  DeserializeSpaceList(SerializeSpaceList(list), restored);

  EXPECT_EQ(Describe(restored.favorites().pinned_root()), "A,B,Early");
  EXPECT_EQ(restored.favorites().pinned_root()->children()[1]->url(),
            GURL("https://b.test/"));
  EXPECT_EQ(Describe(restored.active_space().pinned_root()), "");
}

TEST(SidebarSerializerTest, FavoritesKeepTheirSpace) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel& favorites = list.favorites();
  favorites.AddTab(favorites.pinned_root(), 0, GURL("https://a.test/"), u"A");
  SidebarNode* b = favorites.AddTab(favorites.pinned_root(), 1,
                                    GURL("https://b.test/"), u"B");
  favorites.SetFavoriteSpace(b, work->id());
  list.set_has_synced_favorite_spaces(true);

  SpaceList restored;
  DeserializeSpaceList(SerializeSpaceList(list), restored);

  const auto& entries = restored.favorites().pinned_root()->children();
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_FALSE(entries[0]->favorite_space().is_valid());
  EXPECT_EQ(entries[1]->favorite_space(), work->id());
  EXPECT_TRUE(restored.FindSpace(work->id()));
  EXPECT_TRUE(restored.has_synced_favorite_spaces());
}

TEST(SidebarSerializerTest, FavoritesSkipAllButTabs) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "Home"}], "favorites": [
            {"type": "folder", "title": "F", "children": []},
            {"type": "tab", "title": "A", "url": "https://a.test/"},
            {"type": "split", "children": [
              {"type": "tab", "title": "B", "url": "https://b.test/"}]},
            "junk"]})",
      base::JSON_PARSE_RFC);
  ASSERT_TRUE(data);
  SpaceList list;
  DeserializeSpaceList(data->GetDict(), list);
  EXPECT_EQ(Describe(list.favorites().pinned_root()), "A");
  // From a version that knows nothing of favorites' spaces.
  EXPECT_FALSE(list.has_synced_favorite_spaces());
}

TEST(SidebarSerializerTest, OlderFilesHaveNoFavorites) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "Home", "pinned": [
            {"type": "tab", "title": "P", "url": "https://p.test/"}]}]})",
      base::JSON_PARSE_RFC);
  ASSERT_TRUE(data);
  SpaceList list;
  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 1u);
  EXPECT_TRUE(list.favorites().pinned_root()->children().empty());
  EXPECT_EQ(Describe(list.active_space().pinned_root()), "P");
}

TEST(SidebarSerializerTest, TheActiveSpaceKeepsWhatItHadBeforeTheLoad) {
  SpaceList saved;
  saved.active_space().SetName(u"Home");
  saved.active_space().AddTab(saved.active_space().today_root(), 0,
                              GURL("https://saved.test/"), u"Saved");
  SpaceList list;
  // A window opened before the load.
  list.active_space().AddTab(list.active_space().today_root(), 0,
                             GURL("https://early.test/"), u"Early");

  DeserializeSpaceList(SerializeSpaceList(saved), list);

  EXPECT_EQ(Names(list), "[Home]");
  EXPECT_EQ(Describe(list.active_space().today_root()), "Saved,Early");
}

TEST(SidebarSerializerTest, ReadsVersion1AsOneSpace) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 1,
          "pinned": [{"type": "tab", "title": "A", "url": "https://a.test/"}],
          "today": [{"type": "tab", "title": "T", "url": "https://t.test/"}]})",
      base::JSON_PARSE_RFC);
  SpaceList list;

  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 1u);

  EXPECT_EQ(list.spaces().size(), 1u);
  EXPECT_EQ(Describe(list.active_space().pinned_root()), "A");
  EXPECT_EQ(Describe(list.active_space().today_root()), "T");
}

TEST(SidebarSerializerTest, RoundTripsArchiveState) {
  SpaceList list;
  SpaceModel& model = list.active_space();
  const base::Time viewed = base::Time::Now() - base::Hours(3);
  SidebarNode* tab =
      model.AddTab(model.today_root(), 0, GURL("https://t.test/"), u"T");
  model.SetLastActive(tab, viewed);
  SidebarNode* a = model.AddTab(model.today_root(), 1, GURL("https://a.test/"),
                                u"A");
  SidebarNode* b = model.AddTab(model.today_root(), 2, GURL("https://b.test/"),
                                u"B");
  const base::Uuid a_id = a->id();
  const base::Uuid b_id = b->id();
  const base::Uuid split_id = model.Split(a, b)->id();
  const base::Time archived = base::Time::Now();
  model.Archive(model.today_root()->children()[1].get(), archived);
  model.SetArchiveAfter(base::Days(7));

  SpaceList restored;
  DeserializeSpaceList(SerializeSpaceList(list), restored);

  SpaceModel& space = restored.active_space();
  EXPECT_EQ(space.archive_after(), base::Days(7));
  ASSERT_EQ(Describe(space.today_root()), "T");
  EXPECT_EQ(space.today_root()->children()[0]->last_active(), viewed);
  ASSERT_EQ(space.archive().size(), 1u);
  EXPECT_EQ(space.archive()[0].archived_at, archived);
  ASSERT_EQ(space.archive()[0].tabs.size(), 2u);
  EXPECT_EQ(space.archive()[0].tabs[1].title, u"B");
  EXPECT_EQ(space.archive()[0].tabs[1].url, GURL("https://b.test/"));
  // IDs too: sync knows archived entries by them.
  EXPECT_EQ(space.archive()[0].id, split_id);
  EXPECT_EQ(space.archive()[0].tabs[0].id, a_id);
  EXPECT_EQ(space.archive()[0].tabs[1].id, b_id);
}

// A space that stays on this device says so; synced ones (and older files)
// have no key.
TEST(SidebarSerializerTest, LocalOnlyRoundTrips) {
  SpaceList list;
  list.AddSpace(1, u"Private")->SetSynced(false);
  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue* spaces = data.FindList("spaces");
  ASSERT_TRUE(spaces);
  ASSERT_EQ(spaces->size(), 2u);
  EXPECT_FALSE((*spaces)[0].GetDict().contains("local_only"));
  EXPECT_EQ((*spaces)[1].GetDict().FindBool("local_only"), true);

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  ASSERT_EQ(restored.spaces().size(), 2u);
  EXPECT_TRUE(restored.spaces()[0]->synced());
  EXPECT_FALSE(restored.spaces()[1]->synced());
}

// Link rules (docs/design/link-routing.md) are saved with the spaces, a
// rule whose space is gone included.
TEST(SidebarSerializerTest, LinkRulesRoundTrip) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  const base::Uuid gone = base::Uuid::GenerateRandomV4();
  ASSERT_TRUE(list.SetLinkRule("github.com", work->id()));
  ASSERT_TRUE(list.SetLinkRule("gist.github.com", list.spaces()[0]->id()));
  ASSERT_TRUE(list.SetLinkRule("example.org", gone));
  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue* rules = data.FindList("link_rules");
  ASSERT_TRUE(rules);
  EXPECT_EQ(rules->size(), 3u);

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_EQ(restored.link_rules().rules(), list.link_rules().rules());
  EXPECT_EQ(restored.FindRoutedSpace(GURL("https://github.com/x")),
            restored.spaces()[1].get());
  EXPECT_EQ(restored.FindRoutedSpace(GURL("https://gist.github.com/")),
            restored.spaces()[0].get());
  // Kept, but routes nothing.
  ASSERT_TRUE(restored.link_rules().Find("example.org"));
  EXPECT_FALSE(restored.FindRoutedSpace(GURL("https://example.org/")));
}

// Older files have no rules; unreadable rules are left out.
TEST(SidebarSerializerTest, LinkRulesMissingOrUnreadable) {
  std::optional<base::Value> older = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "Home"}]})", base::JSON_PARSE_RFC);
  SpaceList list;
  EXPECT_EQ(DeserializeSpaceList(older->GetDict(), list), 1u);
  EXPECT_TRUE(list.link_rules().empty());

  const std::string space = list.spaces()[0]->id().AsLowercaseString();
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "Home", "id": ")" + space +
          R"("}], "link_rules": [{"domain": "github.com", "space": ")" +
          space +
          R"("}, {"domain": "GitHub .com", "space": ")" + space +
          R"("}, {"domain": "example.com"}, {"domain": "example.net",
          "space": "nope"}, 7]})",
      base::JSON_PARSE_RFC);
  ASSERT_TRUE(data);
  SpaceList read;
  DeserializeSpaceList(data->GetDict(), read);
  ASSERT_EQ(read.link_rules().size(), 1u);
  EXPECT_EQ(read.link_rules().rules()[0].domain, "github.com");
}

TEST(SidebarSerializerTest, OlderFilesGetTheDefaultArchiveDelay) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "Home", "archive_after_hours": 0},
                                   {"name": "Work"}]})",
      base::JSON_PARSE_RFC);
  SpaceList list;

  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 2u);

  EXPECT_EQ(list.spaces()[0]->archive_after(), base::TimeDelta());
  EXPECT_EQ(list.spaces()[1]->archive_after(), kDefaultArchiveAfter);
}

// Palette colors are saved by name, as older versions read them; any other
// color as #rrggbb.
TEST(SidebarSerializerTest, SavesCustomColorsAsHex) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  list.active_space().SetColor(SpaceColor::kBlue);
  work->SetColor(SpaceColor::FromRGB(0x12, 0xab, 0x0f));

  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue* spaces = data.FindList("spaces");
  ASSERT_TRUE(spaces);
  EXPECT_EQ(*(*spaces)[0].GetDict().FindString("color"), "blue");
  EXPECT_EQ(*(*spaces)[1].GetDict().FindString("color"), "#12ab0f");

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_EQ(restored.spaces()[0]->color(), SpaceColor::kBlue);
  EXPECT_EQ(restored.spaces()[1]->color(), SpaceColor::FromRGB(0x12, 0xab, 0x0f));
}

TEST(SidebarSerializerTest, RoundTripsGradients) {
  SpaceList list;
  list.active_space().SetColor(SpaceColor::kBlue);
  list.active_space().SetGradient(
      {SpaceColor::kPink, SpaceColor::FromRGB(1, 2, 3)});

  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue* gradient =
      (*data.FindList("spaces"))[0].GetDict().FindList("gradient");
  ASSERT_TRUE(gradient);
  EXPECT_EQ(*gradient, base::ListValue().Append("pink").Append("#010203"));

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_EQ(restored.active_space().gradient(),
            (std::vector<SpaceColor>{SpaceColor::kPink,
                                     SpaceColor::FromRGB(1, 2, 3)}));
}

TEST(SidebarSerializerTest, PlainColorsSaveNoGradient) {
  SpaceList list;
  list.active_space().SetColor(SpaceColor::kBlue);
  const base::DictValue data = SerializeSpaceList(list);
  const base::DictValue& space = (*data.FindList("spaces"))[0].GetDict();
  EXPECT_FALSE(space.Find("gradient"));
  // Defaults aren't saved.
  EXPECT_FALSE(space.Find("intensity"));
  EXPECT_FALSE(space.Find("grain"));
}

TEST(SidebarSerializerTest, RoundTripsIntensityAndGrain) {
  SpaceList list;
  list.active_space().SetColor(SpaceColor::kBlue);
  list.active_space().SetIntensity(0.75);
  list.active_space().SetGrain(0.5);

  SpaceList restored;
  DeserializeSpaceList(SerializeSpaceList(list), restored);
  EXPECT_EQ(restored.active_space().intensity(), 0.75);
  EXPECT_EQ(restored.active_space().grain(), 0.5);
}

// Opaque, the default, is left out; any space can be translucent, grey too.
TEST(SidebarSerializerTest, RoundTripsTranslucency) {
  SpaceList list;
  list.active_space().SetTranslucency(0.6);
  list.AddSpace(1, u"Work");

  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue& spaces = *data.FindList("spaces");
  EXPECT_EQ(spaces[0].GetDict().FindDouble("translucency"), 0.6);
  EXPECT_FALSE(spaces[1].GetDict().Find("translucency"));

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_EQ(restored.spaces()[0]->translucency(), 0.6);
  EXPECT_EQ(restored.spaces()[1]->translucency(), 0);
}

TEST(SidebarSerializerTest, RoundTripsAppearance) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  work->SetAppearance(SpaceAppearance::kLight);
  play->SetAppearance(SpaceAppearance::kDark);

  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue& spaces = *data.FindList("spaces");
  EXPECT_FALSE(spaces[0].GetDict().Find("appearance"));
  EXPECT_EQ(*spaces[1].GetDict().FindString("appearance"), "light");

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_EQ(restored.spaces()[0]->appearance(), SpaceAppearance::kAuto);
  EXPECT_EQ(restored.spaces()[1]->appearance(), SpaceAppearance::kLight);
  EXPECT_EQ(restored.spaces()[2]->appearance(), SpaceAppearance::kDark);
}

TEST(SidebarSerializerTest, RoundTripsIcons) {
  SpaceList list;
  SpaceModel* work = list.AddSpace(1, u"Work");
  SpaceModel* play = list.AddSpace(2, u"Play");
  work->SetIcon(*SpaceIcon::Symbol("work"));
  play->SetIcon(*SpaceIcon::Emoji("🎮"));

  const base::DictValue data = SerializeSpaceList(list);
  const base::ListValue* spaces = data.FindList("spaces");
  ASSERT_TRUE(spaces);
  // None isn't saved.
  EXPECT_FALSE((*spaces)[0].GetDict().Find("icon"));
  EXPECT_EQ(*(*spaces)[1].GetDict().FindStringByDottedPath("icon.symbol"),
            "work");
  EXPECT_EQ(*(*spaces)[2].GetDict().FindStringByDottedPath("icon.emoji"),
            "🎮");

  SpaceList restored;
  DeserializeSpaceList(data, restored);
  EXPECT_TRUE(restored.spaces()[0]->icon().is_none());
  EXPECT_EQ(restored.spaces()[1]->icon(), *SpaceIcon::Symbol("work"));
  EXPECT_EQ(restored.spaces()[2]->icon(), *SpaceIcon::Emoji("🎮"));
}

TEST(SidebarSerializerTest, UnreadableIconsAreLeftOut) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "A", "icon": {"symbol": "Bad!"}},
                                   {"name": "B", "icon": {"shape": "x"}},
                                   {"name": "C", "icon": "home"}]})",
      base::JSON_PARSE_RFC);
  SpaceList list;

  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 3u);

  for (const auto& space : list.spaces()) {
    EXPECT_TRUE(space->icon().is_none());
  }
}

TEST(SidebarSerializerTest, UnreadableColorsStayGrey) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"version": 2, "spaces": [{"name": "A", "color": "teal"},
                                   {"name": "B", "color": "#12ab0"},
                                   {"name": "C", "color": "#0x12ab"},
                                   {"name": "D", "color": "#FFAA00"}]})",
      base::JSON_PARSE_RFC);
  SpaceList list;

  EXPECT_EQ(DeserializeSpaceList(data->GetDict(), list), 4u);

  EXPECT_EQ(list.spaces()[0]->color(), SpaceColor::kGrey);
  EXPECT_EQ(list.spaces()[1]->color(), SpaceColor::kGrey);
  EXPECT_EQ(list.spaces()[2]->color(), SpaceColor::kGrey);
  EXPECT_EQ(list.spaces()[3]->color(), SpaceColor::FromRGB(0xff, 0xaa, 0x00));
}

TEST(SidebarSerializerTest, RoundTripsSavedUrls) {
  SpaceModel model;
  SidebarNode* a =
      model.AddTab(model.pinned_root(), 0, GURL("https://a.test/"), u"A");
  model.SetUrl(a, GURL("https://a.test/elsewhere"));
  model.SetTitle(a, u"Elsewhere");
  model.AddTab(model.today_root(), 0, GURL("https://b.test/"), u"B");

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  ASSERT_EQ(restored.pinned_root()->children().size(), 1u);
  const SidebarNode& pinned = *restored.pinned_root()->children()[0];
  EXPECT_EQ(pinned.url(), GURL("https://a.test/elsewhere"));
  EXPECT_EQ(pinned.saved_url(), GURL("https://a.test/"));
  EXPECT_EQ(pinned.saved_title(), u"A");
  ASSERT_EQ(restored.today_root()->children().size(), 1u);
  EXPECT_TRUE(restored.today_root()->children()[0]->saved_url().is_empty());
}


TEST(SidebarSerializerTest, RoundTripsLiveFolders) {
  SpaceModel model;
  SidebarNode* work = model.AddFolder(model.pinned_root(), 0, u"Work");
  SidebarNode* live = model.AddLiveFolder(
      work, 0, u"PRs",
      LiveSource("github",
                 base::DictValue().Set("query", "is:pr").Set("max", 20),
                 GURL("https://plugins.test/github.js"), "abc123"));
  const base::Time refreshed = base::Time::Now();
  model.ReplaceLiveItems(
      live,
      {{"1", GURL("https://github.test/1"), u"One"},
       {"2", GURL("https://github.test/2"), u"Two"}},
      refreshed, [](const SidebarNode&) { return false; });
  model.SetUnseen(live->children()[1].get(), true);
  const base::Uuid one_id = live->children()[0]->id();

  SpaceModel restored;
  DeserializeSpace(SerializeSpace(model), restored);

  EXPECT_EQ(Describe(restored.pinned_root()), "Work{PRs{One,Two}}");
  const SidebarNode* folder =
      restored.pinned_root()->children()[0]->children()[0].get();
  ASSERT_TRUE(folder->is_live_folder());
  EXPECT_EQ(*folder->live_source(), *live->live_source());
  EXPECT_EQ(folder->live_refreshed(), refreshed);
  EXPECT_EQ(folder->children()[0]->id(), one_id);
  EXPECT_EQ(folder->children()[0]->live_item_key(), "1");
  EXPECT_FALSE(folder->children()[0]->unseen());
  EXPECT_EQ(folder->children()[1]->live_item_key(), "2");
  EXPECT_TRUE(folder->children()[1]->unseen());
  EXPECT_EQ(folder->children()[1]->saved_url(), GURL("https://github.test/2"));
}

TEST(SidebarSerializerTest, LiveFoldersComeBackPlainWhereTheyCantBe) {
  std::optional<base::Value> data = base::JSONReader::Read(
      R"({"pinned": [
            {"type": "folder", "title": "NoPlugin", "live": {"config": {}},
             "children": [{"type": "tab", "title": "x", "url": "https://x.test/",
                           "live_item": "x"}]},
            {"type": "folder", "title": "Live",
             "live": {"plugin": "rss", "config": {"url": "https://f.test/"}},
             "children": [
               {"type": "tab", "title": "a", "url": "https://a.test/",
                "live_item": "a", "unseen": true},
               {"type": "tab", "title": "keyless", "url": "https://k.test/"},
               {"type": "folder", "title": "inner"},
               {"type": "split", "children": [
                 {"type": "tab", "title": "p", "url": "https://p.test/"},
                 {"type": "tab", "title": "q", "url": "https://q.test/"}]}]},
            {"type": "tab", "title": "stray", "url": "https://s.test/",
             "live_item": "s", "unseen": true}],
          "today": [
            {"type": "folder", "title": "InToday",
             "live": {"plugin": "rss", "config": {}},
             "children": [{"type": "tab", "title": "t", "url": "https://t.test/",
                           "live_item": "t"}]}]})",
      base::JSON_PARSE_RFC);
  SpaceModel model;
  DeserializeSpace(data->GetDict(), model);

  EXPECT_EQ(Describe(model.pinned_root()), "NoPlugin{x},Live{a},stray");
  const SidebarNode* no_plugin = model.pinned_root()->children()[0].get();
  EXPECT_FALSE(no_plugin->is_live_folder());
  EXPECT_FALSE(no_plugin->children()[0]->is_live_item());
  const SidebarNode* live = model.pinned_root()->children()[1].get();
  EXPECT_TRUE(live->is_live_folder());
  EXPECT_TRUE(live->live_refreshed().is_null());
  EXPECT_TRUE(live->children()[0]->unseen());
  const SidebarNode* stray = model.pinned_root()->children()[2].get();
  EXPECT_FALSE(stray->is_live_item());
  EXPECT_FALSE(stray->unseen());

  EXPECT_EQ(Describe(model.today_root()), "InToday{t}");
  const SidebarNode* in_today = model.today_root()->children()[0].get();
  EXPECT_FALSE(in_today->is_live_folder());
  EXPECT_FALSE(in_today->children()[0]->is_live_item());
}

TEST(SidebarSerializerTest, ClosedLiveFoldersComeBack) {
  SpaceModel model;
  SidebarNode* live = model.AddLiveFolder(
      model.pinned_root(), 0, u"News",
      LiveSource("rss", base::DictValue().Set("url", "https://f.test/")));
  model.ReplaceLiveItems(live, {{"a", GURL("https://a.test/"), u"A"}},
                         base::Time::Now(),
                         [](const SidebarNode&) { return false; });
  const base::DictValue saved = SerializeEntry(*live);
  const base::DictValue saved_entry = SerializeEntry(*live->children()[0]);
  model.Remove(live);

  // Back in Pinned, it's live again.
  SidebarNode* back = DeserializeEntry(saved, model, model.pinned_root(), 0);
  ASSERT_TRUE(back);
  EXPECT_TRUE(back->is_live_folder());
  EXPECT_EQ(Describe(model.pinned_root()), "News{A}");
  // An entry closed on its own comes back into its folder, or as a plain tab.
  model.Remove(back->children()[0].get());
  SidebarNode* entry = DeserializeEntry(saved_entry, model, back, 0);
  ASSERT_TRUE(entry);
  EXPECT_TRUE(entry->is_live_item());
  SidebarNode* plain =
      DeserializeEntry(saved_entry, model, model.today_root(), 0);
  ASSERT_TRUE(plain);
  EXPECT_FALSE(plain->is_live_item());
  // A live folder's place takes nothing else.
  EXPECT_FALSE(DeserializeEntry(SerializeEntry(*plain), model, back, 0));

  // Restored into Today, it's a plain folder.
  SidebarNode* in_today =
      DeserializeEntry(saved, model, model.today_root(), 0);
  ASSERT_TRUE(in_today);
  EXPECT_FALSE(in_today->is_live_folder());
}

}  // namespace
}  // namespace compass
