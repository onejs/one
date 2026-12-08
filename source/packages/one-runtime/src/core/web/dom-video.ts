import { ContainerKind, ContainerRecord, sameRecord } from '../../ios/container-record'
import type {
  NativeContainerEvent,
  NativeContainerSpec,
  PeachNode,
  VideoSnapshot,
} from '../../web/coreContract'

type VideoFlags = {
  muted: boolean
  loop: boolean
  playsInline: boolean
}

export type VideoProps = Partial<VideoFlags> & { src?: string; controls?: boolean }

type PlayRequest = { resolve(): void; reject(error: Error): void }

export class DOMVideo {
  private flags: VideoFlags = { muted: false, loop: false, playsInline: false }
  private props: VideoProps = {}
  private pending: PlayRequest[] = []
  private playing = false
  private failed = false
  private paused = true
  private spec: NativeContainerSpec = {
    kind: 'video',
    payload: new Uint8Array(),
    onEvent: this.onEvent.bind(this),
  }

  constructor(
    private readonly node: () => PeachNode,
    private readonly read: (node: PeachNode) => VideoSnapshot | null,
    private readonly command: (
      node: PeachNode,
      name: 'play' | 'pause' | 'seek',
      time?: number,
    ) => void,
    private readonly fire: (event: string) => void,
  ) {}

  configure({ src, muted, loop, playsInline, controls }: VideoProps) {
    if (src !== this.props.src) {
      this.rejectPending('The media source changed.')
      this.playing = this.failed = false
      this.paused = true
    }
    const props = { src, muted, loop, playsInline, controls }
    for (const flag of ['muted', 'loop', 'playsInline'] as const)
      if (this.props[flag] !== props[flag]) this.flags[flag] = !!props[flag]
    this.props = props
    // media_record.h Video
    const record = new ContainerRecord(ContainerKind.video)
      .string(src)
      .flag(this.flags.muted)
      .flag(this.flags.loop)
      .flag(this.flags.playsInline)
      .flag(!!controls)
      .bytes()
    const previous = this.spec.payload
    if (!(previous instanceof Uint8Array && sameRecord(previous, record)))
      this.spec = { ...this.spec, payload: record }
    return this.spec
  }

  get snapshot() {
    return this.read(this.node())
  }

  get isPaused() {
    return this.paused
  }

  flag(name: keyof VideoFlags) {
    return this.flags[name]
  }

  setFlag(name: keyof VideoFlags, value: boolean) {
    if (this.flags[name] === value) return false
    this.flags[name] = value
    return true
  }

  seek(time: number) {
    this.command(this.node(), 'seek', time)
  }

  play() {
    if (this.failed) return Promise.reject(this.unsupported())
    if (this.playing) return Promise.resolve()
    const pending = new Promise<void>((resolve, reject) =>
      this.pending.push({ resolve, reject }),
    )
    if (this.paused) {
      this.paused = false
      this.command(this.node(), 'play')
    }
    return pending
  }

  pause() {
    if (this.paused) return
    this.paused = true
    this.playing = false
    this.rejectPending('Playback was paused.')
    this.command(this.node(), 'pause')
  }

  detach() {
    this.rejectPending('The media element was removed.')
  }

  private unsupported() {
    return new DOMException('No supported source was found.', 'NotSupportedError')
  }

  private rejectPending(message: string) {
    const error = new DOMException(message, 'AbortError')
    for (const request of this.pending.splice(0)) request.reject(error)
  }

  private onEvent({ event }: NativeContainerEvent) {
    let settled: PlayRequest[] = []
    if (event === 'playing') {
      this.playing = !this.paused
      if (this.playing) settled = this.pending.splice(0)
    } else if (event === 'error') {
      this.failed = this.paused = true
      this.playing = false
      settled = this.pending.splice(0)
    } else if (event === 'pause' && this.snapshot?.paused) {
      this.paused = true
      this.playing = false
      this.rejectPending('Playback was paused.')
    }
    this.fire(event)
    for (const request of settled) {
      if (event === 'playing') request.resolve()
      else request.reject(this.unsupported())
    }
  }
}
