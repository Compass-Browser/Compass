// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/views/sidebar/space_icon_image.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/no_destructor.h"
#include "base/notreached.h"
#include "base/strings/utf_string_conversions.h"
#include "compass/browser/sidebar/space_model.h"
#include "compass/browser/ui/views/sidebar/space_glyphs_table.h"
#include "ui/color/color_id.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/vector_icon_types.h"

namespace compass {

namespace {

// A glyph as a gfx::VectorIcon, made once and kept for good: icons are
// cached by address, so they must not go away.
struct GlyphIcon {
  gfx::VectorIconRep rep;
  std::unique_ptr<gfx::VectorIcon> icon;
  std::string name;
};

// The space glyph |name| (space_glyphs_table.h, Solar's Linear glyphs), or
// null for a name this build doesn't know.
const gfx::VectorIcon* GetSymbolIcon(std::string_view name) {
  static base::NoDestructor<
      std::map<std::string, std::unique_ptr<GlyphIcon>, std::less<>>>
      icons;
  auto it = icons->find(name);
  if (it != icons->end()) {
    return it->second ? it->second->icon.get() : nullptr;
  }
  std::unique_ptr<GlyphIcon> glyph;
  for (const space_glyphs::Glyph& entry : space_glyphs::kGlyphs) {
    if (entry.name != name) {
      continue;
    }
    glyph = std::make_unique<GlyphIcon>();
    glyph->name = "compass_space_" + std::string(name);
    glyph->rep.path = entry.path;
    glyph->icon = std::make_unique<gfx::VectorIcon>(&glyph->rep, 1u,
                                                    glyph->name.c_str());
    break;
  }
  const gfx::VectorIcon* icon = glyph ? glyph->icon.get() : nullptr;
  icons->emplace(std::string(name), std::move(glyph));
  return icon;
}

// An emoji, centered in a square.
class EmojiSource : public gfx::CanvasImageSource {
 public:
  EmojiSource(std::u16string emoji, int size)
      : gfx::CanvasImageSource(gfx::Size(size, size)),
        emoji_(std::move(emoji)) {}
  EmojiSource(const EmojiSource&) = delete;
  EmojiSource& operator=(const EmojiSource&) = delete;
  ~EmojiSource() override = default;

  // gfx::CanvasImageSource:
  void Draw(gfx::Canvas* canvas) override {
    const gfx::FontList base;
    // The glyph a little smaller than the square, as the switcher shows it.
    const gfx::FontList font =
        base.DeriveWithSizeDelta(size().height() - 3 - base.GetFontSize());
    canvas->DrawStringRectWithFlags(emoji_, font, SK_ColorBLACK,
                                    gfx::Rect(size()),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const std::u16string emoji_;
};

}  // namespace

ui::ImageModel GetSpaceIconImage(const SpaceIcon& icon, int size) {
  switch (icon.kind()) {
    case SpaceIcon::Kind::kNone:
      return ui::ImageModel();
    case SpaceIcon::Kind::kSymbol: {
      const gfx::VectorIcon* vector_icon = GetSymbolIcon(icon.value());
      return vector_icon ? ui::ImageModel::FromVectorIcon(
                               *vector_icon, ui::kColorMenuIcon, size)
                         : ui::ImageModel();
    }
    case SpaceIcon::Kind::kEmoji:
      return ui::ImageModel::FromImageSkia(
          gfx::CanvasImageSource::MakeImageSkia<EmojiSource>(
              base::UTF8ToUTF16(icon.value()), size));
  }
  NOTREACHED();
}

}  // namespace compass
