import UIKit

@objcMembers public final class OneNativeSystemDatePickerView: UIView, OneNativeDirectMeasure {
  private let picker = UIDatePicker()
  private var controlled = OneNativeControlled<Double>(0)
  public var onChange: ((Double, Int, Int) -> Void)?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    picker.preferredDatePickerStyle = .compact
    picker.addTarget(self, action: #selector(valueChanged), for: .valueChanged)
    addSubview(picker)
    accessibilityElements = [picker]
    registerForTraitChanges([UITraitPreferredContentSizeCategory.self, UITraitLayoutDirection.self]) {
      (view: OneNativeSystemDatePickerView, _) in view.setNeedsLayout()
    }
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configure(
    _ value: Double, acknowledgedEvent: Int, revision: Int, minimum: Double, maximum: Double,
    components: String, label: String, hint: String, disabled: Bool
  ) {
    if let next = controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    let mode: UIDatePicker.Mode
    switch components {
    case "date": mode = .date
    case "hourAndMinute": mode = .time
    case "dateAndTime": mode = .dateAndTime
    default: preconditionFailure("unsupported DatePicker displayedComponents: \(components)")
    }
    if picker.datePickerMode != mode {
      picker.datePickerMode = mode
      setNeedsLayout()
    }
    let minimumDate = Date(timeIntervalSince1970: minimum / 1_000)
    let maximumDate = Date(timeIntervalSince1970: maximum / 1_000)
    if picker.minimumDate != minimumDate || picker.maximumDate != maximumDate {
      if let previousMax = picker.maximumDate, minimumDate > previousMax {
        picker.maximumDate = maximumDate
      }
      if picker.minimumDate != minimumDate { picker.minimumDate = minimumDate }
      if picker.maximumDate != maximumDate { picker.maximumDate = maximumDate }
    }
    picker.isEnabled = !disabled
    picker.accessibilityLabel = label.isEmpty ? nil : label
    picker.accessibilityHint = hint.isEmpty ? nil : hint
    let selected = min(maximum, max(minimum, controlled.value))
    let date = Date(timeIntervalSince1970: selected / 1_000)
    if picker.date != date {
      picker.setDate(date, animated: false)
      setNeedsLayout()
    }
  }

  public func directSizeThatFits(_ size: CGSize) -> CGSize? {
    let fit = picker.sizeThatFits(UIView.layoutFittingCompressedSize)
    let width = size.width < .greatestFiniteMagnitude ? max(size.width, fit.width) : fit.width
    return CGSize(width: width, height: fit.height)
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    let size = picker.sizeThatFits(UIView.layoutFittingCompressedSize)
    let x = effectiveUserInterfaceLayoutDirection == .rightToLeft ? bounds.maxX - size.width : bounds.minX
    let y = bounds.minY + (max(bounds.height, size.height) - size.height) / 2
    let frame = CGRect(origin: CGPoint(x: x, y: y), size: size)
    if picker.frame != frame { picker.frame = frame }
  }

  @objc private func valueChanged() {
    guard window != nil else { return }
    let value = picker.date.timeIntervalSince1970 * 1_000
    if controlled.change(value) {
      onChange?(value, controlled.eventCount, controlled.revision)
    }
    setNeedsLayout()
  }
}
