// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_FORMAT_H_
#define COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_FORMAT_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/values.h"
#include "compass/components/compass_reports/analytics_prefs.h"

// What the apps send to the reports server (docs/design/analytics.md),
// exactly as schema/v1.json allows: that file is the server's copy too
// (Compass-Browser/compass-reports), and report_format_unittest.cc checks
// everything built here against it.
namespace compass::reports {

inline constexpr int kSchemaVersion = 1;

// Which app sent it: no identifier of the install, the device or the user.
struct ClientInfo {
  std::string platform;  // "mac", "windows", "linux", "android", "ios"
  std::string os;        // the OS's major version only
  std::string version;   // Compass's version
  std::string channel;   // "canary", "beta", "stable" or "dev"
  std::string language;  // the UI's language, without region

  base::DictValue ToDict() const;
};

// This process's platform and OS major version, with |version|, |channel|
// and the UI |locale| ("it-IT" becomes "it").
ClientInfo MakeClientInfo(std::string_view version,
                          std::string_view channel,
                          std::string_view locale);

// The current states the ping reports with the day counts; unknown ones
// are left out.
struct FeatureStates {
  std::optional<int> spaces;
  std::optional<int> profiles;
  std::optional<int> boosts;
  std::optional<bool> sync_enabled;
  std::optional<bool> adblock_enabled;
  std::optional<bool> default_browser;

  // ping.states: what's unknown on a platform stays unset and isn't sent.
  // ai_provider: "none", "anthropic", "openai", "gemini", "compatible" or
  // "claude_code"; theme: "system", "light" or "dark"; sidebar_side:
  // "left" or "right". Other values aren't sent.
  std::optional<std::string> ai_provider;
  std::optional<bool> ai_memory;
  std::optional<bool> mcp_enabled;
  std::optional<bool> god_mode;
  std::optional<bool> toolbar_shown;
  std::optional<bool> translucent;
  std::optional<std::string> theme;
  std::optional<std::string> sidebar_side;
  std::optional<int> auto_archive_hours;
  std::optional<int> link_routing_rules;
  std::optional<int> live_folders;
};

// The daily ping: |counts| holds day counts by name (IsDayCount(); others
// ignored): the features', then "uses" and "settings" when any is above
// zero; "states" when any is known.
base::DictValue BuildPing(const ClientInfo& client,
                          const base::DictValue& counts,
                          const FeatureStates& states,
                          int crashes);

// A bug report or idea. |contact| only if the user typed one; |system|
// only if they chose to add it (BuildSystemInfo()).
base::DictValue BuildFeedback(const ClientInfo& client,
                              std::string_view kind,
                              std::string_view text,
                              std::string_view contact,
                              std::optional<base::DictValue> system);

// System info for feedback, only the schema's fields: |gpu| is the
// renderer's name (e.g. "Apple M3"), empty to leave it out.
base::DictValue BuildSystemInfo(std::string_view gpu,
                                int displays,
                                int extensions);

// One crash. |process| as the schema's enum; |note| only if written.
base::DictValue BuildCrash(const ClientInfo& client,
                           std::string_view process,
                           std::string_view note);

// Pretty JSON, for "See what's sent".
std::string ToPrettyJson(const base::DictValue& report);

// A multipart/form-data body: the "report" part (JSON) and, if |file| isn't
// empty, a |file_part| of |file_type|. Returns the body and sets
// |content_type| (with its boundary).
std::string BuildMultipart(const base::DictValue& report,
                           std::string_view file_part,
                           std::string_view file_type,
                           base::span<const uint8_t> file,
                           std::string* content_type);

// Proof of work (the server's pow.ts): the smallest decimal nonce with
// SHA-256("<challenge>:<nonce>") starting with |bits| zero bits. Slow on
// purpose (about 2^bits hashes): call it off the UI thread.
std::string SolveChallenge(std::string_view challenge, int bits);

}  // namespace compass::reports

#endif  // COMPASS_COMPONENTS_COMPASS_REPORTS_REPORT_FORMAT_H_
