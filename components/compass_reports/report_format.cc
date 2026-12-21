// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/compass_reports/report_format.h"

#include <algorithm>
#include <array>
#include <bit>
#include <initializer_list>
#include <optional>
#include <string>

#include "base/json/json_writer.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/strings/stringprintf.h"
#include "base/system/sys_info.h"
#include "build/build_config.h"
#include "crypto/hash.h"
#include "third_party/re2/src/re2/re2.h"

#if BUILDFLAG(IS_WIN)
#include "base/win/windows_version.h"
#endif

namespace compass::reports {
namespace {

int Clamp(int n) {
  return std::clamp(n, 0, kMaxCount);
}

std::string Platform() {
#if BUILDFLAG(IS_ANDROID)
  return "android";
#elif BUILDFLAG(IS_MAC)
  return "mac";
#elif BUILDFLAG(IS_WIN)
  return "windows";
#elif BUILDFLAG(IS_IOS)
  return "ios";
#else
  return "linux";
#endif
}

// Windows 11 still says 10.0; Linux's is the kernel's.
std::string OsMajor() {
#if BUILDFLAG(IS_WIN)
  return base::win::GetVersion() >= base::win::Version::WIN11 ? "11" : "10";
#else
  int32_t major = 0, minor = 0, bugfix = 0;
  base::SysInfo::OperatingSystemVersionNumbers(&major, &minor, &bugfix);
  return base::NumberToString(std::clamp(major, 0, 999));
#endif
}

// Without spaces or line breaks, so a part's text can't end the part.
std::string RandomBoundary() {
  return "compass-" + base::ToLowerASCII(base::HexEncode(
                          base::RandBytesAsVector(16)));
}

}  // namespace

base::DictValue ClientInfo::ToDict() const {
  return base::DictValue()
      .Set("platform", platform)
      .Set("os", os)
      .Set("version", version)
      .Set("channel", channel)
      .Set("language", language);
}

ClientInfo MakeClientInfo(std::string_view version,
                          std::string_view channel,
                          std::string_view locale) {
  ClientInfo info;
  info.platform = Platform();
  info.os = OsMajor();
  info.version = RE2::FullMatch(version, R"([0-9]{1,10}(\.[0-9]{1,10}){1,3})")
                     ? std::string(version)
                     : "0.0";
  info.channel = (channel == "canary" || channel == "beta" ||
                  channel == "stable" || channel == "dev")
                     ? std::string(channel)
                     : "stable";
  std::string language =
      base::ToLowerASCII(locale.substr(0, locale.find_first_of("-_")));
  info.language =
      RE2::FullMatch(language, "[a-z]{2,3}") ? language : std::string("und");
  return info;
}

base::DictValue BuildPing(const ClientInfo& client,
                          const base::DictValue& counts,
                          const FeatureStates& states,
                          int crashes) {
  base::DictValue features;
  if (states.spaces) {
    features.Set(kFeatureSpaces, Clamp(*states.spaces));
  }
  if (states.profiles) {
    features.Set(kFeatureProfiles, Clamp(*states.profiles));
  }
  if (states.boosts) {
    features.Set(kFeatureBoosts, Clamp(*states.boosts));
  }
  for (std::string_view name : kDayCounts) {
    std::optional<int> n = counts.FindInt(name);
    if (n && *n > 0) {
      features.Set(name, Clamp(*n));
    }
  }
  if (states.sync_enabled) {
    features.Set(kFeatureSyncEnabled, *states.sync_enabled);
  }
  if (states.adblock_enabled) {
    features.Set(kFeatureAdBlockEnabled, *states.adblock_enabled);
  }
  if (states.default_browser) {
    features.Set(kFeatureDefaultBrowser, *states.default_browser);
  }
  base::DictValue ping = base::DictValue()
                            .Set("schema", kSchemaVersion)
                            .Set("type", "ping")
                            .Set("client", client.ToDict())
                            .Set("crashes", Clamp(crashes))
                            .Set("features", std::move(features));

  base::DictValue uses;
  for (std::string_view name : kUseCounts) {
    std::optional<int> n = counts.FindInt(name);
    if (n && *n > 0) {
      uses.Set(name, Clamp(*n));
    }
  }
  if (!uses.empty()) {
    ping.Set("uses", std::move(uses));
  }

  base::DictValue more;
  auto set_enum = [&more](std::string_view key,
                          const std::optional<std::string>& value,
                          std::initializer_list<std::string_view> allowed) {
    if (value && std::ranges::contains(allowed, std::string_view(*value))) {
      more.Set(key, *value);
    }
  };
  auto set_bool = [&more](std::string_view key, std::optional<bool> value) {
    if (value) {
      more.Set(key, *value);
    }
  };
  auto set_count = [&more](std::string_view key, std::optional<int> value) {
    if (value) {
      more.Set(key, Clamp(*value));
    }
  };
  set_enum("ai_provider", states.ai_provider,
           {"none", "anthropic", "openai", "gemini", "compatible",
            "claude_code"});
  set_bool("ai_memory", states.ai_memory);
  set_bool("mcp_enabled", states.mcp_enabled);
  set_bool("god_mode", states.god_mode);
  set_bool("toolbar_shown", states.toolbar_shown);
  set_bool("translucent", states.translucent);
  set_enum("theme", states.theme, {"system", "light", "dark"});
  set_enum("sidebar_side", states.sidebar_side, {"left", "right"});
  set_count("auto_archive_hours", states.auto_archive_hours);
  set_count("link_routing_rules", states.link_routing_rules);
  set_count("live_folders", states.live_folders);
  if (!more.empty()) {
    ping.Set("states", std::move(more));
  }

  base::DictValue panes;
  base::DictValue changes;
  for (std::string_view pane : kSettingsPanes) {
    std::optional<int> opened =
        counts.FindInt(base::StrCat({"settings.panes.", pane}));
    if (opened && *opened > 0) {
      panes.Set(pane, Clamp(*opened));
    }
    std::optional<int> changed =
        counts.FindInt(base::StrCat({"settings.changes.", pane}));
    if (changed && *changed > 0) {
      changes.Set(pane, Clamp(*changed));
    }
  }
  std::optional<int> opens = counts.FindInt("settings.opens");
  if ((opens && *opens > 0) || !panes.empty() || !changes.empty()) {
    base::DictValue settings;
    if (opens && *opens > 0) {
      settings.Set("opens", Clamp(*opens));
    }
    if (!panes.empty()) {
      settings.Set("panes", std::move(panes));
    }
    if (!changes.empty()) {
      settings.Set("changes", std::move(changes));
    }
    ping.Set("settings", std::move(settings));
  }
  return ping;
}

base::DictValue BuildFeedback(const ClientInfo& client,
                              std::string_view kind,
                              std::string_view text,
                              std::string_view contact,
                              std::optional<base::DictValue> system) {
  base::DictValue report = base::DictValue()
                               .Set("schema", kSchemaVersion)
                               .Set("type", "feedback")
                               .Set("kind", kind == "idea" ? "idea" : "bug")
                               .Set("text", text)
                               .Set("client", client.ToDict());
  std::string contact_trimmed(
      base::TrimWhitespaceASCII(contact, base::TRIM_ALL));
  if (!contact_trimmed.empty()) {
    report.Set("contact", contact_trimmed);
  }
  if (system) {
    report.Set("system", std::move(*system));
  }
  return report;
}

base::DictValue BuildSystemInfo(std::string_view gpu,
                                int displays,
                                int extensions) {
  base::DictValue system;
#if defined(ARCH_CPU_ARM64)
  system.Set("arch", "arm64");
#elif defined(ARCH_CPU_X86_64)
  system.Set("arch", "x64");
#elif defined(ARCH_CPU_X86)
  system.Set("arch", "x86");
#elif defined(ARCH_CPU_ARMEL)
  system.Set("arch", "arm");
#endif
  system.Set("memory_gb",
             Clamp(static_cast<int>(
                 (base::SysInfo::AmountOfTotalPhysicalMemory().InMiB() + 512) /
                 1024)));
  if (!gpu.empty()) {
    system.Set("gpu", std::string(gpu.substr(0, 200)));
  }
#if BUILDFLAG(IS_ANDROID)
  system.Set("device_model",
             std::string(base::SysInfo::HardwareModelName()).substr(0, 100));
#endif
  system.Set("displays", Clamp(displays));
  system.Set("extensions", Clamp(extensions));
  return system;
}

base::DictValue BuildCrash(const ClientInfo& client,
                           std::string_view process,
                           std::string_view note) {
  static constexpr std::array<std::string_view, 7> kProcesses = {
      "browser", "renderer", "gpu", "utility", "app", "extension", "other"};
  base::DictValue report =
      base::DictValue()
          .Set("schema", kSchemaVersion)
          .Set("type", "crash")
          .Set("process", std::ranges::contains(kProcesses, process)
                              ? std::string(process)
                              : std::string("other"))
          .Set("client", client.ToDict());
  std::string note_trimmed(base::TrimWhitespaceASCII(note, base::TRIM_ALL));
  if (!note_trimmed.empty()) {
    report.Set("note", note_trimmed);
  }
  return report;
}

std::string ToPrettyJson(const base::DictValue& report) {
  return base::WriteJsonWithOptions(report,
                                    base::JSONWriter::OPTIONS_PRETTY_PRINT)
      .value_or("{}");
}

std::string BuildMultipart(const base::DictValue& report,
                           std::string_view file_part,
                           std::string_view file_type,
                           base::span<const uint8_t> file,
                           std::string* content_type) {
  const std::string boundary = RandomBoundary();
  std::string body = base::StringPrintf(
      "--%s\r\nContent-Disposition: form-data; name=\"report\"\r\n"
      "Content-Type: application/json\r\n\r\n%s\r\n",
      boundary.c_str(), base::WriteJson(report).value_or("{}").c_str());
  if (!file.empty()) {
    body += base::StringPrintf(
        "--%s\r\nContent-Disposition: form-data; name=\"%s\"; "
        "filename=\"%s\"\r\nContent-Type: %s\r\n\r\n",
        boundary.c_str(), std::string(file_part).c_str(),
        std::string(file_part).c_str(), std::string(file_type).c_str());
    body.append(base::as_string_view(file));
    body += "\r\n";
  }
  body += "--" + boundary + "--\r\n";
  *content_type = "multipart/form-data; boundary=" + boundary;
  return body;
}

std::string SolveChallenge(std::string_view challenge, int bits) {
  const std::string prefix = std::string(challenge) + ":";
  for (uint64_t nonce = 0;; ++nonce) {
    const std::string n = base::NumberToString(nonce);
    const auto hash = crypto::hash::Sha256(prefix + n);
    int zeros = 0;
    for (uint8_t byte : hash) {
      if (byte == 0) {
        zeros += 8;
        continue;
      }
      zeros += std::countl_zero(byte);
      break;
    }
    if (zeros >= bits) {
      return n;
    }
  }
}

}  // namespace compass::reports
