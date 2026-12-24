import Observation
import SwiftUI
import UIKit

@objcMembers public final class OneNativeTextFieldView: UIView, OneNativeComposable, OneNativeFocusedContent, OneNativeDirectMeasure, OneNativeTextInputOwner {
  public var onSDKEvent: ((String, String) -> Void)?
  public var onChange: ((String, Int, Int) -> Void)?
  public var onFocusChange: ((Bool, Int, Int) -> Void)?
  public var onSubmit: ((Int) -> Void)?
  public var onHeight: ((CGFloat) -> Void)?

  private let input = OneNativeTextInputHost(secure: false)
  @nonobjc var containsComposedFocus: Bool { input.containsFocus }

  public override init(frame: CGRect) {
    super.init(frame: frame)
    input.attach(to: self)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    input.configureAccessibility(OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier))
  }

  public func configureStyle(_ style: [String: Any]) {
    input.configureStyle(OneNativeStyle(dictionary: style))
  }

  public func configure(_ value: String, acknowledgedEvent: Int, revision: Int, syncStateId: Int, focused: Bool, acknowledgedFocusEvent: Int, focusRevision: Int, label: String, prompt: String, axis: String) {
    input.configure(value, acknowledgedEvent: acknowledgedEvent, revision: revision, syncStateId: syncStateId,
                    focused: focused, acknowledgedFocusEvent: acknowledgedFocusEvent, focusRevision: focusRevision,
                    label: label, prompt: prompt, axis: axis)
  }

  public func compositionContent() -> AnyView { input.compositionContent() }
  public func composeInto(_ parent: OneNativeCompositionParent) { input.composeInto(parent) }
  public func decompose() { input.decompose() }
  public func propagateActive(_ active: Bool) { input.propagateActive(active) }
  public override func didMoveToWindow() { super.didMoveToWindow(); input.update() }
  public override func layoutSubviews() { super.layoutSubviews(); input.update() }
  public func directSizeThatFits(_ size: CGSize) -> CGSize? { input.directSizeThatFits(size) }
  public func reset() { input.reset() }
}

protocol OneNativeTextInputOwner: AnyObject {
  var onSDKEvent: ((String, String) -> Void)? { get }
  var onChange: ((String, Int, Int) -> Void)? { get }
  var onFocusChange: ((Bool, Int, Int) -> Void)? { get }
  var onSubmit: ((Int) -> Void)? { get }
  var onHeight: ((CGFloat) -> Void)? { get }
}

@Observable private final class OneNativeTextInputModel {
  var controlled = OneNativeControlled<String>("")
  var controlledFocus = OneNativeControlled<Bool>(false)
  var label = ""
  var prompt = ""
  var axis = "horizontal"
  var accessibility = OneNativeAccessibility()
  var swiftStyle = OneNativeStyle()

  @ObservationIgnored var active = false
  @ObservationIgnored var hasNativeFocus = false
  @ObservationIgnored private var submitCount = 0
  @ObservationIgnored private var syncStateId: Int32 = 0
  @ObservationIgnored private var syncToken = 0
  @ObservationIgnored weak var host: OneNativeTextInputHost?

  func bindSyncState(_ id: Int32) {
    guard id != syncStateId else { return }
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(syncStateId, token: syncToken) }
    syncStateId = id
    syncToken = 0
    guard id != 0 else { return }
    if let current = OneNativeSyncRegistry.get(id) as? String { controlled.adopt(current) }
    syncToken = OneNativeSyncRegistry.observe(id) { [weak self] value in
      guard let self, let next = value as? String, self.controlled.adopt(next) else { return }
      self.host?.syncText()
    }
  }

  deinit {
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(syncStateId, token: syncToken) }
  }

  func change(_ value: String) {
    guard active, controlled.change(value) else { return }
    if syncStateId != 0 { OneNativeSyncRegistry.set(syncStateId, value: value as NSObject) }
    host?.owner?.onChange?(value, controlled.eventCount, controlled.revision)
  }

  func changeFocus(_ value: Bool) {
    hasNativeFocus = value
    guard active, controlledFocus.change(value) else { return }
    host?.owner?.onFocusChange?(value, controlledFocus.eventCount, controlledFocus.revision)
  }

  func submit() {
    guard active else { return }
    submitCount += 1
    host?.owner?.onSubmit?(submitCount)
  }

  func emitSDKEvent(_ name: String, _ value: String) {
    if active { host?.owner?.onSDKEvent?(name, value) }
  }
}

final class OneNativeTextInputHost: NSObject, UITextFieldDelegate {
  fileprivate private(set) weak var owner: (UIView & OneNativeTextInputOwner)?
  private let secure: Bool
  private var model = OneNativeTextInputModel()
  private weak var compositionParent: OneNativeCompositionParent?
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<OneNativeTextInputContent>>?
  private var directStyle: DirectInputStyle? = DirectInputStyle()
  private var field: UITextField?
  private var appliedSizeCategory: UIContentSizeCategory?
  private var lastHeight: CGFloat?
  var containsFocus: Bool { model.hasNativeFocus }

  init(secure: Bool) {
    self.secure = secure
    super.init()
    model.host = self
  }

  func attach(to view: UIView & OneNativeTextInputOwner) {
    owner = view
    view.registerForTraitChanges([UITraitPreferredContentSizeCategory.self, UITraitLayoutDirection.self, OneNativeDeferredFocus.self, OneNativeKeyboardToolbar.self]) {
      (view: UIView, _) in view.setNeedsLayout()
    }
  }

  func configureAccessibility(_ next: OneNativeAccessibility) {
    guard model.accessibility != next else { return }
    model.accessibility = next
    if let field { syncIdentity(field) }
  }

  func configureStyle(_ next: OneNativeStyle) {
    let previous = model.swiftStyle
    guard previous != next else { return }
    model.swiftStyle = next
    directStyle = DirectInputStyle(next)
    appliedSizeCategory = nil
    if let owner {
      if previous.sdkModifiers.filter({ OneNativeStyle.isListRowModifier($0[0]) })
        != next.sdkModifiers.filter({ OneNativeStyle.isListRowModifier($0[0]) }) {
        compositionParent?.refreshRow(for: owner)
      }
      owner.setNeedsLayout()
    }
  }

  func configure(_ value: String, acknowledgedEvent: Int, revision: Int, syncStateId: Int,
                 focused: Bool, acknowledgedFocusEvent: Int, focusRevision: Int,
                 label: String, prompt: String, axis: String = "horizontal") {
    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) { model.controlled = next }
    model.bindSyncState(Int32(syncStateId))
    let focus = model.controlledFocus.applying(focused, acknowledged: acknowledgedFocusEvent, revision: focusRevision)
    if let focus { model.controlledFocus = focus }
    let identityChanged = model.label != label || model.prompt != prompt
    if model.label != label { model.label = label }
    if model.prompt != prompt { model.prompt = prompt }
    if model.axis != axis {
      model.axis = axis
      owner?.setNeedsLayout()
    }
    if let field, model.axis == "horizontal", directStyle != nil {
      syncText()
      if identityChanged { syncIdentity(field) }
      if focus != nil { syncFocus(field) }
    }
  }

  func compositionContent() -> AnyView { AnyView(OneNativeTextInputContent(model: model, secure: secure)) }

  func composeInto(_ parent: OneNativeCompositionParent) {
    model.active = false
    removeField()
    controller?.detach()
    controller = nil
    model.hasNativeFocus = false
    compositionParent = parent
    model.active = parent.compositionActive
  }

  func decompose() {
    compositionParent = nil
    model.active = false
    model.hasNativeFocus = false
    owner?.setNeedsLayout()
  }

  func propagateActive(_ active: Bool) { model.active = active }

  func update() {
    guard let owner, compositionParent == nil else { return }
    guard owner.window != nil else {
      model.active = false
      field?.resignFirstResponder()
      controller?.hostLeftWindow(owner)
      model.hasNativeFocus = false
      return
    }
    if let style = mountedStyle {
      if controller != nil {
        model.active = false
        controller?.detach()
        controller = nil
        model.hasNativeFocus = false
      }
      mountField(in: owner, style: style)
      return
    }
    model.active = false
    removeField()
    if controller == nil {
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(
        content: OneNativeTextInputContent(model: model, secure: secure),
        onHeight: { [weak self] height in self?.owner?.onHeight?(height) }
      ))
    }
    controller?.attach(to: owner)
    model.active = controller?.isAttached == true
  }

  func directSizeThatFits(_ size: CGSize) -> CGSize? {
    guard let owner, compositionParent == nil, let style = mountedStyle else { return nil }
    let font = style.text.font(compatibleWith: owner.traitCollection)
    let width = size.width < .greatestFiniteMagnitude ? max(0, size.width)
      : (displayText as NSString).size(withAttributes: [.font: font]).width
    return CGSize(width: width, height: fieldHeight(font))
  }

  private var mountedStyle: DirectInputStyle? {
    guard model.axis == "horizontal", owner?.traitCollection[OneNativeKeyboardToolbar.self] != true else { return nil }
    return directStyle
  }

  private var placeholder: String { model.prompt.isEmpty ? model.label : model.prompt }
  private var displayText: String {
    let value = model.controlled.value
    if value.isEmpty { return placeholder }
    return secure ? String(repeating: "•", count: value.utf16.count) : value
  }

  private func fieldHeight(_ font: UIFont) -> CGFloat {
    // swiftui gives the horizontal text field an extra point above its line.
    ceil(font.lineHeight) + (secure ? 0 : 1)
  }

  private func mountField(in owner: UIView, style: DirectInputStyle) {
    let control = field ?? UITextField()
    if field == nil {
      control.isSecureTextEntry = secure
      control.borderStyle = .none
      control.delegate = self
      control.addTarget(self, action: #selector(editingChanged(_:)), for: .editingChanged)
      field = control
      syncIdentity(control)
      syncText()
      owner.addSubview(control)
    }
    let traits = owner.traitCollection
    if appliedSizeCategory != traits.preferredContentSizeCategory {
      appliedSizeCategory = traits.preferredContentSizeCategory
      control.font = style.text.font(compatibleWith: traits)
      control.textColor = style.text.color
      control.tintColor = style.tint
      control.autocorrectionType = style.traits.autocorrection ?? (secure ? .no : .default)
      control.autocapitalizationType = style.traits.capitalization ?? (secure ? .none : .sentences)
      control.keyboardType = style.traits.keyboard
      control.textContentType = style.traits.contentType
      control.returnKeyType = style.traits.returnKey
      control.isEnabled = style.isEnabled
      if control.isFirstResponder { control.reloadInputViews() }
    }
    let rtl = owner.effectiveUserInterfaceLayoutDirection == .rightToLeft
    control.textAlignment = style.text.alignment == "center" ? .center
      : (style.text.alignment == "trailing") != rtl ? .right : .left
    let height = fieldHeight(control.font ?? style.text.font(compatibleWith: traits))
    let scale = max(1, traits.displayScale)
    let y = ((owner.bounds.midY - height / 2) * scale).rounded() / scale
    control.frame = CGRect(x: owner.bounds.minX, y: y, width: owner.bounds.width, height: height)
    let wasActive = model.active
    model.active = true
    syncFocus(control)
    if !wasActive, model.controlledFocus.value, !control.isFirstResponder {
      DispatchQueue.main.async { [weak self, weak control] in
        if let control { self?.syncFocus(control) }
      }
    }
    if lastHeight != height {
      lastHeight = height
      self.owner?.onHeight?(height)
    }
  }

  fileprivate func syncText() {
    guard let field, field.text != model.controlled.value else { return }
    field.text = model.controlled.value
  }

  private func syncIdentity(_ control: UITextField) {
    let ax = model.accessibility
    control.placeholder = placeholder
    control.accessibilityLabel = ax.label.isEmpty ? nil : ax.label
    control.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
    control.accessibilityValue = ax.value.isEmpty ? nil : ax.value
    control.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
  }

  private func syncFocus(_ control: UITextField) {
    guard control === field, model.active else { return }
    control.oneNativeSyncTextFocus(model.controlledFocus.value && control.isEnabled)
  }

  @objc private func editingChanged(_ control: UITextField) {
    model.change(control.text ?? "")
  }

  func textFieldDidBeginEditing(_ textField: UITextField) { model.changeFocus(true) }
  func textFieldDidEndEditing(_ textField: UITextField) { model.changeFocus(false) }

  func textFieldShouldReturn(_ textField: UITextField) -> Bool {
    if directStyle?.emitsSubmit == true { model.emitSDKEvent("onSubmit", "") }
    model.submit()
    textField.resignFirstResponder()
    return false
  }

  private func removeField() {
    guard let field else { return }
    field.resignFirstResponder()
    field.removeFromSuperview()
    self.field = nil
    appliedSizeCategory = nil
    lastHeight = nil
  }

  func reset() {
    compositionParent = nil
    model.active = false
    model.bindSyncState(0)
    model.host = nil
    removeField()
    controller?.detach()
    controller = nil
    model = OneNativeTextInputModel()
    model.host = self
    directStyle = DirectInputStyle()
    owner?.setNeedsLayout()
  }
}

struct DirectTextInputTraits {
  private(set) var autocorrection: UITextAutocorrectionType?
  private(set) var capitalization: UITextAutocapitalizationType?
  private(set) var contentType: UITextContentType?
  private(set) var keyboard: UIKeyboardType = .default
  private(set) var returnKey: UIReturnKeyType = .default

  mutating func apply(_ modifier: [String]) -> Bool {
    switch (modifier[0], modifier[1]) {
    case ("autocorrectionDisabled", "true"), ("disableAutocorrection", "true"): autocorrection = .no
    case ("autocorrectionDisabled", "false"), ("disableAutocorrection", "false"): autocorrection = .yes
    case ("disableAutocorrection", "null"): autocorrection = nil
    case ("textInputAutocapitalization", "null"): capitalization = nil
    case ("textInputAutocapitalization", "never"), ("autocapitalization", "none"): capitalization = UITextAutocapitalizationType.none
    case ("textInputAutocapitalization", "words"), ("autocapitalization", "words"): capitalization = .words
    case ("textInputAutocapitalization", "sentences"), ("autocapitalization", "sentences"): capitalization = .sentences
    case ("textInputAutocapitalization", "characters"), ("autocapitalization", "allCharacters"): capitalization = .allCharacters
    case ("textContentType", "null"): contentType = nil
    case ("textContentType", let value):
      if let type = OneNativeStyle.resolveTextContentType(value) { contentType = type }
    case ("keyboardType", let value):
      guard let type = OneNativeStyle.resolveKeyboardType(value) else { return false }
      keyboard = type
    case ("submitLabel", let value):
      guard let label = Self.returnKeys[value] else { return false }
      returnKey = label
    default: return false
    }
    return true
  }

  private static let returnKeys: [String: UIReturnKeyType] = [
    "done": .done, "go": .go, "send": .send, "join": .join, "route": .route, "search": .search,
    "return": .default, "next": .next, "continue": .continue,
  ]
}

private struct DirectInputStyle {
  var text = DirectTextStyle()
  var tint: UIColor?
  var traits = DirectTextInputTraits()
  var isEnabled = true
  var emitsSubmit = false

  init() {}

  init?(_ style: OneNativeStyle) {
    var textStyle = style
    tint = style.tint
    textStyle.tint = nil
    textStyle.sdkModifiers = []
    for modifier in style.sdkModifiers where !traits.apply(modifier) {
      switch (modifier[0], modifier[1]) {
      case ("disabled", "true"): isEnabled = false
      case ("disabled", "false"), ("textFieldStyle", "plain"), ("textFieldStyle", "automatic"): break
      case ("onSubmit", _): emitsSubmit = true
      default: textStyle.sdkModifiers.append(modifier)
      }
    }
    guard let text = DirectTextStyle(textStyle) else { return nil }
    self.text = text
  }
}

private struct OneNativeTextInputContent: View {
  let model: OneNativeTextInputModel
  let secure: Bool

  @ViewBuilder var body: some View {
    let text = Binding(get: { model.controlled.value }, set: { model.change($0) })
    let prompt = model.prompt.isEmpty ? nil : Text(model.prompt)
    if secure {
      fieldModifiers(SecureField(text: text, prompt: prompt) { Text(model.label) })
    } else {
      fieldModifiers(TextField(text: text, prompt: prompt, axis: OneNativeGenerated.axis(model.axis)) { Text(model.label) })
    }
  }

  private func fieldModifiers(_ field: some View) -> some View {
    field
      .onSubmit(of: .text) { model.submit() }
      .oneNativeTextFocus(model.controlledFocus.value, onChange: model.changeFocus)
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
