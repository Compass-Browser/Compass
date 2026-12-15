import SwiftUI
import UIKit

// Compass's UI icons are Solar's (docs/design/ios.md, "Icons"): image sets in
// Assets.xcassets/Solar that tools/solar_icons.py writes from
// ui/solar_icons/ios.json. "icon.<name>" is the Linear style; "icon.<name>.fill"
// the Bold one, for a selected or active state. They're template images, so
// foregroundStyle and tint color them as they did SF Symbols. The space
// glyphs users pick are Solar too: "space.<name>" (SpaceGlyphs, SpaceIcon).

/// A Solar icon sized like the SF Symbol it replaced: a square as tall as a
/// line of the environment's font, so `.font`, Dynamic Type and the text
/// beside it size it (an image from a catalog doesn't follow the font).
/// It sits on the text's baseline in a `.firstTextBaseline` stack.
struct Icon: View {
  let name: String

  init(_ name: String) { self.name = name }

  var body: some View {
    LineSquare {
      Text(verbatim: "M").hidden().accessibilityHidden(true)
      Image(decorative: name).renderingMode(.template).resizable().scaledToFit()
    }
  }
}

/// Sizes itself to a square as tall as its first subview (the hidden line of
/// text) and fills it with the second. Baselines come from the text.
private struct LineSquare: Layout {
  func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
    let side = subviews.first?.sizeThatFits(.unspecified).height ?? 0
    return CGSize(width: side, height: side)
  }

  func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
    guard subviews.count == 2 else { return }
    subviews[0].place(at: CGPoint(x: bounds.midX, y: bounds.midY), anchor: .center, proposal: .unspecified)
    subviews[1].place(at: bounds.origin, proposal: ProposedViewSize(bounds.size))
  }
}

extension View {
  /// What `.symbolEffect(.pulse, isActive:)` did for a symbol: the view
  /// fades out and back in while active.
  @ViewBuilder func iconPulse(isActive: Bool = true) -> some View {
    if isActive {
      phaseAnimator([1.0, 0.3]) { view, opacity in view.opacity(opacity) } animation: { _ in .easeInOut(duration: 0.7) }
    } else {
      self
    }
  }

  /// What `.symbolEffect(.bounce, value:)` did for a symbol: a quick spring
  /// up and back each time `value` changes.
  func iconBounce<V: Equatable>(value: V) -> some View {
    keyframeAnimator(initialValue: 1.0, trigger: value) { view, scale in
      view.scaleEffect(scale)
    } keyframes: { _ in
      SpringKeyframe(1.25, duration: 0.15)
      SpringKeyframe(1.0, duration: 0.35)
    }
  }
}

/// `Icon`, for constraints inside types with their own `Icon` parameter.
typealias InlineIcon = Icon

/// Labels in text (rows, captions, buttons in a sheet, empty states): the
/// icon follows the font, as the symbol did. Not in menus: they show only
/// an Image, so menu items take `Label(_:icon:)`.
extension Label where Title == Text, Icon == InlineIcon {
  init(_ titleKey: LocalizedStringKey, inlineIcon: String) {
    self.init { Text(titleKey) } icon: { InlineIcon(inlineIcon) }
  }

  @_disfavoredOverload
  init<S: StringProtocol>(_ title: S, inlineIcon: String) {
    self.init { Text(title) } icon: { InlineIcon(inlineIcon) }
  }
}

/// An empty state's icon (ContentUnavailableView), as large as the system
/// draws a symbol there.
struct UnavailableIcon: View {
  let name: String

  var body: some View {
    Icon(name).font(.system(size: 48))
  }
}

extension Label where Title == Text, Icon == UnavailableIcon {
  init(_ titleKey: LocalizedStringKey, unavailableIcon: String) {
    self.init { Text(titleKey) } icon: { UnavailableIcon(name: unavailableIcon) }
  }
}

extension ContentUnavailableView where Label == SwiftUI.Label<Text, UnavailableIcon>, Description == Text?, Actions == EmptyView {
  init(_ titleKey: LocalizedStringKey, icon: String, description: Text? = nil) {
    self.init { SwiftUI.Label(titleKey, unavailableIcon: icon) } description: { description }
  }
}

// Labels, buttons and menus with an icon in a menu, list or toolbar: the
// image at its natural 24 pt (menus take only an Image, not a custom view).

extension Label where Title == Text, Icon == Image {
  init(_ titleKey: LocalizedStringKey, icon: String) {
    self.init(titleKey, image: icon)
  }

  @_disfavoredOverload
  init<S: StringProtocol>(_ title: S, icon: String) {
    self.init(title, image: icon)
  }
}

extension Button where Label == SwiftUI.Label<Text, Image> {
  init(_ titleKey: LocalizedStringKey, icon: String, role: ButtonRole? = nil, action: @escaping () -> Void) {
    self.init(role: role, action: action) { SwiftUI.Label(titleKey, image: icon) }
  }

  @_disfavoredOverload
  init<S: StringProtocol>(_ title: S, icon: String, role: ButtonRole? = nil, action: @escaping () -> Void) {
    self.init(role: role, action: action) { SwiftUI.Label(title, image: icon) }
  }
}

extension Menu where Label == SwiftUI.Label<Text, Image> {
  init(_ titleKey: LocalizedStringKey, icon: String, @ViewBuilder content: () -> Content) {
    self.init(content: content) { SwiftUI.Label(titleKey, image: icon) }
  }

  @_disfavoredOverload
  init<S: StringProtocol>(_ title: S, icon: String, @ViewBuilder content: () -> Content) {
    self.init(content: content) { SwiftUI.Label(title, image: icon) }
  }
}

extension Toggle where Label == SwiftUI.Label<Text, Image> {
  init(_ titleKey: LocalizedStringKey, icon: String, isOn: Binding<Bool>) {
    self.init(isOn: isOn) { SwiftUI.Label(titleKey, image: icon) }
  }
}

extension UIImage {
  /// A Solar icon for UIKit (context menus, UIActions): template, 24 pt.
  static func icon(_ name: String) -> UIImage? {
    UIImage(named: name)?.withRenderingMode(.alwaysTemplate)
  }
}
