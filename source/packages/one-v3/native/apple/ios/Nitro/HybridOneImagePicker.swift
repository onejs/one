#if ONE_GROUP_PHOTOS
import AVFoundation
import ImageIO
import NitroModules
import UniformTypeIdentifiers
#if os(macOS)
  import AppKit
#else
  import PhotosUI
  import UIKit
#endif

// imperative image picker: PHPickerViewController for the library, which
// needs no permission, UIImagePickerController for the crop UI and the
// camera, which captures a photo unless mediaTypes is videos-only. picked
// assets are copied into the app cache and returned as file uris. backing
// out, a denied permission, and a missing camera all resolve canceled; only
// runtime failures reject. all state is touched on the main queue only.
final class HybridOneImagePicker: HybridOneImagePickerSpec {
  private static let failed = "E_IMAGE_PICKER_FAILED"
  #if !os(macOS)
  private let delegate = HybridOneImagePickerDelegate()
  #endif
  private var pending: (verb: String, promise: Promise<ImagePickerNativeResult>)?
  // set on launch, read by the picker delegate; one request is in flight at a time.
  private var allowsImages = false
  private var allowsVideos = false
  private var quality = 1.0

  #if !os(macOS)
  override init() {
    super.init()
    delegate.owner = self
  }
  #endif

  // MARK: entry points

  func launchLibrary(options: ResolvedImagePickerOptions) throws -> Promise<ImagePickerNativeResult>
  {
    let promise = Promise<ImagePickerNativeResult>()
    DispatchQueue.main.async {
      guard self.takePending("launchLibrary", promise) else { return }
      let allowsImages = options.mediaTypes.contains(.images)
      let allowsVideos = options.mediaTypes.contains(.videos)
      if !allowsImages && !allowsVideos {
        // unreachable from the js entries, which validate first; settle
        // rather than hang a direct caller.
        self.rejectPending("launchLibrary", "mediaTypes must list at least one media type")
        return
      }
      self.quality = options.quality
      if options.allowsEditing {
        // the crop UI edits one image: js rejects anything else first.
        guard allowsImages && !allowsVideos else {
          self.rejectPending("launchLibrary", "allowsEditing only supports images")
          return
        }
        #if os(macOS)
        self.rejectPending("launchLibrary", "allowsEditing is unavailable on macOS")
        #else
        self.presentLibraryEditor()
        #endif
        return
      }
      self.allowsImages = allowsImages
      self.allowsVideos = allowsVideos
      #if os(macOS)
      PeachMacPresentPhotos(allowsImages, allowsVideos, Int(options.selectionLimit)) { result, urls in
        if result == "failed" {
          self.rejectPending("launchLibrary", "the photo picker could not open or copy a photo")
          return
        }
        guard let urls, !urls.isEmpty else {
          self.resolvePendingCanceled()
          return
        }
        self.load(urls.compactMap(URL.init(string:)).map { url in
          (UTType(filenameExtension: url.pathExtension)?.identifier, { done in
            done(url, nil)
            try? FileManager.default.removeItem(at: url.deletingLastPathComponent())
          })
        }, quality: self.quality)
      }
      #else
      guard let presenter = Self.topViewController(), presenter.presentedViewController == nil
      else {
        self.rejectPending("launchLibrary", "found no view controller to present from")
        return
      }
      var config = PHPickerConfiguration()
      if allowsImages && allowsVideos {
        config.filter = .any(of: [.images, .videos])
      } else if allowsVideos {
        config.filter = .videos
      } else {
        config.filter = .images
      }
      // zero is unlimited on both sides, so the value passes through.
      config.selectionLimit = Int(options.selectionLimit)
      config.selection = .ordered
      if #available(iOS 17.0, *) {
        // compatible transcodes modern captures (heic) to the widely readable
        // representation, so the provider yields public.jpeg.
        config.preferredAssetRepresentationMode = .compatible
      }
      let picker = PHPickerViewController(configuration: config)
      picker.delegate = self.delegate
      picker.presentationController?.delegate = self.delegate
      picker.modalPresentationStyle = .automatic
      presenter.present(picker, animated: true)
      #endif
    }
    return promise
  }

  func launchCamera(options: ResolvedImagePickerOptions) throws -> Promise<ImagePickerNativeResult>
  {
    let promise = Promise<ImagePickerNativeResult>()
    DispatchQueue.main.async {
      guard self.takePending("launchCamera", promise) else { return }
      #if os(macOS)
      // a simulated app has no camera, as on the ios simulator
      self.resolvePendingCanceled()
      #else
      // refusing and missing hardware are ordinary outcomes: both resolve
      // canceled, like backing out of the picker.
      if !UIImagePickerController.isSourceTypeAvailable(.camera) {
        self.resolvePendingCanceled()
        return
      }
      // without the key the os kills the app on first camera access, so the
      // missing manifest entry is a rejection naming the fix, not a crash.
      if !Self.cameraDeclared {
        self.rejectPending(
          "launchCamera",
          "camera needs NSCameraUsageDescription: set native.app imagePicker.camera and rerun one prebuild"
        )
        return
      }
      // a photo unless mediaTypes is videos-only; mixed requests capture a
      // photo on both platforms, so shared code stays predictable.
      let wantsVideo =
        options.mediaTypes.contains(.videos) && !options.mediaTypes.contains(.images)
      if options.allowsEditing && wantsVideo {
        // unreachable from the js entries, which validate first.
        self.rejectPending("launchCamera", "allowsEditing only supports images")
        return
      }
      if wantsVideo && !Self.microphoneDeclared {
        self.rejectPending(
          "launchCamera",
          "camera video needs NSMicrophoneUsageDescription: set native.app imagePicker.microphone and rerun one prebuild"
        )
        return
      }
      self.quality = options.quality
      switch AVCaptureDevice.authorizationStatus(for: .video) {
      case .denied, .restricted:
        self.resolvePendingCanceled()
      case .notDetermined:
        AVCaptureDevice.requestAccess(for: .video) { granted in
          DispatchQueue.main.async {
            if granted {
              self.presentCamera(
                wantsVideo: wantsVideo, allowsEditing: options.allowsEditing,
                videoMaxDuration: options.videoMaxDuration, videoQuality: options.videoQuality)
            } else {
              self.resolvePendingCanceled()
            }
          }
        }
      default:
        self.presentCamera(
          wantsVideo: wantsVideo, allowsEditing: options.allowsEditing,
          videoMaxDuration: options.videoMaxDuration, videoQuality: options.videoQuality)
      }
      #endif
    }
    return promise
  }

  #if os(macOS)
  // the simulated app's own grant, which never asks for the mac's camera
  private var cameraGranted = false

  func getCameraPermissions() throws -> Promise<CameraPermissionResponse> {
    Promise.resolved(withResult: CameraPermissionResponse(
      status: cameraGranted ? .granted : .undetermined, granted: cameraGranted, canAskAgain: true))
  }

  func requestCameraPermissions() throws -> Promise<CameraPermissionResponse> {
    cameraGranted = true
    return try getCameraPermissions()
  }
  #else
  func getCameraPermissions() throws -> Promise<CameraPermissionResponse> {
    // a read, never a prompt; outside the pending slot so it answers during a pick.
    return Promise.resolved(withResult: Self.cameraPermissionResponse())
  }

  func requestCameraPermissions() throws -> Promise<CameraPermissionResponse> {
    if !Self.cameraDeclared {
      return Promise.rejected(
        withError: oneNativeError(
          Self.failed,
          "ImagePicker.requestCameraPermissions: camera needs NSCameraUsageDescription: set native.app imagePicker.camera and rerun one prebuild"
        ))
    }
    if AVCaptureDevice.authorizationStatus(for: .video) != .notDetermined {
      return Promise.resolved(withResult: Self.cameraPermissionResponse())
    }
    let promise = Promise<CameraPermissionResponse>()
    AVCaptureDevice.requestAccess(for: .video) { _ in
      DispatchQueue.main.async {
        promise.resolve(withResult: Self.cameraPermissionResponse())
      }
    }
    return promise
  }

  private static var cameraDeclared: Bool {
    return Bundle.main.object(forInfoDictionaryKey: "NSCameraUsageDescription") != nil
  }

  private static var microphoneDeclared: Bool {
    return Bundle.main.object(forInfoDictionaryKey: "NSMicrophoneUsageDescription") != nil
  }

  private static func cameraPermissionResponse() -> CameraPermissionResponse {
    switch AVCaptureDevice.authorizationStatus(for: .video) {
    case .authorized:
      return CameraPermissionResponse(status: .granted, granted: true, canAskAgain: true)
    case .notDetermined:
      return CameraPermissionResponse(status: .undetermined, granted: false, canAskAgain: true)
    default:
      return CameraPermissionResponse(status: .denied, granted: false, canAskAgain: false)
    }
  }

  // MARK: camera

  private func presentCamera(
    wantsVideo: Bool, allowsEditing: Bool, videoMaxDuration: Double, videoQuality: String
  ) {
    guard let presenter = Self.topViewController(), presenter.presentedViewController == nil
    else {
      rejectPending("launchCamera", "found no view controller to present from")
      return
    }
    let picker = UIImagePickerController()
    picker.sourceType = .camera
    if wantsVideo {
      picker.mediaTypes = [UTType.movie.identifier]
      if videoMaxDuration > 0 {
        picker.videoMaximumDuration = videoMaxDuration
      }
      picker.videoQuality = Self.captureQuality(videoQuality)
    } else {
      picker.mediaTypes = [UTType.image.identifier]
      picker.allowsEditing = allowsEditing
    }
    picker.delegate = delegate
    picker.presentationController?.delegate = delegate
    presenter.present(picker, animated: true)
  }

  private static func captureQuality(_ videoQuality: String) -> UIImagePickerController.QualityType {
    switch videoQuality {
    case "medium": return .typeMedium
    case "low": return .typeLow
    default: return .typeHigh
    }
  }

  // MARK: library crop UI

  // the legacy picker with editing shows the system crop UI (always
  // square on ios) for one library image.
  private func presentLibraryEditor() {
    guard let presenter = Self.topViewController(), presenter.presentedViewController == nil
    else {
      rejectPending("launchLibrary", "found no view controller to present from")
      return
    }
    let picker = UIImagePickerController()
    picker.sourceType = .photoLibrary
    picker.mediaTypes = [UTType.image.identifier]
    picker.allowsEditing = true
    picker.delegate = delegate
    picker.presentationController?.delegate = delegate
    presenter.present(picker, animated: true)
  }

  fileprivate func pickerDidFinish(
    _ picker: UIImagePickerController, info: [UIImagePickerController.InfoKey: Any]
  ) {
    let mediaType = info[.mediaType] as? String
    if mediaType == UTType.movie.identifier {
      oneUIKitDismiss(picker, animated: true) {
        guard let url = info[.mediaURL] as? URL else {
          self.rejectPending("launchCamera", "the camera returned no video")
          return
        }
        self.finishVideo(source: url, verb: "launchCamera", removeSource: false)
      }
      return
    }
    // a photo: the crop UI result when editing, the original otherwise.
    let image = (info[.editedImage] ?? info[.originalImage]) as? UIImage
    oneUIKitDismiss(picker, animated: true) {
      guard let image else {
        self.rejectPending(self.pendingVerb(), "the picker returned no image")
        return
      }
      self.finishPhoto(image: image, verb: self.pendingVerb())
    }
  }

  private func pendingVerb() -> String {
    return pending?.verb ?? "launchCamera"
  }

  fileprivate func pickerDidCancel(_ picker: UIImagePickerController) {
    oneUIKitDismiss(picker, animated: true) {
      self.resolvePendingCanceled()
    }
  }

  private func finishPhoto(image: UIImage, verb: String) {
    guard let cgImage = image.cgImage else {
      rejectPending(verb, "the picker returned no image")
      return
    }
    // the capture encodes to jpeg at the requested quality.
    let mimeType = "image/jpeg"
    let fileExtension = "jpg"
    guard let data = image.jpegData(compressionQuality: quality) else {
      rejectPending(verb, "could not encode the photo")
      return
    }
    guard let destination = Self.cacheURL(prefix: "IMG", extension: fileExtension) else {
      rejectPending(verb, "could not save the photo")
      return
    }
    do {
      try data.write(to: destination, options: .atomic)
    } catch {
      rejectPending(verb, error.localizedDescription)
      return
    }
    var width = Double(cgImage.width)
    var height = Double(cgImage.height)
    // left and right orientations (exif 5 to 8) store the pixels transposed
    // to the display axes, so the reported size swaps to match what renders.
    switch image.imageOrientation {
    case .left, .leftMirrored, .right, .rightMirrored:
      swap(&width, &height)
    default:
      break
    }
    self.resolvePending([
      ImagePickerAsset(
        uri: destination.absoluteString, width: width, height: height, mimeType: mimeType,
        fileName: destination.lastPathComponent, fileSize: Double(data.count),
        duration: nil, type: .image)
    ])
  }

  private func finishVideo(source: URL, verb: String, removeSource: Bool) {
    let scoped = source.startAccessingSecurityScopedResource()
    defer { if scoped { source.stopAccessingSecurityScopedResource() } }
    guard let destination = Self.cacheURL(prefix: "VID", extension: "mov") else {
      rejectPending(verb, "could not save the video")
      return
    }
    do {
      if FileManager.default.fileExists(atPath: destination.path) {
        try FileManager.default.removeItem(at: destination)
      }
      try FileManager.default.copyItem(at: source, to: destination)
      if removeSource, source != destination {
        try? FileManager.default.removeItem(at: source)
      }
    } catch {
      rejectPending(verb, error.localizedDescription)
      return
    }
    let asset = AVURLAsset(url: destination)
    let durationMs = CMTimeGetSeconds(asset.duration).isFinite
      ? CMTimeGetSeconds(asset.duration) * 1000 : 0
    let fileSize = (try? FileManager.default.attributesOfItem(atPath: destination.path))?[
      .size] as? NSNumber
    asset.loadTracks(withMediaType: .video) { tracks, _ in
      // naturalSize is the encoded size; rotation handling stays out of
      // this small api.
      let size = tracks?.first?.naturalSize ?? .zero
      DispatchQueue.main.async {
        self.resolvePending([
          ImagePickerAsset(
            uri: destination.absoluteString, width: Double(size.width),
            height: Double(size.height), mimeType: "video/quicktime",
            fileName: destination.lastPathComponent, fileSize: fileSize?.doubleValue,
            duration: durationMs, type: .video)
        ])
      }
    }
  }

  // MARK: library

  fileprivate func libraryDidFinish(_ picker: PHPickerViewController, results: [PHPickerResult]) {
    let allowsImages = self.allowsImages
    let allowsVideos = self.allowsVideos
    let quality = self.quality
    // dismiss first: loading file representations can take a while and the
    // picker staying up meanwhile reads as a hang.
    oneUIKitDismiss(picker, animated: true) {
      if results.isEmpty {
        self.resolvePendingCanceled()
        return
      }
      self.load(results.map { result in
        let provider = result.itemProvider
        let chosen = Self.typeIdentifier(
          provider, allowsImages: allowsImages, allowsVideos: allowsVideos)
        return (chosen, { done in
          guard let chosen else { return }
          provider.loadFileRepresentation(forTypeIdentifier: chosen, completionHandler: done)
        })
      }, quality: quality)
    }
  }
  #endif

  // one group entry per item; a video item leaves from its track callback.
  // the assets array is indexed, so ordered selection order survives the
  // out-of-order completions. the first failure rejects the whole call.
  private func load(
    _ items: [(type: String?, file: (@escaping (URL?, Error?) -> Void) -> Void)], quality: Double
  ) {
    let lock = NSLock()
    // written from completion queues under the lock, read on notify.
    var assets = [ImagePickerAsset?](repeating: nil, count: items.count)
    var failure: String?
    let fail = { (message: String) in
      lock.lock()
      if failure == nil { failure = message }
      lock.unlock()
    }
    let group = DispatchGroup()
    for (index, item) in items.enumerated() {
      guard let chosen = item.type else {
        fail("picked an item of an unsupported type")
        continue
      }
      group.enter()
      item.file { url, error in
        Self.finishItem(
          url: url, error: error, chosen: chosen, quality: quality, fail: fail
        ) { asset in
          lock.lock()
          assets[index] = asset
          lock.unlock()
          group.leave()
        } failed: {
          group.leave()
        }
      }
    }
    // every item rejected up front leaves the group empty and still notifies.
    group.notify(queue: .main) {
      let loaded = assets.compactMap { $0 }
      if failure != nil || loaded.count != assets.count {
        self.rejectPending("launchLibrary", failure ?? "could not load a picked item")
        return
      }
      self.resolvePending(loaded)
    }
  }

  #if !os(macOS)
  private static func typeIdentifier(
    _ provider: NSItemProvider, allowsImages: Bool, allowsVideos: Bool
  ) -> String? {
    for identifier in provider.registeredTypeIdentifiers {
      guard let type = UTType(identifier) else { continue }
      if allowsImages && type.conforms(to: .image) { return identifier }
      if allowsVideos && type.conforms(to: .movie) { return identifier }
    }
    return nil
  }
  #endif

  // the provider deletes its file when this callback returns, so the copy
  // happens here, synchronously.
  private static func finishItem(
    url: URL?, error: Error?, chosen: String, quality: Double, fail: (String) -> Void,
    done: @escaping (ImagePickerAsset) -> Void, failed: () -> Void
  ) {
    guard let url else {
      fail(error?.localizedDescription ?? "could not load a picked item")
      failed()
      return
    }
    let type = UTType(chosen)
    let isVideo = type?.conforms(to: .movie) ?? false
    var ext = type?.preferredFilenameExtension ?? url.pathExtension
    if ext.isEmpty { ext = "dat" }
    let destination = cacheURL(prefix: isVideo ? "VID" : "IMG", extension: ext)
    let scoped = url.startAccessingSecurityScopedResource()
    var copyError: Error?
    if let destination {
      do {
        try FileManager.default.copyItem(at: url, to: destination)
      } catch {
        copyError = error
      }
    }
    if scoped { url.stopAccessingSecurityScopedResource() }
    guard let destination, copyError == nil else {
      fail(copyError?.localizedDescription ?? "could not copy a picked item")
      failed()
      return
    }
    let fileSize = (try? FileManager.default.attributesOfItem(atPath: destination.path))?[
      .size] as? NSNumber
    if !isVideo {
      // quality below 1 recompresses jpeg-family captures; png and bmp
      // keep their pixels, like expo.
      let lower = ext.lowercased()
      if quality < 1 && lower != "png" && lower != "bmp" {
        if let compressed = compressImage(destination, quality: quality) {
          done(compressed)
          return
        }
      }
      let size = imageSize(destination)
      done(
        ImagePickerAsset(
          uri: destination.absoluteString, width: size.width, height: size.height,
          mimeType: type?.preferredMIMEType, fileName: destination.lastPathComponent,
          fileSize: fileSize?.doubleValue, duration: nil, type: .image))
      return
    }
    let mimeType = type?.preferredMIMEType
    AVURLAsset(url: destination).loadTracks(withMediaType: .video) { tracks, _ in
      // naturalSize is the encoded size; rotation handling stays out of
      // this small api.
      let size = tracks?.first?.naturalSize ?? .zero
      let durationMs = CMTimeGetSeconds(AVURLAsset(url: destination).duration)
      done(
        ImagePickerAsset(
          uri: destination.absoluteString, width: Double(size.width),
          height: Double(size.height), mimeType: mimeType,
          fileName: destination.lastPathComponent, fileSize: fileSize?.doubleValue,
          duration: durationMs.isFinite ? durationMs * 1000 : nil, type: .video))
    }
  }

  // recompress a copied image to jpeg at the requested quality, replacing
  // the file. null when the image did not decode. the new jpeg carries no
  // exif, so the decode applies the orientation to the pixels at full size.
  private static func compressImage(_ url: URL, quality: Double) -> ImagePickerAsset? {
    guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
      let properties = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
      let width = (properties[kCGImagePropertyPixelWidth] as? NSNumber)?.intValue,
      let height = (properties[kCGImagePropertyPixelHeight] as? NSNumber)?.intValue,
      let cgImage = CGImageSourceCreateThumbnailAtIndex(
        source, 0,
        [
          kCGImageSourceCreateThumbnailFromImageAlways: true,
          kCGImageSourceCreateThumbnailWithTransform: true,
          kCGImageSourceThumbnailMaxPixelSize: max(width, height),
        ] as CFDictionary)
    else {
      return nil
    }
    #if os(macOS)
    let encoded = NSBitmapImageRep(cgImage: cgImage)
      .representation(using: .jpeg, properties: [.compressionFactor: quality])
    #else
    let encoded = UIImage(cgImage: cgImage).jpegData(compressionQuality: quality)
    #endif
    guard let data = encoded else { return nil }
    let destination = url.deletingPathExtension().appendingPathExtension("jpg")
    do {
      try data.write(to: destination, options: .atomic)
      if destination != url { try? FileManager.default.removeItem(at: url) }
    } catch {
      return nil
    }
    let size = imageSize(destination)
    return ImagePickerAsset(
      uri: destination.absoluteString, width: size.width, height: size.height,
      mimeType: "image/jpeg", fileName: destination.lastPathComponent,
      fileSize: Double(data.count), duration: nil, type: .image)
  }

  #if !os(macOS)
  // MARK: interactive dismiss

  // swiping a sheet down bypasses both picker delegates, so without this the
  // promise would hang. settling is idempotent: whichever delegate fires
  // first wins and the other is a no-op.
  fileprivate func presentationDidDismiss() {
    resolvePendingCanceled()
  }

  #endif

  // MARK: files

  private static func cacheURL(prefix: String, extension ext: String) -> URL? {
    let files = FileManager.default
    guard let cache = files.urls(for: .cachesDirectory, in: .userDomainMask).first else {
      return nil
    }
    let directory = cache.appendingPathComponent("one-native-image-picker", isDirectory: true)
    do {
      try files.createDirectory(at: directory, withIntermediateDirectories: true)
    } catch {
      return nil
    }
    return directory.appendingPathComponent("\(prefix)_\(UUID().uuidString).\(ext)")
  }

  private static func imageSize(_ url: URL) -> (width: Double, height: Double) {
    guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
      let properties = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any]
    else {
      return (0, 0)
    }
    let width = (properties[kCGImagePropertyPixelWidth] as? NSNumber)?.doubleValue ?? 0
    let height = (properties[kCGImagePropertyPixelHeight] as? NSNumber)?.doubleValue ?? 0
    // exif orientations 5 to 8 store the pixels transposed to the display
    // axes, so the reported size swaps to match what renders. a missing
    // orientation reads 0 and falls through unswapped.
    let orientation = (properties[kCGImagePropertyOrientation] as? NSNumber)?.intValue ?? 0
    if orientation >= 5 && orientation <= 8 {
      return (height, width)
    }
    return (width, height)
  }

  // MARK: promise plumbing

  // one launch in flight: native owns the slot, so a second launch rejects
  // instead of clobbering the pending promise.
  private func takePending(_ verb: String, _ promise: Promise<ImagePickerNativeResult>) -> Bool {
    if pending != nil {
      promise.reject(
        withError: oneNativeError(
          Self.failed, "ImagePicker.\(verb): another request is already in flight"))
      return false
    }
    pending = (verb, promise)
    return true
  }

  private func resolvePending(_ assets: [ImagePickerAsset]) {
    let promise = pending?.promise
    pending = nil
    promise?.resolve(withResult: ImagePickerNativeResult(canceled: false, assets: assets))
  }

  private func resolvePendingCanceled() {
    let promise = pending?.promise
    pending = nil
    promise?.resolve(withResult: ImagePickerNativeResult(canceled: true, assets: nil))
  }

  private func rejectPending(_ verb: String, _ message: String) {
    let promise = pending?.promise
    pending = nil
    promise?.reject(withError: oneNativeError(Self.failed, "ImagePicker.\(verb): \(message)"))
  }

  #if !os(macOS)
  private static func topViewController() -> UIViewController? {
    var top = oneNativePresentationWindow()?.rootViewController
    while let presented = top?.presentedViewController {
      top = presented
    }
    return top
  }
  #endif
}

#if !os(macOS)

// the picker and presentation delegate protocols need an NSObject, which a
// hybrid object cannot subclass.
final class HybridOneImagePickerDelegate: NSObject, PHPickerViewControllerDelegate,
  UIImagePickerControllerDelegate, UINavigationControllerDelegate,
  UIAdaptivePresentationControllerDelegate
{
  weak var owner: HybridOneImagePicker?

  func picker(_ picker: PHPickerViewController, didFinishPicking results: [PHPickerResult]) {
    owner?.libraryDidFinish(picker, results: results)
  }

  func imagePickerController(
    _ picker: UIImagePickerController,
    didFinishPickingMediaWithInfo info: [UIImagePickerController.InfoKey: Any]
  ) {
    owner?.pickerDidFinish(picker, info: info)
  }

  func imagePickerControllerDidCancel(_ picker: UIImagePickerController) {
    owner?.pickerDidCancel(picker)
  }

  func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
    owner?.presentationDidDismiss()
  }
}
#endif
#endif
