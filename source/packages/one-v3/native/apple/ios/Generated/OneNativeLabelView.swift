import Observation
import SwiftUI
import UIKit

@Observable private final class LabelModel {
  var label: String = ""
  var systemImage: String = ""
  var accessibility = OneNativeAccessibility()
  var swiftStyle = OneNativeStyle()
  @ObservationIgnored var active = false
  @ObservationIgnored var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

}
@objcMembers public final class OneNativeLabelView: UIView, OneNativeComposable, OneNativeDirectMeasure {
  public var onSDKEvent: ((String, String) -> Void)?

  private var model = LabelModel()
  public var onHeight: ((CGFloat) -> Void)?
  @nonobjc var onContentChange: (() -> Void)?
  @nonobjc var buttonLabel: (title: String, systemImage: String)? {
    guard model.swiftStyle == OneNativeStyle(), model.accessibility == OneNativeAccessibility() else { return nil }
    return (NSLocalizedString(model.label, comment: ""), model.systemImage)
  }
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<LabelContent>>?
  private var directStyle: DirectLabelStyle? = DirectLabelStyle(OneNativeStyle())
  private var directLabel: DirectNativeLabel?
  private var labelNeedsConfiguration = true
  private var directHeight: CGFloat?
  public override init(frame: CGRect) {
    super.init(frame: frame)
    registerForTraitChanges([UITraitPreferredContentSizeCategory.self, UITraitLayoutDirection.self]) {
      (view: OneNativeLabelView, _) in
      view.labelNeedsConfiguration = true
      view.setNeedsLayout()
    }
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      directLabel?.updateAccessibility(next, title: localizedTitle)
      onContentChange?()
    }
  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      directStyle = DirectLabelStyle(next)
      labelNeedsConfiguration = true
      setNeedsLayout()
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
      onContentChange?()
    }
  }
  public func configure(_ label: String, systemImage: String) {
    guard model.label != label || model.systemImage != systemImage else { return }
    if model.label != label { model.label = label }
    if model.systemImage != systemImage { model.systemImage = systemImage }
    labelNeedsConfiguration = true
    setNeedsLayout()
    onContentChange?()
  }


  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(LabelContent(model: model)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach(); controller = nil
    removeDirectLabel()
    compositionParent = parent
    bindCallbacks()
    model.active = parent.compositionActive
  }
  public func decompose() { compositionParent = nil; model.active = false; setNeedsLayout() }
  public func propagateActive(_ active: Bool) { model.active = active }
  public override func didMoveToWindow() { super.didMoveToWindow(); updateHost() }
  public override func layoutSubviews() { super.layoutSubviews(); updateHost() }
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
      if label.superview == nil { addSubview(label) }
      let size = label.measure(width: bounds.width)
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      label.frame = CGRect(x: rtl ? bounds.maxX - size.width : bounds.minX,
                           y: bounds.midY - size.height / 2, width: size.width, height: size.height)
      if directHeight != size.height {
        directHeight = size.height
        onHeight?(size.height)
      }
      return
    }
    removeDirectLabel()
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(content: LabelContent(model: model), onHeight: { [weak self] height in self?.onHeight?(height) }))
    }
    controller?.attach(to: self)
    model.active = controller?.isAttached == true
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard compositionParent == nil, let label = configuredLabel() else { return nil }
    return label.measure(width: size.width)
  }

  @nonobjc private var localizedTitle: String { NSLocalizedString(model.label, comment: "") }

  private func configuredLabel() -> DirectNativeLabel? {
    guard let style = directStyle else { return nil }
    let label = directLabel ?? DirectNativeLabel()
    directLabel = label
    if labelNeedsConfiguration {
      labelNeedsConfiguration = false
      let title = localizedTitle
      label.configure(title: title, symbol: model.systemImage, style: style, traits: traitCollection,
                      rtl: effectiveUserInterfaceLayoutDirection == .rightToLeft)
      label.updateAccessibility(model.accessibility, title: title)
    }
    return label
  }

  private func removeDirectLabel() {
    directLabel?.removeFromSuperview()
    directLabel = nil
    directHeight = nil
    labelNeedsConfiguration = true
  }

  public func reset() {
    onContentChange = nil
    compositionParent = nil
    model.active = false; model.onSDKEvent = nil
    controller?.detach(); controller = nil; model = LabelModel()
    removeDirectLabel()
    directStyle = DirectLabelStyle(OneNativeStyle())
  }
}

private struct DirectLabelStyle {
  let text: DirectTextStyle
  let showsTitle: Bool
  let showsSymbol: Bool

  init?(_ style: OneNativeStyle) {
    var textStyle = style
    var labelStyle = "automatic"
    textStyle.sdkModifiers.removeAll { modifier in
      guard modifier[0] == "labelStyle",
            ["automatic", "titleAndIcon", "titleOnly", "iconOnly"].contains(modifier[1]) else { return false }
      labelStyle = modifier[1]
      return true
    }
    guard let text = DirectTextStyle(textStyle) else { return nil }
    self.text = text
    showsTitle = labelStyle != "iconOnly"
    showsSymbol = labelStyle != "titleOnly"
  }
}

private final class DirectNativeLabel: UIView {
  private let titleLabel = UILabel()
  private let imageView = UIImageView()
  private var symbolName = ""

  init() {
    super.init(frame: .zero)
    isAccessibilityElement = true
    isUserInteractionEnabled = false
    titleLabel.isAccessibilityElement = false
    imageView.isAccessibilityElement = false
    addSubview(imageView)
    addSubview(titleLabel)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  func configure(title: String, symbol: String, style: DirectLabelStyle, traits: UITraitCollection, rtl: Bool) {
    let font = style.text.font(compatibleWith: traits)
    let name = style.showsSymbol ? symbol : ""
    if symbolName != name || titleLabel.font != font {
      symbolName = name
      imageView.image = name.isEmpty ? nil : DirectSymbolStyle.cachedImage(
        named: name,
        variableValue: nil,
        configuration: UIImage.SymbolConfiguration(font: font),
        template: false
      )
    }
    titleLabel.font = font
    titleLabel.text = style.showsTitle ? title : nil
    titleLabel.numberOfLines = style.text.lineLimit
    titleLabel.lineBreakMode = style.text.truncation
    titleLabel.textAlignment = style.text.alignment == "center" ? .center
      : (style.text.alignment == "trailing") != rtl ? .right : .left
    titleLabel.textColor = style.text.color
    imageView.tintColor = style.text.color
    setNeedsLayout()
  }

  func updateAccessibility(_ accessibility: OneNativeAccessibility, title: String) {
    isAccessibilityElement = !title.isEmpty || !accessibility.label.isEmpty || !accessibility.identifier.isEmpty
    accessibilityLabel = accessibility.label.isEmpty ? title : accessibility.label
    accessibilityHint = accessibility.hint.isEmpty ? nil : accessibility.hint
    accessibilityValue = accessibility.value.isEmpty ? nil : accessibility.value
    accessibilityIdentifier = accessibility.identifier.isEmpty ? nil : accessibility.identifier
    accessibilityTraits = titleLabel.text == nil ? .image : .staticText
  }

  private func contentFrames(width: CGFloat) -> (icon: CGRect, title: CGRect) {
    let icon = imageView.image?.size ?? .zero
    let gap: CGFloat = icon.width > 0 && titleLabel.text?.isEmpty == false ? 8 : 0
    let available = max(0, width - icon.width - gap)
    var title = titleLabel.text?.isEmpty == false && available > 0
      ? titleLabel.sizeThatFits(CGSize(width: available, height: .greatestFiniteMagnitude)) : .zero
    title.width = min(title.width, available)
    // a SwiftUI label sets its symbol and title on one baseline
    var drop: CGFloat = 0
    if gap > 0, let baseline = imageView.image?.baselineOffsetFromBottom {
      let scale = traitCollection.displayScale
      drop = icon.height - baseline - (titleLabel.font.ascender * scale).rounded() / scale
    }
    return (CGRect(origin: CGPoint(x: 0, y: max(0, -drop)), size: icon),
            CGRect(origin: CGPoint(x: icon.width + gap, y: max(0, drop)), size: title))
  }

  func measure(width: CGFloat) -> CGSize {
    let (icon, title) = contentFrames(width: width)
    return CGSize(width: title.maxX, height: max(icon.maxY, title.maxY))
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    let (icon, title) = contentFrames(width: bounds.width)
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    func place(_ frame: CGRect) -> CGRect {
      CGRect(x: rtl ? bounds.maxX - frame.maxX : bounds.minX + frame.minX, y: bounds.minY + frame.minY,
             width: frame.width, height: frame.height)
    }
    imageView.frame = place(icon)
    titleLabel.frame = place(title)
  }
}

private struct LabelContent: View {
  let model: LabelModel
  var body: some View {
    Label(LocalizedStringKey(model.label), systemImage: model.systemImage)
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
