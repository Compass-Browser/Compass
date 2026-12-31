// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassModel
import CompassUI
import SwiftUI
import UIKit

// How the sidebar's folders and dividers look (docs/design/ios.md, "Folders
// and dividers"; the desktop's sidebar.md, "Icon and color", "Dividers" and
// "Folder style"): the folder style, a divider's row, and the sheet that
// sets an icon and a color.

/// Settings → Folder Style, on this device only (the desktop's
/// prefs::FolderStyle): how an open folder shows which tabs are its own.
enum FolderStyle: String, CaseIterable, Identifiable {
  /// Indented, as always.
  case plain
  /// A line beside them in the folder's color.
  case guideLine
  /// The folder and its tabs on a card tinted with its color.
  case cards

  static let key = "FolderStyle"

  var id: String { rawValue }
  var name: String {
    switch self {
    case .plain: String(localized: "Folder style: plain", defaultValue: "Plain", comment: "Settings, Folder Style option: the sidebar's folders have no decoration.")
    case .guideLine: String(localized: "Folder style: guide line", defaultValue: "Guide Line", comment: "Settings, Folder Style option: a vertical line in the folder's color beside its tabs in the sidebar.")
    case .cards: String(localized: "Folder style: cards", defaultValue: "Cards", comment: "Settings, Folder Style option: each folder in the sidebar is on a rounded card tinted with its color.")
    }
  }

  /// How far in a folder's entries are, and from the trailing edge.
  var insets: (leading: CGFloat, trailing: CGFloat) {
    switch self {
    case .plain: (SidebarStyle.indent, 0)
    case .guideLine: (26, 0)
    case .cards: (SidebarStyle.indent, 5)
    }
  }
}

extension SidebarNode {
  /// The color of a folder's line or card: its own, or grey. A live folder
  /// has none (the desktop's CanHaveNodeLook()).
  var railColor: Color { (isLiveFolder ? nil : color)?.color ?? .gray }
}

/// A folder's or divider's own icon: a symbol in `color`, or an emoji.
struct NodeGlyph: View {
  let kind: SpaceIcon.Kind
  let color: RGB?

  var body: some View {
    switch kind {
    case .symbol(let glyph):
      Icon(glyph.asset)
        .font(.system(size: 15))
        .foregroundStyle(color?.color ?? Color.primary)
        .opacity(color == nil ? 0.7 : 1)
    case .emoji(let emoji):
      Text(emoji).font(.system(size: 15))
    }
  }
}

/// A divider in the sidebar: its icon, its title, then a line to the end;
/// with neither, only the line.
struct DividerLine: View {
  let node: SidebarNode

  static let height: CGFloat = 34

  var body: some View {
    HStack(spacing: 0) {
      if let icon = SpaceIcon.parse(node.icon) {
        NodeGlyph(kind: icon, color: node.color).fixedSize().padding(.trailing, 7)
      }
      if !node.title.isEmpty {
        Text(node.title)
          .font(.system(size: 13, weight: .semibold))
          .lineLimit(1)
          .opacity(0.55)
          .padding(.trailing, 10)
          // A long title takes the row, down to the line's shortest.
          .layoutPriority(1)
      }
      Rectangle()
        .fill(Color.primary.opacity(0.2))
        .frame(height: 1)
        .frame(minWidth: 16)
    }
    .padding(.horizontal, 12)
    .frame(height: Self.height)
    .contentShape(Rectangle())
    .contentShape(.contextMenuPreview, RoundedRectangle(cornerRadius: SidebarStyle.rowRadius))
    .accessibilityElement(children: .ignore)
    .accessibilityLabel(node.title.isEmpty ? Self.name : node.title)
    .accessibilityIdentifier("SidebarDivider")
  }

  /// What a divider without a title is called.
  static var name: String {
    String(localized: "Divider", comment: "What a sidebar divider (a line between pinned tabs) without a title is called.")
  }
}

extension View {
  /// "New Divider": asks for a title, which may stay empty, and adds the
  /// divider at the end of `parent()`.
  func newDividerAlert(isPresented: Binding<Bool>, in parent: @escaping () -> SidebarNode?) -> some View {
    modifier(NewDividerAlert(isPresented: isPresented, parent: parent))
  }
}

private struct NewDividerAlert: ViewModifier {
  @Environment(AppModel.self) private var app
  @Binding var isPresented: Bool
  let parent: () -> SidebarNode?
  @State private var title = ""

  func body(content: Content) -> some View {
    content.alert("New Divider", isPresented: $isPresented) {
      TextField("Title (optional)", text: $title)
      Button("Cancel", role: .cancel) { title = "" }
      Button("Add") {
        let name = title.trimmingCharacters(in: .whitespacesAndNewlines)
        title = ""
        guard let parent = parent() else { return }
        withAnimation(SidebarStyle.motion) { _ = app.store.addDivider(title: name, to: parent) }
      }
    }
  }
}

/// "Icon and Color…" of a folder or divider: the palette, any other color,
/// icons, and behind the last two tiles every symbol and any emoji. What
/// changes shows (and syncs) at once.
struct NodeLookEditor: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  let nodeID: String

  @State private var pickingGlyph = false
  @State private var typingEmoji = false
  /// The color well's, sent to the store at most every 50 ms (as
  /// ThemeEditor): a drag in it changes it all the time.
  @State private var picked: RGB?
  @State private var pushing: Task<Void, Never>?

  /// The icons shown first; "…" has them all.
  private static let glyphs = [
    "chat", "work", "person", "code", "database", "graduation", "book", "map", "home", "music", "video", "camera",
    "globe", "bolt",
  ].compactMap(SpaceGlyphs.named)

  var body: some View {
    NavigationStack {
      ScrollView {
        if let node = app.store.node(id: nodeID) {
          VStack(spacing: 8) {
            colors(node)
            icons(node)
          }
          .padding(.horizontal, 16)
          .padding(.bottom, 16)
        }
      }
      .navigationTitle(title)
      .navigationBarTitleDisplayMode(.inline)
      .toolbar {
        ToolbarItem(placement: .confirmationAction) {
          Button("Done") { dismiss() }.accessibilityIdentifier("NodeLookDone")
        }
      }
    }
    .presentationDetents([.medium, .large])
    .presentationDragIndicator(.visible)
    // Gone, here or on another device: nothing left to edit.
    .onChange(of: app.store.node(id: nodeID) == nil) { _, gone in
      if gone { dismiss() }
    }
    .onDisappear { push() }
  }

  private var title: String {
    let title = app.store.node(id: nodeID)?.title ?? ""
    return title.isEmpty ? DividerLine.name : title
  }

  // MARK: Color

  private func colors(_ node: SidebarNode) -> some View {
    let shown = picked ?? node.color
    return CardSection(String(localized: "Color")) {
      HStack(spacing: 0) {
        swatch(
          String(localized: "Folder color: none", defaultValue: "None", comment: "Sidebar folder's or divider's color: it has none."),
          selected: shown == nil
        ) {
          NoneSign().foregroundStyle(Color.primary.opacity(0.5))
        } pick: { set(node, nil) }
        ForEach(SpaceColor.folderColors, id: \.self) { color in
          swatch(color.name, selected: shown == color.rgb) {
            Circle().fill(color.rgb?.color ?? .gray)
          } pick: { set(node, color.rgb) }
        }
      }
      .padding(.horizontal, 6)
      .padding(.vertical, 4)
      ColorPicker(
        selection: Binding(
          get: { shown?.color ?? SpaceTheme.greyAccent },
          set: { color in
            picked = RGB(color)
            guard pushing == nil else { return }
            pushing = Task { @MainActor in
              try? await Task.sleep(for: .milliseconds(50))
              if !Task.isCancelled { push() }
            }
          }),
        supportsOpacity: false
      ) {
        Text("Any Color").font(.system(size: 16, weight: .medium))
      }
      .padding(.horizontal, 14)
      .frame(minHeight: 50)
      .overlay(alignment: .top) { Rectangle().fill(.separator).frame(height: 1 / 3) }
    }
  }

  private func swatch<Fill: View>(
    _ name: String, selected: Bool, @ViewBuilder fill: () -> Fill, pick: @escaping () -> Void
  ) -> some View {
    Button(action: pick) {
      fill()
        .frame(width: 26, height: 26)
        .padding(3)
        .overlay(Circle().strokeBorder(Color.primary.opacity(selected ? 0.7 : 0), lineWidth: 2))
        .frame(maxWidth: .infinity, minHeight: 44)
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .accessibilityLabel(name)
    .accessibilityAddTraits(selected ? .isSelected : [])
  }

  private func set(_ node: SidebarNode, _ color: RGB?) {
    pushing?.cancel()
    pushing = nil
    picked = nil
    app.store.setColor(node, color)
  }

  /// Gives the node the well's color.
  private func push() {
    pushing?.cancel()
    pushing = nil
    guard let color = picked else { return }
    picked = nil
    if let node = app.store.node(id: nodeID) { app.store.setColor(node, color) }
  }

  // MARK: Icon

  private func icons(_ node: SidebarNode) -> some View {
    let current = SpaceIcon.parse(node.icon)
    let accent = (picked ?? node.color)?.color ?? .accentColor
    let glyph: SpaceGlyphs.Glyph? = if case .symbol(let glyph)? = current { glyph } else { nil }
    let emoji: String? = if case .emoji(let emoji)? = current { emoji } else { nil }
    /// Chosen from all of them, and not in the grid: "…" shows it.
    let other = glyph.flatMap { Self.glyphs.contains($0) ? nil : $0 }
    return VStack(alignment: .leading, spacing: 6) {
      Text(String(localized: "Icon", comment: "Section of the sheet that sets a sidebar folder's or divider's icon and color.").uppercased())
        .font(.system(size: 12, weight: .semibold))
        .tracking(0.4)
        .opacity(0.55)
        .padding(.leading, 6)
        .accessibilityAddTraits(.isHeader)
      LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 7), spacing: 8) {
        tile(
          node.isDivider ? String(localized: "No icon", comment: "Onboarding: VoiceOver name of the icon choice that shows the space name's first letter.") : String(localized: "Folder icon", comment: "A sidebar folder's icon: the usual folder."),
          selected: current == nil, accent: accent
        ) {
          if node.isDivider { NoneSign().frame(width: 20, height: 20) } else { Icon("icon.folder") }
        } pick: { app.store.setIcon(node, "") }
        ForEach(Self.glyphs) { glyph in
          tile(glyph.label, selected: current == .symbol(glyph), accent: accent) {
            Icon(glyph.asset)
          } pick: { app.store.setIcon(node, SpaceIcon.value(glyph)) }
        }
        tile(
          String(localized: "More Symbols", comment: "Onboarding: VoiceOver name of the button that opens every space glyph."),
          selected: other != nil, accent: accent
        ) {
          Icon(other?.asset ?? "icon.more")
        } pick: { pickingGlyph = true }
        tile(
          String(localized: "Emoji", comment: "Sheet that sets a sidebar folder's or divider's icon: the button to type an emoji."),
          selected: emoji != nil, accent: accent
        ) {
          Text(emoji ?? "🙂")
        } pick: { typingEmoji = true }
        // The emoji keyboard types into this.
        .background(EmojiField(isTyping: $typingEmoji) { app.store.setIcon(node, "emoji:\($0)") })
      }
    }
    .padding(.top, 10)
    .sheet(isPresented: $pickingGlyph) {
      SpaceGlyphPicker(selected: glyph, accent: accent) { app.store.setIcon(node, SpaceIcon.value($0)) }
    }
  }

  private func tile<Content: View>(
    _ name: String, selected: Bool, accent: Color, @ViewBuilder content: () -> Content, pick: @escaping () -> Void
  ) -> some View {
    Button(action: pick) {
      // Square, as wide as its column.
      Color.clear
        .aspectRatio(1, contentMode: .fit)
        .overlay {
          content()
            .font(.system(size: 17))
            .foregroundStyle(selected ? accent : Color.primary.opacity(0.75))
        }
        .background(
          selected ? AnyShapeStyle(accent.opacity(0.16)) : AnyShapeStyle(cardFill),
          in: RoundedRectangle(cornerRadius: 11, style: .continuous))
        .overlay(
          RoundedRectangle(cornerRadius: 11, style: .continuous).strokeBorder(accent.opacity(selected ? 1 : 0), lineWidth: 2))
        .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .accessibilityLabel(name)
    .accessibilityAddTraits(selected ? .isSelected : [])
  }
}

/// A circle with a line through it: none.
private struct NoneSign: View {
  var body: some View {
    GeometryReader { geo in
      let side = min(geo.size.width, geo.size.height)
      Circle().strokeBorder(lineWidth: 1.5)
      Path { path in
        // Between the circle's edges, at 45 degrees.
        let inset = side * 0.15
        path.move(to: CGPoint(x: inset, y: side - inset))
        path.addLine(to: CGPoint(x: side - inset, y: inset))
      }
      .stroke(lineWidth: 1.5)
    }
  }
}

/// An unseen text field that opens the emoji keyboard while `isTyping`, and
/// takes the first emoji typed.
private struct EmojiField: UIViewRepresentable {
  @Binding var isTyping: Bool
  let pick: (String) -> Void

  final class Field: UITextField {
    // The emoji keyboard, if the user has it; else the usual one.
    override var textInputMode: UITextInputMode? {
      UITextInputMode.activeInputModes.first { $0.primaryLanguage == "emoji" } ?? super.textInputMode
    }
    // Not nil, or the mode above is ignored.
    override var textInputContextIdentifier: String? { "" }
    override func caretRect(for position: UITextPosition) -> CGRect { .zero }
    override var canBecomeFirstResponder: Bool { true }
  }

  final class Coordinator: NSObject, UITextFieldDelegate {
    var parent: EmojiField
    init(_ parent: EmojiField) { self.parent = parent }

    func textField(_ field: UITextField, shouldChangeCharactersIn range: NSRange, replacementString string: String) -> Bool {
      if let emoji = string.first(where: \.isEmoji) {
        parent.pick(String(emoji))
        field.resignFirstResponder()
      }
      return false
    }

    func textFieldShouldReturn(_ field: UITextField) -> Bool {
      field.resignFirstResponder()
      return false
    }

    func textFieldDidEndEditing(_ field: UITextField) { parent.isTyping = false }
  }

  func makeCoordinator() -> Coordinator { Coordinator(self) }

  func makeUIView(context: Context) -> Field {
    let field = Field()
    field.delegate = context.coordinator
    field.tintColor = .clear
    field.textColor = .clear
    field.returnKeyType = .done
    field.autocorrectionType = .no
    field.isAccessibilityElement = false
    return field
  }

  func updateUIView(_ field: Field, context: Context) {
    context.coordinator.parent = self
    if isTyping, !field.isFirstResponder {
      // After this update: becoming the first responder changes state.
      DispatchQueue.main.async { field.becomeFirstResponder() }
    }
  }
}

extension Character {
  /// Shown as an emoji: digits, "#" and the like aren't, though Unicode
  /// lists them.
  var isEmoji: Bool {
    guard let first = unicodeScalars.first else { return false }
    return first.properties.isEmojiPresentation || (first.properties.isEmoji && unicodeScalars.count > 1)
  }
}

extension SpaceIcon {
  /// A space's icon for a menu item, which takes only an image: a symbol or
  /// the name's first letter in the menu's color, or an emoji.
  @MainActor static func menuImage(_ space: Space) -> Image {
    switch parse(space.icon) {
    case .symbol(let glyph): Image(glyph.asset).renderingMode(.template)
    case .emoji(let emoji): draw(emoji, font: .systemFont(ofSize: 19)).renderingMode(.original)
    case nil:
      draw(space.name.first.map { String($0).uppercased() } ?? "•", font: .systemFont(ofSize: 18, weight: .bold))
        .renderingMode(.template)
    }
  }

  /// Text in the middle of a 24 pt image, as large as the icons beside it.
  @MainActor private static func draw(_ text: String, font: UIFont) -> Image {
    let side = CGFloat(24)
    let string = NSAttributedString(string: text, attributes: [.font: font, .foregroundColor: UIColor.black])
    let size = string.size()
    return Image(uiImage: UIGraphicsImageRenderer(size: CGSize(width: side, height: side)).image { _ in
      string.draw(at: CGPoint(x: (side - size.width) / 2, y: (side - size.height) / 2))
    })
  }
}
