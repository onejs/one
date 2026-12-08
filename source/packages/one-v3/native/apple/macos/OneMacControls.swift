import AppKit

@objc(OneMacButtonHostView)
final class OneMacButtonHostView: NSView, OneMacosButtonHosting {
  private let button = NSButton(frame: .zero)
  @objc var onPress: (() -> Void)?
  @objc var title = "" { didSet { if title != oldValue { button.title = title } } }
  @objc var systemImage = "" {
    didSet {
      guard systemImage != oldValue else { return }
      button.image = systemImage.isEmpty ? nil : NSImage(systemSymbolName: systemImage, accessibilityDescription: nil)
      button.imagePosition = title.isEmpty ? .imageOnly : .imageLeading
    }
  }
  @objc var disabled = false { didSet { if disabled != oldValue { button.isEnabled = !disabled } } }
  @objc var bordered = true { didSet { if bordered != oldValue { button.isBordered = bordered } } }
  // the accent bezel of a dialog's confirming button. it takes no return key
  // equivalent, so a caller that already handles return does not confirm twice.
  @objc var prominent = false { didSet { if prominent != oldValue { button.bezelColor = prominent ? .controlAccentColor : nil } } }

  override init(frame: NSRect) {
    super.init(frame: frame)
    button.bezelStyle = .rounded
    button.setButtonType(.momentaryPushIn)
    button.target = self
    button.action = #selector(press)
    button.autoresizingMask = [.width, .height]
    button.frame = bounds
    addSubview(button)
    setAccessibilityElement(false)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

  @objc private func press() {
    guard !disabled else { return }
    onPress?()
  }

  override func accessibilityPerformPress() -> Bool {
    guard !disabled else { return false }
    button.performClick(nil)
    return true
  }
}

@objc(OneMacSegmentedControlHostView)
final class OneMacSegmentedControlHostView: NSView, OneMacosSegmentedControlHosting {
  private let control = NSSegmentedControl()
  private var controlled = OneNativeControlled(-1)
  @objc var onChange: ((Int, Int, Int) -> Void)?
  @objc var disabled = false { didSet { if disabled != oldValue { control.isEnabled = !disabled } } }
  @objc var controlRole = "automatic" {
    didSet {
      guard controlRole != oldValue else { return }
      if #available(macOS 27.0, *) {
        switch controlRole {
        case "tabs": control.role = .tabs
        case "valueSelection": control.role = .valueSelection
        default: control.role = .automatic
        }
        control.segmentStyle = controlRole == "automatic" ? .rounded : .automatic
      }
    }
  }
  @objc var labels: [String] = [] {
    didSet {
      guard labels != oldValue else { return }
      control.segmentCount = labels.count
      for (index, label) in labels.enumerated() {
        control.setLabel(label, forSegment: index)
      }
      displayValue()
    }
  }

  override init(frame: NSRect) {
    super.init(frame: frame)
    control.trackingMode = .selectOne
    control.segmentStyle = .rounded
    control.target = self
    control.action = #selector(selectSegment)
    control.autoresizingMask = [.width, .height]
    control.frame = bounds
    addSubview(control)
    setAccessibilityElement(false)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

  private func displayValue() {
    let target = labels.indices.contains(controlled.value) ? controlled.value : -1
    if control.selectedSegment != target {
      control.selectedSegment = target
    }
  }

  @objc func applyValue(_ value: Int, acknowledged: Int, revision: Int) {
    if let next = controlled.applying(value, acknowledged: acknowledged, revision: revision) {
      controlled = next
    }
    displayValue()
  }

  @objc private func selectSegment() {
    guard !disabled, labels.indices.contains(control.selectedSegment) else { return }
    guard controlled.change(control.selectedSegment) else { return }
    onChange?(controlled.value, controlled.eventCount, controlled.revision)
  }
}

@objc(OneMacPopUpButtonHostView)
final class OneMacPopUpButtonHostView: NSView, OneMacosPopUpButtonHosting {
  private let control = NSPopUpButton(frame: .zero, pullsDown: false)
  private var controlled = OneNativeControlled(-1)
  @objc var onChange: ((Int, Int, Int) -> Void)?
  @objc var disabled = false { didSet { if disabled != oldValue { control.isEnabled = !disabled } } }
  @objc var labels: [String] = [] {
    didSet {
      guard labels != oldValue else { return }
      control.removeAllItems()
      // addItems(withTitles:) drops duplicate titles, so each item is added on its own
      for label in labels {
        control.addItem(withTitle: "")
        control.lastItem?.title = label
      }
      displayValue()
    }
  }

  override init(frame: NSRect) {
    super.init(frame: frame)
    if #available(macOS 26.0, *) {
      control.bezelStyle = .glass
      control.borderShape = .capsule
    }
    control.target = self
    control.action = #selector(selectItem)
    control.autoresizingMask = [.width, .height]
    control.frame = bounds
    addSubview(control)
    setAccessibilityElement(false)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

  private func displayValue() {
    let target = labels.indices.contains(controlled.value) ? controlled.value : -1
    if control.indexOfSelectedItem != target {
      control.selectItem(at: target)
    }
  }

  @objc func applyValue(_ value: Int, acknowledged: Int, revision: Int) {
    if let next = controlled.applying(value, acknowledged: acknowledged, revision: revision) {
      controlled = next
    }
    displayValue()
  }

  @objc private func selectItem() {
    guard !disabled, labels.indices.contains(control.indexOfSelectedItem) else { return }
    guard controlled.change(control.indexOfSelectedItem) else {
      displayValue()
      return
    }
    onChange?(controlled.value, controlled.eventCount, controlled.revision)
  }
}
