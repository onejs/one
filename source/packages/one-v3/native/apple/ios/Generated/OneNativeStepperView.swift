import Observation
import SwiftUI
import UIKit

@Observable private final class StepperModel {
  var controlled = OneNativeControlled<Double>(0)
  var label: String = ""
  var minimumValue: Double = 0
  var maximumValue: Double = 100
  var step: Double = 1
  var accessibility = OneNativeAccessibility()
  var swiftStyle = OneNativeStyle()
  @ObservationIgnored var active = false
  @ObservationIgnored var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

  @ObservationIgnored var syncStateId: Int = 0
  @ObservationIgnored private var syncToken: Int = 0
  @ObservationIgnored var onSyncChange: (() -> Void)?
  func bindSyncState(_ id: Int) {
    if id == syncStateId { return }
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(Int32(syncStateId), token: syncToken) }
    syncStateId = id
    syncToken = 0
    if id == 0 { return }
    if let current = OneNativeSyncRegistry.get(Int32(id)) as? Double { controlled.adopt(current) }
    syncToken = OneNativeSyncRegistry.observe(Int32(id)) { [weak self] value in
      guard let self, let next = value as? Double else { return }
      if self.controlled.adopt(next) { self.onSyncChange?() }
    }
  }
  deinit {
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(Int32(syncStateId), token: syncToken) }
  }
  @ObservationIgnored var onChange: ((Double, Int, Int) -> Void)?
  func change(_ value: Double) {
    guard active, controlled.value != value else { return }
    controlled.change(value)
    if syncStateId != 0 { OneNativeSyncRegistry.set(Int32(syncStateId), value: value as NSObject) }
    onChange?(value, controlled.eventCount, controlled.revision)
  }
}
@objcMembers public final class OneNativeStepperView: UIView, OneNativeComposable, OneNativeDirectMeasure {
  public var onSDKEvent: ((String, String) -> Void)?

  public var onChange: ((Double, Int, Int) -> Void)?
  private var model = StepperModel()
  public var onHeight: ((CGFloat) -> Void)?
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<StepperContent>>?
  private var directStyle = DirectStepperStyle(OneNativeStyle())
  private var stepper: UIStepper?
  private var title: UILabel?
  private var measuredHeight: CGFloat?
  public override init(frame: CGRect) {
    super.init(frame: frame)
    registerForTraitChanges([UITraitPreferredContentSizeCategory.self, UITraitLayoutDirection.self]) {
      (view: OneNativeStepperView, _) in view.setNeedsLayout()
    }
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      if let stepper { updateAccessibility(stepper) }
    }
  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      directStyle = DirectStepperStyle(next)
      setNeedsLayout()
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
    }
  }
  public func configure(_ value: Double, acknowledgedEvent: Int, revision: Int, syncStateId: Int, label: String, minimumValue: Double, maximumValue: Double, step: Double) {
    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) { model.controlled = next }
    model.bindSyncState(syncStateId)
    if model.label != label { model.label = label; setNeedsLayout() }
    if model.minimumValue != minimumValue { model.minimumValue = minimumValue }
    if model.maximumValue != maximumValue { model.maximumValue = maximumValue }
    if model.step != step { model.step = step }
    updateValue()
  }


  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(StepperContent(model: model)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    controller?.detach(); controller = nil
    removeStepper()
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

    model.onChange = { [weak self] value, count, revision in self?.onChange?(value, count, revision) }
    model.onSyncChange = { [weak self] in self?.updateValue() }
  }
  private func updateHost() {
    guard compositionParent == nil else { return }
    model.active = false
    guard window != nil else { controller?.hostLeftWindow(self); return }
    if let style = directStyle {
      controller?.detach()
      controller = nil
      layoutStepper(style)
      return
    }
    removeStepper()
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(content: StepperContent(model: model), onHeight: { [weak self] height in self?.onHeight?(height) }))
    }
    controller?.attach(to: self)
    model.active = controller?.isAttached == true
  }
  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard compositionParent == nil, let style = directStyle else { return nil }
    let controlSize = makeStepper().intrinsicContentSize
    let labelSize = titleSize(style, width: size.width - controlSize.width - 8)
    let minimumWidth = controlSize.width + (labelSize.width > 0 ? labelSize.width + 8 : 0)
    return CGSize(width: size.width == .greatestFiniteMagnitude ? minimumWidth : max(size.width, minimumWidth),
                  height: max(controlSize.height, labelSize.height))
  }

  private func makeStepper() -> UIStepper {
    if let stepper { return stepper }
    let control = UIStepper()
    control.addTarget(self, action: #selector(valueChanged(_:)), for: .valueChanged)
    stepper = control
    return control
  }

  private func titleSize(_ style: DirectStepperStyle, width: CGFloat) -> CGSize {
    guard !style.hidesLabel, !model.label.isEmpty else { return .zero }
    let label = title ?? UILabel()
    label.isAccessibilityElement = false
    label.numberOfLines = 0
    label.text = model.label
    label.font = .preferredFont(forTextStyle: .body, compatibleWith: traitCollection)
    label.textColor = .label
    title = label
    return label.sizeThatFits(CGSize(width: max(0, width), height: .greatestFiniteMagnitude))
  }

  private func layoutStepper(_ style: DirectStepperStyle) {
    let control = makeStepper()
    if control.superview == nil { addSubview(control); bindCallbacks() }
    if control.isEnabled != style.isEnabled { control.isEnabled = style.isEnabled }
    updateValue()
    let size = control.intrinsicContentSize
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    let labelSize = titleSize(style, width: bounds.width - size.width - 8)
    let height = max(size.height, labelSize.height)
    let centerY = bounds.minY + (max(bounds.height, height) / 2)
    let x = style.hidesLabel == rtl ? bounds.maxX - size.width : bounds.minX
    control.frame = CGRect(x: x, y: centerY - size.height / 2, width: size.width, height: size.height)
    if let title, labelSize != .zero {
      if title.superview == nil { addSubview(title) }
      title.frame = CGRect(x: rtl ? bounds.maxX - labelSize.width : bounds.minX,
                           y: ((centerY - labelSize.height / 2) * traitCollection.displayScale).rounded() / traitCollection.displayScale,
                           width: labelSize.width, height: labelSize.height)
    } else {
      title?.removeFromSuperview()
    }
    model.active = true
    if measuredHeight != height { measuredHeight = height; onHeight?(height) }
  }

  private func updateValue() {
    guard let stepper else { return }
    // the stepper records a direction so an off-grid value can still reach either bound.
    let value = model.controlled.value
    let minimum = value > model.minimumValue ? -1.0 : 0
    let maximum = value < model.maximumValue ? 1.0 : 0
    if stepper.minimumValue != minimum { stepper.minimumValue = minimum }
    if stepper.maximumValue != maximum { stepper.maximumValue = maximum }
    if stepper.value != 0 { stepper.value = 0 }
    updateAccessibility(stepper)
  }

  private func updateAccessibility(_ control: UIStepper) {
    let accessibility = model.accessibility
    let label = accessibility.label.isEmpty ? model.label : accessibility.label
    control.accessibilityLabel = label.isEmpty ? nil : label
    control.accessibilityHint = accessibility.hint.isEmpty ? nil : accessibility.hint
    control.accessibilityValue = accessibility.value.isEmpty
      ? model.controlled.value.formatted(.number.grouping(.never)) : accessibility.value
    control.accessibilityIdentifier = accessibility.identifier.isEmpty ? nil : accessibility.identifier
  }

  @objc private func valueChanged(_ control: UIStepper) {
    let value = model.controlled.value + control.value * model.step
    model.change(min(model.maximumValue, max(model.minimumValue, value)))
    updateValue()
  }

  private func removeStepper() {
    stepper?.removeFromSuperview()
    stepper = nil
    title?.removeFromSuperview()
    title = nil
    measuredHeight = nil
  }

  public func reset() {
    compositionParent = nil
    model.active = false; model.onSDKEvent = nil; model.onChange = nil
    controller?.detach(); controller = nil; model = StepperModel()
    removeStepper()
    directStyle = DirectStepperStyle(OneNativeStyle())
  }
}

private struct DirectStepperStyle {
  var isEnabled = true
  var hidesLabel = false

  init?(_ style: OneNativeStyle) {
    guard !style.hasBaseStyle else { return nil }
    for modifier in style.sdkModifiers {
      switch (modifier[0], modifier[1]) {
      case ("disabled", "true"): isEnabled = false
      case ("labelsHidden", "true"): hidesLabel = true
      case ("disabled", "false"), ("labelsHidden", "false"): break
      default: return nil
      }
    }
  }
}
private struct StepperContent: View {
  let model: StepperModel
  var body: some View {
    let _ = model.controlled.value
    Stepper(value: Binding(
        get: { model.controlled.value },
        set: { value in model.change(value) }
      ), in: model.minimumValue...model.maximumValue, step: model.step) {
        Text(model.label)
      } onEditingChanged: { _ in }
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
