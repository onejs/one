#if ONE_GROUP_MEDIA
import AVFoundation
import os
import UIKit
import Vision

private final class CameraFrameTap: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate {
  static let symbologies: [String: VNBarcodeSymbology] = [
    "qr": .qr, "ean13": .ean13, "ean8": .ean8, "upce": .upce,
    "code128": .code128, "code39": .code39, "code93": .code93,
    "pdf417": .pdf417, "aztec": .aztec, "dataMatrix": .dataMatrix,
  ]
  static let videoSettings: [String: Any] = [
    kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
  ]

  let queue = DispatchQueue(label: "dev.one.camera.frames", qos: .userInitiated)
  private let analysis = DispatchQueue(label: "dev.one.camera.codes", qos: .userInitiated)
  private let available = DispatchSemaphore(value: 1)
  private let request: VNDetectBarcodesRequest
  private let names: [VNBarcodeSymbology: String]
  private let preview: (CVPixelBuffer?, Double) -> Void
  private let code: (String, String, CGRect, CGSize) -> Void
  private var lastCodes: [VNBarcodeSymbology: Set<String>] = [:]

  var scansCodes: Bool { !names.isEmpty }

  init(
    types: [String], preview: @escaping (CVPixelBuffer?, Double) -> Void,
    code: @escaping (String, String, CGRect, CGSize) -> Void
  ) {
    let request = VNDetectBarcodesRequest()
    let supported = Set((try? request.supportedSymbologies()) ?? [])
    var names: [VNBarcodeSymbology: String] = [:]
    for name in types {
      if let type = Self.symbologies[name], supported.contains(type) { names[type] = name }
    }
    self.request = request
    self.names = names
    self.preview = preview
    self.code = code
    super.init()
    if !names.isEmpty { request.symbologies = Array(names.keys) }
  }

  func captureOutput(
    _ output: AVCaptureOutput, didOutput buffer: CMSampleBuffer, from connection: AVCaptureConnection
  ) {
    if let frame = CMSampleBufferGetImageBuffer(buffer) {
      submit(frame, time: CMSampleBufferGetPresentationTimeStamp(buffer).seconds)
    }
  }

  // time is the frame's host-clock presentation time in seconds
  func submit(_ frame: CVPixelBuffer, time: Double) {
    preview(frame, time * 1_000_000)
    guard scansCodes, available.wait(timeout: .now()) == .success else { return }
    analysis.async {
      defer { self.available.signal() }
      let handler = VNImageRequestHandler(cvPixelBuffer: frame, options: [:])
      guard (try? handler.perform([self.request])) != nil else { return }
      let size = CGSize(width: CVPixelBufferGetWidth(frame), height: CVPixelBufferGetHeight(frame))
      var current: [VNBarcodeSymbology: Set<String>] = [:]
      for observation in self.request.results ?? [] {
        guard let name = self.names[observation.symbology], let data = observation.payloadStringValue,
          current[observation.symbology, default: []].insert(data).inserted,
          self.lastCodes[observation.symbology]?.contains(data) != true else { continue }
        let rect = observation.boundingBox
        self.code(name, data, CGRect(x: rect.minX, y: 1 - rect.maxY, width: rect.width, height: rect.height), size)
      }
      // a different code replaces the current set; an empty result can be a missed scan.
      if !current.isEmpty { self.lastCodes = current }
    }
  }

  func clear() { queue.sync { preview(nil, 0) } }
}

#if targetEnvironment(simulator)
private final class CameraFixture {
  let layer: AVPlayerLayer
  private let tap: CameraFrameTap
  private let player: AVPlayer
  private let timer: DispatchSourceTimer
  private var loop: NSObjectProtocol?

  init(url: URL, tap: CameraFrameTap) {
    var settings = CameraFrameTap.videoSettings
    settings[kCVPixelBufferIOSurfacePropertiesKey as String] = [:]
    let output = AVPlayerItemVideoOutput(pixelBufferAttributes: settings)
    let item = AVPlayerItem(url: url)
    item.add(output)
    let player = AVPlayer(playerItem: item)
    self.tap = tap
    self.player = player
    layer = AVPlayerLayer(player: player)
    layer.videoGravity = .resizeAspectFill
    loop = NotificationCenter.default.addObserver(
      forName: .AVPlayerItemDidPlayToEndTime, object: item, queue: .main
    ) { [weak player] _ in
      player?.seek(to: .zero)
      player?.play()
    }
    timer = DispatchSource.makeTimerSource(queue: tap.queue)
    timer.schedule(deadline: .now(), repeating: .milliseconds(8))
    timer.setEventHandler {
      let time = output.itemTime(forHostTime: CACurrentMediaTime())
      if output.hasNewPixelBuffer(forItemTime: time),
        let frame = output.copyPixelBuffer(forItemTime: time, itemTimeForDisplay: nil)
      { tap.submit(frame, time: CACurrentMediaTime()) }
    }
    timer.activate()
    player.play()
  }

  deinit {
    timer.cancel()
    tap.clear()
    player.pause()
    layer.removeFromSuperlayer()
    if let loop { NotificationCenter.default.removeObserver(loop) }
  }
}
#endif

// one capture in flight; AVCapturePhotoOutput holds its delegate weakly.
private final class CameraPhotoDelegate: NSObject, AVCapturePhotoCaptureDelegate {
  let finish: (AVCapturePhoto?, Error?) -> Void

  init(finish: @escaping (AVCapturePhoto?, Error?) -> Void) {
    self.finish = finish
  }

  func photoOutput(
    _ output: AVCapturePhotoOutput,
    didFinishProcessingPhoto photo: AVCapturePhoto,
    error: Error?
  ) {
    finish(photo, error)
  }
}

@objcMembers public final class OneNativeCameraView: UIView {
  public var onStateChange: ((String) -> Void)?
  public var onCodeScanned: ((String, String, CGRect) -> Void)?
  // every frame the tap sees, with its presentation time in microseconds, then nil when it
  // stops; installed before mounting and snapshotted by each capture session.
  public var onFrame: ((CVPixelBuffer?, Double) -> Void)?
  // requestId, uri, width, height, base64, error ("" on success).
  public var onPicture: ((Int, String, Int, Int, String, String) -> Void)?
  public var onRecording: ((Int, String, Double, Int, Int, String) -> Void)?

  public override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }

  private var previewLayer: AVCaptureVideoPreviewLayer {
    layer as! AVCaptureVideoPreviewLayer
  }

  private let sessionQueue = DispatchQueue(label: "dev.one.camera.capture")
  private var session: AVCaptureSession?
  private var sessionGeneration = 0
  // owned by sessionQueue.
  private var frameTap: CameraFrameTap?
  private var photoOutput: AVCapturePhotoOutput?
  private var captureDevice: AVCaptureDevice?
  private var photoDelegates: [Int: CameraPhotoDelegate] = [:]
  private var recordings: [Int: MovieRecording] = [:]
  private var recordingId: Int?
  private var sessionObservers: [NSObjectProtocol] = []
  private var rotationCoordinator: AVCaptureDevice.RotationCoordinator?
  private var rotationObservation: NSKeyValueObservation?
  private var sessionPending = false
  private var sessionReady = false
  private var active = false
  private var facing = "back"
  private var codeTypes: [String] = []
  private var fps: Double = 0
  private var hdr = false
  private var stabilization = "off"
  private var flash = "off"
  private var torch = false
  private var zoom: Double = 0
  private let pendingDeviceSettings = OSAllocatedUnfairLock<(torch: Bool, zoom: Double)?>(initialState: nil)
  private var generation = 0
  private var lastState = ""
  private var activeObserver: NSObjectProtocol?
  private var backgroundObserver: NSObjectProtocol?
  #if targetEnvironment(simulator)
  private var fixture: CameraFixture?
  #endif

  public override init(frame: CGRect) {
    super.init(frame: frame)
    clipsToBounds = true
    isAccessibilityElement = true
    accessibilityLabel = "Camera preview"
    previewLayer.videoGravity = .resizeAspectFill
    activeObserver = NotificationCenter.default.addObserver(
      forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main
    ) { [weak self] _ in self?.refresh() }
    backgroundObserver = NotificationCenter.default.addObserver(
      forName: UIApplication.didEnterBackgroundNotification, object: nil, queue: .main
    ) { [weak self] _ in self?.refresh() }
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  deinit {
    if let activeObserver { NotificationCenter.default.removeObserver(activeObserver) }
    if let backgroundObserver { NotificationCenter.default.removeObserver(backgroundObserver) }
    for observer in sessionObservers { NotificationCenter.default.removeObserver(observer) }
  }

  public override func didMoveToWindow() {
    super.didMoveToWindow()
    refresh()
  }

  #if targetEnvironment(simulator)
  public override func layoutSubviews() {
    super.layoutSubviews()
    fixture?.layer.frame = bounds
  }
  #endif

  public func configure(
    _ active: Bool, facing: String, codeTypes: [String], fps: Double, hdr: Bool, stabilization: String
  ) {
    guard self.active != active || self.facing != facing || self.codeTypes != codeTypes ||
      self.fps != fps || self.hdr != hdr || self.stabilization != stabilization else { return }
    self.active = active
    self.facing = facing
    self.codeTypes = codeTypes
    self.fps = fps
    self.hdr = hdr
    self.stabilization = stabilization
    refresh(reconfigure: true)
  }

  // flash, torch and zoom change the running device without restarting the session.
  public func configureCapture(_ flash: String, torch: Bool, zoom: Double) {
    guard self.flash != flash || self.torch != torch || self.zoom != zoom else { return }
    self.flash = flash
    self.torch = torch
    self.zoom = zoom
    let scheduled = pendingDeviceSettings.withLock {
      let needsWork = $0 == nil
      $0 = (torch, zoom)
      return needsWork
    }
    if scheduled {
      sessionQueue.async { [weak self] in
        guard let self else { return }
        let settings = self.pendingDeviceSettings.withLock {
          let settings = $0
          $0 = nil
          return settings
        }
        if let settings { self.applyDeviceSettings(torch: settings.torch, zoom: settings.zoom) }
      }
    }
  }

  public func reset() {
    active = false
    facing = "back"
    codeTypes = []
    fps = 0
    hdr = false
    stabilization = "off"
    flash = "off"
    torch = false
    zoom = 0
    refresh()
  }

  private func applyDeviceSettings(torch: Bool, zoom: Double) {
    guard let device = captureDevice, (try? device.lockForConfiguration()) != nil else { return }
    defer { device.unlockForConfiguration() }
    let torchMode: AVCaptureDevice.TorchMode = torch ? .on : .off
    if device.hasTorch, device.isTorchModeSupported(torchMode) { device.torchMode = torchMode }
    let low = device.minAvailableVideoZoomFactor
    let high = device.maxAvailableVideoZoomFactor
    let factor = low + CGFloat(zoom) * (high - low)
    if device.videoZoomFactor != factor { device.videoZoomFactor = factor }
  }

  private static func chooseVideoFormat(
    _ device: AVCaptureDevice, session: AVCaptureSession, fps: Double, hdr: Bool,
    stabilization: AVCaptureVideoStabilizationMode
  ) -> Bool {
    let formats = device.formats.filter { !$0.videoSupportedFrameRateRanges.isEmpty }
    let hdrFormats = hdr ? formats.filter {
      $0.isVideoHDRSupported && $0.supportedColorSpaces.contains(.HLG_BT2020)
    } : []
    let available = hdrFormats.isEmpty ? formats : hdrFormats
    let stable = available.filter { $0.isVideoStabilizationModeSupported(stabilization) }
    let candidates = stable.isEmpty ? available : stable
    let current = device.activeFormat
    let currentSize = CMVideoFormatDescriptionGetDimensions(current.formatDescription)
    let preferredSize = Double(currentSize.width) * Double(currentSize.height)
    let wantedFps = fps > 0 ? fps : 30
    var best: (format: AVCaptureDevice.Format, duration: CMTime, fpsError: Double, sizeError: Double)?
    for format in candidates {
      let size = CMVideoFormatDescriptionGetDimensions(format.formatDescription)
      let sizeError = abs(Double(size.width) * Double(size.height) - preferredSize)
      for range in format.videoSupportedFrameRateRanges {
        let rate = min(max(wantedFps, range.minFrameRate), range.maxFrameRate)
        let fpsError = abs(rate - wantedFps)
        if let best, best.fpsError < fpsError ||
          (best.fpsError == fpsError && best.sizeError <= sizeError) { continue }
        let duration: CMTime
        if rate == range.maxFrameRate { duration = range.minFrameDuration }
        else if rate == range.minFrameRate { duration = range.maxFrameDuration }
        else { duration = CMTime(seconds: 1 / rate, preferredTimescale: 1_000_000_000) }
        best = (format, duration, fpsError, sizeError)
      }
    }
    guard let best, (try? device.lockForConfiguration()) != nil else { return false }
    defer { device.unlockForConfiguration() }
    session.sessionPreset = .inputPriority
    session.automaticallyConfiguresCaptureDeviceForWideColor = false
    device.activeFormat = best.format
    device.activeVideoMinFrameDuration = best.duration
    device.activeVideoMaxFrameDuration = best.duration
    let useHDR = !hdrFormats.isEmpty
    device.automaticallyAdjustsVideoHDREnabled = false
    if useHDR { device.activeColorSpace = .HLG_BT2020 }
    else if best.format.supportedColorSpaces.contains(.sRGB) { device.activeColorSpace = .sRGB }
    if best.format.isVideoHDRSupported { device.isVideoHDREnabled = useHDR }
    return useHDR
  }

  public func takePicture(_ requestId: Int, quality: Double, base64: Bool) {
    let fail = { [weak self] (code: String, message: String) in
      self?.onPicture?(requestId, "", 0, 0, "", "\(code): \(message)")
    }
    guard sessionReady, let coordinator = rotationCoordinator else {
      let state = lastState.isEmpty ? "waiting" : lastState
      fail("E_CAMERA_NOT_READY", "CameraView is not ready to take a picture (state: \(state))")
      return
    }
    let angle = coordinator.videoRotationAngleForHorizonLevelCapture
    let flashName = flash
    let current = generation
    sessionQueue.async { [weak self] in
      guard let self, let output = self.photoOutput,
        output.availablePhotoCodecTypes.contains(.jpeg)
      else {
        DispatchQueue.main.async { fail("E_CAMERA_NOT_READY", "CameraView has no photo output") }
        return
      }
      let settings = AVCapturePhotoSettings(format: [
        AVVideoCodecKey: AVVideoCodecType.jpeg,
        AVVideoCompressionPropertiesKey: [AVVideoQualityKey: quality],
      ])
      let flashMode: AVCaptureDevice.FlashMode =
        flashName == "on" ? .on : flashName == "auto" ? .auto : .off
      if output.supportedFlashModes.contains(flashMode) { settings.flashMode = flashMode }
      if let connection = output.connection(with: .video),
        connection.isVideoRotationAngleSupported(angle)
      {
        connection.videoRotationAngle = angle
      }
      let delegate = CameraPhotoDelegate { [weak self] photo, error in
        guard let self else { return }
        // photo callbacks arrive on the output's private queue.
        self.sessionQueue.async { self.photoDelegates[requestId] = nil }
        let result = Self.savePicture(photo: photo, error: error, base64: base64)
        DispatchQueue.main.async {
          guard self.generation == current else {
            fail("E_CAMERA_INACTIVE", "CameraView stopped before the picture was taken")
            return
          }
          switch result {
          case .success(let picture):
            self.onPicture?(requestId, picture.uri, picture.width, picture.height, picture.base64, "")
          case .failure(let failure):
            fail("E_CAMERA_CAPTURE", failure.message)
          }
        }
      }
      self.photoDelegates[requestId] = delegate
      output.capturePhoto(with: settings, delegate: delegate)
    }
  }

  private struct SavedPicture {
    let uri: String
    let width: Int
    let height: Int
    let base64: String
  }

  private struct CaptureFailure: Error {
    let message: String
  }

  private struct SavedRecording {
    let uri: String
    let duration: Double
    let width: Int
    let height: Int
  }

  private final class MovieRecording: NSObject, AVCaptureFileOutputRecordingDelegate, @unchecked Sendable {
    let startId: Int
    let generation: Int
    let session: AVCaptureSession
    let output: AVCaptureMovieFileOutput
    let audio: AVCaptureDeviceInput?
    weak var owner: OneNativeCameraView?
    var stopId: Int?
    var started = false
    var result: Result<SavedRecording, CaptureFailure>?

    init(
      startId: Int, generation: Int, session: AVCaptureSession, output: AVCaptureMovieFileOutput,
      audio: AVCaptureDeviceInput?, owner: OneNativeCameraView
    ) {
      self.startId = startId
      self.generation = generation
      self.session = session
      self.output = output
      self.audio = audio
      self.owner = owner
    }

    func fileOutput(
      _ output: AVCaptureFileOutput, didStartRecordingTo fileURL: URL, from connections: [AVCaptureConnection]
    ) {
      guard let owner else { return }
      owner.sessionQueue.async {
        self.started = true
        owner.emitRecording(self.startId, generation: self.generation)
        if self.stopId != nil || owner.recordingId != self.startId { self.output.stopRecording() }
      }
    }

    func fileOutput(
      _ output: AVCaptureFileOutput, didFinishRecordingTo fileURL: URL,
      from connections: [AVCaptureConnection], error: Error?
    ) {
      guard let owner else {
        try? FileManager.default.removeItem(at: fileURL)
        return
      }
      owner.sessionQueue.async {
        self.session.beginConfiguration()
        self.session.removeOutput(self.output)
        if let audio = self.audio { self.session.removeInput(audio) }
        self.session.commitConfiguration()
        Task {
          let result = await OneNativeCameraView.saveRecording(fileURL, error: error)
          owner.sessionQueue.async { owner.finishRecording(self, result: result) }
        }
      }
    }
  }

  public func startRecording(_ requestId: Int, audio: Bool) {
    let current = generation
    guard sessionReady, let coordinator = rotationCoordinator else {
      emitRecording(requestId, generation: current, error: "E_CAMERA_NOT_READY: Camera is not ready")
      return
    }
    let angle = coordinator.videoRotationAngleForHorizonLevelCapture
    let start = { [weak self] (allowed: Bool) in
      guard let self else { return }
      guard self.generation == current else {
        self.emitRecording(requestId, generation: nil, error: "E_CAMERA_INACTIVE: Camera stopped")
        return
      }
      guard allowed else {
        self.emitRecording(requestId, generation: current, error: "E_CAMERA_AUDIO_PERMISSION: Microphone access is required")
        return
      }
      self.sessionQueue.async {
        self.beginRecording(requestId, generation: current, audio: audio, angle: angle)
      }
    }
    if !audio {
      start(true)
    } else if Bundle.main.object(forInfoDictionaryKey: "NSMicrophoneUsageDescription") == nil {
      start(false)
    } else if AVCaptureDevice.authorizationStatus(for: .audio) == .notDetermined {
      AVCaptureDevice.requestAccess(for: .audio) { granted in DispatchQueue.main.async { start(granted) } }
    } else {
      start(AVCaptureDevice.authorizationStatus(for: .audio) == .authorized)
    }
  }

  private func beginRecording(_ id: Int, generation: Int, audio: Bool, angle: CGFloat) {
    guard let session, session.isRunning, sessionGeneration == generation, recordingId == nil else {
      emitRecording(id, generation: nil, error: "E_CAMERA_RECORD: Camera is unavailable or already recording")
      return
    }
    do {
      let directory = try Self.captureDirectory()
      let file = directory.appendingPathComponent("\(UUID().uuidString).mov")
      let output = AVCaptureMovieFileOutput()
      var microphone: AVCaptureDeviceInput?
      if audio {
        guard let device = AVCaptureDevice.default(for: .audio) else {
          emitRecording(id, generation: generation, error: "E_CAMERA_RECORD: No microphone is available")
          return
        }
        microphone = try AVCaptureDeviceInput(device: device)
      }
      session.beginConfiguration()
      if let microphone, !session.canAddInput(microphone) {
        session.commitConfiguration()
        emitRecording(id, generation: generation, error: "E_CAMERA_RECORD: The session cannot add audio")
        return
      }
      if let microphone { session.addInput(microphone) }
      guard session.canAddOutput(output) else {
        if let microphone { session.removeInput(microphone) }
        session.commitConfiguration()
        emitRecording(id, generation: generation, error: "E_CAMERA_RECORD: The session cannot record video")
        return
      }
      session.addOutput(output)
      if let connection = output.connection(with: .video) {
        if connection.isVideoRotationAngleSupported(angle) { connection.videoRotationAngle = angle }
        if connection.isVideoStabilizationSupported {
          connection.preferredVideoStabilizationMode = session.outputs.compactMap {
            ($0 as? AVCaptureVideoDataOutput)?.connection(with: .video)?.preferredVideoStabilizationMode
          }.first ?? .off
        }
      }
      session.commitConfiguration()
      let movie = MovieRecording(
        startId: id, generation: generation, session: session, output: output,
        audio: microphone, owner: self
      )
      recordings[id] = movie
      recordingId = id
      output.startRecording(to: file, recordingDelegate: movie)
    } catch {
      emitRecording(id, generation: generation, error: "E_CAMERA_RECORD: \(error.localizedDescription)")
    }
  }

  public func stopRecording(_ requestId: Int) {
    let current = generation
    sessionQueue.async {
      guard let id = self.recordingId, let movie = self.recordings[id], movie.stopId == nil else {
        self.emitRecording(requestId, generation: current, error: "E_CAMERA_RECORD: Camera is not recording")
        return
      }
      movie.stopId = requestId
      if let result = movie.result {
        self.finishRecording(movie, result: result)
      } else if movie.started {
        movie.output.stopRecording()
      }
    }
  }

  private func finishRecording(_ movie: MovieRecording, result: Result<SavedRecording, CaptureFailure>) {
    guard recordingId == movie.startId else {
      recordings[movie.startId] = nil
      if case .success(let saved) = result, let url = URL(string: saved.uri) {
        try? FileManager.default.removeItem(at: url)
      }
      return
    }
    if !movie.started {
      switch result {
      case .success:
        emitRecording(movie.startId, generation: movie.generation)
      case .failure(let error):
        emitRecording(movie.startId, generation: movie.generation, error: "E_CAMERA_RECORD: \(error.message)")
        if movie.stopId == nil {
          recordingId = nil
          recordings[movie.startId] = nil
          return
        }
      }
    }
    let reply = movie.stopId
    guard let reply else {
      movie.result = result
      return
    }
    recordingId = nil
    recordings[movie.startId] = nil
    switch result {
    case .success(let saved): emitRecording(reply, generation: movie.generation, saved: saved)
    case .failure(let error): emitRecording(reply, generation: movie.generation, error: "E_CAMERA_RECORD: \(error.message)")
    }
  }

  private func emitRecording(
    _ id: Int, generation: Int?, saved: SavedRecording? = nil, error: String = ""
  ) {
    DispatchQueue.main.async { [weak self] in
      guard let self, generation == nil || self.generation == generation else { return }
      self.onRecording?(id, saved?.uri ?? "", saved?.duration ?? 0, saved?.width ?? 0, saved?.height ?? 0, error)
    }
  }

  private static func captureDirectory() throws -> URL {
    let directory = try FileManager.default
      .url(for: .cachesDirectory, in: .userDomainMask, appropriateFor: nil, create: true)
      .appendingPathComponent("Camera", isDirectory: true)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    return directory
  }

  private static func saveRecording(_ file: URL, error: Error?) async -> Result<SavedRecording, CaptureFailure> {
    do {
      if let error, (error as NSError).userInfo[AVErrorRecordingSuccessfullyFinishedKey] as? Bool != true {
        throw error
      }
      let asset = AVURLAsset(url: file)
      let duration = try await asset.load(.duration).seconds
      guard let video = try await asset.loadTracks(withMediaType: .video).first, duration.isFinite else {
        try? FileManager.default.removeItem(at: file)
        return .failure(CaptureFailure(message: "The camera returned no video"))
      }
      let (size, transform) = try await video.load(.naturalSize, .preferredTransform)
      let upright = CGRect(origin: .zero, size: size).applying(transform)
      return .success(SavedRecording(
        uri: file.absoluteString, duration: duration,
        width: Int(upright.width.rounded()), height: Int(upright.height.rounded())
      ))
    } catch {
      try? FileManager.default.removeItem(at: file)
      return .failure(CaptureFailure(message: error.localizedDescription))
    }
  }

  // writes the jpeg to caches/Camera and reports its displayed size: exif
  // orientations 5 to 8 are rotated a quarter turn, so their sides swap.
  private static func savePicture(
    photo: AVCapturePhoto?, error: Error?, base64: Bool
  ) -> Result<SavedPicture, CaptureFailure> {
    if let error { return .failure(CaptureFailure(message: error.localizedDescription)) }
    guard let data = photo?.fileDataRepresentation(),
      let source = CGImageSourceCreateWithData(data as CFData, nil),
      let properties = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
      let pixelWidth = properties[kCGImagePropertyPixelWidth] as? Int,
      let pixelHeight = properties[kCGImagePropertyPixelHeight] as? Int
    else { return .failure(CaptureFailure(message: "The camera returned no image data")) }
    let orientation = properties[kCGImagePropertyOrientation] as? Int ?? 1
    let quarterTurn = (5...8).contains(orientation)
    do {
      let directory = try captureDirectory()
      let file = directory.appendingPathComponent("\(UUID().uuidString).jpg")
      try data.write(to: file, options: .atomic)
      return .success(SavedPicture(
        uri: file.absoluteString,
        width: quarterTurn ? pixelHeight : pixelWidth,
        height: quarterTurn ? pixelWidth : pixelHeight,
        base64: base64 ? data.base64EncodedString() : ""
      ))
    } catch {
      return .failure(CaptureFailure(message: error.localizedDescription))
    }
  }

  private func emitState(_ state: String) {
    guard lastState != state else { return }
    lastState = state
    accessibilityValue = state
    onStateChange?(state)
  }

  public func replayState() {
    if !lastState.isEmpty { onStateChange?(lastState) }
  }

  private func emitState(_ state: String, generation: Int) {
    DispatchQueue.main.async { [weak self] in
      guard let self, self.generation == generation else { return }
      self.sessionPending = false
      self.emitState(state)
    }
  }

  private func refresh(reconfigure: Bool = false) {
    guard active, window != nil, UIApplication.shared.applicationState == .active else {
      stop(with: "inactive")
      return
    }
    #if targetEnvironment(simulator)
    if let path = ProcessInfo.processInfo.environment["PEACH_CAMERA_FIXTURE"] {
      if fixture != nil && !reconfigure { return }
      generation += 1
      let current = generation
      releaseSession()
      let tap = makeFrameTap(types: codeTypes, generation: current, preview: onFrame)
      let source = CameraFixture(url: URL(fileURLWithPath: path), tap: tap)
      fixture = source
      layer.addSublayer(source.layer)
      source.layer.frame = bounds
      emitState("ready")
      return
    }
    #endif
    guard AVCaptureDevice.authorizationStatus(for: .video) == .authorized else {
      stop(with: "permission-required")
      return
    }

    if !reconfigure && (sessionReady || sessionPending) { return }
    generation += 1
    let current = generation
    releaseSession()
    sessionPending = true

    let position: AVCaptureDevice.Position = facing == "front" ? .front : .back
    let requestedNames = codeTypes
    let fps = fps
    let hdr = hdr
    let stabilization: AVCaptureVideoStabilizationMode =
      stabilization == "cinematic" ? .cinematic : stabilization == "standard" ? .standard : .off
    let preview = onFrame
    sessionQueue.async { [weak self] in
      guard let self else { return }
      self.stopCapture()
      guard let device = AVCaptureDevice.default(
        .builtInWideAngleCamera, for: .video, position: position
      ) else {
        self.emitState("unavailable", generation: current)
        return
      }

      let next = AVCaptureSession()
      next.beginConfiguration()
      next.sessionPreset = .high
      do {
        let input = try AVCaptureDeviceInput(device: device)
        guard next.canAddInput(input) else {
          next.commitConfiguration()
          self.emitState("failed", generation: current)
          return
        }
        next.addInput(input)
      } catch {
        next.commitConfiguration()
        self.emitState("failed", generation: current)
        return
      }

      let frames = AVCaptureVideoDataOutput()
      guard next.canAddOutput(frames) else {
        next.commitConfiguration()
        self.emitState("failed", generation: current)
        return
      }
      next.addOutput(frames)
      let photo = AVCapturePhotoOutput()
      guard next.canAddOutput(photo) else {
        next.commitConfiguration()
        self.emitState("failed", generation: current)
        return
      }
      next.addOutput(photo)
      let useHDR = (fps > 0 || hdr || stabilization != .off) &&
        Self.chooseVideoFormat(device, session: next, fps: fps, hdr: hdr, stabilization: stabilization)
      frames.alwaysDiscardsLateVideoFrames = true
      let hdrPixels = kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange
      let frameFormat = useHDR && frames.availableVideoPixelFormatTypes.contains(hdrPixels)
        ? hdrPixels : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
      frames.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: frameFormat]
      let tap = self.makeFrameTap(types: requestedNames, generation: current, preview: preview)
      frames.setSampleBufferDelegate(tap, queue: tap.queue)
      if let connection = frames.connection(with: .video) {
        if connection.isVideoMirroringSupported {
          connection.automaticallyAdjustsVideoMirroring = false
          connection.isVideoMirrored = position == .front
        }
        if connection.isVideoStabilizationSupported {
          connection.preferredVideoStabilizationMode =
            device.activeFormat.isVideoStabilizationModeSupported(stabilization) ? stabilization :
            device.activeFormat.isVideoStabilizationModeSupported(.standard) ? .standard : .off
        }
      }
      next.commitConfiguration()
      self.frameTap = tap
      self.photoOutput = photo
      self.captureDevice = device

      let stateWhenRunning = !requestedNames.isEmpty && !tap.scansCodes ? "unsupported" : "ready"
      self.session = next
      self.sessionGeneration = current
      DispatchQueue.main.async { [weak self] in
        guard let self, self.generation == current else { return }
        self.previewLayer.session = next
        let coordinator = AVCaptureDevice.RotationCoordinator(
          device: device, previewLayer: self.previewLayer
        )
        self.rotationCoordinator = coordinator
        self.rotationObservation = coordinator.observe(
          \.videoRotationAngleForHorizonLevelPreview, options: [.initial, .new]
        ) { [weak self] coordinator, _ in
          guard let self, let connection = self.previewLayer.connection else { return }
          let angle = coordinator.videoRotationAngleForHorizonLevelPreview
          if connection.isVideoRotationAngleSupported(angle) {
            connection.videoRotationAngle = angle
          }
          self.sessionQueue.async {
            if let connection = frames.connection(with: .video),
              connection.isVideoRotationAngleSupported(angle)
            { connection.videoRotationAngle = angle }
          }
        }
        self.observeSession(next)
        let queue = self.sessionQueue
        let torch = self.torch
        let zoom = self.zoom
        queue.async { [weak self] in
          guard let self, self.session === next else { return }
          next.startRunning()
          self.applyDeviceSettings(torch: torch, zoom: zoom)
          let running = next.isRunning
          DispatchQueue.main.async { [weak self] in
            guard let self, self.generation == current else { return }
            self.sessionReady = running
            self.sessionPending = false
            self.emitState(running ? stateWhenRunning : "failed")
          }
        }
      }
    }
  }

  private func makeFrameTap(
    types: [String], generation current: Int, preview: ((CVPixelBuffer?, Double) -> Void)?
  ) -> CameraFrameTap {
    CameraFrameTap(types: types, preview: { preview?($0, $1) }) { [weak self] type, data, bounds, frameSize in
      DispatchQueue.main.async {
        guard let self, self.generation == current else { return }
        self.onCodeScanned?(type, data, self.previewBounds(bounds, frameSize: frameSize))
      }
    }
  }

  private func stop(with state: String) {
    generation += 1
    releaseSession()
    sessionQueue.async { self.stopCapture() }
    emitState(state)
  }

  private func stopCapture() {
    if let id = recordingId, let movie = recordings[id] {
      recordingId = nil
      if !movie.started { emitRecording(id, generation: nil, error: "E_CAMERA_INACTIVE: Camera stopped") }
      if let stop = movie.stopId { emitRecording(stop, generation: nil, error: "E_CAMERA_INACTIVE: Camera stopped") }
      if let result = movie.result { finishRecording(movie, result: result) }
      else if movie.started { movie.output.stopRecording() }
    }
    session?.stopRunning()
    frameTap?.clear()
    session = nil
    frameTap = nil
    photoOutput = nil
    captureDevice = nil
  }

  private func releaseSession() {
    #if targetEnvironment(simulator)
    fixture = nil
    #endif
    for observer in sessionObservers { NotificationCenter.default.removeObserver(observer) }
    sessionObservers.removeAll()
    rotationObservation?.invalidate()
    rotationObservation = nil
    rotationCoordinator = nil
    previewLayer.session = nil
    sessionPending = false
    sessionReady = false
  }

  private func observeSession(_ currentSession: AVCaptureSession) {
    let center = NotificationCenter.default
    sessionObservers.append(center.addObserver(
      forName: AVCaptureSession.wasInterruptedNotification, object: currentSession, queue: .main
    ) { [weak self] _ in self?.emitState("inactive") })
    sessionObservers.append(center.addObserver(
      forName: AVCaptureSession.interruptionEndedNotification, object: currentSession, queue: .main
    ) { [weak self] _ in self?.refresh(reconfigure: true) })
    sessionObservers.append(center.addObserver(
      forName: AVCaptureSession.runtimeErrorNotification, object: currentSession, queue: .main
    ) { [weak self] notification in
      guard let self else { return }
      let error = notification.userInfo?[AVCaptureSessionErrorKey] as? AVError
      if error?.code == .mediaServicesWereReset {
        self.refresh(reconfigure: true)
      } else {
        self.sessionReady = false
        self.emitState("failed")
      }
    })
  }

  private func previewBounds(_ rect: CGRect, frameSize: CGSize) -> CGRect {
    let scale = max(bounds.width / frameSize.width, bounds.height / frameSize.height)
    let width = frameSize.width * scale
    let height = frameSize.height * scale
    return CGRect(
      x: (bounds.width - width) / 2 + rect.minX * width,
      y: (bounds.height - height) / 2 + rect.minY * height,
      width: rect.width * width,
      height: rect.height * height
    )
  }
}

#endif
