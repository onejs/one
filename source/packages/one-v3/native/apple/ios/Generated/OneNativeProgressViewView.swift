import SwiftUI
import UIKit

private enum DirectProgressControl: Equatable {
  case spinner(UIActivityIndicatorView.Style)
  case bar

  func makeView() -> UIView {
    switch self {
    case .spinner(let style):
      let spinner = UIActivityIndicatorView(style: style)
      spinner.hidesWhenStopped = false
      return spinner
    case .bar:
      return UIProgressView(progressViewStyle: .default)
    }
  }
}

private struct DirectProgressStyle {
  var control: DirectProgressControl
  var scale: CGFloat = 1
  var labelsHidden = false
  var tint: UIColor?
  var opacity: CGFloat
  var padding: NSDirectionalEdgeInsets
  var width: CGFloat?
  var height: CGFloat?
  var alignment = "center"
  var reservesEmptyLabel: Bool

  init?(_ style: OneNativeStyle, indeterminate: Bool) {
    guard !style.hasReactiveFontOrFrame, !style.hasReactivePaddingOrOpacity else { return nil }
    var base = style
    base.tint = nil
    base.opacity = nil
    base.padding = nil
    base.paddingTop = nil
    base.paddingLeading = nil
    base.paddingBottom = nil
    base.paddingTrailing = nil
    base.width = nil
    base.height = nil
    base.sdkModifiers = []
    guard base == OneNativeStyle() else { return nil }

    tint = style.tint
    opacity = style.opacity ?? 1
    padding = NSDirectionalEdgeInsets(
      top: style.padding ?? style.paddingTop ?? 0,
      leading: style.padding ?? style.paddingLeading ?? 0,
      bottom: style.padding ?? style.paddingBottom ?? 0,
      trailing: style.padding ?? style.paddingTrailing ?? 0
    )
    width = style.width
    height = style.height
    reservesEmptyLabel = opacity != 1 || padding != .zero || width != nil || height != nil
    var circular = indeterminate
    var size: UIActivityIndicatorView.Style = .medium
    var hasFrame = width != nil || height != nil
    for modifier in style.sdkModifiers {
      let value = modifier[1]
      switch modifier[0] {
      case "labelsHidden" where value == "true" || value == "false":
        if value == "true" { labelsHidden = true }
      case "progressViewStyle":
        switch value {
        case "automatic": circular = indeterminate
        case "circular": circular = true
        case "linear" where !indeterminate: circular = false
        default: return nil
        }
      case "controlSize":
        switch value {
        case "mini", "small":
          size = .medium
          scale = 0.7
          reservesEmptyLabel = true
        case "regular": size = .medium; scale = 1
        case "large": size = .large; scale = 1
        case "extraLarge":
          size = .large
          scale = 1
          reservesEmptyLabel = true
        default: return nil
        }
      case "accentColor":
        if style.tint == nil { tint = OneNativeStyle.resolveSDKColor(value, modifier: "accentColor").map { UIColor($0) } }
      case "frameWithWidthAndHeightAndAlignment" where !hasFrame && opacity == 1:
        guard let values = try? JSONDecoder().decode([String?].self, from: Data(value.utf8)),
          values.count == 3, let alignment = values[2], ["leading", "center", "trailing"].contains(alignment)
        else { return nil }
        let decodedWidth = values[0].flatMap(Double.init)
        let decodedHeight = values[1].flatMap(Double.init)
        guard values[0] == nil || decodedWidth != nil, values[1] == nil || decodedHeight != nil else { return nil }
        width = decodedWidth.map { CGFloat($0) }
        height = decodedHeight.map { CGFloat($0) }
        self.alignment = alignment
        hasFrame = true
        reservesEmptyLabel = true
      default:
        return nil
      }
    }
    guard (0...1).contains(opacity),
      [padding.top, padding.leading, padding.bottom, padding.trailing, width ?? 0, height ?? 0]
        .allSatisfy({ $0.isFinite && $0 >= 0 })
    else { return nil }
    control = circular ? .spinner(size) : .bar
    reservesEmptyLabel = !labelsHidden && (reservesEmptyLabel || !indeterminate)
    if !circular { scale = 1 }
  }
}

private final class ProgressViewModel: ObservableObject {
  @Published var label: String = ""
  @Published var value: Double = 0
  @Published var total: Double = 1
  @Published var indeterminate: Bool = false
  @Published var accessibility = OneNativeAccessibility()
  @Published var swiftStyle = OneNativeStyle()
  var active = false
  var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

}
@objcMembers public final class OneNativeProgressViewView: UIView, OneNativeComposable, OneNativeDirectMeasure {
  public var onSDKEvent: ((String, String) -> Void)?

  private var model = ProgressViewModel()
  public var onHeight: ((CGFloat) -> Void)?
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<ProgressViewContent>>?
  private var directView: UIView?
  private var directLabel: UILabel?
  private var directStyle = DirectProgressStyle(OneNativeStyle(), indeterminate: false)
  private var appliedControl: DirectProgressControl?
  private var appliedDirectTint: UIColor?
  private var directDirty = true
  private var lastDirectBounds = CGSize.zero
  private var lastDirectRTL = false
  private var lastDirectHeight: CGFloat = -1
  public override init(frame: CGRect) { super.init(frame: frame) }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      syncDirectAccessibility()
    }
  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      directStyle = DirectProgressStyle(next, indeterminate: model.indeterminate)
      directDirty = true
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
      updateHost()
    }
  }
  public func configure(_ label: String, value: Double, total: Double, indeterminate: Bool) {
    var changed = false
    if model.label != label { model.label = label; changed = true }
    if model.value != value { model.value = value; changed = true }
    if model.total != total { model.total = total; changed = true }
    if model.indeterminate != indeterminate {
      model.indeterminate = indeterminate
      directStyle = DirectProgressStyle(model.swiftStyle, indeterminate: indeterminate)
      changed = true
    }
    if changed { directDirty = true; updateHost() }
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard compositionParent == nil, let directStyle else { return nil }
    let view = control(for: directStyle)
    return geometry(for: view, style: directStyle, proposedWidth: size.width).size
  }

  private func control(for style: DirectProgressStyle) -> UIView {
    if appliedControl == style.control, let directView { return directView }
    removeDirectProgress()
    let view = style.control.makeView()
    directView = view
    appliedControl = style.control
    return view
  }

  private func label(for style: DirectProgressStyle) -> UILabel? {
    guard !style.labelsHidden, !model.label.isEmpty else { return nil }
    let label = directLabel ?? UILabel()
    if directLabel == nil {
      label.font = .preferredFont(forTextStyle: .body, compatibleWith: traitCollection)
      label.adjustsFontForContentSizeCategory = true
      label.numberOfLines = 0
      label.isAccessibilityElement = false
      directLabel = label
    }
    if label.text != model.label { label.text = model.label }
    label.textColor = style.control == .bar ? .label : .secondaryLabel
    return label
  }

  private func geometry(for view: UIView, style: DirectProgressStyle, proposedWidth: CGFloat)
    -> (size: CGSize, indicator: CGRect, label: CGRect) {
    let bar = style.control == .bar
    let horizontalPadding = style.padding.leading + style.padding.trailing
    let available = max(0, (style.width ?? proposedWidth) - horizontalPadding)
    let label = label(for: style)
    let labelSize = available > 0
      ? label?.sizeThatFits(CGSize(width: available, height: .greatestFiniteMagnitude)) ?? .zero
      : .zero
    // an empty SwiftUI Text still occupies its placeholder line.
    let emptyLabel = model.label.isEmpty
    let labelHeight = emptyLabel && style.reservesEmptyLabel ? CGFloat(14) : labelSize.height
    let spacing: CGFloat = labelHeight == 0 ? 0 : bar ? 4 : emptyLabel ? 0 : (20.0 / 3.0)
    var indicatorSize = view.intrinsicContentSize
    indicatorSize.height *= style.scale
    if bar {
      indicatorSize.width = available < .greatestFiniteMagnitude ? available : labelSize.width
    } else {
      indicatorSize.width *= style.scale
    }
    let innerWidth = max(indicatorSize.width, labelSize.width)
    let innerHeight = indicatorSize.height + labelHeight + spacing
    let paddedWidth = innerWidth + horizontalPadding
    let paddedHeight = innerHeight + style.padding.top + style.padding.bottom
    let pixelScale = max(1, traitCollection.displayScale)
    let measuredHeight = (paddedHeight * pixelScale).rounded() / pixelScale
    let size = CGSize(width: style.width ?? paddedWidth, height: style.height ?? measuredHeight)
    let extraWidth = size.width - paddedWidth
    let inset = style.alignment == "leading" ? 0 : style.alignment == "trailing" ? extraWidth : extraWidth / 2
    let x = inset + style.padding.leading
    let y = (size.height - paddedHeight) / 2 + style.padding.top
    let indicator = CGRect(
      x: x + (innerWidth - indicatorSize.width) / 2,
      y: y + (bar ? labelHeight + spacing : 0),
      width: indicatorSize.width, height: indicatorSize.height
    )
    let labelFrame = CGRect(
      x: x + (bar ? 0 : (innerWidth - labelSize.width) / 2),
      y: y + (bar ? 0 : indicatorSize.height + spacing),
      width: labelSize.width, height: labelSize.height
    )
    return (size, indicator, labelFrame)
  }

  private func syncDirectAccessibility() {
    guard let view = directView else { return }
    let ax = model.accessibility
    view.isAccessibilityElement = true
    view.accessibilityLabel = ax.label.isEmpty ? (model.label.isEmpty ? nil : model.label) : ax.label
    view.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
    view.accessibilityValue = ax.value.isEmpty ? nil : ax.value
    view.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
  }

  private func removeDirectProgress() {
    (directView as? UIActivityIndicatorView)?.stopAnimating()
    directView?.removeFromSuperview()
    directView = nil
    appliedControl = nil
    appliedDirectTint = nil
    directDirty = true
    lastDirectBounds = .zero
    lastDirectRTL = false
    directLabel?.removeFromSuperview()
    directLabel = nil
    lastDirectHeight = -1
  }

  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(ProgressViewContent(model: model)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    removeDirectProgress()
    controller?.detach(); controller = nil
    compositionParent = parent
    bindCallbacks()
    model.active = parent.compositionActive
  }
  public func decompose() { compositionParent = nil; model.active = false }
  public func propagateActive(_ active: Bool) { model.active = active }
  public override func didMoveToSuperview() {
    super.didMoveToSuperview()
    guard superview != nil, window == nil, compositionParent == nil,
      let directStyle, directStyle.control == .bar, directView?.superview !== self
    else { return }
    let view = control(for: directStyle)
    if let bar = view as? UIProgressView {
      if appliedDirectTint != directStyle.tint {
        appliedDirectTint = directStyle.tint
        bar.progressTintColor = directStyle.tint
      }
      bar.progress = Float(model.value / model.total)
    }
    syncDirectAccessibility()
    addSubview(view)
  }
  public override func didMoveToWindow() {
    super.didMoveToWindow()
    if compositionParent == nil, directStyle != nil {
      guard window != nil else {
        if let spinner = directView as? UIActivityIndicatorView, spinner.isAnimating {
          spinner.stopAnimating()
        }
        model.active = false
        return
      }
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      if !directDirty && directView?.superview === self && bounds.size == lastDirectBounds && rtl == lastDirectRTL {
        if let spinner = directView as? UIActivityIndicatorView, !spinner.isAnimating {
          spinner.startAnimating()
        }
        model.active = true
        return
      }
    }
    updateHost()
  }
  public override func layoutSubviews() {
    super.layoutSubviews()
    if compositionParent == nil, directStyle != nil {
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      if !directDirty && directView?.superview === self && bounds.size == lastDirectBounds && rtl == lastDirectRTL {
        return
      }
    }
    updateHost()
  }
  private func bindCallbacks() {
    model.onSDKEvent = { [weak self] name, value in self?.onSDKEvent?(name, value) }

  }
  private func updateHost() {
    guard compositionParent == nil else { return }
    if let directStyle {
      controller?.detach(); controller = nil
      let inWindow = window != nil
      guard inWindow || (directStyle.control == .bar && superview != nil && directView?.superview === self) else {
        if let spinner = directView as? UIActivityIndicatorView, spinner.isAnimating {
          spinner.stopAnimating()
        }
        model.active = false
        return
      }
      let view = control(for: directStyle)
      if let spinner = view as? UIActivityIndicatorView {
        if appliedDirectTint != directStyle.tint {
          appliedDirectTint = directStyle.tint
          spinner.color = directStyle.tint
        }
        if !spinner.isAnimating { spinner.startAnimating() }
      } else if let bar = view as? UIProgressView {
        if appliedDirectTint != directStyle.tint {
          appliedDirectTint = directStyle.tint
          bar.progressTintColor = directStyle.tint
        }
        bar.progress = Float(model.value / model.total)
      }
      syncDirectAccessibility()
      let geometry = geometry(for: view, style: directStyle, proposedWidth: bounds.width)
      let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
      let origin = CGPoint(x: rtl ? bounds.maxX : bounds.minX, y: max(bounds.minY, bounds.midY - geometry.size.height / 2))
      let pixelScale = max(1, traitCollection.displayScale)
      func position(_ view: UIView, _ frame: CGRect) {
        let x = rtl ? origin.x - frame.midX : origin.x + frame.midX
        let y = ((origin.y + frame.minY) * pixelScale).rounded() / pixelScale + frame.height / 2
        view.center = CGPoint(x: x, y: y)
        view.alpha = directStyle.opacity
      }
      let indicator = geometry.indicator
      view.bounds.size = CGSize(width: indicator.width / directStyle.scale, height: indicator.height / directStyle.scale)
      view.transform = CGAffineTransform(scaleX: directStyle.scale, y: directStyle.scale)
      position(view, indicator)
      if view.superview == nil { addSubview(view) }
      if !inWindow { view.layoutIfNeeded() }
      if let label = label(for: directStyle) {
        label.bounds.size = geometry.label.size
        position(label, geometry.label)
        if label.superview == nil { addSubview(label) }
      } else {
        directLabel?.removeFromSuperview()
      }
      directDirty = false
      lastDirectBounds = bounds.size
      lastDirectRTL = rtl
      if lastDirectHeight != geometry.size.height {
        lastDirectHeight = geometry.size.height
        onHeight?(geometry.size.height)
      }
      model.active = inWindow
      return
    }
    removeDirectProgress()
    model.active = false
    guard window != nil else { controller?.hostLeftWindow(self); return }
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(content: ProgressViewContent(model: model), onHeight: { [weak self] height in self?.onHeight?(height) }))
    }
    controller?.attach(to: self)
    model.active = controller?.isAttached == true
  }
  public func reset() {
    compositionParent = nil
    model.active = false; model.onSDKEvent = nil
    removeDirectProgress()
    controller?.detach(); controller = nil; model = ProgressViewModel()
    directStyle = DirectProgressStyle(model.swiftStyle, indeterminate: model.indeterminate)
  }
}
private struct ProgressViewContent: View {
  @ObservedObject var model: ProgressViewModel
  var body: some View {
    Group {
        if model.indeterminate {
          ProgressView { Text(model.label) }
        } else {
          ProgressView(value: model.value, total: model.total) { Text(model.label) }
        }
      }
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
