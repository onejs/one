#if ONE_GROUP_MEDIA && !os(macOS)
import AVFoundation
import Foundation
import NitroModules

// the microphone as single channel samples, held until the app reads them:
// at most two seconds. everything but read runs on the queue it was made with.
final class OneMicrophone {
  private let engine = AVAudioEngine()
  private let queue: DispatchQueue
  private let onReady: () -> Void
  private let onEnd: (MicrophoneEndReason) -> Void
  private var observers: [NSObjectProtocol] = []

  private let lock = NSLock()
  private var samples: [Float] = []
  private var sampleRate = 0.0
  private var dropped = 0
  private var announced = false

  init(
    queue: DispatchQueue, onReady: @escaping () -> Void,
    onEnd: @escaping (MicrophoneEndReason) -> Void
  ) {
    self.queue = queue
    self.onReady = onReady
    self.onEnd = onEnd
  }

  func start() throws {
    try listen()
    observe(.AVAudioEngineConfigurationChange, object: engine) { microphone in
      // the input changed, such as headphones being unplugged. the engine has stopped.
      microphone.engine.inputNode.removeTap(onBus: 0)
      do { try microphone.listen() } catch { microphone.onEnd(.failed) }
    }
    observe(AVAudioSession.mediaServicesWereResetNotification) { $0.onEnd(.failed) }
  }

  func stop() {
    for observer in observers { NotificationCenter.default.removeObserver(observer) }
    observers = []
    engine.inputNode.removeTap(onBus: 0)
    engine.stop()
  }

  func interrupt() { onEnd(.interrupted) }

  func read() throws -> MicrophoneRead {
    lock.lock()
    defer {
      samples.removeAll(keepingCapacity: true)
      dropped = 0
      announced = false
      lock.unlock()
    }
    return MicrophoneRead(
      samples: try samples.withUnsafeBytes { try ArrayBuffer.copy(data: Data($0)) },
      sampleRate: sampleRate, dropped: Double(dropped))
  }

  private func observe(
    _ name: Notification.Name, object: Any? = nil, _ run: @escaping (OneMicrophone) -> Void
  ) {
    observers.append(
      NotificationCenter.default.addObserver(forName: name, object: object, queue: nil) {
        [weak self] _ in
        self?.queue.async {
          guard let self, !self.observers.isEmpty else { return }
          run(self)
        }
      })
  }

  private func listen() throws {
    let input = engine.inputNode
    let format = input.outputFormat(forBus: 0)
    // a tap on an input without channels raises an exception
    guard format.sampleRate > 0, format.channelCount > 0 else {
      throw NSError(domain: AVFoundationErrorDomain, code: AVError.deviceNotConnected.rawValue)
    }
    lock.lock()
    if sampleRate != format.sampleRate {
      dropped += samples.count
      samples.removeAll()
      sampleRate = format.sampleRate
    }
    lock.unlock()
    input.installTap(
      onBus: 0, bufferSize: AVAudioFrameCount(format.sampleRate / 20), format: format
    ) { [weak self] buffer, _ in self?.append(buffer) }
    engine.prepare()
    try engine.start()
  }

  private func append(_ buffer: AVAudioPCMBuffer) {
    guard let channels = buffer.floatChannelData, buffer.frameLength > 0 else { return }
    let frames = Int(buffer.frameLength)
    let count = Int(buffer.format.channelCount)
    lock.lock()
    let begin = samples.count
    samples.append(contentsOf: UnsafeBufferPointer(start: channels[0], count: frames))
    if count > 1 {
      for frame in 0..<frames {
        for channel in 1..<count { samples[begin + frame] += channels[channel][frame] }
        samples[begin + frame] /= Float(count)
      }
    }
    let excess = samples.count - Int(sampleRate * 2)
    if excess > 0 {
      samples.removeFirst(excess)
      dropped += excess
    }
    let announce = !announced
    announced = true
    lock.unlock()
    if announce { onReady() }
  }
}
#endif
