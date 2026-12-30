---
title: Audio
description: Play tracks, record or stream the microphone, and answer lock screen controls
---

`One.Audio` plays local files and remote URLs, records the microphone to
AAC files or hands its sound to your code live, and handles interruptions and lock screen controls. Playback
comes in two forms: a singleton (`play`, `pause`, `resume`, `seek`, `stop`)
that holds one track at a time, and independent `AudioPlayer` instances from
`createPlayer` or `useAudioPlayer`, each with its own position, volume, and
rate.

On iOS playback runs on `AVPlayer` and recording on `AVAudioRecorder`,
with `MPNowPlayingSession` and the remote command center behind lock
screen controls. On Android playback runs on `MediaPlayer` and recording
on `MediaRecorder`, with audio focus driving interruptions and a
`MediaSession` behind the controls. On web an `HTMLAudioElement` plays
and `MediaRecorder` plus `getUserMedia` records.

## Usage

```tsx
import { One } from 'one'

await One.Audio.play('https://example.com/episode.m4a')
const status = await One.Audio.getPlaybackStatus()
if (status.state === 'playing') {
  await One.Audio.pause()
  await One.Audio.seek(30_000)
  await One.Audio.resume()
}
await One.Audio.stop()
```

Every singleton call resolves with the playback status, so a screen can
drive its transport buttons from the returned value.

## Live microphone audio

`startMicrophone` hands your code the microphone's sound while the person is
still speaking, for dictation, voice assistants, and level meters. It runs on
iOS, Android, and web, and rejects on Mac, Linux, and Windows.

```tsx
import { One } from 'one'

async function dictate(socket: WebSocket) {
  if ((await One.Audio.requestRecordingPermission()) !== 'granted') return

  const microphone = await One.Audio.startMicrophone({
    onSamples({ samples, sampleRate }) {
      const pcm = Int16Array.from(samples, (value) => value * 32767)
      socket.send(JSON.stringify({ sampleRate }))
      socket.send(pcm.buffer)
    },
    onEnd(reason) {
      if (reason !== 'stopped') console.warn('The microphone ended:', reason)
    },
  })

  return () => microphone.stop()
}
```

Each chunk is one channel of `Float32Array` samples from -1 to 1, about ten
to twenty chunks a second. The array is yours to keep. `sampleRate` is the
rate the device used, often 48000, and it can change during a stream when
headphones are connected, so read it from each chunk.

One holds at most two seconds of sound while your code is busy. After that it
drops the oldest samples and counts them in `dropped` on the next chunk.

`stop()` turns the microphone off, delivers the samples it still held, and
then calls `onEnd('stopped')`. The stream also ends by itself: with
`'interrupted'` when a phone call, another app, or the background takes the
microphone, and with `'failed'` when the device stops working. Call
`startMicrophone` again to continue.

Set `native.app.audio.microphone` and request the permission first, as for a
recording. Nothing is written to a file. A stream and a recording cannot run
together, but players can play during a stream. One does not remove their
sound from what the microphone hears on iOS and Android.

## How it works

The singleton `play()` builds a player for the URI, replacing any previous
one, and switches the shared audio session to the playback category on
iOS. Every transport call resolves with the playback status: the state
(idle, loading, playing, paused, ended, or failed), the URI, the position,
the duration when finite, and the error when failed. A remote source can
report loading until enough data arrives; `seek` needs a ready item and
rejects while loading or failed. `resume` restarts an ended item from the
beginning.

Pass `{ positionMs, paused }` to `play` to load a track at a position
without hearing its opening. With either option set, `play` prepares the
item, seeks exactly to the position, and resolves only after the seek
lands: paused when `paused` is true, otherwise started from the position.
The status reports loading until then, and on iOS can still read loading
for a moment after a started load resolves. A `pause` or `resume` during the
load changes whether it starts, `seek` rejects with `E_AUDIO_STATE`, and a
new `play` or `stop` rejects the pending load with `E_AUDIO_STATE`. A
position past the end loads at the end, where the status can read ended
and `resume` restarts from the beginning. A load error rejects and leaves
the status failed; on web a source that cannot seek, such as a server
without range requests, fails the same way rather than starting at 0.
Starting playback replaces the previous player; stop a paused player before
recording. Native work runs on the main thread on both platforms, and every
failure rejects with an `Error` whose `code` holds a stable `E_AUDIO_*`
value.

Recording writes AAC in an `.m4a` file under the app cache on native.
Request the recording permission first; playback alone needs none. Set
`native.app.audio.microphone` to the purpose string before prebuild: it
becomes `NSMicrophoneUsageDescription` on iOS and stamps `RECORD_AUDIO`
into the Android manifest. Recording and playback cannot run together.
The recorder pauses on interruption and reports paused, so resume after
the interruption ends. Files in cache can be evicted, so move a keeper to
permanent storage with `One.FileSystem.move`.

`watchInterruptions` reports when another session takes over: the type is
began or ended, and `shouldResume` is the system's recommendation, not an
automatic action. One pauses its own player or recorder on began; resume
only after ended, per your own policy. On iOS the notice comes from
`AVAudioSession` on the main queue; on Android it comes from audio focus
loss. `watchRemoteCommands` reports play, pause, and seek from the system
controls, with the position on seek, after your screen registers metadata
with `setNowPlayingInfo`. Artwork must be an existing local `file://`
image, so download remote art to cache first. `stop` or a new `play`
clears the metadata and handlers; `clearNowPlayingInfo` removes them while
the player keeps playing.

The system controls belong to one owner at a time: the singleton or one
player instance. `player.setNowPlayingInfo(info)` makes that player the
owner with the given metadata, taking over from the singleton or another
player without clearing the controls in between. Remote play, pause, and
seek then drive only the owner, and `watchRemoteCommands` events carry
its `playerId`; events from the singleton have none. Each owner releases
only its own claim: `player.clearNowPlayingInfo()`, `player.remove()`, and
a hook unmount release a player's claim, while `Audio.clearNowPlayingInfo`,
`stop`, and a new `play` release only the singleton's. Once ownership has
moved, the old owner's cleanup leaves the new owner alone, and nothing
falls back to the singleton when a player releases. `player.replace` keeps
the claim and its metadata, so set new metadata when the track changes.
Interruptions pause every player, and the controls show the owner paused.
One fades nothing for you: to crossfade, start the next
player, ramp both volumes, move the controls to the next player, and
remove the old one. On Android the background service follows the owner,
so an owning player keeps playing in the background like the singleton.
On web a newer claim or release wins over a slower one still decoding its
artwork, which then rejects.

For playback with another app in front, set
`native.app.audio.background: true` and rerun prebuild. On iOS this adds
`audio` to the background modes and playback activates the playback
category before the app backgrounds. On Android it stamps a
`mediaPlayback` foreground service that runs while audio plays.

Player instances are independent of each other and of the singleton. The
source is a URI string, `{ uri, headers, name }`, or `null` for a player
with no media yet; numeric asset ids throw, so bundle audio as a file and
pass its URI. Options are `{ updateInterval, crossOrigin }`: the status
poll interval in milliseconds (default 500, driving `addListener` and
`useAudioPlayerStatus`) and the web-only CORS mode. `useAudioPlayer`
creates one player, replaces its source when the source value changes,
and removes it on unmount. `useAudioPlayerStatus` returns the current
status and re-renders on every update. Time reads in seconds.
`setPlaybackRate` changes speed without reloading: 0 to 2 on iOS and web,
0.1 to 2 on Android, else `E_AUDIO_RATE`. Pitch quality is iOS only.
Source headers apply on iOS and Android and are ignored on web.

`pan` places a player from -1 (left) to 1 (right). `setEqualizer` takes
`{ enabled, preamp, gains }`: a preamp and ten band gains, each from -12 to
12 dB, with the bands at the frequencies in `audioEqualizerFrequencies`
(exported from `one/audio`). `useAudioSampleListener(player, listener)`
turns on sampling and calls `listener` with each `{ channels, timestamp }`
sample, for meters and visualizers; it does nothing where
`isAudioSamplingSupported` is false.

On web, URI inputs use browser HTTP, HTTPS, data, or blob URLs, and
autoplay policy can reject playback without a user gesture. A stopped
recording returns its encoded byte length and a blob URL in the browser's
own codec; release it with `URL.revokeObjectURL` when finished. The Media
Session API supplies metadata and remote commands when the browser has it.
Browsers have no OS audio interruptions, so `watchInterruptions` returns a
remover and never fires.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getRecordingPermissionStatus",
      "type": "() => Promise<AudioRecordingPermission>",
      "description": "Undetermined, granted, or denied, without prompting."
    },
    {
      "name": "requestRecordingPermission",
      "type": "() => Promise<AudioRecordingPermission>",
      "description": "Ask for microphone access for recording."
    },
    {
      "name": "play",
      "type": "(uri: string, options?: AudioPlayOptions) => Promise<AudioPlaybackStatus>",
      "description": "Play one URI on the singleton, replacing any current track. Options load at a position, optionally paused."
    },
    {
      "name": "getPlaybackStatus",
      "type": "() => Promise<AudioPlaybackStatus>",
      "description": "The singleton state, URI, position, and duration."
    },
    {
      "name": "pause",
      "type": "() => Promise<AudioPlaybackStatus>",
      "description": "Pause the singleton and report its status."
    },
    {
      "name": "resume",
      "type": "() => Promise<AudioPlaybackStatus>",
      "description": "Resume the singleton, or restart an ended item."
    },
    {
      "name": "seek",
      "type": "(positionMs: number) => Promise<AudioPlaybackStatus>",
      "description": "Move the singleton to a millisecond position."
    },
    {
      "name": "stop",
      "type": "() => Promise<void>",
      "description": "Stop the singleton and clear its metadata."
    },
    {
      "name": "startRecording",
      "type": "() => Promise<AudioRecordingStatus>",
      "description": "Start recording the microphone to a cache file."
    },
    {
      "name": "getRecordingStatus",
      "type": "() => Promise<AudioRecordingStatus>",
      "description": "The recorder state, file URI, and elapsed time."
    },
    {
      "name": "pauseRecording",
      "type": "() => Promise<AudioRecordingStatus>",
      "description": "Pause the recorder without ending the file."
    },
    {
      "name": "resumeRecording",
      "type": "() => Promise<AudioRecordingStatus>",
      "description": "Resume a paused recorder."
    },
    {
      "name": "stopRecording",
      "type": "() => Promise<AudioRecordingResult>",
      "description": "End the recording and report its file."
    },
    {
      "name": "startMicrophone",
      "type": "(options: MicrophoneOptions) => Promise<{ stop(): void }>",
      "description": "Hand live microphone samples to onSamples until stop, an interruption, or a failure."
    },
    {
      "name": "watchInterruptions",
      "type": "(onEvent: (event: AudioInterruptionEvent) => void) => () => void",
      "description": "Hear began and ended. Returns a stop function."
    },
    {
      "name": "setNowPlayingInfo",
      "type": "(info: AudioNowPlayingInfo) => Promise<void>",
      "description": "Make the singleton the owner of the system media controls."
    },
    {
      "name": "clearNowPlayingInfo",
      "type": "() => Promise<void>",
      "description": "Release the controls if the singleton owns them, keep playing."
    },
    {
      "name": "watchRemoteCommands",
      "type": "(onEvent: (event: AudioRemoteCommandEvent) => void) => () => void",
      "description": "Hear play, pause, and seek. Returns a stop function."
    },
    {
      "name": "createPlayer",
      "type": "(source: AudioSource, options: AudioPlayerOptions) => AudioPlayer",
      "description": "An independent player. Both arguments default; remove it by hand."
    }
  ]}
/>

<PropsTable
  title="Microphone options"
  data={[
    {
      "name": "onSamples",
      "type": "(chunk: { samples: Float32Array; sampleRate: number; dropped: number }) => void",
      "description": "Each piece of sound, in order. dropped counts samples lost since the last chunk."
    },
    {
      "name": "onEnd",
      "type": "(reason: 'stopped' | 'interrupted' | 'failed') => void",
      "description": "Called once, after the last chunk."
    }
  ]}
/>

<PropsTable
  title="Player"
  source="audio/types.ts#AudioPlayer"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "The native player id."
    },
    {
      "name": "currentTime",
      "type": "number",
      "description": "Position in seconds."
    },
    {
      "name": "duration",
      "type": "number",
      "description": "Length in seconds, 0 while unknown."
    },
    {
      "name": "playing",
      "type": "boolean",
      "description": "Whether sound is coming out right now."
    },
    {
      "name": "paused",
      "type": "boolean",
      "description": "Whether the player is paused."
    },
    {
      "name": "isLoaded",
      "type": "boolean",
      "description": "Whether media is loaded."
    },
    {
      "name": "isBuffering",
      "type": "boolean",
      "description": "Whether the player is waiting on data."
    },
    {
      "name": "isAudioSamplingSupported",
      "type": "boolean",
      "description": "Whether this player can deliver audio samples: true on iOS and on web with Web Audio, false on Android."
    },
    {
      "name": "loop",
      "type": "boolean",
      "description": "Restart the track at the end."
    },
    {
      "name": "muted",
      "type": "boolean",
      "description": "Silence this player."
    },
    {
      "name": "volume",
      "type": "number",
      "description": "Gain from 0 to 1."
    },
    {
      "name": "pan",
      "type": "number",
      "default": "0",
      "description": "Stereo position from -1 (left) to 1 (right)."
    },
    {
      "name": "playbackRate",
      "type": "number",
      "description": "The current speed."
    },
    {
      "name": "shouldCorrectPitch",
      "type": "boolean",
      "description": "Keep the pitch at changed speeds. Default true."
    },
    {
      "name": "play",
      "type": "() => void",
      "description": "Play, loading first when needed."
    },
    {
      "name": "pause",
      "type": "() => void",
      "description": "Pause this player."
    },
    {
      "name": "seekTo",
      "type": "( seconds: number, toleranceMillisBefore?: number, toleranceMillisAfter?: number ) => Promise<void>",
      "description": "Seek in seconds. Tolerances are iOS only."
    },
    {
      "name": "replace",
      "type": "(source: AudioSource) => void",
      "description": "Swap the media, clearing any error."
    },
    {
      "name": "setNowPlayingInfo",
      "type": "(info: AudioNowPlayingInfo) => Promise<void>",
      "description": "Make this player the owner of the system media controls."
    },
    {
      "name": "clearNowPlayingInfo",
      "type": "() => Promise<void>",
      "description": "Release the controls if this player owns them."
    },
    {
      "name": "remove",
      "type": "() => void",
      "description": "Release the player and its controls claim. Idempotent."
    },
    {
      "name": "getStatus",
      "type": "() => AudioStatus",
      "description": "Read the status synchronously."
    },
    {
      "name": "setPlaybackRate",
      "type": "(rate: number, pitchCorrectionQuality?: PitchCorrectionQuality) => void",
      "description": "Set the speed without reloading."
    },
    {
      "name": "setEqualizer",
      "type": "(settings: AudioEqualizer) => void",
      "description": "A ten-band equalizer: enabled, a preamp, and ten gains from -12 to 12 dB."
    },
    {
      "name": "setAudioSamplingEnabled",
      "type": "(enabled: boolean) => void",
      "description": "Start or stop audioSampleUpdate events. useAudioSampleListener calls it for you."
    },
    {
      "name": "addListener",
      "type": "(event: 'playbackStatusUpdate' | 'audioSampleUpdate', listener) => AudioPlayerSubscription",
      "description": "playbackStatusUpdate: the status on each update interval, plus once on subscribe. audioSampleUpdate: each audio sample while sampling is on."
    },
    {
      "name": "removeAllListeners",
      "type": "() => void",
      "description": "Stop the status polling."
    }
  ]}
/>

<PropsTable
  title="Player status"
  source="audio/types.ts#AudioStatus"
  data={[
    {
      "name": "currentTime",
      "type": "number",
      "description": "Position in seconds."
    },
    {
      "name": "didJustFinish",
      "type": "boolean",
      "description": "Set on a natural end, cleared by play, seek, or replace."
    },
    {
      "name": "duration",
      "type": "number",
      "description": "Length in seconds."
    },
    {
      "name": "error",
      "type": "string | null",
      "description": "A load or playback failure, else null."
    },
    {
      "name": "id",
      "type": "string",
      "description": "The native player id."
    },
    {
      "name": "isBuffering",
      "type": "boolean",
      "description": "Whether the player is waiting on data."
    },
    {
      "name": "isLoaded",
      "type": "boolean",
      "description": "Whether media is loaded."
    },
    {
      "name": "loop",
      "type": "boolean",
      "description": "Whether the track restarts at the end."
    },
    {
      "name": "mute",
      "type": "boolean",
      "description": "Mirrors the muted property."
    },
    {
      "name": "playbackRate",
      "type": "number",
      "description": "The current speed."
    },
    {
      "name": "playing",
      "type": "boolean",
      "description": "Whether sound is coming out right now."
    },
    {
      "name": "shouldCorrectPitch",
      "type": "boolean",
      "description": "Whether pitch is held at changed speeds."
    }
  ]}
/>

<PropsTable
  title="Player source"
  source="audio/types.ts#AudioSourceObject"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The audio file or stream URL."
    },
    {
      "name": "headers",
      "type": "Record<string, string>",
      "description": "Request headers. Native only."
    },
    {
      "name": "name",
      "type": "string",
      "description": "A label for your own bookkeeping."
    }
  ]}
/>

<PropsTable
  title="Player options"
  source="audio/types.ts#AudioPlayerOptions"
  data={[
    {
      "name": "updateInterval",
      "type": "number",
      "description": "Status poll interval in milliseconds. Default 500."
    },
    {
      "name": "crossOrigin",
      "type": "\"anonymous\" | \"use-credentials\"",
      "description": "The CORS mode. Web only."
    }
  ]}
/>

<PropsTable
  title="Play options"
  source="audio/contracts.ts#AudioPlayOptions"
  data={[
    {
      "name": "positionMs",
      "type": "number",
      "description": "Start here, in milliseconds. Default 0."
    },
    {
      "name": "paused",
      "type": "boolean",
      "description": "Stay paused at the position until resume."
    }
  ]}
/>

<PropsTable
  title="Playback status"
  source="audio/contracts.ts#AudioPlaybackStatus"
  data={[
    {
      "name": "state",
      "type": "AudioPlaybackState",
      "description": "Idle, loading, playing, paused, ended, or failed."
    },
    {
      "name": "uri",
      "type": "string",
      "description": "The playing URI."
    },
    {
      "name": "positionMs",
      "type": "number",
      "description": "Position in milliseconds."
    },
    {
      "name": "durationMs",
      "type": "number",
      "description": "Length in milliseconds, when finite."
    },
    {
      "name": "error",
      "type": "string",
      "description": "The failure, when the state is failed."
    }
  ]}
/>

<PropsTable
  title="Recording status"
  source="audio/contracts.ts#AudioRecordingStatus"
  data={[
    {
      "name": "state",
      "type": "AudioRecordingState",
      "description": "Idle, recording, or paused."
    },
    {
      "name": "uri",
      "type": "string",
      "description": "The file being written."
    },
    {
      "name": "durationMs",
      "type": "number",
      "description": "Recorded audio so far, excluding pauses."
    }
  ]}
/>

<PropsTable
  title="Recording result"
  source="audio/contracts.ts#AudioRecordingResult"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The finished file."
    },
    {
      "name": "durationMs",
      "type": "number",
      "description": "Recorded audio, excluding pauses."
    },
    {
      "name": "size",
      "type": "number",
      "description": "The file size in bytes."
    }
  ]}
/>

<PropsTable
  title="Now playing"
  source="audio/contracts.ts#AudioNowPlayingInfo"
  data={[
    {
      "name": "title",
      "type": "string",
      "description": "The track title on the controls."
    },
    {
      "name": "artist",
      "type": "string",
      "description": "The artist line."
    },
    {
      "name": "albumTitle",
      "type": "string",
      "description": "The album line."
    },
    {
      "name": "artworkUri",
      "type": "string",
      "description": "A local file image for the artwork."
    }
  ]}
/>

<PropsTable
  title="Interruption"
  source="audio/contracts.ts#AudioInterruptionEvent"
  data={[
    {
      "name": "type",
      "type": "AudioInterruptionType",
      "description": "Began or ended."
    },
    {
      "name": "shouldResume",
      "type": "boolean",
      "description": "The system recommendation to resume."
    }
  ]}
/>

<PropsTable
  title="Remote command"
  source="audio/contracts.ts#AudioRemoteCommandEvent"
  data={[
    {
      "name": "type",
      "type": "AudioRemoteCommandType",
      "description": "Play, pause, or seek."
    },
    {
      "name": "positionMs",
      "type": "number",
      "description": "The target on seek."
    },
    {
      "name": "playerId",
      "type": "string",
      "description": "The owning player, absent for the singleton."
    }
  ]}
/>

<PropsTable
  title="Subscription"
  source="audio/types.ts#AudioPlayerSubscription"
  data={[
    {
      "name": "remove",
      "type": "() => void",
      "description": "Stop this listener."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Engine | AVPlayer | MediaPlayer | Audio element |
| Recorder | AAC file in cache | AAC file in cache | Blob URL |
| Interrupt | Session notice | Audio focus | Never fires |
| Controls | Lock screen session | Media session | Media Session |
| Background | Audio mode | Foreground service | Tab must stay open |
| Mic setup | Usage text | Runtime permission | Browser prompt |

## Limits and gotchas

- **The singleton plays one thing at a time.** A new `play` replaces the
  current track. Use player instances for overlapping or independent tracks.
- **Playback owns the shared session.** It switches the category, which can
  replace another feature's audio setup. Stop audio before speech
  recognition or another audio feature.
- **Recordings live in cache; move what you keep.** Stop returns a cache
  file the system can evict. Move keepers with `One.FileSystem.move`.
- **A removed player stays removed.** Every method after `remove` throws.
  The hooks remove on unmount; hand-created players need one `remove` call.
- **Web playback needs a gesture.** Autoplay policy can reject `play`
  called outside a user action.
- **One owner holds the controls.** A player's claim replaces the
  singleton's and the other way round. Remote commands reach only the
  owner, so pause the other player of a crossfade yourself.
- **Resume restarts an ended singleton.** There is no stay-at-end state;
  seeking back first gives the same result explicitly.

## Examples

### Play an episode with a speed toggle

```tsx
import { useAudioPlayer, useAudioPlayerStatus } from 'one'

function Episode({ uri }: { uri: string }) {
  const player = useAudioPlayer(uri)
  const status = useAudioPlayerStatus(player)

  function toggleSpeed() {
    player.setPlaybackRate(status.playbackRate === 1 ? 1.5 : 1)
  }

  return (
    <>
      <button type="button" onClick={() => (status.playing ? player.pause() : player.play())}>{status.playing ? 'Pause' : 'Play'}</button>
      <button type="button" onClick={toggleSpeed}>{`${status.playbackRate}x speed`}</button>
      <span>
        {Math.floor(status.currentTime)}s of {Math.floor(status.duration)}s
      </span>
    </>
  )
}
```

The hook owns the player: it creates it, replaces its source when the URI
changes, and removes it on unmount. The status hook re-renders on every
status update.

### Record a memo and keep it

```tsx
import { useState } from 'react'
import { One } from 'one'

function MemoRecorder({ keepDir }: { keepDir: string }) {
  const [kept, setKept] = useState('')

  async function record() {
    const permission = await One.Audio.requestRecordingPermission()
    if (permission !== 'granted') return
    await One.Audio.startRecording()
  }

  async function finish() {
    const recorded = await One.Audio.stopRecording()
    const keptUri = `${keepDir}/memo.m4a`
    await One.FileSystem.move(recorded.uri, keptUri)
    setKept(keptUri)
  }

  return (
    <>
      <button type="button" onClick={record}>Record</button>
      <button type="button" onClick={finish}>Stop and keep</button>
      {kept ? <span>Kept {kept}</span> : null}
    </>
  )
}
```

Recording starts only after the grant. Moving the file out of cache right
away keeps the memo safe from eviction.

### Drive lock screen controls

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useNowPlaying(trackUri: string, title: string, artist: string) {
  useEffect(() => {
    async function setup() {
      await One.Audio.play(trackUri)
      await One.Audio.setNowPlayingInfo({ title, artist })
    }
    setup()
    const stopWatching = One.Audio.watchRemoteCommands((event) => {
      void One.Audio.getPlaybackStatus().then((status) => {
        console.log(event.type, status.state, status.positionMs)
      })
    })
    return () => {
      stopWatching()
      void One.Audio.stop()
    }
  }, [trackUri, title, artist])
}
```

Metadata is set after playback starts, because the controls attach to the
current player. One already applies remote play, pause, and seek to the
player; the listener only keeps the screen in step.

### Swap recordings at the same position

```tsx
import { One } from 'one'

async function switchRecording(uri: string) {
  const { positionMs } = await One.Audio.getPlaybackStatus()
  await One.Audio.play(uri, { positionMs, paused: true })
  await One.Audio.resume()
}
```

The new recording is ready at the old position before it makes a sound, so
its opening never plays. A second switch before the first finishes rejects
the first with `E_AUDIO_STATE`.

### Crossfade with lock screen controls

```tsx
import { One, type AudioPlayer } from 'one'

async function crossfade(from: AudioPlayer, uri: string, title: string) {
  const to = One.Audio.createPlayer(uri)
  to.volume = 0
  await to.seekTo(from.currentTime).catch(() => {})
  to.play()
  await to.setNowPlayingInfo({ title })
  for (let step = 1; step <= 20; step++) {
    await new Promise<void>((resolve) => setTimeout(resolve, 100))
    to.volume = step / 20
    from.volume = 1 - step / 20
  }
  from.remove()
  return to
}
```

Moving the controls before the fade keeps the lock screen card up the
whole time, and removing the old player afterwards leaves the new owner in
place. `seekTo` needs a loaded player, so production code waits for
`isLoaded` before seeking.
