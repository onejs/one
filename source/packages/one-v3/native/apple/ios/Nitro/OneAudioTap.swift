import AVFoundation
import MediaToolbox
import os

final class OneAudioTap {
  struct Equalizer: Equatable {
    static let frequencies: [Float] = [
      60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000,
    ]

    var enabled = false
    var preamp: Float = 0
    var gains = SIMD16<Float>.zero

    init() {}

    init(enabled: Bool, preamp: Double, gains: [Double]) {
      self.enabled = enabled
      self.preamp = Float(preamp)
      for (index, gain) in gains.enumerated() {
        self.gains[index] = Float(gain)
      }
    }
  }

  private struct Settings {
    var sampling: Bool
    var equalizer: Equalizer
    var pan: Float
  }

  private static let capacity = 1024
  private static let maxChannels = 32
  private weak var item: AVPlayerItem?
  private var lock = os_unfair_lock()
  private var frames = [Float](repeating: 0, count: capacity * maxChannels)
  private var sampleCount = 0
  private var channelCount = 0
  private var timestamp = 0.0
  private var pending = false
  private var isFloat = false
  private var settings: Settings
  private var pendingSettings: Settings?
  private var renderer: EqualizerRenderer?

  init?(item: AVPlayerItem, sampling: Bool, equalizer: Equalizer, pan: Float) {
    guard let track = item.tracks.compactMap(\.assetTrack).first(where: { $0.mediaType == .audio })
    else { return nil }
    self.item = item
    settings = Settings(sampling: sampling, equalizer: equalizer, pan: pan)
    var callbacks = MTAudioProcessingTapCallbacks(
      version: kMTAudioProcessingTapCallbacksVersion_0,
      clientInfo: Unmanaged.passUnretained(self).toOpaque(),
      init: { _, client, storage in
        guard let client else { return }
        _ = Unmanaged<OneAudioTap>.fromOpaque(client).retain()
        storage.pointee = client
      },
      finalize: { tap in
        Unmanaged<OneAudioTap>.fromOpaque(MTAudioProcessingTapGetStorage(tap)).release()
      },
      prepare: { tap, maxFrames, format in
        OneAudioTap.owner(tap).prepare(format, maxFrames: maxFrames)
      },
      unprepare: { tap in
        OneAudioTap.owner(tap).renderer = nil
      },
      process: { tap, count, _, buffers, actual, flags in
        var time = CMTimeRange.invalid
        guard MTAudioProcessingTapGetSourceAudio(tap, count, buffers, flags, &time, actual) == noErr
        else { return }
        OneAudioTap.owner(tap).process(buffers, count: Int(actual.pointee), time: time.start.seconds)
      })
    var tap: MTAudioProcessingTap?
    guard MTAudioProcessingTapCreate(kCFAllocatorDefault, &callbacks,
      kMTAudioProcessingTapCreationFlag_PostEffects, &tap) == noErr, let tap
    else { return nil }
    let parameters = AVMutableAudioMixInputParameters(track: track)
    parameters.audioTapProcessor = tap
    let mix = AVMutableAudioMix()
    mix.inputParameters = [parameters]
    item.audioMix = mix
  }

  func detach() {
    item?.audioMix = nil
  }

  func configure(sampling: Bool, equalizer: Equalizer, pan: Float) {
    os_unfair_lock_lock(&lock)
    pendingSettings = Settings(sampling: sampling, equalizer: equalizer, pan: pan)
    if !sampling { pending = false }
    os_unfair_lock_unlock(&lock)
  }

  private func prepare(_ description: UnsafePointer<AudioStreamBasicDescription>, maxFrames: Int) {
    guard let format = AVAudioFormat(streamDescription: description) else {
      isFloat = false
      return
    }
    isFloat = format.commonFormat == .pcmFormatFloat32
    if let capacity = AVAudioFrameCount(exactly: maxFrames), capacity > 0,
      format.commonFormat != .otherFormat
    {
      renderer = EqualizerRenderer(format: format, capacity: capacity)
      renderer?.configure(settings.equalizer)
    }
  }

  private func process(_ list: UnsafeMutablePointer<AudioBufferList>, count: Int, time: Double) {
    guard count > 0 else { return }
    var update: Settings?
    if os_unfair_lock_trylock(&lock) {
      update = pendingSettings
      pendingSettings = nil
      os_unfair_lock_unlock(&lock)
    }
    if let update {
      if update.equalizer != settings.equalizer { renderer?.configure(update.equalizer) }
      settings = update
    }
    if settings.equalizer.enabled { renderer?.process(list, count: AVAudioFrameCount(count)) }
    if settings.pan != 0 { balance(list, count: count) }
    if settings.sampling { write(list, count: count, time: time) }
  }

  // the Web Audio stereo panner law, so web and Apple hosts pan alike.
  private func balance(_ list: UnsafeMutablePointer<AudioBufferList>, count: Int) {
    guard isFloat else { return }
    let pan = settings.pan
    let angle = (pan <= 0 ? pan + 1 : pan) * .pi / 2
    let toLeft = cos(angle)
    let toRight = sin(angle)
    var left: (samples: UnsafeMutablePointer<Float>, stride: Int)?
    var right: (samples: UnsafeMutablePointer<Float>, stride: Int)?
    var channel = 0
    for buffer in UnsafeMutableAudioBufferListPointer(list) {
      guard let data = buffer.mData else { continue }
      let channels = Int(buffer.mNumberChannels)
      guard Int(buffer.mDataByteSize) >= count * channels * MemoryLayout<Float>.size else { continue }
      let samples = data.assumingMemoryBound(to: Float.self)
      for i in 0..<channels {
        if channel == 0 { left = (samples + i, channels) }
        if channel == 1 { right = (samples + i, channels) }
        channel += 1
      }
    }
    guard let left, let right else { return }
    for frame in 0..<count {
      let l = left.samples[frame * left.stride]
      let r = right.samples[frame * right.stride]
      if pan <= 0 {
        left.samples[frame * left.stride] = l + r * toLeft
        right.samples[frame * right.stride] = r * toRight
      } else {
        left.samples[frame * left.stride] = l * toLeft
        right.samples[frame * right.stride] = r + l * toRight
      }
    }
  }

  private static func owner(_ tap: MTAudioProcessingTap) -> OneAudioTap {
    Unmanaged<OneAudioTap>.fromOpaque(MTAudioProcessingTapGetStorage(tap)).takeUnretainedValue()
  }

  private func write(_ list: UnsafeMutablePointer<AudioBufferList>, count: Int, time: Double) {
    guard isFloat, count > 0, time.isFinite, os_unfair_lock_trylock(&lock) else { return }
    defer { os_unfair_lock_unlock(&lock) }
    let buffers = UnsafeMutableAudioBufferListPointer(list)
    let size = min(Self.capacity, count)
    var channel = 0
    for buffer in buffers {
      guard let data = buffer.mData else { continue }
      let channels = Int(buffer.mNumberChannels)
      guard Int(buffer.mDataByteSize) >= count * channels * MemoryLayout<Float>.size else { continue }
      let samples = data.assumingMemoryBound(to: Float.self)
      for i in 0..<channels {
        if channel == Self.maxChannels { break }
        for frame in 0..<size {
          frames[channel * Self.capacity + frame] = samples[(count - size + frame) * channels + i]
        }
        channel += 1
      }
    }
    guard channel > 0 else { return }
    channelCount = channel
    sampleCount = size
    timestamp = max(0, time)
    pending = true
  }

  func read() -> AudioSample? {
    os_unfair_lock_lock(&lock)
    defer { os_unfair_lock_unlock(&lock) }
    guard pending else { return nil }
    pending = false
    let channels = (0..<channelCount).map { channel in
      let start = channel * Self.capacity
      return AudioSampleChannel(frames: frames[start..<(start + sampleCount)].map(Double.init))
    }
    return AudioSample(channels: channels, timestamp: timestamp)
  }
}

private final class EqualizerRenderer {
  private let engine = AVAudioEngine()
  private let effect = AVAudioUnitEQ(numberOfBands: OneAudioTap.Equalizer.frequencies.count)
  private let bands: [AVAudioUnitEQFilterParameters]
  private let render: AVAudioEngineManualRenderingBlock
  private let output: AVAudioPCMBuffer
  private var input: UnsafePointer<AudioBufferList>?

  init?(format: AVAudioFormat, capacity: AVAudioFrameCount) {
    guard let output = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: capacity),
      let processingFormat = AVAudioFormat(
        standardFormatWithSampleRate: format.sampleRate, channels: format.channelCount)
    else { return nil }
    self.output = output
    bands = effect.bands
    for (index, band) in bands.enumerated() {
      let frequency = OneAudioTap.Equalizer.frequencies[index]
      band.filterType = .parametric
      band.frequency = frequency
      band.bandwidth = 1
      band.bypass = Double(frequency) >= format.sampleRate / 2
    }
    do {
      try engine.enableManualRenderingMode(.realtime, format: format, maximumFrameCount: capacity)
      engine.attach(effect)
      let inputNode = engine.inputNode
      engine.connect(inputNode, to: effect, format: processingFormat)
      engine.connect(effect, to: engine.outputNode, format: processingFormat)
      render = engine.manualRenderingBlock
      guard inputNode.setManualRenderingInputPCMFormat(format, inputBlock: { [unowned self] _ in input })
      else { return nil }
      try engine.start()
    } catch {
      return nil
    }
  }

  func configure(_ equalizer: OneAudioTap.Equalizer) {
    effect.globalGain = equalizer.preamp
    for (index, band) in bands.enumerated() { band.gain = equalizer.gains[index] }
  }

  func process(_ buffers: UnsafeMutablePointer<AudioBufferList>, count: AVAudioFrameCount) {
    guard count <= output.frameCapacity else { return }
    output.frameLength = count
    input = UnsafePointer(buffers)
    defer { input = nil }
    var error: OSStatus = noErr
    guard render(count, output.mutableAudioBufferList, &error) == .success else { return }
    let source = UnsafeMutableAudioBufferListPointer(output.mutableAudioBufferList)
    let destination = UnsafeMutableAudioBufferListPointer(buffers)
    for index in source.indices {
      guard let from = source[index].mData, let to = destination[index].mData else { continue }
      memcpy(to, from, Int(source[index].mDataByteSize))
    }
  }
}
