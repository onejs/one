import SwiftUI
import UIKit

protocol OneNativeButtonLabel: AnyObject {
  var onContentChange: (() -> Void)? { get set }
}

extension OneNativeTextView: OneNativeButtonLabel {}
extension OneNativeImageView: OneNativeButtonLabel {}
extension OneNativeLabelView: OneNativeButtonLabel {}

struct OneNativeButtonSymbol: Equatable {
  var name: String
  var variableValue: Double? = nil
  var pointSize: CGFloat? = nil
  var weight: UIImage.SymbolWeight? = nil
  var color: UIColor? = nil
}

private struct DirectButtonAppearance: Equatable {
  var style = "automatic"
  var isEnabled = true
  var title: String?
  var symbol: OneNativeButtonSymbol?
  var tint: UIColor?
  var role: UIButton.Role
  var size: CGSize?

  func symbolConfiguration() -> UIImage.SymbolConfiguration? {
    guard let symbol else { return nil }
    if let pointSize = symbol.pointSize {
      return UIImage.SymbolConfiguration(
        pointSize: pointSize, weight: symbol.weight ?? .regular, scale: .medium
      )
    }
    let scale = UIImage.SymbolConfiguration(scale: .medium)
    return symbol.weight.map { scale.applying(UIImage.SymbolConfiguration(weight: $0)) } ?? scale
  }

  func configuration(symbolImage: UIImage? = nil, resolveSymbolSync: Bool = true) -> UIButton.Configuration {
    var configuration: UIButton.Configuration
    switch style {
    case "borderedProminent":
      configuration = .filled()
      configuration.baseBackgroundColor = role == .destructive ? .systemRed : tint
    #if ONE_IOS_26_SDK
    case "glass":
      if #available(iOS 26, *) { configuration = .glass() }
      else { preconditionFailure("glass buttons require iOS 26") }
    case "glassProminent":
      if #available(iOS 26, *) { configuration = .prominentGlass() }
      else { preconditionFailure("glass buttons require iOS 26") }
    #endif
    default:
      configuration = .plain()
      configuration.contentInsets = .zero
      configuration.baseForegroundColor = style == "plain" ? .label : (role == .destructive ? .systemRed : tint)
    }
    configuration.title = title
    configuration.titleAlignment = .center
    if let symbol, let imageConfiguration = symbolConfiguration() {
      configuration.image = resolveSymbolSync
        ? DirectSymbolStyle.cachedImage(
            named: symbol.name,
            variableValue: symbol.variableValue,
            configuration: imageConfiguration
          )
        : symbolImage
      configuration.preferredSymbolConfigurationForImage = imageConfiguration
      if let color = symbol.color { configuration.baseForegroundColor = color }
      if title != nil { configuration.imagePadding = 8 }
    }
    return configuration
  }
}

private final class ButtonModel: ObservableObject {
  @Published var buttonRole: String = ""
  var onHeight: ((CGFloat) -> Void)?
  @Published var accessibility = OneNativeAccessibility()
  var active = false
  var onAction: ((Int) -> Void)?
  private var actionCount = 0

  func action() {
    guard active else { return }
    actionCount += 1
    onAction?(actionCount)
  }
}

private struct ButtonContent: View {
  @ObservedObject var model: ButtonModel
  @ObservedObject var children: OneNativeChildren
  @ObservedObject var style: OneNativeContainerStyle
  let standalone: Bool

  var body: some View {
    Button(role: oneNativeButtonButtonRole(model.buttonRole), action: { model.action() }, label: {
      HStack(spacing: 0) {
        ForEach(children.items) { child in child.content }
      }
    })
    .oneNativeAccessibility(model.accessibility)
    .frame(maxWidth: standalone ? .infinity : nil, alignment: .leading)
    .oneNativeContainerStyle(style)
    .oneNativeMeasured(standalone, model.onHeight)
  }
}

private func oneNativeButtonButtonRole(_ value: String) -> SwiftUI.ButtonRole? {
  switch value {
  case "": return nil
  case "destructive": return SwiftUI.ButtonRole.destructive
  case "cancel": return SwiftUI.ButtonRole.cancel
  case "confirm":    if #available(iOS 26, *) { return SwiftUI.ButtonRole.confirm }
    preconditionFailure("OneNativeButton buttonRole confirm requires iOS 26")
  case "close":    if #available(iOS 26, *) { return SwiftUI.ButtonRole.close }
    preconditionFailure("OneNativeButton buttonRole close requires iOS 26")
  default: preconditionFailure("invalid OneNativeButton buttonRole: \(value)")
  }
}

@objcMembers
public final class OneNativeButtonView: OneNativeContainerView, OneNativeDirectMeasure {
  public var onAction: ((Int) -> Void)?
  public var onMeasure: ((CGFloat) -> Void)?
  private let model: ButtonModel
  private var directButton: UIButton?
  private var appliedAppearance: DirectButtonAppearance?
  private weak var labelView: OneNativeButtonLabel?
  private var lastHeight: CGFloat?
  private var directDirty = true
  private var lastButtonBounds = CGSize.zero
  private var symbolRequestToken: UInt64 = 0

  public init() {
    let model = ButtonModel()
    self.model = model
    super.init(styled: { children, style, standalone in
      AnyView(ButtonContent(model: model, children: children, style: style, standalone: standalone))
    })
    model.onAction = { [weak self] count in self?.onAction?(count) }
    model.onHeight = { [weak self] height in self?.onMeasure?(height) }
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configure(buttonRole: String) {
    if model.buttonRole != buttonRole {
      model.buttonRole = buttonRole
      directDirty = true
      setNeedsLayout()
    }
  }

  public override func setActive(_ active: Bool) { model.active = active }

  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      syncButtonAccessibility()
    }
  }

  private func directAppearance() -> DirectButtonAppearance? {
    let title: String?
    var symbol: OneNativeButtonSymbol? = nil
    switch onlyComposedChild {
    case let text as OneNativeTextView:
      guard let plainText = text.plainText else { return nil }
      title = plainText
    case let image as OneNativeImageView:
      guard let imageSymbol = image.buttonSymbol else { return nil }
      title = nil
      symbol = imageSymbol
    case let label as OneNativeLabelView:
      guard let content = label.buttonLabel else { return nil }
      title = content.title
      symbol = OneNativeButtonSymbol(name: content.systemImage)
    default:
      return nil
    }
    guard title?.contains(where: \.isNewline) != true else { return nil }
    let role: UIButton.Role
    switch model.buttonRole {
    case "": role = .normal
    case "destructive": role = .destructive
    case "cancel": role = .cancel
    case "confirm":
      guard #available(iOS 26, *) else { return nil }
      role = .primary
    default: return nil
    }
    var base = style.swiftStyle
    guard !base.hasReactiveFontOrFrame else { return nil }
    let tint = base.tint
    base.tint = nil
    var size: CGSize?
    if symbol != nil, title == nil {
      if let pointSize = base.fontSize {
        guard pointSize.isFinite, pointSize > 0 else { return nil }
        if symbol?.pointSize == nil { symbol?.pointSize = pointSize }
      }
      if let fontWeight = base.fontWeight {
        guard let weight = DirectSymbolStyle.weight(fontWeight) else { return nil }
        if symbol?.weight == nil { symbol?.weight = weight }
      }
      if symbol?.color == nil { symbol?.color = base.foregroundStyle }
      if let width = base.width, let height = base.height {
        guard width.isFinite, height.isFinite, width > 0, height > 0 else { return nil }
        size = CGSize(width: width, height: height)
        base.width = nil
        base.height = nil
      }
      base.fontSize = nil
      base.fontWeight = nil
      base.foregroundStyle = nil
    }
    let modifiers = base.sdkModifiers
    base.sdkModifiers = []
    guard base == OneNativeStyle() else { return nil }
    var next = DirectButtonAppearance(title: title, symbol: symbol, tint: tint, role: role, size: size)
    for modifier in modifiers {
      guard modifier.count == 2 else { return nil }
      let value = modifier[1]
      switch modifier[0] {
      case "disabled" where value == "true" || value == "false":
        if value == "true" { next.isEnabled = false }
      case "buttonStyle":
        next.style = value
      case "contentShape" where symbol != nil && title == nil && value == "rect":
        break
      case "frameWithWidthAndHeightAndAlignment" where symbol != nil && title == nil && next.size == nil:
        guard let frame = DirectSymbolStyle.fixedFrame(value), frame.alignment == .center else { return nil }
        next.size = frame.size
      default:
        return nil
      }
    }
    switch next.style {
    case "plain", "automatic":
      break
    case "borderedProminent" where next.isEnabled:
      break
    #if ONE_IOS_26_SDK
    case "glass", "glassProminent":
      guard #available(iOS 26, *) else { return nil }
    #endif
    default:
      return nil
    }
    return next
  }

  public override func didMoveToWindow() {
    // fabric attaches the view before assigning the layout box.
    if window != nil && bounds.width == 0 { setNeedsLayout() }
    else { super.didMoveToWindow() }
  }

  override func updateHost() {
    guard !isComposedInParent else {
      super.updateHost()
      return
    }
    guard window != nil else {
      if directButton != nil {
        propagateActive(false)
        return
      }
      super.updateHost()
      return
    }
    if !directDirty && directButton?.superview === self && bounds.size == lastButtonBounds {
      propagateActive(true)
      return
    }
    let nextLabel = onlyComposedChild as? OneNativeButtonLabel
    if nextLabel !== labelView {
      stopObservingLabel()
      labelView = nextLabel
      nextLabel?.onContentChange = { [weak self] in
        self?.directDirty = true
        self?.setNeedsLayout()
      }
    }
    if let appearance = directAppearance() {
      let button = button(for: appearance)
      let size = appearance.size ?? button.intrinsicContentSize
      if size.width <= bounds.width {
        detachHostController()
        let alignLeading =
          (appearance.style == "borderedProminent" || appearance.style == "automatic"
            || appearance.style == "plain") && appearance.size == nil
        let intrinsicWidth = alignLeading || appearance.size != nil
        let width = intrinsicWidth ? size.width : bounds.width
        let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
        let leading = rtl ? bounds.maxX - width : bounds.minX
        let frame = CGRect(
          x: alignLeading ? leading : bounds.midX - width / 2,
          y: bounds.midY - size.height / 2, width: width, height: size.height
        )
        if button.frame != frame { button.frame = frame }
        if button.superview == nil { addSubview(button) }
        directDirty = false
        lastButtonBounds = bounds.size
        propagateActive(true)
        if size.height != lastHeight {
          lastHeight = size.height
          onMeasure?(size.height)
        }
        return
      }
      button.removeFromSuperview()
      lastHeight = nil
      directDirty = true
    } else {
      removeButton()
    }
    super.updateHost()
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard !isComposedInParent, let appearance = directAppearance() else { return nil }
    let intrinsic = appearance.size ?? button(for: appearance).intrinsicContentSize
    guard intrinsic.width <= size.width else { return nil }
    return intrinsic
  }

  private func button(for appearance: DirectButtonAppearance) -> UIButton {
    let button: UIButton
    if let existing = directButton {
      button = existing
    } else {
      button = UIButton(type: .system)
      button.addTarget(self, action: #selector(didPress), for: .primaryActionTriggered)
      directButton = button
    }
    if appliedAppearance != appearance {
      symbolRequestToken &+= 1
      button.role = appearance.role
      button.isEnabled = appearance.isEnabled
      button.tintColor = appearance.tint
      if appearance.size != nil, let symbol = appearance.symbol,
        let imageConfiguration = appearance.symbolConfiguration()
      {
        switch DirectSymbolStyle.cachedImageIfReady(
          named: symbol.name,
          variableValue: symbol.variableValue,
          configuration: imageConfiguration
        ) {
        case .hit(let cached):
          button.configuration = appearance.configuration(symbolImage: cached, resolveSymbolSync: false)
        case .miss:
          button.configuration = appearance.configuration(symbolImage: nil, resolveSymbolSync: false)
          let token = symbolRequestToken
          DirectSymbolStyle.loadImageAsync(
            named: symbol.name,
            variableValue: symbol.variableValue,
            configuration: imageConfiguration
          ) { [weak self] resolved in
            guard let self, self.symbolRequestToken == token, self.appliedAppearance == appearance,
              let currentButton = self.directButton
            else { return }
            currentButton.configuration = appearance.configuration(
              symbolImage: resolved,
              resolveSymbolSync: false
            )
            self.syncButtonAccessibility()
          }
        }
      } else {
        button.configuration = appearance.configuration()
      }
      appliedAppearance = appearance
      syncButtonAccessibility()
    }
    return button
  }

  private func syncButtonAccessibility() {
    guard let button = directButton else { return }
    let ax = model.accessibility
    let symbolLabel = appliedAppearance?.title == nil ? button.configuration?.image?.accessibilityLabel : nil
    button.accessibilityLabel = ax.label.isEmpty ? symbolLabel : ax.label
    button.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
    button.accessibilityValue = ax.value.isEmpty ? nil : ax.value
    button.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
  }

  private func stopObservingLabel() {
    labelView?.onContentChange = nil
    labelView = nil
  }

  private func removeButton() {
    symbolRequestToken &+= 1
    directButton?.removeFromSuperview()
    directButton = nil
    appliedAppearance = nil
    lastHeight = nil
    directDirty = true
    lastButtonBounds = .zero
  }

  @objc private func didPress() { model.action() }

  public override func configureSwiftStyle(_ dictionary: [String: Any]) {
    directDirty = true
    super.configureSwiftStyle(dictionary)
    setNeedsLayout()
  }

  public override func insertChild(_ child: UIView, at index: Int) {
    directDirty = true
    super.insertChild(child, at: index)
    setNeedsLayout()
  }

  public override func reconcileComposedChildren(_ next: [NSObject]) {
    directDirty = true
    super.reconcileComposedChildren(next)
    setNeedsLayout()
  }

  public override func removeChild(_ child: UIView) {
    directDirty = true
    if child === labelView { stopObservingLabel() }
    super.removeChild(child)
    setNeedsLayout()
  }

  public override func composeInto(_ parent: OneNativeCompositionParent) {
    stopObservingLabel()
    removeButton()
    super.composeInto(parent)
  }

  public override func reset() {
    stopObservingLabel()
    removeButton()
    model.buttonRole = ""
    model.accessibility = OneNativeAccessibility()
    super.reset()
  }
}
