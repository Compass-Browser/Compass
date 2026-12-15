// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import SwiftUI

/// Every space glyph (docs/design/ios.md, "Space icons"), in a sheet: the
/// catalog's categories as sections of a grid, and a search field that
/// matches a glyph's label in the current language and in English, its name
/// and its category's label (GlyphSearch). The chosen glyph is filled with
/// the space's accent; picking one calls `pick` and closes the sheet.
struct SpaceGlyphPicker: View {
  @Environment(\.dismiss) private var dismiss
  /// The space's glyph, if it has one.
  let selected: SpaceGlyphs.Glyph?
  let accent: Color
  let pick: (SpaceGlyphs.Glyph) -> Void

  @State private var query = ""

  /// The glyphs of each category, in the catalog's order.
  private static let sections: [(category: SpaceGlyphs.Category, glyphs: [SpaceGlyphs.Glyph])] = {
    let grouped = Dictionary(grouping: SpaceGlyphs.all, by: \.category)
    return SpaceGlyphs.categories.compactMap { category in
      grouped[category.id].map { (category, $0) }
    }
  }()

  /// The sections with what the search matches, the empty ones left out.
  private var shown: [(category: SpaceGlyphs.Category, glyphs: [SpaceGlyphs.Glyph])] {
    guard !query.trimmingCharacters(in: .whitespaces).isEmpty else { return Self.sections }
    return Self.sections.compactMap { section in
      let category = section.category
      let glyphs = section.glyphs.filter {
        GlyphSearch.matches(query, terms: [$0.label, $0.en, $0.name, category.label, category.en])
      }
      return glyphs.isEmpty ? nil : (category, glyphs)
    }
  }

  var body: some View {
    let shown = shown
    NavigationStack {
      ScrollViewReader { proxy in
        ScrollView {
          LazyVGrid(
            columns: [GridItem(.adaptive(minimum: 48, maximum: 64), spacing: 6)], spacing: 6,
            pinnedViews: [.sectionHeaders]
          ) {
            ForEach(shown, id: \.category.id) { section in
              Section {
                ForEach(section.glyphs) { cell($0) }
              } header: {
                header(section.category)
              }
            }
          }
          .padding(.horizontal, 16)
          .padding(.bottom, 16)
        }
        .onAppear {
          if let selected { proxy.scrollTo(selected.id, anchor: .center) }
        }
      }
      .overlay {
        if shown.isEmpty {
          ContentUnavailableView("No Symbols Found", icon: "icon.search")
        }
      }
      .searchable(
        text: $query, placement: .navigationBarDrawer(displayMode: .always),
        prompt: Text("Search Symbols", comment: "Space glyph picker: the search field's placeholder."))
      .navigationTitle(Text("Symbols", comment: "Space glyph picker: the sheet's title."))
      .navigationBarTitleDisplayMode(.inline)
      .toolbar {
        ToolbarItem(placement: .cancellationAction) {
          Button("Cancel") { dismiss() }
        }
      }
    }
    .presentationDetents([.medium, .large])
    .presentationDragIndicator(.visible)
  }

  private func header(_ category: SpaceGlyphs.Category) -> some View {
    Text(verbatim: category.label)
      .font(.footnote.weight(.semibold))
      .foregroundStyle(.secondary)
      .textCase(.uppercase)
      .frame(maxWidth: .infinity, alignment: .leading)
      .padding(.top, 14)
      .padding(.bottom, 6)
      .background(Color(.systemBackground))
      .accessibilityAddTraits(.isHeader)
  }

  private func cell(_ glyph: SpaceGlyphs.Glyph) -> some View {
    let chosen = glyph == selected
    return Button {
      pick(glyph)
      dismiss()
    } label: {
      Icon(glyph.asset)
        .font(.system(size: 18, weight: .semibold))
        .frame(maxWidth: .infinity, minHeight: 48)
        .foregroundStyle(chosen ? Color.white : Color.primary)
        .background(
          chosen ? AnyShapeStyle(accent) : AnyShapeStyle(Color.primary.opacity(0.06)),
          in: RoundedRectangle(cornerRadius: 11, style: .continuous))
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .id(glyph.id)
    .accessibilityLabel(Text(verbatim: glyph.label))
    .accessibilityAddTraits(chosen ? .isSelected : [])
    .accessibilityIdentifier("SpaceGlyph-\(glyph.name)")
  }
}
