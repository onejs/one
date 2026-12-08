import CoreText
import SwiftUI
import UIKit

private final class TextModel: ObservableObject {
  @Published var text: String = ""
  @Published var accessibility = OneNativeAccessibility()
  @Published var swiftStyle = OneNativeStyle()
  var active = false
  var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

}
@objcMembers public final class OneNativeTextView: UIView, OneNativeComposable, OneNativeDirectMeasure {
  public var onSDKEvent: ((String, String) -> Void)?

  private var model = TextModel()
  public var onHeight: ((CGFloat) -> Void)?
  @nonobjc var onContentChange: (() -> Void)?
  @nonobjc var plainText: String? {
    guard model.swiftStyle == OneNativeStyle(), model.accessibility == OneNativeAccessibility() else {
      return nil
    }
    return model.text
  }
  @nonobjc var pickerOption: (tag: String, title: String)? {
    let style = model.swiftStyle
    guard !style.hasBaseStyle, style.sdkModifiers.count == 1, let tag = style.sdkModifiers.first,
      tag.count == 2, tag[0] == "tag", model.accessibility == OneNativeAccessibility()
    else { return nil }
    return (tag[1], model.text)
  }
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<TextContent>>?
  private var directStyle: DirectTextStyle? = DirectTextStyle()
  private var directLabel: UILabel?
  private var directHeight: CGFloat?
  private var directContentSizeCategory: UIContentSizeCategory?
  private var directDirty = true
  private var lastDirectBounds = CGSize.zero
  private var lastDirectRTL = false
  public override init(frame: CGRect) { super.init(frame: frame) }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      onContentChange?()
      syncLabelAccessibility()
    }
  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      directStyle = DirectTextStyle(next)
      directContentSizeCategory = nil
      directDirty = true
      setNeedsLayout()
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
      onContentChange?()
    }
  }
  public func configure(_ text: String) {
    if model.text != text {
      model.text = text
      directDirty = true
      onContentChange?()
      setNeedsLayout()
    }
  }


  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(TextContent(model: model)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach(); controller = nil
    removeDirectLabel()
    compositionParent = parent
    bindCallbacks()
    model.active = parent.compositionActive
  }
  public func decompose() {
    compositionParent = nil
    model.active = false
    directDirty = true
    setNeedsLayout()
  }
  public func propagateActive(_ active: Bool) { model.active = active }
  private var directLayoutClean: Bool {
    guard compositionParent == nil, directStyle != nil, !directDirty, directLabel?.superview === self else { return false }
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    return bounds.size == lastDirectBounds && rtl == lastDirectRTL &&
      directContentSizeCategory == traitCollection.preferredContentSizeCategory
  }
  public override func didMoveToWindow() {
    super.didMoveToWindow()
    if window == nil && controller == nil { return }
    if window != nil && directLayoutClean { return }
    updateHost()
  }
  public override func layoutSubviews() {
    super.layoutSubviews()
    if directLayoutClean { return }
    updateHost()
  }
  public override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    if traitCollection.preferredContentSizeCategory != previousTraitCollection?.preferredContentSizeCategory {
      directDirty = true
      setNeedsLayout()
    }
  }
  private func bindCallbacks() {
    model.onSDKEvent = { [weak self] name, value in self?.onSDKEvent?(name, value) }

  }
  private func updateHost() {
    guard compositionParent == nil else { return }
    model.active = false
    guard window != nil else { controller?.hostLeftWindow(self); return }
    if let label = configuredLabel() {
      controller?.detach()
      controller = nil
      let size = measureLabel(label, width: bounds.width)
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      let scale = max(1, traitCollection.displayScale)
      let y = ((bounds.midY - size.height / 2) * scale).rounded() / scale
      let frame = CGRect(x: rtl ? bounds.maxX - size.width : bounds.minX, y: y,
                         width: size.width, height: size.height)
      if label.frame != frame { label.frame = frame }
      if label.superview == nil { addSubview(label) }
      directDirty = false
      lastDirectBounds = bounds.size
      lastDirectRTL = rtl
      if directHeight != size.height {
        directHeight = size.height
        onHeight?(size.height)
      }
      return
    }
    removeDirectLabel()
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(content: TextContent(model: model), onHeight: { [weak self] height in self?.onHeight?(height) }))
    }
    controller?.attach(to: self)
    model.active = controller?.isAttached == true
  }
  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard compositionParent == nil, let label = configuredLabel() else { return nil }
    return measureLabel(label, width: size.width)
  }

  private func measureLabel(_ label: UILabel, width: CGFloat) -> CGSize {
    // an empty SwiftUI Text contributes its placeholder line to the layout.
    if model.text.isEmpty { return CGSize(width: 0, height: 14) }
    guard width > 0 else { return .zero }
    let measured = label.sizeThatFits(CGSize(width: width, height: .greatestFiniteMagnitude))
    return CGSize(width: min(width, measured.width), height: measured.height)
  }

  private func configuredLabel() -> UILabel? {
    guard let style = directStyle else { return nil }
    let label: UILabel
    if let directLabel {
      label = directLabel
    } else {
      label = UILabel()
      directLabel = label
      syncLabelAccessibility()
    }
    if directContentSizeCategory != traitCollection.preferredContentSizeCategory {
      label.font = style.font(compatibleWith: traitCollection)
      label.textColor = style.color
      label.numberOfLines = style.lineLimit
      label.lineBreakMode = style.truncation
      directContentSizeCategory = traitCollection.preferredContentSizeCategory
    }
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    let alignment = style.alignment == "center" ? NSTextAlignment.center
      : (style.alignment == "trailing") != rtl ? .right : .left
    if label.textAlignment != alignment { label.textAlignment = alignment }
    if label.text != model.text {
      label.text = model.text
      syncLabelAccessibility()
    }
    return label
  }

  private func syncLabelAccessibility() {
    guard let label = directLabel else { return }
    let ax = model.accessibility
    label.isAccessibilityElement = !model.text.isEmpty || !ax.label.isEmpty || !ax.identifier.isEmpty
    label.accessibilityLabel = ax.label.isEmpty ? model.text : ax.label
    label.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
    label.accessibilityValue = ax.value.isEmpty ? nil : ax.value
    label.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
  }

  private func removeDirectLabel() {
    directLabel?.removeFromSuperview()
    directLabel = nil
    directHeight = nil
    directContentSizeCategory = nil
    directDirty = true
    lastDirectBounds = .zero
    lastDirectRTL = false
  }

  public func reset() {
    onContentChange = nil
    compositionParent = nil
    model.active = false; model.onSDKEvent = nil
    controller?.detach(); controller = nil; model = TextModel()
    removeDirectLabel()
    directStyle = DirectTextStyle()
  }
}

struct DirectTextStyle {
  var pointSize: CGFloat?
  var textStyle: UIFont.TextStyle?
  var weight: UIFont.Weight?
  var design: UIFontDescriptor.SystemDesign?
  var color: UIColor = .label
  var truncation: NSLineBreakMode = .byTruncatingTail
  var lineLimit = 0
  var alignment = "leading"
  var monospacedDigit = false

  init() {}

  init?(_ style: OneNativeStyle) {
    guard !style.hasReactiveFontOrFrame else { return nil }
    if let size = style.fontSize, !size.isFinite || size <= 0 { return nil }
    var remaining = style
    remaining.fontSize = nil
    remaining.textStyle = nil
    remaining.fontWeight = nil
    remaining.fontDesign = nil
    remaining.foregroundStyle = nil
    remaining.sdkModifiers = []
    guard remaining == OneNativeStyle() else { return nil }

    pointSize = style.fontSize ?? (style.textStyle == nil && (style.fontWeight != nil || style.fontDesign != nil)
      ? UIFont.buttonFontSize : nil)
    color = style.foregroundStyle ?? .label
    if pointSize == nil, let name = style.textStyle {
      switch OneNativeStyle.resolveTextStyle(name) {
      case .largeTitle: textStyle = .largeTitle
      case .title: textStyle = .title1
      case .title2: textStyle = .title2
      case .title3: textStyle = .title3
      case .headline: textStyle = .headline
      case .subheadline: textStyle = .subheadline
      case .body: textStyle = .body
      case .callout: textStyle = .callout
      case .footnote: textStyle = .footnote
      case .caption: textStyle = .caption1
      case .caption2: textStyle = .caption2
      default: return nil
      }
    }
    if let name = style.fontWeight {
      switch OneNativeStyle.resolveWeight(name) {
      case .ultraLight: weight = .ultraLight
      case .thin: weight = .thin
      case .light: weight = .light
      case .regular: weight = .regular
      case .medium: weight = .medium
      case .semibold: weight = .semibold
      case .bold: weight = .bold
      case .heavy: weight = .heavy
      case .black: weight = .black
      default: return nil
      }
    }
    if let name = style.fontDesign {
      switch OneNativeStyle.resolveDesign(name) {
      case .default: design = .default
      case .serif: design = .serif
      case .rounded: design = .rounded
      case .monospaced: design = .monospaced
      @unknown default: return nil
      }
    }
    for modifier in style.sdkModifiers {
      switch (modifier[0], modifier[1]) {
      case ("lineLimitWithOptionalInt", "null"): lineLimit = 0
      case ("lineLimitWithOptionalInt", let value):
        guard let count = Int(value), count > 0 else { return nil }
        lineLimit = count
      case ("truncationMode", "head"): truncation = .byTruncatingHead
      case ("truncationMode", "middle"): truncation = .byTruncatingMiddle
      case ("truncationMode", "tail"): truncation = .byTruncatingTail
      case ("multilineTextAlignmentWithTextAlignment", let value) where ["leading", "center", "trailing"].contains(value):
        alignment = value
      case ("monospacedDigit", "true"): monospacedDigit = true
      case ("monospacedDigit", "false"): break
      case ("monospaced", "true"): design = .monospaced
      case ("monospaced", "false"): break
      case ("foregroundColor", let value):
        color = OneNativeStyle.resolveSDKColor(value, modifier: "foregroundColor").map { UIColor($0) } ?? .label
      default: return nil
      }
    }
  }

  func font(compatibleWith traits: UITraitCollection) -> UIFont {
    let font: UIFont
    if let size = pointSize {
      font = .systemFont(ofSize: size, weight: weight ?? .regular)
    } else {
      let preferred = UIFont.preferredFont(forTextStyle: textStyle ?? .body, compatibleWith: traits)
      font = weight.map { .systemFont(ofSize: preferred.pointSize, weight: $0) } ?? preferred
    }
    var descriptor = font.fontDescriptor
    if let design, let designed = descriptor.withDesign(design) { descriptor = designed }
    if monospacedDigit {
      descriptor = descriptor.addingAttributes([
        .featureSettings: [[
          UIFontDescriptor.FeatureKey.type: kNumberSpacingType,
          UIFontDescriptor.FeatureKey.selector: kMonospacedNumbersSelector
        ]]
      ])
    }
    return descriptor == font.fontDescriptor ? font : UIFont(descriptor: descriptor, size: font.pointSize)
  }
}
private struct TextContent: View {
  @ObservedObject var model: TextModel
  var body: some View {
    Text(verbatim: model.text)
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
