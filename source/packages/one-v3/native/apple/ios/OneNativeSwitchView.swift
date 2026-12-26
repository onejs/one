import UIKit

@objcMembers public final class OneNativeSwitchView: UIView, OneNativeDirectMeasure {
  private static let labelSpacing: CGFloat = 8
  private let control = UISwitch()
  private var labelView: UILabel?
  private var controlled = OneNativeControlled(false)
  private var label = ""
  private var hint = ""
  private var hidesLabel = false
  private var checkbox = false
  public var onChange: ((Bool, Int, Int) -> Void)?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    control.addTarget(self, action: #selector(switchChanged), for: .valueChanged)
    addSubview(control)
    control.isAccessibilityElement = true
    accessibilityElements = [control]
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func setCheckbox(_ checkbox: Bool) {
    guard self.checkbox != checkbox else { return }
    self.checkbox = checkbox
    applyAccessibility()
  }

  public func configure(
    _ value: Bool, acknowledgedEvent: Int, revision: Int, label: String,
    hidesLabel: Bool, disabled: Bool, hint: String, tint: UIColor?
  ) {
    if let next = controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    if control.isOn != controlled.value { control.isOn = controlled.value }
    control.isEnabled = !disabled
    if control.onTintColor != tint { control.onTintColor = tint }
    self.hint = hint
    if self.label != label || self.hidesLabel != hidesLabel {
      self.label = label
      self.hidesLabel = hidesLabel
      if hidesLabel { labelView?.removeFromSuperview() }
      labelView?.text = label
      setNeedsLayout()
    }
    applyAccessibility()
  }

  private func applyAccessibility() {
    if checkbox {
      control.isAccessibilityElement = false
      control.accessibilityLabel = nil
      control.accessibilityHint = nil
      control.accessibilityIdentifier = nil
      isAccessibilityElement = true
      accessibilityElements = nil
      accessibilityLabel = label
      accessibilityHint = hint.isEmpty ? nil : hint
      // the words PeachAccessibility gives a checkbox the page draws
      accessibilityValue = [
        NSLocalizedString("checkbox", comment: ""),
        controlled.value
          ? NSLocalizedString("checked", comment: "")
          : NSLocalizedString("unchecked", comment: ""),
      ].joined(separator: ", ")
      accessibilityTraits = control.isEnabled ? [] : .notEnabled
    } else {
      isAccessibilityElement = false
      accessibilityLabel = nil
      accessibilityHint = nil
      accessibilityValue = nil
      accessibilityIdentifier = nil
      accessibilityTraits = []
      control.isAccessibilityElement = true
      control.accessibilityLabel = label
      control.accessibilityHint = hint.isEmpty ? nil : hint
      accessibilityElements = [control]
    }
  }

  public override func accessibilityActivate() -> Bool {
    guard checkbox else { return super.accessibilityActivate() }
    guard control.isEnabled else { return false }
    control.setOn(!control.isOn, animated: true)
    switchChanged()
    return true
  }

  public func directSizeThatFits(_ proposal: CGSize) -> CGSize? {
    let size = control.intrinsicContentSize
    if hidesLabel { return size }
    let minimumWidth = size.width + Self.labelSpacing
    let text = labelSize(width: proposal.width - minimumWidth)
    let width = proposal.width.isFinite && proposal.width < .greatestFiniteMagnitude
      ? max(proposal.width, size.width) : minimumWidth + text.width
    return CGSize(width: width, height: max(size.height, text.height))
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    let size = control.intrinsicContentSize
    let rtl = effectiveUserInterfaceLayoutDirection == .rightToLeft
    let leading = hidesLabel != rtl
    let scale = max(1, traitCollection.displayScale)
    control.frame = CGRect(
      x: leading ? bounds.minX : max(bounds.minX, bounds.maxX - size.width),
      y: ((bounds.midY - size.height / 2) * scale).rounded() / scale,
      width: control.bounds.width,
      height: size.height
    )
    control.oneNativeRefreshTrackBackdrop()
    if !hidesLabel {
      let text = labelSize(width: bounds.width - size.width - Self.labelSpacing)
      if let labelView {
        if labelView.superview == nil { addSubview(labelView) }
        labelView.frame = CGRect(
          x: rtl ? bounds.maxX - text.width : bounds.minX,
          y: ((bounds.midY - text.height / 2) * scale).rounded() / scale,
          width: text.width,
          height: text.height
        )
      }
    }
  }

  private func labelSize(width: CGFloat) -> CGSize {
    let view: UILabel
    if let labelView {
      view = labelView
    } else {
      view = UILabel()
      view.font = .preferredFont(forTextStyle: .body, compatibleWith: traitCollection)
      view.adjustsFontForContentSizeCategory = true
      view.numberOfLines = 0
      view.isAccessibilityElement = false
      view.text = label
      labelView = view
    }
    let available = max(0, width)
    guard available > 0 else { return .zero }
    let size = view.sizeThatFits(CGSize(width: available, height: .greatestFiniteMagnitude))
    return CGSize(width: min(size.width, available), height: size.height)
  }

  @objc private func switchChanged() {
    guard window != nil, controlled.change(control.isOn) else { return }
    if checkbox { applyAccessibility() }
    onChange?(controlled.value, controlled.eventCount, controlled.revision)
  }
}
