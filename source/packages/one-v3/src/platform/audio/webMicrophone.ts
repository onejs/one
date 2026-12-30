import type { MicrophoneChunk } from './contracts'
import type { MicrophoneSource } from './microphone'

// runs on the browser's audio thread, which keeps going while the page is
// busy: a chunk is sent once the page has taken the one before it.
const processor = `registerProcessor('one-microphone', class extends AudioWorkletProcessor {
  blocks = []
  held = 0
  dropped = 0
  taken = true
  stopped = false
  constructor() {
    super()
    this.port.onmessage = ({ data }) => {
      if (data === 'taken') this.taken = true
      else {
        this.stopped = true
        this.send()
      }
    }
  }
  send() {
    const samples = new Float32Array(this.held)
    let at = 0
    for (const block of this.blocks) {
      samples.set(block, at)
      at += block.length
    }
    this.port.postMessage(
      { chunk: { samples, sampleRate, dropped: this.dropped }, last: this.stopped },
      [samples.buffer],
    )
    this.blocks = []
    this.held = this.dropped = 0
    this.taken = false
  }
  process([channels]) {
    if (this.stopped) return false
    if (!channels.length) return true
    const block = new Float32Array(channels[0].length)
    for (const channel of channels)
      for (let at = 0; at < block.length; at++) block[at] += channel[at] / channels.length
    // resampling can pass full scale
    for (let at = 0; at < block.length; at++) block[at] = Math.max(-1, Math.min(1, block[at]))
    this.blocks.push(block)
    this.held += block.length
    while (this.held > sampleRate * 2) {
      const lost = this.blocks.shift().length
      this.held -= lost
      this.dropped += lost
    }
    if (this.taken && this.held >= sampleRate / 20) this.send()
    return true
  }
})`

export function microphoneSource(open: () => Promise<MediaStream>): MicrophoneSource {
  const nothing = { samples: new Float32Array(0), sampleRate: 0, dropped: 0 }
  let chunk: MicrophoneChunk = nothing
  let stream: MediaStream | undefined
  let context: AudioContext | undefined
  let port: MessagePort | undefined
  let finished = () => {}

  async function close() {
    stream?.getTracks().forEach((track) => track.stop())
    await context?.close()
  }

  return {
    async start(onReady, onEnd) {
      stream = await open()
      const url = URL.createObjectURL(new Blob([processor], { type: 'text/javascript' }))
      try {
        context = new AudioContext()
        await context.audioWorklet.addModule(url)
        const node = new AudioWorkletNode(context, 'one-microphone')
        port = node.port
        port.onmessage = ({
          data,
        }: MessageEvent<{ chunk: MicrophoneChunk; last: boolean }>) => {
          chunk = data.chunk
          if (data.last) return finished()
          port?.postMessage('taken')
          onReady()
        }
        // a node that leads nowhere is not run. this one's output is silent.
        context.createMediaStreamSource(stream).connect(node).connect(context.destination)
        // it can wait for the page's first click
        context.resume().catch(() => {})
      } catch (error) {
        await close()
        throw error
      } finally {
        URL.revokeObjectURL(url)
      }
      const [track] = stream.getAudioTracks()
      track.addEventListener('mute', () => onEnd('interrupted'))
      track.addEventListener('ended', () => onEnd('failed'))
    },
    read() {
      const heard = chunk
      chunk = nothing
      return heard
    },
    async stop() {
      await new Promise<void>((resolve) => {
        finished = resolve
        port?.postMessage('stop')
        // the browser can have paused the audio thread, which then never answers
        setTimeout(resolve, 200)
      })
      await close()
    },
  }
}
