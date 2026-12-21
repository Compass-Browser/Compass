// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/report_format.h"

#include <algorithm>
#include <climits>
#include <string>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_util.h"
#include "crypto/hash.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/re2/src/re2/re2.h"

namespace compass::reports {
namespace {

// schema/v1.json, the server's own list of what may be sent.
const base::DictValue& Schema() {
  static const base::NoDestructor<base::DictValue> schema([] {
    base::FilePath root;
    CHECK(base::PathService::Get(base::DIR_SRC_TEST_DATA_ROOT, &root));
    std::string text;
    CHECK(base::ReadFileToString(
        root.AppendASCII("compass/components/compass_reports/schema/v1.json"),
        &text));
    return std::move(*base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC));
  }());
  return *schema;
}

// The same subset of JSON Schema the server checks (validate.ts): an
// empty string when |v| fits |node|, else where it doesn't.
std::string Check(const base::Value& v,
                  const base::DictValue& node_in,
                  const std::string& path) {
  const base::DictValue* node = &node_in;
  if (const std::string* ref = node->FindString("$ref")) {
    node = Schema().FindDict("$defs")->FindDict(
        ref->substr(std::string("#/$defs/").size()));
    CHECK(node) << *ref;
  }
  if (const base::Value* c = node->Find("const")) {
    return v == *c ? "" : path + ": not the const";
  }
  if (const base::ListValue* e = node->FindList("enum")) {
    return std::ranges::contains(*e, v) ? "" : path + ": not in the enum";
  }
  const std::string& type = *node->FindString("type");
  if (type == "string") {
    if (!v.is_string()) {
      return path + ": not a string";
    }
    if (const std::string* p = node->FindString("pattern")) {
      if (!RE2::PartialMatch(v.GetString(), *p)) {
        return path + ": bad format";
      }
    }
    const size_t len = v.GetString().size();
    if (len < static_cast<size_t>(node->FindInt("minLength").value_or(0)) ||
        len > static_cast<size_t>(
                  node->FindInt("maxLength").value_or(1 << 30))) {
      return path + ": length";
    }
    return "";
  }
  if (type == "integer") {
    if (!v.is_int()) {
      return path + ": not an integer";
    }
    return v.GetInt() >= node->FindInt("minimum").value_or(INT_MIN) &&
                   v.GetInt() <= node->FindInt("maximum").value_or(INT_MAX)
               ? ""
               : path + ": out of range";
  }
  if (type == "boolean") {
    return v.is_bool() ? "" : path + ": not a boolean";
  }
  CHECK_EQ(type, "object");
  if (!v.is_dict()) {
    return path + ": not an object";
  }
  const base::DictValue* props = node->FindDict("properties");
  if (const base::ListValue* required = node->FindList("required")) {
    for (const base::Value& k : *required) {
      if (!v.GetDict().contains(k.GetString())) {
        return path + "." + k.GetString() + ": missing";
      }
    }
  }
  for (const auto [k, x] : v.GetDict()) {
    const base::DictValue* p = props ? props->FindDict(k) : nullptr;
    if (!p) {
      return path + "." + k + ": not allowed";
    }
    std::string e = Check(x, *p, path + "." + k);
    if (!e.empty()) {
      return e;
    }
  }
  return "";
}

std::string Validate(const base::DictValue& report) {
  const std::string& type = *report.FindString("type");
  for (const base::Value& branch : *Schema().FindList("oneOf")) {
    const base::DictValue& b = branch.GetDict();
    if (*b.FindDictByDottedPath("properties.type")->FindString("const") ==
        type) {
      return Check(base::Value(report.Clone()), b, "$");
    }
  }
  return "no branch for " + type;
}

ClientInfo Client() {
  return MakeClientInfo("143.0.7499.40", "beta", "it-IT");
}

TEST(CompassReportFormatTest, ClientInfo) {
  ClientInfo c = Client();
  EXPECT_EQ(c.language, "it");
  EXPECT_EQ(c.channel, "beta");
  EXPECT_TRUE(RE2::FullMatch(c.os, "[0-9]{1,3}")) << c.os;
  EXPECT_EQ(MakeClientInfo("143.0", "weird", "pt_BR").channel, "stable");
  EXPECT_EQ(MakeClientInfo("143.0", "dev", "pt_BR").language, "pt");
  EXPECT_EQ(MakeClientInfo("v1 beta", "dev", "").version, "0.0");
  // Compass's own versions: a date and a build.
  EXPECT_EQ(MakeClientInfo("20261128.2009", "stable", "").version,
            "20261128.2009");
  EXPECT_EQ(MakeClientInfo("12345678901.1", "stable", "").version, "0.0");
  EXPECT_EQ(MakeClientInfo("1.2", "dev", "").language, "und");
}

TEST(CompassReportFormatTest, PingFitsTheSchema) {
  base::DictValue counts;
  counts.Set(kFeaturePeekOpens, 3);
  counts.Set(kFeatureTranslations, 2);
  counts.Set("not_a_feature", 5);
  counts.Set(kFeatureSpaces, 9);  // a state, not a count: ignored
  FeatureStates states;
  states.spaces = 4;
  states.profiles = 2;
  states.boosts = 1;
  states.sync_enabled = true;
  states.adblock_enabled = false;
  states.default_browser = true;
  base::DictValue ping = BuildPing(Client(), counts, states, 2);
  EXPECT_EQ(Validate(ping), "");
  const base::DictValue& f = *ping.FindDict("features");
  EXPECT_EQ(f.FindInt(kFeaturePeekOpens), 3);
  EXPECT_EQ(f.FindInt(kFeatureSpaces), 4);
  EXPECT_FALSE(f.contains("not_a_feature"));
  EXPECT_FALSE(f.contains(kFeatureCommandBarOpens));
  EXPECT_EQ(ping.FindInt("crashes"), 2);

  // Every feature the schema has is one the apps know, and vice versa.
  const base::DictValue* schema_features = nullptr;
  for (const base::Value& b : *Schema().FindList("oneOf")) {
    if (*b.GetDict().FindDictByDottedPath("properties.type")->FindString(
            "const") == "ping") {
      schema_features = b.GetDict().FindDictByDottedPath(
          "properties.features.properties");
    }
  }
  ASSERT_TRUE(schema_features);
  for (std::string_view name :
       {kFeatureSpaces, kFeatureProfiles, kFeatureBoosts, kFeaturePeekOpens,
        kFeatureCommandBarOpens, kFeatureAiSidebarOpens,
        kFeatureSplitViewOpens, kFeatureLittleWindowOpens,
        kFeatureTranslations, kFeatureSyncEnabled, kFeatureAdBlockEnabled,
        kFeatureDefaultBrowser}) {
    EXPECT_TRUE(schema_features->contains(name)) << name;
  }
  EXPECT_EQ(schema_features->size(), 12u);
}

// Uses, states and settings: sent only when there's something, and every
// name the apps know is the schema's.
TEST(CompassReportFormatTest, MoreGroupsFitTheSchema) {
  base::DictValue counts;
  counts.Set(kUseReaderOpens, 2);
  counts.Set(kUseAiMessages, 7);
  counts.Set(kUseDrmPlays, 0);
  counts.Set("settings.opens", 3);
  counts.Set("settings.panes.ai", 2);
  counts.Set("settings.changes.ai", 4);
  counts.Set("settings.panes.nowhere", 9);
  FeatureStates states;
  states.ai_provider = "claude_code";
  states.theme = "dark";
  states.sidebar_side = "upside-down";  // not the schema's: left out
  states.ai_memory = true;
  states.live_folders = 3;
  base::DictValue ping = BuildPing(Client(), counts, states, 0);
  EXPECT_EQ(Validate(ping), "");
  EXPECT_EQ(ping.FindIntByDottedPath("uses.reader_opens"), 2);
  EXPECT_FALSE(ping.FindDict("uses")->contains(kUseDrmPlays));
  EXPECT_EQ(*ping.FindStringByDottedPath("states.ai_provider"), "claude_code");
  EXPECT_FALSE(ping.FindDict("states")->contains("sidebar_side"));
  EXPECT_EQ(ping.FindIntByDottedPath("settings.opens"), 3);
  EXPECT_EQ(ping.FindIntByDottedPath("settings.changes.ai"), 4);
  EXPECT_FALSE(ping.FindDictByDottedPath("settings.panes")->contains("nowhere"));

  // Nothing counted, nothing known: no groups.
  base::DictValue bare = BuildPing(Client(), base::DictValue(), FeatureStates(), 0);
  EXPECT_FALSE(bare.contains("uses"));
  EXPECT_FALSE(bare.contains("states"));
  EXPECT_FALSE(bare.contains("settings"));

  const base::DictValue* ping_schema = nullptr;
  for (const base::Value& b : *Schema().FindList("oneOf")) {
    if (*b.GetDict().FindDictByDottedPath("properties.type")->FindString(
            "const") == "ping") {
      ping_schema = b.GetDict().FindDict("properties");
    }
  }
  ASSERT_TRUE(ping_schema);
  const base::DictValue* uses = ping_schema->FindDictByDottedPath("uses.properties");
  ASSERT_TRUE(uses);
  for (std::string_view name : kUseCounts) {
    EXPECT_TRUE(uses->contains(name)) << name;
  }
  EXPECT_EQ(uses->size(), kUseCounts.size());
  const base::DictValue* panes =
      ping_schema->FindDictByDottedPath("settings.properties.panes.properties");
  ASSERT_TRUE(panes);
  for (std::string_view pane : kSettingsPanes) {
    EXPECT_TRUE(panes->contains(pane)) << pane;
  }
  EXPECT_EQ(panes->size(), kSettingsPanes.size());
}

TEST(CompassReportFormatTest, CountsAreClamped) {
  base::DictValue counts;
  counts.Set(kFeaturePeekOpens, 10 * kMaxCount);
  base::DictValue ping = BuildPing(Client(), counts, {}, -3);
  EXPECT_EQ(Validate(ping), "");
  EXPECT_EQ(ping.FindIntByDottedPath("features.peek_opens"), kMaxCount);
  EXPECT_EQ(ping.FindInt("crashes"), 0);
}

TEST(CompassReportFormatTest, FeedbackAndCrashFitTheSchema) {
  base::DictValue bare =
      BuildFeedback(Client(), "bug", "Tabs vanish", "  ", std::nullopt);
  EXPECT_EQ(Validate(bare), "");
  EXPECT_FALSE(bare.contains("contact"));
  EXPECT_FALSE(bare.contains("system"));
  base::DictValue full =
      BuildFeedback(Client(), "idea", "More colors", " me@example.org ",
                    BuildSystemInfo("Apple M3", 2, 7));
  EXPECT_EQ(Validate(full), "");
  EXPECT_EQ(*full.FindString("contact"), "me@example.org");

  EXPECT_EQ(Validate(BuildCrash(Client(), "renderer", "")), "");
  base::DictValue crash = BuildCrash(Client(), "zygote", " typing ");
  EXPECT_EQ(Validate(crash), "");
  EXPECT_EQ(*crash.FindString("process"), "other");
  EXPECT_EQ(*crash.FindString("note"), "typing");
}

TEST(CompassReportFormatTest, TheValidatorRefusesExtras) {
  base::DictValue ping = BuildPing(Client(), {}, {}, 0);
  ping.Set("install_id", "x");
  EXPECT_EQ(Validate(ping), "$.install_id: not allowed");
}

TEST(CompassReportFormatTest, Multipart) {
  std::string type;
  const uint8_t png[] = {0x89, 'P', 'N', 'G'};
  std::string body = BuildMultipart(BuildCrash(Client(), "gpu", ""), "dump",
                                    "application/x-minidump", png, &type);
  std::string boundary;
  ASSERT_TRUE(RE2::FullMatch(type, "multipart/form-data; boundary=(\\S+)",
                             &boundary));
  EXPECT_TRUE(base::StartsWith(body, "--" + boundary + "\r\n"));
  EXPECT_TRUE(base::EndsWith(body, "--" + boundary + "--\r\n"));
  EXPECT_NE(body.find("name=\"report\""), std::string::npos);
  EXPECT_NE(body.find("name=\"dump\"; filename=\"dump\"\r\n"
                      "Content-Type: application/x-minidump\r\n\r\n\x89PNG\r\n"),
            std::string::npos);
  std::string no_file =
      BuildMultipart(BuildCrash(Client(), "gpu", ""), "dump", "x", {}, &type);
  EXPECT_EQ(no_file.find("name=\"dump\""), std::string::npos);
}

TEST(CompassReportFormatTest, ProofOfWork) {
  const std::string challenge = "1766200000000.abc.def";
  const std::string nonce = SolveChallenge(challenge, 12);
  const auto hash = crypto::hash::Sha256(challenge + ":" + nonce);
  EXPECT_EQ(hash[0], 0);
  EXPECT_EQ(hash[1] & 0xF0, 0);
  EXPECT_EQ(SolveChallenge(challenge, 0), "0");
}

}  // namespace
}  // namespace compass::reports
