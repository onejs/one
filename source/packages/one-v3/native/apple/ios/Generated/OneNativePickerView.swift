import SwiftUI
import UIKit

private struct PickerOption: Equatable {
  let tag: String
  let title: String
}

private struct DirectPickerMenu: Equatable {
  let options: [PickerOption]
  let selected: PickerOption
  let isEnabled: Bool
  let tint: UIColor?
}

private struct DirectPickerSelection: Equatable {
  let options: [PickerOption]
  var selectedTag: String
  let isEnabled: Bool
  let tint: UIColor?
  var selectedIndex: Int? { options.firstIndex(where: { $0.tag == selectedTag }) }
}

private final class PickerWheel: UIPickerView, UIPickerViewDataSource, UIPickerViewAccessibilityDelegate {
  private var options: [PickerOption] = []
  private var font = UIFont.systemFont(ofSize: 21)
  private var rowHeight: CGFloat = 30
  var onSelect: ((String) -> Void)?

  override init(frame: CGRect) {
    super.init(frame: frame)
    dataSource = self
    delegate = self
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  func apply(_ model: DirectPickerSelection) {
    let metrics = UIFontMetrics(forTextStyle: .title3)
    let nextFont = metrics.scaledFont(for: .systemFont(ofSize: 21), compatibleWith: traitCollection)
    if options != model.options || font != nextFont {
      options = model.options
      font = nextFont
      rowHeight = metrics.scaledValue(for: 30, compatibleWith: traitCollection)
      reloadAllComponents()
    }
    isUserInteractionEnabled = model.isEnabled
    tintColor = model.tint
    accessibilityTraits = model.isEnabled ? [] : .notEnabled
    let row = model.selectedIndex ?? 0
    if options.indices.contains(row), selectedRow(inComponent: 0) != row {
      selectRow(row, inComponent: 0, animated: false)
    }
  }

  func numberOfComponents(in pickerView: UIPickerView) -> Int { 1 }
  func pickerView(_ pickerView: UIPickerView, numberOfRowsInComponent component: Int) -> Int { options.count }
  func pickerView(_ pickerView: UIPickerView, rowHeightForComponent component: Int) -> CGFloat { rowHeight }
  func pickerView(_ pickerView: UIPickerView, titleForRow row: Int, forComponent component: Int) -> String? {
    options.indices.contains(row) ? options[row].title : nil
  }
  func pickerView(_ pickerView: UIPickerView, viewForRow row: Int, forComponent component: Int, reusing view: UIView?) -> UIView {
    let label = view as? UILabel ?? UILabel()
    label.font = font
    label.textColor = .label
    label.textAlignment = .center
    label.text = self.pickerView(pickerView, titleForRow: row, forComponent: component)
    return label
  }
  func pickerView(_ pickerView: UIPickerView, didSelectRow row: Int, inComponent component: Int) {
    guard options.indices.contains(row) else { return }
    onSelect?(options[row].tag)
  }
  func pickerView(_ pickerView: UIPickerView, accessibilityLabelForComponent component: Int) -> String? {
    accessibilityLabel
  }
  func pickerView(_ pickerView: UIPickerView, accessibilityHintForComponent component: Int) -> String? {
    accessibilityHint
  }
}

private final class PickerModel: ObservableObject {
  @Published var controlled = OneNativeControlled<String>("")
  @Published var label: String = ""
  @Published var accessibility = OneNativeAccessibility()
  @Published var swiftStyle = OneNativeStyle()
  var active = false
  var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

  var onChange: ((String, Int, Int) -> Void)?
  func change(_ value: String) {
    guard active, controlled.value != value else { return }
    controlled.change(value)
    onChange?(value, controlled.eventCount, controlled.revision)
  }
}
@objcMembers public final class OneNativePickerView: UIView, OneNativeComposable, OneNativeCompositionParent, OneNativeDirectMeasure {
  public var onSDKEvent: ((String, String) -> Void)?

  public var onChange: ((String, Int, Int) -> Void)?
  private var model = PickerModel()
  private let content = OneNativeChildren()
  private var childViews: [OneNativeTextView] = []
  public var compositionActive: Bool { model.active }
  public var onHeight: ((CGFloat) -> Void)?
  private var controller: OneNativeHostingController<OneNativeMeasuredStandalone<PickerContent>>?
  private var directButton: UIButton?
  private var appliedMenu: DirectPickerMenu?
  private var directSegmented: UISegmentedControl?
  #if arch(wasm32) || arch(wasm64)
  private var segmentHeights: (layout: CGFloat, render: CGFloat) = (0, 0)
  #endif
  private var appliedSegmented: DirectPickerSelection?
  private var directWheel: PickerWheel?
  private var lastHeight: CGFloat?
  public override init(frame: CGRect) {
    super.init(frame: frame)
    if #available(iOS 17.0, *) {
      registerForTraitChanges([UITraitPreferredContentSizeCategory.self]) {
        (view: OneNativePickerView, _) in view.setNeedsLayout()
      }
    }
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      updateDirectAccessibility()
    }
  }
  public func configureStyle(_ style: [String: Any]) {
    let next = OneNativeStyle(dictionary: style)
    if model.swiftStyle != next {
      let previousRows = model.swiftStyle.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      let nextRows = next.sdkModifiers.filter { $0.first?.hasPrefix("listRow") == true }
      model.swiftStyle = next
      if previousRows != nextRows { compositionParent?.refreshRow(for: self) }
      setNeedsLayout()
    }
  }
  public func configure(_ value: String, acknowledgedEvent: Int, revision: Int, label: String) {
    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      model.controlled = next
      setNeedsLayout()
    }
    if model.label != label {
      model.label = label
      updateDirectAccessibility()
    }
  }

  public func insertChild(_ child: UIView, at index: Int) {
    guard let option = child as? OneNativeTextView else {
      preconditionFailure("iOS.Picker accepts Text children")
    }
    let at = min(index, childViews.count)
    childViews.insert(option, at: at)
    option.composeInto(self)
    option.onContentChange = { [weak self] in self?.setNeedsLayout() }
    content.items.insert(
      OneNativeComposedChild(id: String(describing: ObjectIdentifier(child)),
        sourceID: ObjectIdentifier(child), content: option.compositionContent()), at: at)
    setNeedsLayout()
  }
  public func removeChild(_ child: UIView) {
    guard let index = childViews.firstIndex(where: { $0 === child }) else { return }
    let option = childViews.remove(at: index)
    option.onContentChange = nil
    option.decompose()
    content.items.removeAll { $0.sourceID == ObjectIdentifier(child) }
    setNeedsLayout()
  }

  private func directPickerStyle(style target: String) -> (isEnabled: Bool, tint: UIColor?)? {
    guard compositionParent == nil else { return nil }
    var base = model.swiftStyle
    let tint = base.tint
    base.tint = nil
    guard !base.hasBaseStyle else { return nil }
    var matchedStyle = false
    var isEnabled = true
    for modifier in base.sdkModifiers {
      guard modifier.count == 2 else { return nil }
      let value = modifier[1]
      switch modifier[0] {
      case "pickerStyle" where value == target:
        matchedStyle = true
      case "disabled" where value == "true" || value == "false":
        if value == "true" { isEnabled = false }
      case "labelsHidden" where value == "true" || value == "false":
        break
      case "fixedSizeWithNoArguments" where value == "true":
        break
      default:
        return nil
      }
    }
    guard matchedStyle else { return nil }
    return (isEnabled, tint)
  }

  private var directMenu: DirectPickerMenu? {
    guard let parsed = directPickerStyle(style: "menu") else { return nil }
    let options = childViews.compactMap { child in
      child.pickerOption.map { PickerOption(tag: $0.tag, title: $0.title) }
    }
    guard options.count == childViews.count,
      let selected = options.first(where: { $0.tag == model.controlled.value })
    else { return nil }
    return DirectPickerMenu(options: options, selected: selected, isEnabled: parsed.isEnabled, tint: parsed.tint)
  }

  private func directSelection(style: String) -> DirectPickerSelection? {
    guard let parsed = directPickerStyle(style: style) else { return nil }
    let options = childViews.compactMap { child in
      child.pickerOption.map { PickerOption(tag: $0.tag, title: $0.title) }
    }
    guard !options.isEmpty, options.count == childViews.count else { return nil }
    return DirectPickerSelection(
      options: options,
      selectedTag: model.controlled.value,
      isEnabled: parsed.isEnabled,
      tint: parsed.tint
    )
  }

  private func button(for next: DirectPickerMenu) -> UIButton {
    let button: UIButton
    if let existing = directButton {
      button = existing
    } else {
      button = UIButton(type: .system)
      button.showsMenuAsPrimaryAction = true
      button.changesSelectionAsPrimaryAction = true
      directButton = button
    }
    if next != appliedMenu {
      let actions = next.options.map { option in
        UIAction(
          title: option.title, identifier: UIAction.Identifier(option.tag),
          state: option.tag == next.selected.tag ? .on : .off
        ) { [weak self] _ in self?.select(option.tag) }
      }
      button.menu = UIMenu(options: .singleSelection, children: actions)
      var configuration = UIButton.Configuration.plain()
      configuration.title = next.selected.title
      configuration.indicator = .popup
      button.configuration = configuration
      button.isEnabled = next.isEnabled
      button.tintColor = next.tint
      appliedMenu = next
      updateDirectAccessibility()
    }
    return button
  }

  private func segmentedControl(for next: DirectPickerSelection) -> UISegmentedControl {
    let control: UISegmentedControl
    if let existing = directSegmented {
      control = existing
    } else {
      control = UISegmentedControl()
      control.addTarget(self, action: #selector(segmentedChanged(_:)), for: .valueChanged)
      directSegmented = control
    }
    if next != appliedSegmented {
      let optionsChanged = appliedSegmented?.options != next.options
      if optionsChanged {
        control.removeAllSegments()
        #if arch(wasm32) || arch(wasm64)
        // measure the bar heights before inserting titles so UIKit skips text shaping.
        segmentHeights = (control.intrinsicContentSize.height, control.sizeThatFits(.zero).height)
        #endif
        for (index, option) in next.options.enumerated() {
          control.insertSegment(withTitle: option.title, at: index, animated: false)
        }
      }
      // layout can run after uikit selects a segment and before valueChanged.
      let targetIndex = next.selectedIndex ?? UISegmentedControl.noSegment
      if (optionsChanged || appliedSegmented?.selectedTag != next.selectedTag),
         control.selectedSegmentIndex != targetIndex {
        control.selectedSegmentIndex = targetIndex
      }
      control.isEnabled = next.isEnabled
      // swiftui's segmented style tints the control, never its selected segment.
      control.tintColor = next.tint
      appliedSegmented = next
      updateDirectAccessibility()
    }
    return control
  }

  @objc private func segmentedChanged(_ sender: UISegmentedControl) {
    let index = sender.selectedSegmentIndex
    guard let segmented = appliedSegmented, index >= 0, index < segmented.options.count else { return }
    let tag = segmented.options[index].tag
    appliedSegmented?.selectedTag = tag
    updateDirectAccessibility()
    select(tag)
  }

  private func wheelControl() -> PickerWheel {
    if let directWheel { return directWheel }
    let wheel = PickerWheel()
    wheel.onSelect = { [weak self] tag in self?.select(tag) }
    directWheel = wheel
    updateDirectAccessibility()
    return wheel
  }

  private func select(_ tag: String) {
    if let menu = directMenu {
      guard menu.isEnabled, menu.options.contains(where: { $0.tag == tag }) else { return }
      model.change(tag)
      setNeedsLayout()
      return
    }
    if let selection = directSelection(style: "segmented") ?? directSelection(style: "wheel") {
      guard selection.isEnabled, selection.options.contains(where: { $0.tag == tag }) else {
        setNeedsLayout()
        return
      }
      model.change(tag)
      setNeedsLayout()
    }
  }

  private func updateDirectAccessibility() {
    let ax = model.accessibility
    if let button = directButton {
      let label = [model.label, appliedMenu?.selected.title ?? ""].filter { !$0.isEmpty }.joined(separator: ", ")
      button.accessibilityLabel = ax.label.isEmpty ? label : ax.label
      button.accessibilityValue = ax.value.isEmpty ? nil : ax.value
      button.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
      button.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
    }
    if let control = directSegmented {
      let selectedTitle = appliedSegmented.flatMap { seg in seg.selectedIndex.map { seg.options[$0].title } } ?? ""
      let label = [model.label, selectedTitle].filter { !$0.isEmpty }.joined(separator: ", ")
      control.accessibilityLabel = ax.label.isEmpty ? label : ax.label
      control.accessibilityValue = ax.value.isEmpty ? nil : ax.value
      control.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
      control.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
    }
    if let wheel = directWheel {
      wheel.accessibilityLabel = ax.label.isEmpty ? model.label : ax.label
      wheel.accessibilityValue = ax.value.isEmpty ? nil : ax.value
      wheel.accessibilityHint = ax.hint.isEmpty ? nil : ax.hint
      wheel.accessibilityIdentifier = ax.identifier.isEmpty ? nil : ax.identifier
    }
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    if let directMenu {
      let intrinsic = button(for: directMenu).intrinsicContentSize
      return intrinsic.width <= size.width ? intrinsic : nil
    }
    if let directSegmentedModel = directSelection(style: "segmented") {
      // match SwiftUI's segmented Picker: layout reports intrinsicContentSize.height (31pt)
      // while the UISegmentedControl itself renders at sizeThatFits(.zero).height (32pt).
      let control = segmentedControl(for: directSegmentedModel)
      guard size.width > 0 && size.width < .greatestFiniteMagnitude else { return control.intrinsicContentSize }
      #if arch(wasm32) || arch(wasm64)
      return CGSize(width: size.width, height: segmentHeights.layout)
      #else
      return CGSize(width: size.width, height: control.intrinsicContentSize.height)
      #endif
    }
    if directSelection(style: "wheel") != nil {
      let intrinsic = wheelControl().intrinsicContentSize
      let width = size.width > 0 && size.width.isFinite && size.width < .greatestFiniteMagnitude
        ? size.width : intrinsic.width
      return CGSize(width: width, height: intrinsic.height)
    }
    return nil
  }

  private func removeButton() {
    directButton?.removeFromSuperview()
    directButton = nil
    appliedMenu = nil
  }

  private func removeSegmented() {
    directSegmented?.removeFromSuperview()
    directSegmented = nil
    appliedSegmented = nil
  }

  private func removeWheel() {
    directWheel?.removeFromSuperview()
    directWheel = nil
  }

  private func removeDirectControls() {
    removeButton()
    removeSegmented()
    removeWheel()
    lastHeight = nil
  }
  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(PickerContent(model: model, content: content)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    removeDirectControls()
    controller?.detach(); controller = nil
    compositionParent = parent
    bindCallbacks()
    propagateActive(parent.compositionActive)
  }
  public func decompose() { compositionParent = nil; propagateActive(false); setNeedsLayout() }
  public func propagateActive(_ active: Bool) {
    model.active = active
    for child in childViews { child.propagateActive(active) }
  }
  public override func didMoveToWindow() {
    super.didMoveToWindow()
    if window != nil && bounds.width == 0 { setNeedsLayout() }
    else { updateHost() }
  }
  public override func layoutSubviews() { super.layoutSubviews(); updateHost() }
  private func bindCallbacks() {
    model.onSDKEvent = { [weak self] name, value in self?.onSDKEvent?(name, value) }

    model.onChange = { [weak self] value, count, revision in self?.onChange?(value, count, revision) }
  }
  private func updateHost() {
    guard compositionParent == nil else { return }
    propagateActive(false)
    guard window != nil else { controller?.hostLeftWindow(self); return }
    if let directMenu {
      removeSegmented()
      removeWheel()
      let button = button(for: directMenu)
      let size = button.intrinsicContentSize
      if size.width <= bounds.width {
        controller?.detach()
        controller = nil
        if button.superview == nil {
          addSubview(button)
          bindCallbacks()
        }
        let x = effectiveUserInterfaceLayoutDirection == .rightToLeft ? bounds.maxX - size.width : bounds.minX
        button.frame = CGRect(x: x, y: bounds.midY - size.height / 2, width: size.width, height: size.height)
        propagateActive(true)
        if lastHeight != size.height {
          lastHeight = size.height
          onHeight?(size.height)
        }
        return
      }
      button.removeFromSuperview()
      lastHeight = nil
    } else if let directSegmentedModel = directSelection(style: "segmented") {
      removeButton()
      removeWheel()
      let control = segmentedControl(for: directSegmentedModel)
      #if arch(wasm32) || arch(wasm64)
      let (layoutHeight, minimumHeight) = segmentHeights
      #else
      let layoutHeight = control.intrinsicContentSize.height
      let minimumHeight = control.sizeThatFits(.zero).height
      #endif
      let renderHeight = max(bounds.height, minimumHeight)
      controller?.detach()
      controller = nil
      if control.superview == nil {
        addSubview(control)
        bindCallbacks()
      }
      control.frame = CGRect(x: bounds.minX, y: bounds.minY, width: bounds.width, height: renderHeight)
      propagateActive(true)
      if lastHeight != layoutHeight {
        lastHeight = layoutHeight
        onHeight?(layoutHeight)
      }
      return
    } else if let wheelModel = directSelection(style: "wheel") {
      removeButton()
      removeSegmented()
      let wheel = wheelControl()
      let height = wheel.intrinsicContentSize.height
      controller?.detach()
      controller = nil
      if wheel.superview == nil {
        addSubview(wheel)
        bindCallbacks()
      }
      wheel.frame = CGRect(x: bounds.minX, y: bounds.midY - height / 2, width: bounds.width, height: height)
      wheel.apply(wheelModel)
      propagateActive(true)
      if lastHeight != height {
        lastHeight = height
        onHeight?(height)
      }
      return
    } else {
      removeDirectControls()
    }
    if controller == nil {
      bindCallbacks()
      controller = OneNativeHostingController(rootView: OneNativeMeasuredStandalone(content: PickerContent(model: model, content: content), onHeight: { [weak self] height in self?.onHeight?(height) }))
    }
    controller?.attach(to: self)
    propagateActive(controller?.isAttached == true)
  }
  public func reset() {
    compositionParent = nil
    for child in childViews {
      child.onContentChange = nil
      child.decompose()
    }
    childViews.removeAll()
    content.items = []
    removeDirectControls()
    model.active = false; model.onSDKEvent = nil; model.onChange = nil
    controller?.detach(); controller = nil; model = PickerModel()
  }
}
private struct PickerContent: View {
  @ObservedObject var model: PickerModel
  @ObservedObject var content: OneNativeChildren
  var body: some View {
    Picker(selection: Binding(
        get: { model.controlled.value },
        set: { value in model.change(value) }
      )) {
        ForEach(content.items) { child in child.content }
      } label: {
        Text(model.label)
      }
      .oneNativeAccessibility(model.accessibility)
      .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
