import Observation
import SwiftUI
import UIKit

@MainActor @Observable private final class TextEditorModel {
  var controlled = OneNativeControlled<String>("")
  var controlledFocus = OneNativeControlled<Bool>(false)
  var accessibility = OneNativeAccessibility()
  var swiftStyle = OneNativeStyle()

  @ObservationIgnored var active = false
  @ObservationIgnored var hasNativeFocus = false
  @ObservationIgnored weak var owner: OneNativeTextEditorView?
  @ObservationIgnored private var syncStateId: Int32 = 0
  @ObservationIgnored private var syncToken = 0

  func bindSyncState(_ id: Int32) {
    guard id != syncStateId else { return }
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(syncStateId, token: syncToken) }
    syncStateId = id
    syncToken = 0
    guard id != 0 else { return }
    if let current = OneNativeSyncRegistry.get(id) as? String { controlled.adopt(current) }
    syncToken = OneNativeSyncRegistry.observe(id) { [weak self] value in
      guard let self, let next = value as? String, self.controlled.adopt(next) else { return }
      self.owner?.syncText()
    }
  }

  deinit {
    if syncStateId != 0 { OneNativeSyncRegistry.unobserve(syncStateId, token: syncToken) }
  }

  func change(_ value: String) {
    guard active, controlled.change(value) else { return }
    if syncStateId != 0 { OneNativeSyncRegistry.set(syncStateId, value: value as NSObject) }
    owner?.onChange?(value, controlled.eventCount, controlled.revision)
  }

  func changeFocus(_ value: Bool) {
    hasNativeFocus = value
    guard active, controlledFocus.change(value) else { return }
    owner?.onFocusChange?(value, controlledFocus.eventCount, controlledFocus.revision)
  }

  func emitSDKEvent(_ name: String, _ value: String) {
    if active { owner?.onSDKEvent?(name, value) }
  }
}

@objcMembers public final class OneNativeTextEditorView: UIView, OneNativeComposable, OneNativeFocusedContent, UITextViewDelegate {
  public var onSDKEvent: ((String, String) -> Void)?
  public var onChange: ((String, Int, Int) -> Void)?
  public var onFocusChange: ((Bool, Int, Int) -> Void)?
  @nonobjc var containsComposedFocus: Bool { model.hasNativeFocus }

  private var model = TextEditorModel()
  private var controller: OneNativeHostingController<OneNativeStandalone<TextEditorContent>>?
  private weak var compositionParent: OneNativeCompositionParent?
  private var directStyle: DirectTextEditorStyle? = DirectTextEditorStyle()
  private var editor: UITextView?
  private var appliedSizeCategory: UIContentSizeCategory?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    model.owner = self
    registerForTraitChanges([UITraitPreferredContentSizeCategory.self, UITraitLayoutDirection.self, OneNativeDeferredFocus.self, OneNativeKeyboardToolbar.self]) {
      (view: OneNativeTextEditorView, _) in view.setNeedsLayout()
    }
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      if let editor { applyAccessibility(to: editor) }
    }
  }

  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    let previous = model.swiftStyle
    guard previous != next else { return }
    model.swiftStyle = next
    directStyle = DirectTextEditorStyle(next)
    appliedSizeCategory = nil
    setNeedsLayout()
    if previous.sdkModifiers.filter({ OneNativeStyle.isListRowModifier($0[0]) })
      != next.sdkModifiers.filter({ OneNativeStyle.isListRowModifier($0[0]) }) {
      compositionParent?.refreshRow(for: self)
    }
  }

  public func configure(_ value: String, acknowledgedEvent: Int, revision: Int, syncStateId: Int, focused: Bool, acknowledgedFocusEvent: Int, focusRevision: Int) {
    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) { model.controlled = next }
    model.bindSyncState(Int32(syncStateId))
    syncText()
    if let next = model.controlledFocus.applying(focused, acknowledged: acknowledgedFocusEvent, revision: focusRevision) {
      model.controlledFocus = next
      if let editor { syncFocus(editor) }
    }
  }

  public func compositionContent() -> AnyView { AnyView(TextEditorContent(model: model)) }

  public func composeInto(_ parent: OneNativeCompositionParent) {
    model.active = false
    removeEditor()
    controller?.detach()
    controller = nil
    model.hasNativeFocus = false
    compositionParent = parent
    model.active = parent.compositionActive
  }

  public func decompose() {
    compositionParent = nil
    model.active = false
    model.hasNativeFocus = false
    setNeedsLayout()
  }

  public func propagateActive(_ active: Bool) { model.active = active }
  public override func didMoveToWindow() { super.didMoveToWindow(); updateHost() }
  public override func layoutSubviews() { super.layoutSubviews(); updateHost() }

  private func updateHost() {
    guard compositionParent == nil else { return }
    guard window != nil else {
      model.active = false
      editor?.resignFirstResponder()
      model.hasNativeFocus = false
      controller?.hostLeftWindow(self)
      return
    }
    if let directStyle, !traitCollection[OneNativeKeyboardToolbar.self] {
      if controller != nil {
        model.active = false
        controller?.detach()
        controller = nil
        model.hasNativeFocus = false
      }
      mountEditor(directStyle)
      return
    }
    model.active = false
    removeEditor()
    if controller == nil {
      controller = OneNativeHostingController(rootView: OneNativeStandalone(content: TextEditorContent(model: model)))
    }
    controller?.attach(to: self)
    model.active = controller?.isAttached == true
  }

  private func mountEditor(_ style: DirectTextEditorStyle) {
    let control = editor ?? UITextView()
    if editor == nil {
      editor = control
      control.delegate = self
      control.contentInsetAdjustmentBehavior = .never
      control.showsHorizontalScrollIndicator = false
      applyAccessibility(to: control)
      syncText()
      addSubview(control)
    }
    let traits = traitCollection
    if appliedSizeCategory != traits.preferredContentSizeCategory {
      appliedSizeCategory = traits.preferredContentSizeCategory
      control.font = style.text.font(compatibleWith: traits)
      control.textColor = style.text.color
      control.tintColor = style.tint
      control.backgroundColor = style.hidesBackground ? .clear : .systemBackground
      control.autocorrectionType = style.traits.autocorrection ?? .default
      control.autocapitalizationType = style.traits.capitalization ?? .sentences
      control.keyboardType = style.traits.keyboard
      control.textContentType = style.traits.contentType
      control.returnKeyType = style.traits.returnKey
      if control.isFirstResponder { control.reloadInputViews() }
    }
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    let alignment: NSTextAlignment
    switch style.text.alignment {
    case "center": alignment = .center
    case "trailing": alignment = rtl ? .left : .right
    default: alignment = .natural
    }
    if control.textAlignment != alignment { control.textAlignment = alignment }
    if control.frame != bounds { control.frame = bounds }

    let wasActive = model.active
    model.active = true
    syncFocus(control)
    if !wasActive, model.controlledFocus.value, !control.isFirstResponder {
      DispatchQueue.main.async { [weak self, weak control] in
        if let control { self?.syncFocus(control) }
      }
    }
  }

  fileprivate func syncText() {
    guard let editor, editor.text != model.controlled.value else { return }
    editor.text = model.controlled.value
  }

  private func syncFocus(_ control: UITextView) {
    guard control === editor, model.active else { return }
    control.oneNativeSyncTextFocus(model.controlledFocus.value)
  }

  private func applyAccessibility(to control: UITextView) {
    let ax = model.accessibility
    control.accessibilityLabel = ax.label.isEmpty ? nil : ax.label
    control.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
    control.accessibilityValue = ax.value.isEmpty ? nil : ax.value
    control.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
  }

  public func textViewDidChange(_ textView: UITextView) { model.change(textView.text ?? "") }
  public func textViewDidBeginEditing(_ textView: UITextView) { model.changeFocus(true) }
  public func textViewDidEndEditing(_ textView: UITextView) { model.changeFocus(false) }

  private func removeEditor() {
    guard let editor else { return }
    editor.delegate = nil
    editor.resignFirstResponder()
    editor.removeFromSuperview()
    self.editor = nil
    model.hasNativeFocus = false
    appliedSizeCategory = nil
  }

  public func reset() {
    compositionParent = nil
    model.active = false
    model.bindSyncState(0)
    model.owner = nil
    removeEditor()
    controller?.detach()
    controller = nil
    model = TextEditorModel()
    model.owner = self
    directStyle = DirectTextEditorStyle()
    setNeedsLayout()
  }
}

private struct DirectTextEditorStyle {
  var text = DirectTextStyle()
  var traits = DirectTextInputTraits()
  var tint: UIColor?
  var hidesBackground = false

  init() {}

  init?(_ style: OneNativeStyle) {
    var textStyle = style
    tint = style.tint
    textStyle.tint = nil
    textStyle.sdkModifiers = []
    for modifier in style.sdkModifiers where !traits.apply(modifier) {
      switch (modifier[0], modifier[1]) {
      case ("textEditorStyle", "automatic"), ("disabled", "false"): break
      case ("scrollContentBackground", "hidden"): hidesBackground = true
      case ("scrollContentBackground", "automatic"), ("scrollContentBackground", "visible"): hidesBackground = false
      case ("multilineTextAlignmentWithTextAlignment", _), ("monospaced", _),
           ("monospacedDigit", _), ("foregroundColor", _):
        textStyle.sdkModifiers.append(modifier)
      default: return nil
      }
    }
    guard let text = DirectTextStyle(textStyle) else { return nil }
    self.text = text
  }
}

private struct TextEditorContent: View {
  let model: TextEditorModel
  var body: some View {
    TextEditor(text: Binding(
        get: { model.controlled.value },
        set: { value in model.change(value) }
      ))
      .oneNativeTextFocus(model.controlledFocus.value, onChange: model.changeFocus)
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
