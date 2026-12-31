// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_SIDEBAR_SPACE_ICON_H_
#define COMPASS_BROWSER_SIDEBAR_SPACE_ICON_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace compass {

// A space's icon, which the switcher shows instead of the name's first
// letter, or a sidebar folder's or divider's own: none, an emoji, or a glyph of
// Compass's set (named as in ui/space_glyphs/space_glyphs.json; a name this
// build doesn't know shows no icon). See docs/design/spaces.md, "Space icons".
class SpaceIcon {
 public:
  enum class Kind { kNone, kEmoji, kSymbol };

  // The longest emoji and symbol name accepted, in bytes. Emoji sequences
  // (families, flags with tags) take up to ~35.
  static constexpr size_t kMaxEmojiBytes = 64;
  static constexpr size_t kMaxSymbolBytes = 32;

  // None.
  SpaceIcon();
  // nullopt unless |emoji| is non-empty UTF-8 of at most kMaxEmojiBytes
  // without whitespace or control characters. Whether it's one emoji is the
  // page's to check.
  static std::optional<SpaceIcon> Emoji(std::string_view emoji);
  // nullopt unless |name| is 1-kMaxSymbolBytes of [a-z0-9_-].
  static std::optional<SpaceIcon> Symbol(std::string_view name);

  SpaceIcon(const SpaceIcon&);
  SpaceIcon& operator=(const SpaceIcon&);
  ~SpaceIcon();

  Kind kind() const { return kind_; }
  bool is_none() const { return kind_ == Kind::kNone; }
  // The emoji or the symbol's name; empty for none.
  const std::string& value() const { return value_; }

  friend bool operator==(const SpaceIcon&, const SpaceIcon&) = default;

 private:
  SpaceIcon(Kind kind, std::string value);

  Kind kind_ = Kind::kNone;
  std::string value_;
};

}  // namespace compass

#endif  // COMPASS_BROWSER_SIDEBAR_SPACE_ICON_H_
