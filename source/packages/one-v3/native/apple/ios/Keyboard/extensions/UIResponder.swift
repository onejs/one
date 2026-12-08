import Foundation
import UIKit

extension UIResponder {
  static var current: UIResponder? {
    guard let window = UIApplication.shared.activeWindow else { return nil }
    return window.findFirstResponder()
  }
}

extension Optional where Wrapped: UIResponder {
  var reactViewTag: NSNumber {
    return ((self as? UIView)?.superview).reactNativeTag
  }

  var nativeID: String? {
    guard let superview = (self as? UIView)?.superview,
          superview.responds(to: NSSelectorFromString("nativeId"))
    else { return nil }

    return superview.safeValue(forKey: "nativeId") as? String
  }
}

extension Optional where Wrapped: UIResponder {
  var parentScrollView: UIScrollView? {
    var currentResponder: UIResponder? = self

    while let currentView = currentResponder {
      // If the current responder is a vertical, scrollable UIScrollView (excluding UITextView), return it
      if let scrollView = currentView as? UIScrollView,
         !(currentView is UITextView),
         scrollView.frame.width >= scrollView.contentSize.width,
         scrollView.isScrollEnabled
      {
        return scrollView
      }

      // Move to the next responder in the chain
      currentResponder = currentView.next
    }

    // UIScrollView is not found
    return nil
  }
}
