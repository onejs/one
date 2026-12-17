#if ONE_GROUP_QUICKLOOK
import SwiftUI
import UIKit
import AVKit
import QuickLook
import Foundation
import ImageIO
import UniformTypeIdentifiers

@MainActor
private protocol QuickLookPresentation: AnyObject where Self: UIViewController {
  var onClose: (() -> Void)? { get set }
  func observeIndexChanges(_ onChange: ((Int) -> Void)?)
  func replaceItems(_ items: [QuickLookSurface.Item])
}

@MainActor
private final class QuickLookModel: ObservableObject {
  @Published var controlled = OneNativeControlled<Bool>(false)
  @Published var url: String = ""
  @Published var items: [OneNativeQuickLookItem] = []
  @Published var initialIndex: Double = 0
  @Published var accessibility = OneNativeAccessibility()
  @Published var swiftStyle = OneNativeStyle()
  var active = false {
    didSet { if oldValue && !active { endPresentation() } }
  }
  var onSDKEvent: ((String, String) -> Void)?
  func emitSDKEvent(_ name: String, _ value: String) { if active { onSDKEvent?(name, value) } }

  var onChange: ((Bool, Int, Int) -> Void)?
  func change(_ value: Bool) {
    guard active, controlled.value != value else { return }
    controlled.change(value)
    onChange?(value, controlled.eventCount, controlled.revision)
  }
  var onError: ((String, Int) -> Void)?
  private var errorCount = 0
  func error(_ message: String) {
    guard active else { return }
    errorCount += 1
    onError?(message, errorCount)
  }

  var onIndexChange: ((Int) -> Void)?
  var onNativeHandle: ((String) -> Void)?
  private var reportsIndexChanges = false
  private var lendsNativeHandle = false
  private weak var presentedPreview: (any QuickLookPresentation)?
  private var lease: String?

  func configureReporting(_ reportsIndexChanges: Bool, lendsNativeHandle: Bool) {
    guard self.reportsIndexChanges != reportsIndexChanges || self.lendsNativeHandle != lendsNativeHandle else { return }
    self.reportsIndexChanges = reportsIndexChanges
    self.lendsNativeHandle = lendsNativeHandle
    updateReporting()
  }

  func didPresent(_ preview: any QuickLookPresentation) {
    guard active else { return }
    presentedPreview = preview
    updateReporting()
  }

  func endPresentation() {
    presentedPreview?.observeIndexChanges(nil)
    presentedPreview = nil
    updateReporting()
  }

  private func updateReporting() {
    presentedPreview?.observeIndexChanges(reportsIndexChanges ? onIndexChange : nil)
    if let preview = presentedPreview, lendsNativeHandle {
      guard lease == nil else { return }
      let next = PeachNativeHandles.lease(preview)
      lease = next
      onNativeHandle?(next)
    } else if let lease {
      PeachNativeHandles.revoke(lease)
      self.lease = nil
      onNativeHandle?("")
    }
  }

  deinit { if let lease { PeachNativeHandles.revoke(lease) } }
}
@objcMembers public final class OneNativeQuickLookView: UIView, OneNativeComposable {
  public var onSDKEvent: ((String, String) -> Void)?

  public var onChange: ((Bool, Int, Int) -> Void)?
  public var onError: ((String, Int) -> Void)?
  public var onIndexChange: ((Int) -> Void)?
  public var onNativeHandle: ((String) -> Void)?
  private var model = QuickLookModel()
  private var presenter: QuickLookSurface.Coordinator?
  private weak var hostParent: UIViewController?
  private var controller: OneNativeHostingController<OneNativeStandalone<QuickLookContent>>?
  private static let defaultStyle = OneNativeStyle()
  private static let defaultAccessibility = OneNativeAccessibility()
  public override init(frame: CGRect) { super.init(frame: frame) }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    let next = OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier)
    if model.accessibility != next {
      model.accessibility = next
      setNeedsLayout()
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
  public func configure(_ value: Bool, acknowledgedEvent: Int, revision: Int, url: String, initialIndex: Double, reportsIndexChanges: Bool, lendsNativeHandle: Bool) {
    if let next = model.controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) { model.controlled = next }
    if model.url != url { model.url = url }
    if model.initialIndex != initialIndex { model.initialIndex = initialIndex }
    model.configureReporting(reportsIndexChanges, lendsNativeHandle: lendsNativeHandle)
    updatePresentation()
  }
  public func setItems(_ items: [[String: Any]]) { model.items = items.map { OneNativeQuickLookItem(url: $0["url"] as! String, title: $0["title"] as! String, sourceIdentifier: $0["sourceIdentifier"] as! String) } }

  private weak var compositionParent: OneNativeCompositionParent?
  public func compositionContent() -> AnyView { AnyView(QuickLookContent(model: model)) }
  // composed, activation follows the parent: a subtree mounted before root attachment
  // stays silent until the root attaches.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    presenter?.stop()
    presenter = nil
    controller?.detach(); controller = nil
    compositionParent = parent
    bindCallbacks()
    model.active = parent.compositionActive
  }
  public func decompose() { compositionParent = nil; model.active = false }
  public func propagateActive(_ active: Bool) { model.active = active }
  public override func didMoveToWindow() { super.didMoveToWindow(); updateHost() }
  public override func didMoveToSuperview() {
    super.didMoveToSuperview()
    if superview == nil { updateHost() }
  }
  public override func layoutSubviews() {
    super.layoutSubviews()
    updateHost()
    guard compositionParent == nil, window != nil else { return }
    // only authored swiftui modifiers need a rendered anchor.
    if model.swiftStyle != Self.defaultStyle || model.accessibility != Self.defaultAccessibility {
      if controller == nil {
        controller = OneNativeHostingController(rootView: OneNativeStandalone(content: QuickLookContent(model: model, presents: false)))
      }
      controller?.attach(to: self)
    } else {
      controller?.detach()
      controller = nil
    }
  }
  private func bindCallbacks() {
    model.onSDKEvent = { [weak self] name, value in self?.onSDKEvent?(name, value) }

    model.onChange = { [weak self] value, count, revision in self?.onChange?(value, count, revision) }
    model.onError = { [weak self] message, errorCount in self?.onError?(message, errorCount) }
    model.onIndexChange = { [weak self] index in self?.onIndexChange?(index) }
    model.onNativeHandle = { [weak self] lease in self?.onNativeHandle?(lease) }
  }
  private func updateHost() {
    guard compositionParent == nil else { return }
    if window != nil {
      hostParent = oneNativeContainingController
      if !model.active { bindCallbacks() }
      model.active = true
    } else {
      controller?.hostLeftWindow(self)
      // a full-screen preview can cover the host without removing it from its screen.
      model.active = hostParent.map { isDescendant(of: $0.view) }
        ?? (superview != nil && superview?.window == nil)
    }
    updatePresentation()
  }
  private func updatePresentation() {
    guard compositionParent == nil else { return }
    guard model.active && model.controlled.value else {
      presenter?.stop()
      return
    }
    guard window != nil else { return }
    if presenter == nil { presenter = QuickLookSurface.Coordinator(model) }
    presenter?.update(self)
  }
  public func reset() {
    compositionParent = nil
    model.active = false; model.onSDKEvent = nil; model.onChange = nil; model.onError = nil
    presenter?.stop()
    presenter = nil
    hostParent = nil
    controller?.detach(); controller = nil; model = QuickLookModel()
  }
}
private struct QuickLookContent: View {
  @ObservedObject var model: QuickLookModel
  var presents = true
  var body: some View {
    Group {
      if presents { QuickLookSurface(model: model) }
      else { Color.clear }
    }
    .oneNativeAccessibility(model.accessibility)
    .oneNativeStyle(model.swiftStyle, emit: model.emitSDKEvent)
  }
}
private struct QuickLookSurface: UIViewControllerRepresentable {
  @ObservedObject var model: QuickLookModel
  func makeCoordinator() -> Coordinator { Coordinator(model) }
  func makeUIViewController(context: Context) -> Anchor {
    let anchor = Anchor()
    anchor.onAppear = { [weak coordinator = context.coordinator, weak anchor] in
      if let view = anchor?.viewIfLoaded { coordinator?.update(view) }
    }
    return anchor
  }
  func updateUIViewController(_ anchor: Anchor, context: Context) {
    context.coordinator.update(anchor.view)
  }
  static func dismantleUIViewController(_ anchor: Anchor, coordinator: Coordinator) {
    coordinator.stop()
  }

  final class Anchor: UIViewController {
    var onAppear: (() -> Void)?
    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      onAppear?()
    }
  }

  enum PreparedContent: Sendable {
    case photo(UIImage)
    case movie
    case document(UIImage?)

    private static let queue = DispatchQueue(label: "one.quicklook.images", qos: .userInitiated)

    var usesGallery: Bool {
      if case .document = self { return false }
      return true
    }

    private static func imageSource(_ url: URL) -> CGImageSource? {
      guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
            let type = CGImageSourceGetType(source),
            UTType(type as String)?.conforms(to: .image) == true else { return nil }
      return source
    }

    static func load(_ url: URL) async -> Self {
      await withCheckedContinuation { continuation in
        queue.async {
          let prepared: Self = autoreleasepool {
            if UTType(filenameExtension: url.pathExtension)?.conforms(to: .movie) == true {
              return .movie
            }
            guard let source = imageSource(url),
                  let image = UIImage(contentsOfFile: url.path)?.preparingForDisplay() else {
              return .document(nil)
            }
            return CGImageSourceGetCount(source) == 1 ? .photo(image) : .document(image)
          }
          continuation.resume(returning: prepared)
        }
      }
    }
  }

  final class Item: NSObject, QLPreviewItem {
    let url: URL
    let title: String
    var previewItemURL: URL? { url }
    var previewItemTitle: String? { title }
    let sourceIdentifier: String
    let sourceIndex: Int
    init(_ url: URL, title: String, sourceIdentifier: String, sourceIndex: Int) {
      self.url = url
      self.title = title.isEmpty ? url.lastPathComponent : title
      self.sourceIdentifier = sourceIdentifier
      self.sourceIndex = sourceIndex
    }
    var sourceView: UIView? {
      guard let source = OneZoomManager.shared.sourceRepository.getSource(identifier: sourceIdentifier)?.view,
            source.window != nil else { return nil }
      return source
    }
  }

  final class Preview: QLPreviewController, QLPreviewControllerDataSource, QLPreviewControllerDelegate, QuickLookPresentation {
    private var items: [Item]
    private let files: PreviewFiles?
    private let transitionSource: Item
    private let transitionImage: UIImage?
    var onClose: (() -> Void)?
    private var closed = false
    private var indexObservation: NSKeyValueObservation?
    private var lastIndex = NSNotFound

    init(items: [Item], index: Int, files: PreviewFiles?, transitionImage: UIImage?) {
      self.items = items
      self.files = files
      self.transitionSource = items[index]
      self.transitionImage = transitionImage
      super.init(nibName: nil, bundle: nil)
      dataSource = self
      delegate = self
      currentPreviewItemIndex = index
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }
    func replaceItems(_ next: [Item]) {
      guard !closed, !next.isEmpty else { return }
      let activeSourceIndex = items.indices.contains(currentPreviewItemIndex)
        ? items[currentPreviewItemIndex].sourceIndex
        : nil
      items = next
      reloadData()
      if let activeSourceIndex,
         let nextIndex = next.firstIndex(where: { $0.sourceIndex == activeSourceIndex }),
         currentPreviewItemIndex != nextIndex {
        lastIndex = nextIndex
        currentPreviewItemIndex = nextIndex
      }
    }
    override func viewDidLoad() {
      super.viewDidLoad()
      view.accessibilityIdentifier = "OneMediaViewerView"
    }
    func observeIndexChanges(_ onChange: ((Int) -> Void)?) {
      guard let onChange else { indexObservation = nil; return }
      guard indexObservation == nil else { return }
      lastIndex = currentPreviewItemIndex
      let controller: QLPreviewController = self
      indexObservation = controller.observe(\.currentPreviewItemIndex, options: [.new]) { [weak self] _, change in
        guard let self, let index = change.newValue, self.items.indices.contains(index),
              index != self.lastIndex else { return }
        self.lastIndex = index
        onChange(self.items[index].sourceIndex)
      }
    }
    override func viewDidDisappear(_ animated: Bool) {
      super.viewDidDisappear(animated)
      guard isBeingDismissed || presentingViewController == nil else { return }
      close()
    }
    // an interactive dismissal can still cancel, so close only once the finger lifts on a committed drag
    func previewControllerWillDismiss(_ controller: QLPreviewController) {
      guard let transition = transitionCoordinator, transition.isInteractive else { close(); return }
      transition.notifyWhenInteractionChanges { [weak self] context in
        if !context.isCancelled { self?.close() }
      }
    }
    func previewController(_ controller: QLPreviewController, transitionViewFor item: QLPreviewItem) -> UIView? {
      (item as? Item)?.sourceView
    }
    // quick look renders its first preview late, so the zoom carries the image itself
    func previewController(_ controller: QLPreviewController, transitionImageFor item: QLPreviewItem, contentRect: UnsafeMutablePointer<CGRect>) -> UIImage? {
      (item as? Item) === transitionSource ? transitionImage : nil
    }
    func numberOfPreviewItems(in controller: QLPreviewController) -> Int { items.count }
    func previewController(_ controller: QLPreviewController, previewItemAt index: Int) -> QLPreviewItem { items[index] }
    private func close() {
      guard !closed else { return }
      closed = true
      onClose?()
    }
  }

  @MainActor
  final class Slot {
    let source: PreviewSource
    let sourceIndex: Int
    var item: Item?
    var prepared: PreparedContent?
    var errorMessage: String?
    private var loadTask: Task<Void, Never>?
    private var waiters: [() -> Void] = []

    init(_ source: PreviewSource, index: Int, item: Item? = nil, prepared: PreparedContent? = nil) {
      self.source = source
      self.sourceIndex = index
      self.item = item
      self.prepared = prepared
    }

    var title: String {
      if let item { return item.title }
      if !source.title.isEmpty { return source.title }
      return URL(string: source.url)?.lastPathComponent ?? ""
    }

    var sourceView: UIView? {
      if let item { return item.sourceView }
      guard let source = OneZoomManager.shared.sourceRepository.getSource(identifier: source.sourceIdentifier)?.view,
            source.window != nil else { return nil }
      return source
    }

    func ensureLoaded(files: PreviewFiles, onUpdate: (() -> Void)? = nil) {
      if prepared != nil || errorMessage != nil {
        onUpdate?()
        return
      }
      if let onUpdate { waiters.append(onUpdate) }
      guard loadTask == nil else { return }
      let source = self.source
      let index = self.sourceIndex
      loadTask = Task { @MainActor [weak self] in
        do {
          let local = try await Coordinator.resolveSource(source, index: index, folder: files.directory)
          try Task.checkCancellation()
          let content = await PreparedContent.load(local)
          try Task.checkCancellation()
          let resolved = try Coordinator.makePreviewItem(local, source: source, index: index, nativeMedia: content.usesGallery)
          guard let self, !Task.isCancelled else { return }
          self.item = resolved
          self.prepared = content
          self.loadTask = nil
          let pending = self.waiters
          self.waiters = []
          for notify in pending { notify() }
        } catch {
          let cancelled = Task.isCancelled
          guard let self else { return }
          self.loadTask = nil
          if !cancelled {
            self.errorMessage = error.localizedDescription
            let pending = self.waiters
            self.waiters = []
            for notify in pending { notify() }
          }
        }
      }
    }

    func cancel() {
      loadTask?.cancel()
      loadTask = nil
      waiters = []
    }
  }

  final class Gallery: UIViewController, UIPageViewControllerDataSource, UIPageViewControllerDelegate, QuickLookPresentation {
    private let slots: [Slot]
    private let files: PreviewFiles
    private var current: Page
    private var pages: [Int: Page] = [:]
    private var appeared = false
    private let pager = UIPageViewController(transitionStyle: .scroll, navigationOrientation: .horizontal)
    private let barItem = UINavigationItem()
    private lazy var shareButton = UIBarButtonItem(barButtonSystemItem: .action, target: self, action: #selector(share))
    private var paging = false
    private var onIndexChange: ((Int) -> Void)?
    private var onError: ((String) -> Void)?
    private weak var coveredView: UIView?
    private var coveredAccessibilityHidden = false
    var onClose: (() -> Void)?

    init(slots: [Slot], selectedIndex: Int, files: PreviewFiles, onError: ((String) -> Void)? = nil) {
      self.slots = slots
      self.files = files
      self.onError = onError
      current = Page(slots[selectedIndex], files: files)
      super.init(nibName: nil, bundle: nil)
      // keep the zoom source and its window's glass views attached during the gallery.
      modalPresentationStyle = .overFullScreen
      modalPresentationCapturesStatusBarAppearance = true
      overrideUserInterfaceStyle = .dark
      if #available(iOS 18.0, *) {
        let options = UIViewController.Transition.ZoomOptions()
        options.interactiveDismissShouldBegin = { [weak self] context in
          guard let self else { return false }
          let velocity = context.velocity
          if abs(velocity.dx) > abs(velocity.dy) {
            let neighbor = current.slot.sourceIndex + (velocity.dx > 0 ? -1 : 1)
            if slots.indices.contains(neighbor) { return false }
          }
          return !paging && !current.isZoomed && presentedViewController == nil
        }
        options.alignmentRectProvider = { [weak self] context in
          guard let self, let page = current.viewIfLoaded, let imageView = current.displayedImage else { return nil }
          let visibleImage = imageView.convert(imageView.bounds, to: page).intersection(page.bounds)
          guard !visibleImage.isEmpty else { return nil }
          let rect = page.convert(visibleImage, to: context.zoomedViewController.view)
          guard let source = current.slot.sourceView else { return rect }
          return rect.oneZoomCropped(toAspectOf: source.bounds.size)
        }
        preferredTransition = .zoom(options: options) { [weak self] _ in
          self?.current.slot.sourceView
        }
      }
      bind(current)
      pages[selectedIndex] = current
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

    private func page(at index: Int) -> Page {
      if let page = pages[index] { return page }
      let page = Page(slots[index], files: files)
      bind(page)
      pages[index] = page
      return page
    }

    private func bind(_ page: Page) {
      page.onResolved = { [weak self, weak page] in
        guard let self, let page else { return }
        if self.current === page {
          self.syncChrome()
          if let error = page.slot.errorMessage { self.onError?(error) }
          else { self.warmNeighbors(around: page.slot.sourceIndex) }
        }
      }
    }

    private func syncChrome() {
      barItem.title = current.slot.title
      shareButton.isEnabled = current.slot.item != nil
    }

    // once the gallery is up, neighbors also build their pages, so a movie's player
    // loads before a swipe reaches it instead of stalling the drag or the opening zoom.
    private func warmNeighbors(around index: Int) {
      let kept = (index - 1)...(index + 1)
      pages = pages.filter { kept.contains($0.key) }
      for target in kept where target != index && slots.indices.contains(target) {
        slots[target].ensureLoaded(files: files)
        if appeared { page(at: target).loadViewIfNeeded() }
      }
    }

    override func viewDidLoad() {
      super.viewDidLoad()
      view.backgroundColor = .black
      view.accessibilityIdentifier = "OneMediaViewerView"
      view.accessibilityViewIsModal = true

      let bar = UINavigationBar()
      let appearance = UINavigationBarAppearance()
      appearance.configureWithTransparentBackground()
      bar.standardAppearance = appearance
      bar.scrollEdgeAppearance = appearance
      barItem.leftBarButtonItem = UIBarButtonItem(barButtonSystemItem: .close, target: self, action: #selector(close))
      barItem.leftBarButtonItem?.accessibilityIdentifier = "one-media-viewer-close"
      shareButton.accessibilityIdentifier = "one-media-viewer-share"
      barItem.rightBarButtonItem = shareButton
      bar.items = [barItem]
      bar.translatesAutoresizingMaskIntoConstraints = false
      view.addSubview(bar)

      pager.dataSource = self
      pager.delegate = self
      pager.setViewControllers([current], direction: .forward, animated: false)
      addChild(pager)
      pager.view.translatesAutoresizingMaskIntoConstraints = false
      view.addSubview(pager.view)
      pagerScrollView?.isScrollEnabled = slots.count > 1
      syncChrome()
      NSLayoutConstraint.activate([
        bar.leadingAnchor.constraint(equalTo: view.leadingAnchor),
        bar.trailingAnchor.constraint(equalTo: view.trailingAnchor),
        bar.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
        pager.view.leadingAnchor.constraint(equalTo: view.leadingAnchor),
        pager.view.trailingAnchor.constraint(equalTo: view.trailingAnchor),
        pager.view.topAnchor.constraint(equalTo: bar.bottomAnchor),
        pager.view.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
      ])
      pager.didMove(toParent: self)
      if current.slot.prepared != nil {
        warmNeighbors(around: current.slot.sourceIndex)
      }
    }

    override func viewDidAppear(_ animated: Bool) {
      super.viewDidAppear(animated)
      appeared = true
      if current.slot.prepared != nil {
        warmNeighbors(around: current.slot.sourceIndex)
      }
      guard coveredView == nil, let underlay = presentingViewController?.viewIfLoaded else { return }
      coveredView = underlay
      coveredAccessibilityHidden = underlay.accessibilityElementsHidden
      underlay.accessibilityElementsHidden = true
    }

    override func viewDidDisappear(_ animated: Bool) {
      super.viewDidDisappear(animated)
      guard isBeingDismissed || presentingViewController == nil else { return }
      for slot in slots { slot.cancel() }
      coveredView?.accessibilityElementsHidden = coveredAccessibilityHidden
      coveredView = nil
      onClose?()
      onClose = nil
    }

    func observeIndexChanges(_ onChange: ((Int) -> Void)?) {
      onIndexChange = onChange
    }

    private var pagerScrollView: UIScrollView? {
      pager.viewIfLoaded?.subviews.first { $0 is UIScrollView } as? UIScrollView
    }

    func replaceItems(_ items: [Item]) {}

    private func adjacent(to controller: UIViewController, offset: Int) -> UIViewController? {
      guard let page = controller as? Page else { return nil }
      let target = page.slot.sourceIndex + offset
      return slots.indices.contains(target) ? self.page(at: target) : nil
    }

    func pageViewController(_ pager: UIPageViewController, viewControllerBefore controller: UIViewController) -> UIViewController? {
      adjacent(to: controller, offset: -1)
    }

    func pageViewController(_ pager: UIPageViewController, viewControllerAfter controller: UIViewController) -> UIViewController? {
      adjacent(to: controller, offset: 1)
    }

    func pageViewController(_ pager: UIPageViewController, willTransitionTo pendingViewControllers: [UIViewController]) {
      paging = true
    }

    func pageViewController(_ pager: UIPageViewController, didFinishAnimating finished: Bool, previousViewControllers: [UIViewController], transitionCompleted completed: Bool) {
      paging = false
      if completed, let page = pager.viewControllers?.first as? Page {
        current = page
        syncChrome()
        onIndexChange?(page.slot.sourceIndex)
        if page.slot.prepared != nil {
          warmNeighbors(around: page.slot.sourceIndex)
        }
      }
    }

    @objc private func close() { dismiss(animated: true) }

    @objc private func share() {
      guard let item = current.slot.item else { return }
      let sheet = UIActivityViewController(activityItems: [item.url], applicationActivities: nil)
      sheet.popoverPresentationController?.barButtonItem = shareButton
      present(sheet, animated: true)
    }
  }

  final class Page: UIViewController, UIScrollViewDelegate {
    let slot: Slot
    private let files: PreviewFiles
    var onResolved: (() -> Void)?
    private var installed = false
    private let spinner = UIActivityIndicatorView(style: .large)
    private let errorLabel = UILabel()
    private let scroll = UIScrollView()
    private let imageView = UIImageView()
    private var moviePlayer: AVPlayer?
    private var viewport = CGSize.zero

    init(_ slot: Slot, files: PreviewFiles) {
      self.slot = slot
      self.files = files
      super.init(nibName: nil, bundle: nil)
      slot.ensureLoaded(files: files) { [weak self] in
        guard let self else { return }
        if self.isViewLoaded { self.applySlot() }
        self.onResolved?()
      }
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

    var displayedImage: UIImageView? { imageView.image == nil ? nil : imageView }
    var isZoomed: Bool { scroll.zoomScale > scroll.minimumZoomScale }

    override func viewDidLoad() {
      super.viewDidLoad()
      spinner.color = .white
      spinner.hidesWhenStopped = true
      spinner.translatesAutoresizingMaskIntoConstraints = false
      view.addSubview(spinner)
      NSLayoutConstraint.activate([
        spinner.centerXAnchor.constraint(equalTo: view.centerXAnchor),
        spinner.centerYAnchor.constraint(equalTo: view.centerYAnchor),
      ])
      applySlot()
    }

    private func applySlot() {
      guard !installed else { return }
      if let content = slot.prepared, let item = slot.item {
        installed = true
        spinner.stopAnimating()
        install(content, item: item)
        return
      }
      if let message = slot.errorMessage {
        installed = true
        spinner.stopAnimating()
        errorLabel.text = message
        errorLabel.textColor = .secondaryLabel
        errorLabel.font = .preferredFont(forTextStyle: .callout)
        errorLabel.numberOfLines = 0
        errorLabel.textAlignment = .center
        errorLabel.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(errorLabel)
        NSLayoutConstraint.activate([
          errorLabel.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 24),
          errorLabel.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -24),
          errorLabel.centerYAnchor.constraint(equalTo: view.centerYAnchor),
        ])
        return
      }
      spinner.startAnimating()
    }

    private func install(_ content: PreparedContent, item: Item) {
      switch content {
      case .document(let transitionImage):
        installChild(Preview(items: [item], index: 0, files: nil, transitionImage: transitionImage))
      case .photo(let image):
        installPhoto(image, title: item.title)
      case .movie:
        let controller = AVPlayerViewController()
        let player = AVPlayer(url: item.url)
        controller.player = player
        moviePlayer = player
        installChild(controller)
      }
    }

    private func installChild(_ child: UIViewController) {
      addChild(child)
      child.view.frame = view.bounds
      child.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      view.addSubview(child.view)
      child.didMove(toParent: self)
    }

    override func viewDidDisappear(_ animated: Bool) {
      super.viewDidDisappear(animated)
      moviePlayer?.pause()
    }

    private func installPhoto(_ image: UIImage, title: String) {
      scroll.frame = view.bounds
      scroll.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      scroll.delegate = self
      scroll.maximumZoomScale = 5
      scroll.panGestureRecognizer.isEnabled = false
      scroll.showsHorizontalScrollIndicator = false
      scroll.showsVerticalScrollIndicator = false
      scroll.contentInsetAdjustmentBehavior = .never
      view.addSubview(scroll)

      imageView.image = image
      imageView.isAccessibilityElement = true
      imageView.accessibilityLabel = title
      imageView.accessibilityIdentifier = "one-media-viewer-image"
      scroll.addSubview(imageView)

      let tap = UITapGestureRecognizer(target: self, action: #selector(toggleZoom(_:)))
      tap.numberOfTapsRequired = 2
      scroll.addGestureRecognizer(tap)
      view.setNeedsLayout()
    }

    override func viewDidLayoutSubviews() {
      super.viewDidLayoutSubviews()
      let size = scroll.bounds.size
      guard let image = imageView.image, size != viewport, size.width > 0, size.height > 0 else { return }
      viewport = size
      let fit = min(size.width / image.size.width, size.height / image.size.height)
      scroll.zoomScale = scroll.minimumZoomScale
      imageView.frame = CGRect(origin: .zero, size: CGSize(width: image.size.width * fit, height: image.size.height * fit))
      scroll.contentSize = imageView.bounds.size
      centerImage()
    }

    func viewForZooming(in scrollView: UIScrollView) -> UIView? { imageView }

    func scrollViewDidZoom(_ scrollView: UIScrollView) {
      scroll.panGestureRecognizer.isEnabled = isZoomed
      centerImage()
    }

    private func centerImage() {
      let x = max(0, (scroll.bounds.width - scroll.contentSize.width) / 2)
      let y = max(0, (scroll.bounds.height - scroll.contentSize.height) / 2)
      scroll.contentInset = UIEdgeInsets(top: y, left: x, bottom: y, right: x)
    }

    @objc private func toggleZoom(_ gesture: UITapGestureRecognizer) {
      if isZoomed {
        scroll.setZoomScale(scroll.minimumZoomScale, animated: true)
      } else {
        let anchor = gesture.location(in: imageView)
        let width = scroll.bounds.width / 2
        let height = scroll.bounds.height / 2
        scroll.zoom(to: CGRect(x: anchor.x - width / 2, y: anchor.y - height / 2, width: width, height: height), animated: true)
      }
    }
  }

  final class PreviewFiles: Sendable {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent("one-preview-" + UUID().uuidString)

    deinit {
      DispatchQueue.global(qos: .utility).async { [directory] in
        try? FileManager.default.removeItem(at: directory)
      }
    }
  }

  struct PreviewSource: Sendable {
    let url: String
    let title: String
    let sourceIdentifier: String
  }

  @MainActor
  final class Coordinator {
    let model: QuickLookModel
    var preview: (any QuickLookPresentation)?
    var loading: Task<Void, Never>?
    var prefetching: Task<Void, Never>?
    var request = UUID()
    init(_ model: QuickLookModel) { self.model = model }

    private nonisolated static func writeBytes(
      _ data: Data,
      response: URLResponse?,
      source: PreviewSource,
      url: URL,
      index: Int,
      folder: URL
    ) throws -> URL {
      let page = folder.appendingPathComponent(String(index))
      try FileManager.default.createDirectory(at: page, withIntermediateDirectories: true)
      let name = source.title.isEmpty ? (response?.suggestedFilename ?? url.lastPathComponent) : source.title
      var destination = page.appendingPathComponent(URL(fileURLWithPath: name).lastPathComponent)
      if let mime = response?.mimeType, let type = UTType(mimeType: mime),
         type != .data, let ext = type.preferredFilenameExtension,
         UTType(filenameExtension: destination.pathExtension) != type {
        destination = destination.deletingPathExtension().appendingPathExtension(ext)
      } else if destination.pathExtension.isEmpty {
        var ext = url.pathExtension.isEmpty ? URL(fileURLWithPath: response?.suggestedFilename ?? "").pathExtension : url.pathExtension
        if ext.isEmpty,
           let image = CGImageSourceCreateWithData(data as CFData, nil),
           let type = CGImageSourceGetType(image),
           let inferred = UTType(type as String)?.preferredFilenameExtension {
          ext = inferred
        }
        if !ext.isEmpty { destination.appendPathExtension(ext) }
      }
      try data.write(to: destination, options: .atomic)
      return destination
    }

    private nonisolated static func cachedResponse(for url: URL) -> CachedURLResponse? {
      guard let cached = URLCache.shared.cachedResponse(for: URLRequest(url: url)) else { return nil }
      if let http = cached.response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
        return nil
      }
      return cached
    }

    @concurrent nonisolated static func resolveSource(
      _ source: PreviewSource,
      index: Int,
      folder: URL,
      download: Bool = true
    ) async throws -> URL {
      guard let url = URL(string: source.url) else {
        throw NSError(domain: "One.QuickLook", code: 3, userInfo: [NSLocalizedDescriptionKey: "Invalid preview URL."])
      }
      if url.isFileURL {
        return url
      }
      if url.scheme == "data" {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let data = try Data(contentsOf: url)
        guard let image = CGImageSourceCreateWithData(data as CFData, nil),
              let type = CGImageSourceGetType(image),
              let ext = UTType(type as String)?.preferredFilenameExtension else {
          throw NSError(domain: "One.QuickLook", code: 2, userInfo: [NSLocalizedDescriptionKey: "This file cannot be previewed."])
        }
        let local = folder.appendingPathComponent(String(index)).appendingPathExtension(ext)
        try data.write(to: local)
        return local
      }
      if let cached = cachedResponse(for: url) {
        try Task.checkCancellation()
        return try writeBytes(cached.data, response: cached.response, source: source, url: url, index: index, folder: folder)
      }
      // one serves bundle resources by content hash in a hosted preview. materialize
      // the selected image before uikit asks for its zoom alignment, as for a file url.
      if !download {
        guard url.pathComponents.dropLast().suffix(2).elementsEqual(["__peach", "one-core"]),
              UTType(filenameExtension: url.pathExtension)?.conforms(to: .image) == true else { return url }
      }
      let (data, response) = try await URLSession.shared.data(for: URLRequest(url: url))
      guard let response = response as? HTTPURLResponse, (200..<300).contains(response.statusCode) else {
        throw NSError(domain: "One.QuickLook", code: 1, userInfo: [NSLocalizedDescriptionKey: "The preview could not be downloaded."])
      }
      try Task.checkCancellation()
      return try writeBytes(data, response: response, source: source, url: url, index: index, folder: folder)
    }

    @MainActor
    static func makePreviewItem(_ local: URL, source: PreviewSource, index: Int, nativeMedia: Bool) throws -> Item {
      guard FileManager.default.isReadableFile(atPath: local.path),
            nativeMedia || QLPreviewController.canPreview(local as NSURL) else {
        throw NSError(domain: "One.QuickLook", code: 2, userInfo: [NSLocalizedDescriptionKey: "This file cannot be previewed."])
      }
      return Item(local, title: source.title, sourceIdentifier: source.sourceIdentifier, sourceIndex: index)
    }

    private func attachAndPresent(_ controller: any QuickLookPresentation, over root: UIViewController) {
      controller.onClose = { [weak self, weak controller] in
        guard let self, let controller, self.preview === controller else { return }
        self.prefetching?.cancel()
        self.prefetching = nil
        self.preview = nil
        self.model.endPresentation()
        self.model.change(false)
      }
      preview = controller
      loading = nil
      present(controller, over: root)
    }

    func update(_ host: UIView) {
      guard model.controlled.value else { stop(); return }
      guard host.window != nil, preview == nil, loading == nil else { return }
      let sources: [PreviewSource] = model.items.isEmpty
        ? [PreviewSource(url: model.url, title: "", sourceIdentifier: "")]
        : model.items.map { PreviewSource(url: $0.url, title: $0.title, sourceIdentifier: $0.sourceIdentifier) }
      let initialIndex = Int(model.initialIndex)
      let selected = sources.indices.contains(initialIndex) ? initialIndex : 0
      let files = PreviewFiles()

      let request = UUID()
      self.request = request
      loading = Task { @MainActor [weak self, weak host] in
        guard let self, self.request == request else { return }
        guard let host, host.window != nil else { self.loading = nil; return }
        do {
          let selectedURL = try await Self.resolveSource(sources[selected], index: selected, folder: files.directory, download: false)
          try Task.checkCancellation()
          let prepared = selectedURL.isFileURL ? await PreparedContent.load(selectedURL) : nil
          try Task.checkCancellation()
          let selectedItem = try prepared.map {
            try Self.makePreviewItem(selectedURL, source: sources[selected], index: selected, nativeMedia: $0.usesGallery)
          }
          guard self.request == request, model.active, model.controlled.value,
                let root = host.window?.rootViewController else {
            if self.request == request { loading = nil }
            return
          }
          // the gallery shows progress while an uncached selection downloads.
          guard let selectedItem, let prepared, !prepared.usesGallery else {
            let slots = sources.enumerated().map { index, source in
              index == selected
                ? Slot(source, index: index, item: selectedItem, prepared: prepared)
                : Slot(source, index: index)
            }
            let controller = Gallery(slots: slots, selectedIndex: selected, files: files) { [weak self] message in
              self?.model.error(message)
            }
            attachAndPresent(controller, over: root)
            return
          }

          var initialResolved: [Item] = []
          var pendingRemote: [(index: Int, source: PreviewSource)] = []
          var resolvedIndex = 0
          for (index, source) in sources.enumerated() {
            try Task.checkCancellation()
            if index == selected {
              resolvedIndex = initialResolved.count
              initialResolved.append(selectedItem)
              continue
            }
            if let url = URL(string: source.url), url.isFileURL {
              if let sibling = try? Self.makePreviewItem(url, source: source, index: index, nativeMedia: false) {
                initialResolved.append(sibling)
              }
            } else {
              pendingRemote.append((index, source))
            }
          }
          try Task.checkCancellation()
          guard self.request == request, model.active, model.controlled.value,
                let root = host.window?.rootViewController else {
            if self.request == request { loading = nil }
            return
          }
          let transitionImage: UIImage?
          if case .document(let image) = prepared { transitionImage = image } else { transitionImage = nil }
          let controller = Preview(items: initialResolved, index: resolvedIndex, files: files, transitionImage: transitionImage)
          attachAndPresent(controller, over: root)

          if !pendingRemote.isEmpty {
            let localByIndex = Dictionary(uniqueKeysWithValues: initialResolved.map { ($0.sourceIndex, $0) })
            let total = sources.count
            prefetching = Task { @MainActor [weak self, weak controller] in
              var resolvedURLs: [(Int, PreviewSource, URL)] = []
              await withTaskGroup(of: (Int, PreviewSource, URL?).self) { group in
                for pending in pendingRemote {
                  group.addTask {
                    let local = try? await Self.resolveSource(pending.source, index: pending.index, folder: files.directory)
                    return (pending.index, pending.source, local)
                  }
                }
                for await (index, source, local) in group {
                  if let local { resolvedURLs.append((index, source, local)) }
                }
              }
              guard !Task.isCancelled, let self, let controller, self.preview === controller else { return }
              var resolvedByIndex = localByIndex
              for (index, source, local) in resolvedURLs {
                guard !Task.isCancelled else { return }
                if let item = try? Self.makePreviewItem(local, source: source, index: index, nativeMedia: false) {
                  resolvedByIndex[index] = item
                }
              }
              guard !Task.isCancelled, self.preview === controller else { return }
              var ordered: [Item] = []
              ordered.reserveCapacity(resolvedByIndex.count)
              for index in 0..<total {
                if let item = resolvedByIndex[index] { ordered.append(item) }
              }
              if ordered.count > initialResolved.count {
                controller.replaceItems(ordered)
              }
            }
          }
        } catch {
          let cancelled = Task.isCancelled
          guard self.request == request else { return }
          loading = nil
          if !cancelled {
            model.error(error.localizedDescription)
            model.change(false)
          }
        }
      }
    }

    // a reopen tapped while the last preview is still settling waits for that dismissal to end
    func present(_ controller: any QuickLookPresentation, over root: UIViewController) {
      var presenter = root
      while let presented = presenter.presentedViewController {
        if presented.isBeingDismissed, let transition = presented.transitionCoordinator {
          transition.animate(alongsideTransition: nil) { [weak self] _ in
            guard let self, self.preview === controller else { return }
            self.present(controller, over: root)
          }
          return
        }
        presenter = presented
      }
      presenter.present(controller, animated: true) { [weak self, weak controller] in
        guard let self, let controller, self.preview === controller else { return }
        self.model.didPresent(controller)
      }
    }
    func stop() {
      guard loading != nil || prefetching != nil || preview != nil else { return }
      request = UUID()
      loading?.cancel()
      loading = nil
      prefetching?.cancel()
      prefetching = nil
      guard let controller = preview else { return }
      preview = nil
      model.endPresentation()
      if controller.isBeingDismissed {
        controller.transitionCoordinator?.animate(alongsideTransition: nil) { context in
          if context.isCancelled {
            DispatchQueue.main.async { controller.presentingViewController?.dismiss(animated: true) }
          }
        }
        return
      }
      controller.presentingViewController?.dismiss(animated: true)
    }
  }
}


#endif
