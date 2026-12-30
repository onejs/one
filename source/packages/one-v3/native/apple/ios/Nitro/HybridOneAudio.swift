#if ONE_GROUP_MEDIA
import AVFoundation
import Foundation
import MediaPlayer
import NitroModules
import UniformTypeIdentifiers
#if os(macOS)
  import AppKit
private typealias AudioArtwork = NSImage
#else
  import UIKit
private typealias AudioArtwork = UIImage
#endif

final class HybridOneAudio: HybridOneAudioSpec {
  private static let queueKey = DispatchSpecificKey<UInt8>()
  private static let queue: DispatchQueue = {
    let queue = DispatchQueue(label: "one.audio", qos: .userInitiated)
    queue.setSpecific(key: queueKey, value: 0)
    return queue
  }()

  private enum Problem: LocalizedError {
    case invalidURI
    case missingFile
    case manifest
    case permission
    case busy
    case state
    case position
    case recordingFailed
    case metadata
    case artwork
    case unknownPlayer
    case rate
    case equalizer
    case replaced
    case unavailable

    var errorDescription: String? {
      switch self {
      case .invalidURI: return "the audio URI must use file:// or https://"
      case .missingFile: return "the audio file does not exist"
      case .manifest: return "set native.app.audio.microphone before recording"
      case .permission: return "microphone permission is required"
      case .busy: return "stop the current audio operation first"
      case .state: return "the audio operation is not ready"
      case .position: return "the seek position must be finite and nonnegative"
      case .recordingFailed: return "recording could not start or produced an empty file"
      case .metadata: return "now playing title must not be empty"
      case .artwork: return "now playing artwork must be an existing image file"
      case .unknownPlayer: return "the audio player id is not active"
      case .rate: return "the playback rate must be within 0 to 2"
      case .equalizer: return "expected ten equalizer band gains"
      case .replaced: return "playback was replaced before it was ready"
      case .unavailable: return "live microphone audio is available on iOS, Android and web"
      }
    }
  }

  private var player: AVPlayer?
  private var playerURI: String?
  private var playbackPaused = false
  private var playbackEnded = false
  private var endObserver: NSObjectProtocol?
  private var playerStatusObservation: NSKeyValueObservation?
  private var itemStatusObservation: NSKeyValueObservation?
  private var recorder: AVAudioRecorder?
  #if !os(macOS)
  private var microphone: OneMicrophone?
  // the last one, which can still hold samples after it stops
  private let heardLock = NSLock()
  private var heard: OneMicrophone?
  #endif
  private var interruptionListeners: [UUID: (AudioInterruptionEvent) -> Void] = [:]
  private var interruptionObserver: NSObjectProtocol?
  #if os(macOS)
  private var nowPlayingCenter: MPNowPlayingInfoCenter? {
    nowPlayingOwner == nil ? nil : .default()
  }
  #else
  private var nowPlayingSession: MPNowPlayingSession?
  private var nowPlayingCenter: MPNowPlayingInfoCenter? { nowPlayingSession?.nowPlayingInfoCenter }
  #endif
  private var nowPlayingInfo: AudioNowPlayingInfo?
  private var nowPlayingArtwork: AudioArtwork?
  private var remoteTargets: [(MPRemoteCommand, Any)] = []
  // one now playing session at a time, owned by the singleton or by one
  // managed player. owners clear only their own claim, so an old owner's
  // cleanup never clears a newer one.
  private var nowPlayingOwner: NowPlayingOwner?
  private var ownerObservations: [NSKeyValueObservation] = []
  private var pendingLoad: PendingLoad?
  private var remoteCommandListeners: [UUID: (AudioRemoteCommandEvent) -> Void] = [:]

  private final class ManagedAudioPlayer {
    let player: AVPlayer
    var item: AVPlayerItem?
    var paused = true
    var ended = false
    var loop = false
    var muted = false
    var volume = 1.0
    var pan: Float = 0
    var rate = 1.0
    var pitchCorrection = true
    var startError: String?
    var pitchQuality: PitchCorrectionQuality = .medium
    var endObserver: NSObjectProtocol?
    var temporarySource: URL?
    var sampling = false
    var equalizer = OneAudioTap.Equalizer()
    var tap: OneAudioTap?
    var tapObservation: NSKeyValueObservation?

    deinit {
      tap?.detach()
      if let temporarySource { try? FileManager.default.removeItem(at: temporarySource) }
    }

    init(player: AVPlayer) {
      self.player = player
    }
  }

  private var managedPlayers: [String: ManagedAudioPlayer] = [:]
  private let managedIdsLock = NSLock()
  private var managedPlayerIds: Set<String> = []
  private var playbackSessionActive = false

  private enum NowPlayingOwner: Equatable {
    case global
    case managed(String)
  }

  // a singleton play with a position or paused flag: it resolves after the
  // item is ready and the seek lands, before any sound.
  private final class PendingLoad {
    let promise: Promise<AudioPlaybackStatus>
    let positionMs: Double
    var seeking = false

    init(promise: Promise<AudioPlaybackStatus>, positionMs: Double) {
      self.promise = promise
      self.positionMs = positionMs
    }
  }

  override init() {
    super.init()
    #if !os(macOS)
    interruptionObserver = NotificationCenter.default.addObserver(
      forName: AVAudioSession.interruptionNotification, object: nil, queue: nil
    ) { [weak self] note in
      Self.queue.async { self?.handleInterruption(note) }
    }
    #endif
  }

  deinit {
    if let endObserver { NotificationCenter.default.removeObserver(endObserver) }
    if let interruptionObserver { NotificationCenter.default.removeObserver(interruptionObserver) }
    playerStatusObservation?.invalidate()
    itemStatusObservation?.invalidate()
    let managedPlayers = managedPlayers
    managedIdsLock.lock()
    managedPlayerIds.removeAll()
    managedIdsLock.unlock()
    let targets = remoteTargets
    let center = nowPlayingCenter
    #if !os(macOS)
    let microphone = microphone
    #endif
    Self.queue.async {
      #if !os(macOS)
      microphone?.stop()
      #endif
      for managed in managedPlayers.values {
        if let observer = managed.endObserver {
          NotificationCenter.default.removeObserver(observer)
        }
        managed.player.pause()
      }
      for (command, target) in targets { command.removeTarget(target) }
      center?.nowPlayingInfo = nil
    }
  }

  func getRecordingPermissionStatus() throws -> Promise<AudioRecordingPermission> {
    query("getRecordingPermissionStatus") { Self.permissionStatus() }
  }

  func requestRecordingPermission() throws -> Promise<AudioRecordingPermission> {
    let promise = Promise<AudioRecordingPermission>()
    DispatchQueue.main.async {
      guard Self.hasMicrophonePurpose() else {
        promise.reject(withError: Self.failure("requestRecordingPermission", Problem.manifest))
        return
      }
      #if os(macOS)
      AVCaptureDevice.requestAccess(for: .audio) { _ in
        Self.queue.async {
          promise.resolve(withResult: Self.permissionStatus())
        }
      }
      #else
      AVAudioApplication.requestRecordPermission { _ in
        Self.queue.async {
          promise.resolve(withResult: Self.permissionStatus())
        }
      }
      #endif
    }
    return promise
  }

  func play(uri: String, options: AudioPlayOptions) throws -> Promise<AudioPlaybackStatus> {
    let promise = Promise<AudioPlaybackStatus>()
    Self.queue.async {
      do {
        if let status = try self.startPlayback(uri: uri, options: options, promise: promise) {
          promise.resolve(withResult: status)
        }
      } catch {
        promise.reject(withError: Self.failure("play", error))
      }
    }
    return promise
  }

  // returns the status to resolve now, or nil when a prepared load resolves
  // the promise later.
  private func startPlayback(
    uri: String, options: AudioPlayOptions, promise: Promise<AudioPlaybackStatus>
  ) throws -> AudioPlaybackStatus? {
    guard self.recorder == nil else { throw Problem.busy }
    let url = try Self.audioURL(uri)
    if url.isFileURL && !FileManager.default.fileExists(atPath: url.path) {
      throw Problem.missingFile
    }
    let prepare = options.positionMs != nil || options.paused != nil
    let positionMs = options.positionMs ?? 0
    guard positionMs.isFinite && positionMs >= 0 else { throw Problem.position }
    try self.ensurePlaybackSession()
    self.clearPlayer()
    let item = AVPlayerItem(url: url)
    let player = AVPlayer(playerItem: item)
    self.player = player
    self.playerStatusObservation = player.observe(\.timeControlStatus, options: [.new]) {
      [weak self] _, _ in
      Self.queue.async { self?.syncNowPlaying() }
    }
    self.itemStatusObservation = item.observe(\.status, options: [.new]) { [weak self] _, _ in
      Self.queue.async {
        self?.advanceLoad()
        self?.syncNowPlaying()
      }
    }
    self.playerURI = url.absoluteString
    self.playbackPaused = options.paused ?? false
    self.playbackEnded = false
    self.endObserver = NotificationCenter.default.addObserver(
      forName: AVPlayerItem.didPlayToEndTimeNotification, object: item, queue: nil
    ) { [weak self, weak item] _ in
      Self.queue.async {
        guard let self, let item, self.player?.currentItem === item else { return }
        self.playbackEnded = true
        self.syncNowPlaying()
      }
    }
    if prepare {
      self.pendingLoad = PendingLoad(promise: promise, positionMs: positionMs)
      self.advanceLoad()
      return nil
    }
    player.play()
    return self.playbackStatus()
  }

  // moves a prepared load forward once its item settles: seek exactly to
  // the position, then play unless paused. replacement or stop rejects the
  // load in clearPlayer, so a late completion finds a different load and
  // does nothing.
  private func advanceLoad() {
    guard let load = pendingLoad, !load.seeking, let player, let item = player.currentItem
    else { return }
    switch item.status {
    case .failed:
      pendingLoad = nil
      load.promise.reject(withError: Self.failure("play", item.error ?? Problem.state))
    case .readyToPlay:
      load.seeking = true
      var seconds = load.positionMs / 1000
      let duration = item.duration.seconds
      if duration.isFinite && duration >= 0 { seconds = min(seconds, duration) }
      player.seek(
        to: CMTime(seconds: seconds, preferredTimescale: 600),
        toleranceBefore: .zero, toleranceAfter: .zero
      ) { [weak self] finished in
        Self.queue.async {
          guard let self, self.pendingLoad === load else { return }
          self.pendingLoad = nil
          guard finished, self.player === player else {
            load.promise.reject(withError: Self.failure("play", Problem.state))
            return
          }
          if !self.playbackPaused { player.play() }
          self.syncNowPlaying()
          load.promise.resolve(withResult: self.playbackStatus())
        }
      }
    default:
      return
    }
  }

  func getPlaybackStatus() throws -> Promise<AudioPlaybackStatus> {
    query("getPlaybackStatus") { self.playbackStatus() }
  }

  func pause() throws -> Promise<AudioPlaybackStatus> {
    query("pause") {
      guard let player = self.player else { throw Problem.state }
      player.pause()
      self.playbackPaused = true
      self.syncNowPlaying()
      return self.playbackStatus()
    }
  }

  func resume() throws -> Promise<AudioPlaybackStatus> {
    query("resume") {
      guard let player = self.player else { throw Problem.state }
      if self.playbackEnded {
        player.seek(to: .zero)
        self.playbackEnded = false
      }
      self.playbackPaused = false
      // a prepared load plays itself once its seek lands.
      if self.pendingLoad == nil { player.play() }
      self.syncNowPlaying()
      return self.playbackStatus()
    }
  }

  func seek(positionMs: Double) throws -> Promise<AudioPlaybackStatus> {
    let promise = Promise<AudioPlaybackStatus>()
    Self.queue.async {
      guard positionMs.isFinite && positionMs >= 0 else {
        promise.reject(withError: Self.failure("seek", Problem.position))
        return
      }
      guard let player = self.player, player.currentItem?.status == .readyToPlay,
        self.pendingLoad == nil
      else {
        promise.reject(withError: Self.failure("seek", Problem.state))
        return
      }
      player.seek(to: CMTime(seconds: positionMs / 1000, preferredTimescale: 600)) { finished in
        Self.queue.async {
          guard finished, self.player === player else {
            promise.reject(withError: Self.failure("seek", Problem.state))
            return
          }
          self.playbackEnded = false
          self.syncNowPlaying()
          promise.resolve(withResult: self.playbackStatus())
        }
      }
    }
    return promise
  }

  func stop() throws -> Promise<Void> {
    perform("stop") {
      self.clearPlayer()
      self.playbackSessionActive = false
      Self.deactivateSession(recording: false)
    }
  }

  func startRecording() throws -> Promise<AudioRecordingStatus> {
    query("startRecording") {
      guard Self.hasMicrophonePurpose() else { throw Problem.manifest }
      guard Self.permissionStatus() == .granted else { throw Problem.permission }
      if self.playbackEnded || self.player?.currentItem?.status == .failed {
        self.clearPlayer()
        self.playbackSessionActive = false
        Self.deactivateSession(recording: false)
      }
      guard self.player == nil && self.recorder == nil else { throw Problem.busy }
      #if !os(macOS)
      guard self.microphone == nil else { throw Problem.busy }
      #endif
      let files = FileManager.default
      let directory = files.urls(for: .cachesDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("one-native-audio", isDirectory: true)
      try files.createDirectory(at: directory, withIntermediateDirectories: true)
      let url = directory.appendingPathComponent(UUID().uuidString + ".m4a")
      do {
        #if !os(macOS)
        self.playbackSessionActive = false
        try Self.activateRecordingSession()
        #endif
        let settings: [String: Any] = [
          AVFormatIDKey: Int(kAudioFormatMPEG4AAC),
          AVSampleRateKey: 44_100,
          AVNumberOfChannelsKey: 1,
          AVEncoderAudioQualityKey: AVAudioQuality.high.rawValue,
        ]
        let recorder = try AVAudioRecorder(url: url, settings: settings)
        guard recorder.prepareToRecord(), recorder.record() else {
          throw Problem.recordingFailed
        }
        self.recorder = recorder
        return self.recordingStatus()
      } catch {
        Self.deactivateSession(recording: true)
        try? files.removeItem(at: url)
        throw error
      }
    }
  }

  func getRecordingStatus() throws -> Promise<AudioRecordingStatus> {
    query("getRecordingStatus") { self.recordingStatus() }
  }

  func pauseRecording() throws -> Promise<AudioRecordingStatus> {
    query("pauseRecording") {
      guard let recorder = self.recorder else { throw Problem.state }
      recorder.pause()
      return self.recordingStatus()
    }
  }

  func resumeRecording() throws -> Promise<AudioRecordingStatus> {
    query("resumeRecording") {
      guard let recorder = self.recorder else { throw Problem.state }
      guard recorder.record() else { throw Problem.recordingFailed }
      return self.recordingStatus()
    }
  }

  func stopRecording() throws -> Promise<AudioRecordingResult> {
    query("stopRecording") {
      guard let recorder = self.recorder else { throw Problem.state }
      let uri = recorder.url.absoluteString
      let durationMs = recorder.currentTime * 1000
      recorder.stop()
      self.recorder = nil
      Self.deactivateSession(recording: true)
      let attributes = try FileManager.default.attributesOfItem(atPath: recorder.url.path)
      let size = (attributes[.size] as? NSNumber)?.doubleValue ?? 0
      guard size > 0 else {
        try? FileManager.default.removeItem(at: recorder.url)
        throw Problem.recordingFailed
      }
      return AudioRecordingResult(uri: uri, durationMs: durationMs, size: size)
    }
  }

  func startMicrophone(
    onReady: @escaping () -> Void, onEnd: @escaping (MicrophoneEndReason) -> Void
  ) throws -> Promise<Void> {
    perform("startMicrophone") {
      #if os(macOS)
      throw Problem.unavailable
      #else
      guard Self.hasMicrophonePurpose() else { throw Problem.manifest }
      guard Self.permissionStatus() == .granted else { throw Problem.permission }
      guard self.recorder == nil && self.microphone == nil else { throw Problem.busy }
      let microphone = OneMicrophone(queue: Self.queue, onReady: onReady, onEnd: onEnd)
      self.microphone = microphone
      do {
        try Self.activateRecordingSession()
        try microphone.start()
      } catch {
        self.closeMicrophone()
        throw error
      }
      self.heardLock.lock()
      self.heard = microphone
      self.heardLock.unlock()
      #endif
    }
  }

  func readMicrophone() throws -> MicrophoneRead {
    #if os(macOS)
    throw Self.failure("startMicrophone", Problem.unavailable)
    #else
    heardLock.lock()
    let heard = heard
    heardLock.unlock()
    guard let heard else {
      return MicrophoneRead(
        samples: try ArrayBuffer.copy(data: Data()), sampleRate: 0, dropped: 0)
    }
    return try heard.read()
    #endif
  }

  func stopMicrophone() throws -> Promise<Void> {
    perform("stopMicrophone") {
      #if !os(macOS)
      self.closeMicrophone()
      #endif
    }
  }

  #if !os(macOS)
  private func closeMicrophone() {
    guard let microphone else { return }
    microphone.stop()
    self.microphone = nil
    playbackSessionActive = false
    let isPlaying = ([player] + managedPlayers.values.map { $0.player })
      .contains { $0.map { $0.timeControlStatus != .paused } ?? false }
    if isPlaying { try? ensurePlaybackSession() } else { Self.deactivateSession(recording: true) }
  }
  #endif

  func addInterruptionListener(
    onEvent: @escaping (AudioInterruptionEvent) -> Void
  ) throws -> () -> Void {
    let id = UUID()
    Self.queue.async {
      self.interruptionListeners[id] = onEvent
    }
    return { [weak self] in
      Self.queue.async {
        guard let self else { return }
        self.interruptionListeners.removeValue(forKey: id)
      }
    }
  }

  func setNowPlayingInfo(info: AudioNowPlayingInfo) throws -> Promise<Void> {
    perform("setNowPlayingInfo") {
      guard let player = self.player else { throw Problem.state }
      let artwork = try Self.loadNowPlayingArtwork(info)
      self.claimNowPlaying(.global, player: player, info: info, artwork: artwork)
    }
  }

  func clearNowPlayingInfo() throws -> Promise<Void> {
    perform("clearNowPlayingInfo") {
      if self.nowPlayingOwner == .global { self.clearNowPlaying() }
    }
  }

  func setPlayerNowPlayingInfo(playerId: String, info: AudioNowPlayingInfo) throws -> Promise<Void> {
    perform("setPlayerNowPlayingInfo") {
      let managed = try self.managedPlayer(playerId)
      let artwork = try Self.loadNowPlayingArtwork(info)
      self.claimNowPlaying(.managed(playerId), player: managed.player, info: info, artwork: artwork)
    }
  }

  func clearPlayerNowPlayingInfo(playerId: String) throws -> Promise<Void> {
    perform("clearPlayerNowPlayingInfo") {
      if self.nowPlayingOwner == .managed(playerId) { self.clearNowPlaying() }
    }
  }

  func addRemoteCommandListener(
    onEvent: @escaping (AudioRemoteCommandEvent) -> Void
  ) throws -> () -> Void {
    let id = UUID()
    Self.queue.async {
      self.remoteCommandListeners[id] = onEvent
    }
    return { [weak self] in
      Self.queue.async {
        self?.remoteCommandListeners.removeValue(forKey: id)
      }
    }
  }

  func createPlayer(sourceUri: String?, headers: Dictionary<String, String>?) throws -> String {
    try audioSync("createPlayer") {
      let managed = ManagedAudioPlayer(player: AVPlayer())
      if let sourceUri {
        try Self.replaceManagedItem(managed, uri: sourceUri, headers: headers)
        Self.applyPitch(managed)
      }
      let id = UUID().uuidString
      self.installPlayerEndObserver(id: id, managed: managed)
      self.managedPlayers[id] = managed
      self.managedIdsLock.lock()
      self.managedPlayerIds.insert(id)
      self.managedIdsLock.unlock()
      return id
    }
  }

  func playerPlay(playerId: String) throws -> Void {
    managedIdsLock.lock()
    let exists = managedPlayerIds.contains(playerId)
    managedIdsLock.unlock()
    guard exists else { throw Self.failure("playerPlay", Problem.unknownPlayer) }
    // AVAudioSession activation and AVPlayer.rate can stall the main thread over mediaserverd IPC;
    // serialize on the audio queue without blocking the tap handler.
    Self.queue.async {
      guard let managed = self.managedPlayers[playerId] else { return }
      do {
        try self.startManaged(managed)
      } catch {
        managed.startError = error.localizedDescription
      }
    }
  }

  func playerPause(playerId: String) throws -> Void {
    try audioSync("playerPause") {
      let managed = try self.managedPlayer(playerId)
      managed.player.pause()
      managed.paused = true
      self.syncOwner(playerId)
    }
  }

  func playerSeek(
    playerId: String, seconds: Double, toleranceBeforeMs: Double?, toleranceAfterMs: Double?
  ) throws -> Promise<Void> {
    let promise = Promise<Void>()
    Self.queue.async {
      do {
        let managed = try self.managedPlayer(playerId)
        guard seconds.isFinite && seconds >= 0 else { throw Problem.position }
        let player = managed.player
        guard let item = player.currentItem, item.status == .readyToPlay else { throw Problem.state }
        let before = toleranceBeforeMs.map { CMTime(seconds: $0 / 1000, preferredTimescale: 600) }
          ?? .zero
        let after = toleranceAfterMs.map { CMTime(seconds: $0 / 1000, preferredTimescale: 600) }
          ?? .zero
        player.seek(
          to: CMTime(seconds: seconds, preferredTimescale: 600),
          toleranceBefore: before, toleranceAfter: after
        ) { finished in
          Self.queue.async {
            guard finished, self.managedPlayers[playerId] === managed, player.currentItem === item else {
              promise.reject(withError: Self.failure("playerSeek", Problem.state))
              return
            }
            managed.ended = false
            self.syncOwner(playerId)
            promise.resolve()
          }
        }
      } catch {
        promise.reject(withError: Self.failure("playerSeek", error))
      }
    }
    return promise
  }

  func playerReplace(playerId: String, sourceUri: String?, headers: Dictionary<String, String>?) throws -> Void {
    try audioSync("playerReplace") {
      let managed = try self.managedPlayer(playerId)
      try Self.replaceManagedItem(managed, uri: sourceUri, headers: headers)
      self.clearPlayerEndObserver(managed)
      Self.applyPitch(managed)
      managed.paused = true
      managed.ended = false
      self.installPlayerEndObserver(id: playerId, managed: managed)
      if self.nowPlayingOwner == .managed(playerId) {
        self.observeOwner()
        self.syncNowPlaying()
      }
    }
  }

  func removePlayer(playerId: String) throws -> Void {
    Self.onQueue {
      guard let managed = self.managedPlayers.removeValue(forKey: playerId) else { return }
      self.managedIdsLock.lock()
      self.managedPlayerIds.remove(playerId)
      self.managedIdsLock.unlock()
      if self.nowPlayingOwner == .managed(playerId) { self.clearNowPlaying() }
      self.clearPlayerEndObserver(managed)
      managed.player.pause()
      managed.player.replaceCurrentItem(with: nil)
    }
  }

  func getPlayerStatus(playerId: String) throws -> AudioPlayerStatus {
    try audioSync("getPlayerStatus") {
      let managed = try self.managedPlayer(playerId)
      return self.playerStatus(managed)
    }
  }

  func setPlayerRate(playerId: String, rate: Double, pitchQuality: PitchCorrectionQuality?) throws -> Void {
    try audioSync("setPlayerRate") {
      let managed = try self.managedPlayer(playerId)
      guard rate.isFinite && rate >= 0 && rate <= 2 else { throw Problem.rate }
      managed.rate = rate
      if let pitchQuality {
        managed.pitchQuality = pitchQuality
        Self.applyPitch(managed)
      }
      if !managed.paused && !managed.ended {
        managed.player.rate = Float(rate)
      }
    }
  }

  func setPlayerVolume(playerId: String, volume: Double) throws -> Void {
    try audioSync("setPlayerVolume") {
      let managed = try self.managedPlayer(playerId)
      let clamped = min(1, max(0, volume))
      managed.volume = clamped
      managed.player.volume = Float(clamped)
    }
  }

  func setPlayerPan(playerId: String, pan: Double) throws {
    try audioSync("setPlayerPan") {
      let managed = try self.managedPlayer(playerId)
      managed.pan = Float(min(1, max(-1, pan)))
      Self.updateTap(managed)
    }
  }

  func setPlayerEqualizer(playerId: String, enabled: Bool, preamp: Double, gains: [Double]) throws {
    try audioSync("setPlayerEqualizer") {
      let managed = try self.managedPlayer(playerId)
      guard gains.count == OneAudioTap.Equalizer.frequencies.count else { throw Problem.equalizer }
      managed.equalizer = OneAudioTap.Equalizer(enabled: enabled, preamp: preamp, gains: gains)
      Self.updateTap(managed)
    }
  }

  func setPlayerMuted(playerId: String, muted: Bool) throws -> Void {
    try audioSync("setPlayerMuted") {
      let managed = try self.managedPlayer(playerId)
      managed.muted = muted
      managed.player.isMuted = muted
    }
  }

  func setPlayerLoop(playerId: String, loop: Bool) throws -> Void {
    try audioSync("setPlayerLoop") {
      let managed = try self.managedPlayer(playerId)
      managed.loop = loop
    }
  }

  func setPlayerPitchCorrection(playerId: String, enabled: Bool) throws -> Void {
    try audioSync("setPlayerPitchCorrection") {
      let managed = try self.managedPlayer(playerId)
      managed.pitchCorrection = enabled
      Self.applyPitch(managed)
    }
  }

  private func ensurePlaybackSession() throws {
    #if !os(macOS)
    // playing beside a live microphone uses its session
    if microphone != nil { return }
    let session = AVAudioSession.sharedInstance()
    if !playbackSessionActive || session.category != .playback || session.mode != .default {
      try session.setCategory(.playback, mode: .default)
      try session.setActive(true)
      playbackSessionActive = true
    }
    #endif
  }

  private func startManaged(_ managed: ManagedAudioPlayer) throws {
    managed.startError = nil
    try ensurePlaybackSession()
    if managed.ended {
      managed.player.seek(to: .zero)
      managed.ended = false
    }
    managed.paused = false
    managed.player.rate = Float(managed.rate)
  }

  private func syncOwner(_ playerId: String) {
    if nowPlayingOwner == .managed(playerId) { syncNowPlaying() }
  }

  private func managedPlayer(_ id: String) throws -> ManagedAudioPlayer {
    guard let managed = managedPlayers[id] else { throw Problem.unknownPlayer }
    return managed
  }

  private func playerStatus(_ managed: ManagedAudioPlayer) -> AudioPlayerStatus {
    let player = managed.player
    let item = managed.item
    let position = player.currentTime().seconds
    let duration = item?.duration.seconds ?? .nan
    let playing = player.timeControlStatus == .playing
    return AudioPlayerStatus(
      currentTime: position.isFinite ? max(0, position) : 0,
      duration: duration.isFinite && duration >= 0 ? duration : 0,
      playing: playing,
      paused: managed.paused,
      isLoaded: item?.status == .readyToPlay,
      isBuffering: player.timeControlStatus == .waitingToPlayAtSpecifiedRate,
      loop: managed.loop,
      muted: managed.muted,
      volume: managed.volume,
      playbackRate: managed.rate,
      shouldCorrectPitch: managed.pitchCorrection,
      error: managed.startError ?? item?.error?.localizedDescription,
      didJustFinish: managed.ended)
  }

  func supportsPlayerSampling(playerId: String) -> Bool { true }

  func setPlayerSamplingEnabled(playerId: String, enabled: Bool) throws {
    try audioSync("setPlayerSamplingEnabled") {
      let managed = try self.managedPlayer(playerId)
      managed.sampling = enabled
      Self.updateTap(managed)
    }
  }

  func readPlayerAudioSample(playerId: String) throws -> AudioSample? {
    try audioSync("readPlayerAudioSample") {
      let managed = try self.managedPlayer(playerId)
      guard managed.sampling, managed.player.timeControlStatus == .playing else { return nil }
      return managed.tap?.read()
    }
  }

  private static func updateTap(_ managed: ManagedAudioPlayer) {
    guard managed.sampling || managed.equalizer.enabled || managed.pan != 0, let item = managed.item else {
      managed.tapObservation = nil
      managed.tap?.detach()
      managed.tap = nil
      return
    }
    if let tap = managed.tap {
      tap.configure(sampling: managed.sampling, equalizer: managed.equalizer, pan: managed.pan)
      return
    }
    if item.status == .readyToPlay {
      managed.tapObservation = nil
      managed.tap = OneAudioTap(item: item, sampling: managed.sampling, equalizer: managed.equalizer, pan: managed.pan)
    } else if managed.tapObservation == nil {
      managed.tapObservation = item.observe(\.status, options: [.initial, .new]) { [weak managed] item, _ in
        Self.queue.async {
          guard let managed, managed.item === item, item.status == .readyToPlay
          else { return }
          Self.updateTap(managed)
        }
      }
    }
  }

  private static func replaceManagedItem(
    _ managed: ManagedAudioPlayer, uri: String?, headers: Dictionary<String, String>?
  ) throws {
    var temporary: URL?
    let item: AVPlayerItem?
    if let uri, uri.hasPrefix("data:audio/") {
      guard let separator = uri.firstIndex(of: ",") else { throw Problem.invalidURI }
      let metadata = uri[uri.index(uri.startIndex, offsetBy: 5)..<separator].split(separator: ";")
      guard metadata.count == 2, metadata[1] == "base64",
        let suffix = UTType(mimeType: String(metadata[0]))?.preferredFilenameExtension,
        let data = Data(base64Encoded: String(uri[uri.index(after: separator)...]))
      else { throw Problem.invalidURI }
      let url = FileManager.default.temporaryDirectory
        .appendingPathComponent(UUID().uuidString).appendingPathExtension(suffix)
      try data.write(to: url, options: .atomic)
      temporary = url
      item = AVPlayerItem(url: url)
    } else if let uri {
      item = try playerItem(uri: uri, headers: headers)
    } else {
      item = nil
    }
    let previous = managed.temporarySource
    managed.tapObservation = nil
    managed.tap?.detach()
    managed.tap = nil
    managed.item = item
    managed.startError = nil
    managed.temporarySource = temporary
    managed.player.replaceCurrentItem(with: item)
    updateTap(managed)
    if let previous { try? FileManager.default.removeItem(at: previous) }
  }

  private static func playerItem(
    uri: String, headers: Dictionary<String, String>?
  ) throws -> AVPlayerItem {
    let url = try Self.audioURL(uri)
    if url.isFileURL && !FileManager.default.fileExists(atPath: url.path) {
      throw Problem.missingFile
    }
    if url.isFileURL || headers?.isEmpty ?? true {
      return AVPlayerItem(url: url)
    }
    let asset = AVURLAsset(url: url, options: ["AVURLAssetHTTPHeaderFieldsKey": headers!])
    return AVPlayerItem(asset: asset)
  }

  private static func applyPitch(_ managed: ManagedAudioPlayer) {
    guard let item = managed.item else { return }
    if !managed.pitchCorrection {
      item.audioTimePitchAlgorithm = .varispeed
      return
    }
    switch managed.pitchQuality {
    case .low:
      #if os(macOS)
      item.audioTimePitchAlgorithm = .timeDomain
      #else
      item.audioTimePitchAlgorithm = .lowQualityZeroLatency
      #endif
    case .medium: item.audioTimePitchAlgorithm = .timeDomain
    case .high: item.audioTimePitchAlgorithm = .spectral
    }
  }

  private func installPlayerEndObserver(id: String, managed: ManagedAudioPlayer) {
    guard let item = managed.item else { return }
    managed.endObserver = NotificationCenter.default.addObserver(
      forName: AVPlayerItem.didPlayToEndTimeNotification, object: item, queue: nil
    ) { [weak self, weak managed, weak item] _ in
      Self.queue.async {
        guard let self, let managed, let item, self.managedPlayers[id] === managed,
          managed.item === item else { return }
        if managed.loop {
          managed.player.seek(to: .zero) { [weak managed, weak item] _ in
            Self.queue.async {
              guard let managed, let item, managed.item === item, !managed.paused else { return }
              managed.player.rate = Float(managed.rate)
            }
          }
        } else {
          managed.ended = true
          self.syncOwner(id)
        }
      }
    }
  }

  private func clearPlayerEndObserver(_ managed: ManagedAudioPlayer) {
    if let endObserver = managed.endObserver {
      NotificationCenter.default.removeObserver(endObserver)
    }
    managed.endObserver = nil
  }

  private func audioSync<T>(_ verb: String, _ work: @escaping () throws -> T) throws -> T {
    do { return try Self.onQueue { Result(catching: work) }.get() }
    catch { throw Self.failure(verb, error) }
  }

  private static func onQueue<T>(_ work: @escaping () -> T) -> T {
    if DispatchQueue.getSpecific(key: queueKey) != nil { return work() }
    if !Thread.isMainThread { return queue.sync(execute: work) }
    // dispatch sync can run inline on the calling thread.
    var result: T?
    let item = DispatchWorkItem { result = work() }
    queue.async(execute: item)
    item.wait()
    return result!
  }

  #if !os(macOS)
  private func handleInterruption(_ note: Notification) {
    guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
      let kind = AVAudioSession.InterruptionType(rawValue: raw)
    else { return }
    if kind == .began {
      playbackSessionActive = false
      player?.pause()
      if player != nil { playbackPaused = true }
      recorder?.pause()
      microphone?.interrupt()
      for managed in managedPlayers.values {
        managed.player.pause()
        managed.paused = true
      }
      syncNowPlaying()
    }
    let options = AVAudioSession.InterruptionOptions(
      rawValue: note.userInfo?[AVAudioSessionInterruptionOptionKey] as? UInt ?? 0)
    let event = AudioInterruptionEvent(
      type: kind == .began ? .began : .ended,
      shouldResume: kind == .ended && options.contains(.shouldResume))
    for listener in Array(interruptionListeners.values) { listener(event) }
  }

  #endif

  private func playbackStatus() -> AudioPlaybackStatus {
    guard let player, let item = player.currentItem else {
      return AudioPlaybackStatus(
        state: .idle, uri: nil, positionMs: 0, durationMs: nil, error: nil)
    }
    let position = player.currentTime().seconds
    let duration = item.duration.seconds
    let state: AudioPlaybackState
    if item.status == .failed { state = .failed }
    else if pendingLoad != nil { state = .loading }
    else if playbackEnded { state = .ended }
    else if playbackPaused { state = .paused }
    else if item.status != .readyToPlay || player.timeControlStatus == .waitingToPlayAtSpecifiedRate {
      state = .loading
    } else if player.timeControlStatus == .playing { state = .playing }
    else { state = .paused }
    return AudioPlaybackStatus(
      state: state, uri: playerURI,
      positionMs: position.isFinite ? max(0, position * 1000) : 0,
      durationMs: duration.isFinite && duration >= 0 ? duration * 1000 : nil,
      error: item.error?.localizedDescription)
  }

  private func recordingStatus() -> AudioRecordingStatus {
    guard let recorder else {
      return AudioRecordingStatus(state: .idle, uri: nil, durationMs: 0)
    }
    return AudioRecordingStatus(
      state: recorder.isRecording ? .recording : .paused,
      uri: recorder.url.absoluteString, durationMs: recorder.currentTime * 1000)
  }

  private func installRemoteCommands(_ center: MPRemoteCommandCenter) {
    center.playCommand.isEnabled = true
    center.pauseCommand.isEnabled = true
    center.togglePlayPauseCommand.isEnabled = true
    center.changePlaybackPositionCommand.isEnabled = true
    remoteTargets = [
      (center.playCommand, center.playCommand.addTarget { [weak self] _ in
        Self.onQueue { self?.handleRemoteCommand(.play) ?? .noSuchContent }
      }),
      (center.pauseCommand, center.pauseCommand.addTarget { [weak self] _ in
        Self.onQueue { self?.handleRemoteCommand(.pause) ?? .noSuchContent }
      }),
      (center.togglePlayPauseCommand, center.togglePlayPauseCommand.addTarget { [weak self] _ in
        Self.onQueue { self?.handleRemoteToggle() ?? .noSuchContent }
      }),
      (center.changePlaybackPositionCommand,
        center.changePlaybackPositionCommand.addTarget { [weak self] event in
          guard let event = event as? MPChangePlaybackPositionCommandEvent else {
            return .commandFailed
          }
          return Self.onQueue {
            self?.handleRemoteCommand(.seek, positionMs: event.positionTime * 1000) ?? .noSuchContent
          }
        }),
    ]
  }

  private func handleRemoteToggle() -> MPRemoteCommandHandlerStatus {
    guard let player = ownerPlayer() else { return .noSuchContent }
    return handleRemoteCommand(
      ownerPaused() || player.timeControlStatus != .playing ? .play : .pause)
  }

  private func handleRemoteCommand(
    _ type: AudioRemoteCommandType, positionMs: Double? = nil
  ) -> MPRemoteCommandHandlerStatus {
    guard nowPlayingCenter != nil, let owner = nowPlayingOwner else { return .noSuchContent }
    if type == .seek {
      guard let positionMs, positionMs.isFinite, positionMs >= 0 else { return .commandFailed }
    }
    var playerId: String?
    switch owner {
    case .global:
      guard let player else { return .noSuchContent }
      switch type {
      case .play:
        if playbackEnded { player.seek(to: .zero); playbackEnded = false }
        playbackPaused = false
        if pendingLoad == nil { player.play() }
      case .pause:
        player.pause()
        playbackPaused = true
      case .seek:
        guard pendingLoad == nil else { return .commandFailed }
        seekOwner(player, positionMs: positionMs!)
        playbackEnded = false
      }
    case .managed(let id):
      guard let managed = managedPlayers[id] else { return .noSuchContent }
      playerId = id
      switch type {
      case .play:
        do { try startManaged(managed) } catch { return .commandFailed }
      case .pause:
        managed.player.pause()
        managed.paused = true
      case .seek:
        guard managed.player.currentItem?.status == .readyToPlay else { return .commandFailed }
        seekOwner(managed.player, positionMs: positionMs!)
        managed.ended = false
      }
    }
    syncNowPlaying()
    let event = AudioRemoteCommandEvent(type: type, positionMs: positionMs, playerId: playerId)
    for listener in Array(remoteCommandListeners.values) { listener(event) }
    return .success
  }

  private func seekOwner(_ player: AVPlayer, positionMs: Double) {
    player.seek(to: CMTime(seconds: positionMs / 1000, preferredTimescale: 600)) {
      [weak self] _ in
      Self.queue.async { self?.syncNowPlaying() }
    }
  }

  private func ownerPlayer() -> AVPlayer? {
    switch nowPlayingOwner {
    case .global: return player
    case .managed(let id): return managedPlayers[id]?.player
    case nil: return nil
    }
  }

  private func ownerPaused() -> Bool {
    switch nowPlayingOwner {
    case .global: return playbackPaused
    case .managed(let id): return managedPlayers[id]?.paused ?? true
    case nil: return true
    }
  }

  private func ownerEnded() -> Bool {
    switch nowPlayingOwner {
    case .global: return playbackEnded
    case .managed(let id): return managedPlayers[id]?.ended ?? false
    case nil: return false
    }
  }

  private static func loadNowPlayingArtwork(_ info: AudioNowPlayingInfo) throws -> AudioArtwork? {
    guard !info.title.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
      throw Problem.metadata
    }
    guard let artworkUri = info.artworkUri else { return nil }
    guard let url = URL(string: artworkUri), url.isFileURL,
      FileManager.default.fileExists(atPath: url.path),
      let image = AudioArtwork(contentsOfFile: url.path)
    else { throw Problem.artwork }
    return image
  }

  // a claim for the session's own player keeps it. a transfer to another
  // player starts a session for that player and publishes the new card in
  // the same pass, without clearing the old one first. swapping players on
  // one session raised an objective-c exception on the ios 27 simulator.
  private func claimNowPlaying(
    _ owner: NowPlayingOwner, player: AVPlayer, info: AudioNowPlayingInfo, artwork: AudioArtwork?
  ) {
    nowPlayingInfo = info
    nowPlayingArtwork = artwork
    nowPlayingOwner = owner
    #if os(macOS)
    if remoteTargets.isEmpty { installRemoteCommands(.shared()) }
    observeOwner()
    syncNowPlaying()
    #else
    let session: MPNowPlayingSession
    if let current = nowPlayingSession, current.players.count == 1,
      current.players[0] === player
    {
      session = current
    } else {
      for (command, target) in remoteTargets { command.removeTarget(target) }
      session = MPNowPlayingSession(players: [player])
      session.automaticallyPublishesNowPlayingInfo = false
      nowPlayingSession = session
      installRemoteCommands(session.remoteCommandCenter)
    }
    observeOwner()
    syncNowPlaying()
    session.becomeActiveIfPossible { [weak self, weak session] active in
      guard active, let session else { return }
      Self.queue.async { [weak self] in
        guard let self, self.nowPlayingSession === session else { return }
        self.syncNowPlaying()
      }
    }
    #endif
  }

  private func observeOwner() {
    ownerObservations.forEach { $0.invalidate() }
    ownerObservations.removeAll()
    guard let player = ownerPlayer() else { return }
    ownerObservations.append(
      player.observe(\.timeControlStatus, options: [.new]) { [weak self] _, _ in
        Self.queue.async { self?.syncNowPlaying() }
      })
    if let item = player.currentItem {
      ownerObservations.append(
        item.observe(\.status, options: [.new]) { [weak self] _, _ in
          Self.queue.async { self?.syncNowPlaying() }
        })
    }
  }

  private func syncNowPlaying() {
    guard let center = nowPlayingCenter, let info = nowPlayingInfo, let player = ownerPlayer()
    else { return }
    let position = player.currentTime().seconds
    let duration = player.currentItem?.duration.seconds ?? .nan
    var metadata: [String: Any] = [
      MPMediaItemPropertyTitle: info.title,
      MPNowPlayingInfoPropertyMediaType: MPNowPlayingInfoMediaType.audio.rawValue,
      MPNowPlayingInfoPropertyElapsedPlaybackTime: position.isFinite ? max(0, position) : 0,
      MPNowPlayingInfoPropertyPlaybackRate:
        !ownerEnded() && player.timeControlStatus == .playing ? player.rate : 0.0,
      MPNowPlayingInfoPropertyDefaultPlaybackRate: 1.0,
    ]
    if let artist = info.artist { metadata[MPMediaItemPropertyArtist] = artist }
    if let albumTitle = info.albumTitle { metadata[MPMediaItemPropertyAlbumTitle] = albumTitle }
    if duration.isFinite && duration >= 0 {
      metadata[MPMediaItemPropertyPlaybackDuration] = duration
    }
    if let image = nowPlayingArtwork {
      metadata[MPMediaItemPropertyArtwork] = MPMediaItemArtwork(boundsSize: image.size) { _ in image }
    }
    center.nowPlayingInfo = metadata
  }

  private func clearNowPlaying() {
    for (command, target) in remoteTargets { command.removeTarget(target) }
    remoteTargets.removeAll()
    nowPlayingCenter?.nowPlayingInfo = nil
    #if !os(macOS)
    nowPlayingSession = nil
    #endif
    nowPlayingInfo = nil
    nowPlayingArtwork = nil
    nowPlayingOwner = nil
    ownerObservations.forEach { $0.invalidate() }
    ownerObservations.removeAll()
  }

  private func clearPlayer() {
    if nowPlayingOwner == .global { clearNowPlaying() }
    if let load = pendingLoad {
      pendingLoad = nil
      load.promise.reject(withError: Self.failure("play", Problem.replaced))
    }
    playerStatusObservation?.invalidate()
    playerStatusObservation = nil
    itemStatusObservation?.invalidate()
    itemStatusObservation = nil
    if let endObserver { NotificationCenter.default.removeObserver(endObserver) }
    endObserver = nil
    player?.pause()
    player?.replaceCurrentItem(with: nil)
    player = nil
    playerURI = nil
    playbackPaused = false
    playbackEnded = false
  }

  private static func audioURL(_ uri: String) throws -> URL {
    guard let url = URL(string: uri),
      (url.isFileURL || url.scheme == "https"),
      !url.path.isEmpty, url.query == nil || !url.isFileURL,
      url.fragment == nil || !url.isFileURL
    else { throw Problem.invalidURI }
    return url
  }

  private static func permissionStatus() -> AudioRecordingPermission {
    #if os(macOS)
    switch AVCaptureDevice.authorizationStatus(for: .audio) {
    case .authorized: return .granted
    case .denied, .restricted: return .denied
    default: return .undetermined
    }
    #else
    switch AVAudioApplication.shared.recordPermission {
    case .granted: return .granted
    case .denied: return .denied
    default: return .undetermined
    }
    #endif
  }

  private static func hasMicrophonePurpose() -> Bool {
    guard let text = Bundle.main.object(forInfoDictionaryKey: "NSMicrophoneUsageDescription") as? String
    else { return false }
    return !text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
  }

  #if !os(macOS)
  private static func activateRecordingSession() throws {
    let session = AVAudioSession.sharedInstance()
    try session.setCategory(.playAndRecord, mode: .default, options: [.defaultToSpeaker])
    try session.setActive(true)
  }
  #endif

  private static func deactivateSession(recording: Bool) {
    #if !os(macOS)
    let category: AVAudioSession.Category = recording ? .playAndRecord : .playback
    let session = AVAudioSession.sharedInstance()
    if session.category == category && session.mode == .default {
      try? session.setActive(false, options: .notifyOthersOnDeactivation)
    }
    #endif
  }

  private static func failure(_ verb: String, _ error: Error) -> RuntimeError {
    let code: String
    switch error {
    case Problem.invalidURI: code = "E_AUDIO_URI"
    case Problem.missingFile: code = "E_AUDIO_FILE"
    case Problem.manifest: code = "E_AUDIO_MANIFEST"
    case Problem.permission: code = "E_AUDIO_PERMISSION"
    case Problem.busy: code = "E_AUDIO_BUSY"
    case Problem.state: code = "E_AUDIO_STATE"
    case Problem.position: code = "E_AUDIO_POSITION"
    case Problem.metadata: code = "E_AUDIO_METADATA"
    case Problem.artwork: code = "E_AUDIO_ARTWORK"
    case Problem.unknownPlayer: code = "E_AUDIO_STATE"
    case Problem.rate: code = "E_AUDIO_RATE"
    case Problem.replaced: code = "E_AUDIO_STATE"
    case Problem.unavailable: code = "E_AUDIO_UNAVAILABLE"
    default: code = "E_AUDIO_FAILED"
    }
    return oneNativeError(code, "Audio.\(verb): \(error.localizedDescription)")
  }

  private func query<T>(_ verb: String, _ work: @escaping () throws -> T) -> Promise<T> {
    let promise = Promise<T>()
    Self.queue.async {
      do { promise.resolve(withResult: try work()) }
      catch { promise.reject(withError: Self.failure(verb, error)) }
    }
    return promise
  }

  private func perform(_ verb: String, _ work: @escaping () throws -> Void) -> Promise<Void> {
    let promise = Promise<Void>()
    Self.queue.async {
      do {
        try work()
        promise.resolve()
      } catch { promise.reject(withError: Self.failure(verb, error)) }
    }
    return promise
  }
}

#endif
