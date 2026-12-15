import SwiftUI

// react native declares accessibility props on every component through ViewProps, and UIKit
// applies them to the backing UIView. a composed control's UIView is never displayed, so there
// they do nothing. forwarding them into the SwiftUI content is what makes one prop mean the
// same thing standalone and composed.
public struct OneNativeAccessibility: Equatable {
  public var label = ""
  public var hint = ""
  public var value = ""
  public var identifier = ""
  public init() {}
  public init(label: String, hint: String, value: String, identifier: String) {
    self.label = label
    self.hint = hint
    self.value = value
    self.identifier = identifier
  }
}

extension View {
  @ViewBuilder public func oneNativeAccessibility(
    _ accessibility: OneNativeAccessibility,
    decorativeWhenUnlabeled: Bool = false,
    containsChildren: Bool = false
  ) -> some View {
    if containsChildren {
      // a stack is no element of its own, so its identifier would land on every child.
      // containing them makes the stack one element and keeps each child's own props.
      // swiftui reuses a lone child container as this element, so a stack whose only child
      // is another identified stack shares one element with it and the outer props win.
      if accessibility == OneNativeAccessibility() {
        self
      } else {
        self
          .accessibilityElement(children: .contain)
          .oneNativeAccessibilityFields(accessibility)
      }
    } else if decorativeWhenUnlabeled {
      self
        .accessibilityElement(children: .ignore)
        .oneNativeAccessibilityFields(accessibility)
        .accessibilityAddTraits(.isImage)
        .accessibilityHidden(accessibility.label.isEmpty)
    } else {
      self.oneNativeAccessibilityFields(accessibility)
    }
  }

  @ViewBuilder fileprivate func oneNativeAccessibilityFields(
    _ accessibility: OneNativeAccessibility
  ) -> some View {
    if accessibility == OneNativeAccessibility() {
      self
    } else {
      self
        .oneNativeAccessibilityIdentifier(accessibility.identifier)
        .oneNativeAccessibilityLabel(accessibility.label)
        .oneNativeAccessibilityHint(accessibility.hint)
        .oneNativeAccessibilityValue(accessibility.value)
    }
  }

  // an empty string means the prop was not set. applying it anyway would erase the control's
  // own label, so each modifier is skipped instead of passed an empty Text.
  @ViewBuilder fileprivate func oneNativeAccessibilityIdentifier(_ text: String) -> some View {
    if text.isEmpty { self } else { accessibilityIdentifier(text) }
  }
  @ViewBuilder fileprivate func oneNativeAccessibilityLabel(_ text: String) -> some View {
    if text.isEmpty { self } else { accessibilityLabel(Text(text)) }
  }
  @ViewBuilder fileprivate func oneNativeAccessibilityHint(_ text: String) -> some View {
    if text.isEmpty { self } else { accessibilityHint(Text(text)) }
  }
  @ViewBuilder fileprivate func oneNativeAccessibilityValue(_ text: String) -> some View {
    if text.isEmpty { self } else { accessibilityValue(Text(text)) }
  }
}

extension OneNativeAccessibility {
  public func apply(to view: UIView, defaultLabel: String? = nil) {
    view.accessibilityLabel = label.isEmpty ? defaultLabel : label
    view.accessibilityHint = hint.isEmpty ? nil : hint
    view.accessibilityValue = value.isEmpty ? nil : value
    view.accessibilityIdentifier = identifier.isEmpty ? nil : identifier
  }
}
