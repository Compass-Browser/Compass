// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/sidebar/space_icon.h"

#include <algorithm>
#include <utility>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"

namespace compass {

SpaceIcon::SpaceIcon() = default;

SpaceIcon::SpaceIcon(Kind kind, std::string value)
    : kind_(kind), value_(std::move(value)) {}

SpaceIcon::SpaceIcon(const SpaceIcon&) = default;
SpaceIcon& SpaceIcon::operator=(const SpaceIcon&) = default;
SpaceIcon::~SpaceIcon() = default;

// static
std::optional<SpaceIcon> SpaceIcon::Emoji(std::string_view emoji) {
  if (emoji.empty() || emoji.size() > kMaxEmojiBytes ||
      !base::IsStringUTF8(emoji)) {
    return std::nullopt;
  }
  // No whitespace, ASCII controls or C1 controls (U+0080-U+009F).
  std::u16string utf16 = base::UTF8ToUTF16(emoji);
  for (char16_t c : utf16) {
    if (c < 0x20 || (c >= 0x7f && c < 0xa0) || base::IsUnicodeWhitespace(c)) {
      return std::nullopt;
    }
  }
  return SpaceIcon(Kind::kEmoji, std::string(emoji));
}

// static
std::optional<SpaceIcon> SpaceIcon::Symbol(std::string_view name) {
  if (name.empty() || name.size() > kMaxSymbolBytes ||
      !std::ranges::all_of(name, [](char c) {
        return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-' ||
               c == '_';
      })) {
    return std::nullopt;
  }
  return SpaceIcon(Kind::kSymbol, std::string(name));
}

}  // namespace compass
