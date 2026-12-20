package com.margelo.nitro.one

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.BitmapFactory
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.MediaPlayer
import android.media.MediaRecorder
import android.media.audiofx.AudioEffect
import android.media.audiofx.Equalizer
import android.media.audiofx.LoudnessEnhancer
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import com.facebook.react.bridge.ReactApplicationContext
import com.facebook.react.modules.core.PermissionAwareActivity
import com.facebook.react.modules.core.PermissionListener
import com.margelo.nitro.NitroModules
import com.margelo.nitro.core.Promise
import java.io.File
import java.util.UUID
import java.util.concurrent.CountDownLatch
import kotlin.math.abs
import kotlin.math.ln
import kotlin.math.pow
import kotlin.math.roundToInt

// audio playback and recording over MediaPlayer, MediaRecorder,
// AudioManager and MediaSession. everything runs on the main thread
// like the Swift hybrid; focus loss pauses playback and recording and
// emits began, focus gain emits ended. background playback starts the
// prebuild-stamped foreground service only under
// native.app.audio.background; recording never starts a service.
class HybridOneAudio : HybridOneAudioSpec(), PermissionListener {
    private val lock = Any()
    private val main = Handler(Looper.getMainLooper())
    private var pendingPermission: Promise<AudioRecordingPermission>? = null

    private var player: MediaPlayer? = null
    private var playerUri: String? = null
    private var playerPrepared = false
    private var playbackPaused = false
    private var playbackEnded = false
    private var playbackError: String? = null
    private var seekGeneration = 0

    private var recorder: MediaRecorder? = null
    private var recordFile: File? = null
    private var recordBeginElapsed = 0L
    private var recordPausedTotal = 0L
    private var recordPauseBegin = 0L
    private var recordPaused = false

    private var transientLoss = false
    private var focusRequest: AudioFocusRequest? = null
    private val focusListener = AudioManager.OnAudioFocusChangeListener { change ->
        handleFocusChange(change)
    }

    private var mediaSession: MediaSession? = null
    private var nowPlayingInfo: AudioNowPlayingInfo? = null
    private var nowPlayingArtworkPath: String? = null
    // one media session at a time, owned by the singleton or by one managed
    // player. owners clear only their own claim, so an old owner's cleanup
    // never clears a newer one.
    private var nowPlayingOwner: NowPlayingOwner? = null
    private var pendingLoad: PendingLoad? = null
    private var serviceRunning = false
    private val interruptionListeners = mutableMapOf<String, (AudioInterruptionEvent) -> Unit>()
    private val remoteCommandListeners = mutableMapOf<String, (AudioRemoteCommandEvent) -> Unit>()

    private val context: ReactApplicationContext
        get() = NitroModules.applicationContext
            ?: throw IllegalStateException("Audio: the react context is not ready")

    private fun audioManager(): AudioManager =
        context.getSystemService(Context.AUDIO_SERVICE) as AudioManager

    override fun dispose() {
        val permission: Promise<AudioRecordingPermission>?
        synchronized(lock) {
            permission = pendingPermission
            pendingPermission = null
            interruptionListeners.clear()
            remoteCommandListeners.clear()
        }
        permission?.reject(OneNativeError(E_PERMISSION, "Audio.requestRecordingPermission: torn down mid-request"))
        main.post {
            clearPlayer()
            clearNowPlaying()
            val managed = managedPlayers.values.toList()
            managedPlayers.clear()
            managed.forEach { releaseManagedPlayer(it) }
            teardownRecorder(deleteFile = true)
            abandonFocus()
        }
        super.dispose()
    }

    override fun getRecordingPermissionStatus(): Promise<AudioRecordingPermission> {
        val promise = Promise<AudioRecordingPermission>()
        main.post { promise.resolve(permissionStatus()) }
        return promise
    }

    override fun requestRecordingPermission(): Promise<AudioRecordingPermission> {
        val promise = Promise<AudioRecordingPermission>()
        main.post {
            if (!isMicrophoneDeclared()) {
                promise.reject(
                    OneNativeError(E_MANIFEST, "Audio.requestRecordingPermission: set native.app.audio.microphone")
                )
                return@post
            }
            if (permissionStatus() == AudioRecordingPermission.GRANTED) {
                promise.resolve(AudioRecordingPermission.GRANTED)
                return@post
            }
            val activity = context.currentActivity
            val aware = activity as? PermissionAwareActivity
            if (activity == null || aware == null) {
                promise.reject(
                    OneNativeError(E_PERMISSION, "Audio.requestRecordingPermission: found no activity to prompt from")
                )
                return@post
            }
            synchronized(lock) {
                if (pendingPermission != null) {
                    promise.reject(
                        OneNativeError(E_PERMISSION, "Audio.requestRecordingPermission: another request is already in flight")
                    )
                    return@post
                }
                pendingPermission = promise
            }
            markAsked()
            aware.requestPermissions(
                arrayOf(Manifest.permission.RECORD_AUDIO),
                REQUEST_PERMISSION,
                this
            )
        }
        return promise
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<String>,
        grantResults: IntArray
    ): Boolean {
        if (requestCode != REQUEST_PERMISSION) return false
        val pending = synchronized(lock) {
            val pending = pendingPermission
            pendingPermission = null
            pending
        }
        main.post { pending?.resolve(permissionStatus()) }
        return true
    }

    override fun play(uri: String, options: AudioPlayOptions): Promise<AudioPlaybackStatus> {
        val promise = Promise<AudioPlaybackStatus>()
        main.post {
            val prepare = options.positionMs != null || options.paused != null
            val positionMs = options.positionMs ?: 0.0
            if (recorder != null) {
                promise.reject(OneNativeError(E_BUSY, "Audio.play: stop the current audio operation first"))
                return@post
            }
            val parsed = try {
                Uri.parse(uri)
            } catch (e: Exception) {
                null
            }
            if (parsed == null || (parsed.scheme != "file" && parsed.scheme != "https") ||
                parsed.path.isNullOrEmpty() ||
                (parsed.scheme == "file" && (!parsed.query.isNullOrEmpty() || !parsed.fragment.isNullOrEmpty()))
            ) {
                promise.reject(OneNativeError(E_URI, "Audio.play: the audio URI must use file:// or https://"))
                return@post
            }
            if (parsed.scheme == "file" && !File(parsed.path!!).exists()) {
                promise.reject(OneNativeError(E_FILE, "Audio.play: the audio file does not exist"))
                return@post
            }
            if (!positionMs.isFinite() || positionMs < 0) {
                promise.reject(OneNativeError(E_POSITION, "Audio.play: the seek position must be finite and nonnegative"))
                return@post
            }
            try {
                requestFocus()
                clearPlayer()
                val fresh = MediaPlayer()
                fresh.setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                if (parsed.scheme == "file") {
                    fresh.setDataSource(parsed.path!!)
                } else {
                    fresh.setDataSource(context, parsed)
                }
                player = fresh
                playerUri = parsed.toString()
                playerPrepared = false
                playbackPaused = options.paused ?: false
                playbackEnded = false
                playbackError = null
                fresh.setOnPreparedListener { mp ->
                    if (player !== mp) return@setOnPreparedListener
                    playerPrepared = true
                    val load = pendingLoad
                    if (load != null) {
                        seekLoad(mp, load)
                        return@setOnPreparedListener
                    }
                    // a pause while loading holds; resume starts it later.
                    if (!playbackPaused) mp.start()
                    syncService()
                    syncNowPlaying()
                }
                fresh.setOnCompletionListener {
                    playbackEnded = true
                    syncService()
                    syncNowPlaying()
                }
                fresh.setOnErrorListener { _, what, extra ->
                    playbackError = "playback failed ($what/$extra)"
                    pendingLoad?.let { load ->
                        pendingLoad = null
                        load.promise.reject(OneNativeError(E_FAILED, "Audio.play: $playbackError"))
                    }
                    syncService()
                    syncNowPlaying()
                    true
                }
                fresh.prepareAsync()
                if (prepare) {
                    pendingLoad = PendingLoad(promise, positionMs)
                } else {
                    promise.resolve(playbackStatus())
                }
            } catch (e: Exception) {
                clearPlayer()
                abandonFocus()
                promise.reject(OneNativeError(E_FAILED, "Audio.play: ${e.message ?: "playback could not start"}"))
            }
        }
        return promise
    }

    override fun getPlaybackStatus(): Promise<AudioPlaybackStatus> {
        val promise = Promise<AudioPlaybackStatus>()
        main.post { promise.resolve(playbackStatus()) }
        return promise
    }

    override fun pause(): Promise<AudioPlaybackStatus> {
        val promise = Promise<AudioPlaybackStatus>()
        main.post {
            val current = player
            if (current == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.pause: the audio operation is not ready"))
                return@post
            }
            try {
                if (current.isPlaying) current.pause()
            } catch (e: Exception) {
            }
            playbackPaused = true
            syncService()
            syncNowPlaying()
            promise.resolve(playbackStatus())
        }
        return promise
    }

    override fun resume(): Promise<AudioPlaybackStatus> {
        val promise = Promise<AudioPlaybackStatus>()
        main.post {
            val current = player
            if (current == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.resume: the audio operation is not ready"))
                return@post
            }
            try {
                if (playbackEnded) {
                    current.seekTo(0)
                    playbackEnded = false
                }
                playbackPaused = false
                // a prepared load starts itself once its seek lands.
                if (playerPrepared && pendingLoad == null) current.start()
                syncService()
                syncNowPlaying()
                promise.resolve(playbackStatus())
            } catch (e: Exception) {
                promise.reject(OneNativeError(E_STATE, "Audio.resume: the audio operation is not ready"))
            }
        }
        return promise
    }

    override fun seek(positionMs: Double): Promise<AudioPlaybackStatus> {
        val promise = Promise<AudioPlaybackStatus>()
        main.post {
            if (!positionMs.isFinite() || positionMs < 0) {
                promise.reject(OneNativeError(E_POSITION, "Audio.seek: the seek position must be finite and nonnegative"))
                return@post
            }
            val current = player
            if (current == null || !playerPrepared || pendingLoad != null) {
                promise.reject(OneNativeError(E_STATE, "Audio.seek: the audio operation is not ready"))
                return@post
            }
            val generation = ++seekGeneration
            try {
                current.setOnSeekCompleteListener { mp ->
                    if (generation != seekGeneration || player !== mp) {
                        if (generation == seekGeneration) {
                            promise.reject(OneNativeError(E_STATE, "Audio.seek: the audio operation is not ready"))
                        }
                        return@setOnSeekCompleteListener
                    }
                    playbackEnded = false
                    syncNowPlaying()
                    promise.resolve(playbackStatus())
                }
                current.seekTo(positionMs.toLong().coerceAtMost(Int.MAX_VALUE.toLong()).toInt())
            } catch (e: Exception) {
                promise.reject(OneNativeError(E_STATE, "Audio.seek: the audio operation is not ready"))
            }
        }
        return promise
    }

    override fun stop(): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            clearPlayer()
            abandonFocus()
            promise.resolve(Unit)
        }
        return promise
    }

    override fun startRecording(): Promise<AudioRecordingStatus> {
        val promise = Promise<AudioRecordingStatus>()
        main.post {
            if (!isMicrophoneDeclared()) {
                promise.reject(OneNativeError(E_MANIFEST, "Audio.startRecording: set native.app.audio.microphone"))
                return@post
            }
            if (permissionStatus() != AudioRecordingPermission.GRANTED) {
                promise.reject(OneNativeError(E_PERMISSION, "Audio.startRecording: microphone permission is required"))
                return@post
            }
            if (playbackEnded || playbackError != null) {
                clearPlayer()
                abandonFocus()
            }
            if (player != null || recorder != null) {
                promise.reject(OneNativeError(E_BUSY, "Audio.startRecording: stop the current audio operation first"))
                return@post
            }
            try {
                val directory = File(context.cacheDir, "one-native-audio").apply { mkdirs() }
                val file = File(directory, "${UUID.randomUUID()}.m4a")
                requestTransientFocus()
                val fresh = if (Build.VERSION.SDK_INT >= 31) {
                    MediaRecorder(context)
                } else {
                    @Suppress("DEPRECATION")
                    MediaRecorder()
                }
                fresh.setAudioSource(MediaRecorder.AudioSource.MIC)
                fresh.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4)
                fresh.setAudioEncoder(MediaRecorder.AudioEncoder.AAC)
                fresh.setAudioSamplingRate(44_100)
                fresh.setAudioChannels(1)
                fresh.setOutputFile(file.absolutePath)
                try {
                    fresh.prepare()
                    fresh.start()
                } catch (e: Exception) {
                    try {
                        fresh.release()
                    } catch (ignored: Exception) {
                    }
                    abandonFocus()
                    file.delete()
                    throw e
                }
                recorder = fresh
                recordFile = file
                recordBeginElapsed = SystemClock.elapsedRealtime()
                recordPausedTotal = 0
                recordPauseBegin = 0
                recordPaused = false
                promise.resolve(recordingStatus())
            } catch (e: Exception) {
                abandonFocus()
                promise.reject(
                    OneNativeError(E_FAILED, "Audio.startRecording: recording could not start or produced an empty file")
                )
            }
        }
        return promise
    }

    override fun getRecordingStatus(): Promise<AudioRecordingStatus> {
        val promise = Promise<AudioRecordingStatus>()
        main.post { promise.resolve(recordingStatus()) }
        return promise
    }

    override fun pauseRecording(): Promise<AudioRecordingStatus> {
        val promise = Promise<AudioRecordingStatus>()
        main.post {
            val current = recorder
            if (current == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.pauseRecording: the audio operation is not ready"))
                return@post
            }
            try {
                if (Build.VERSION.SDK_INT >= 24 && !recordPaused) {
                    current.pause()
                    recordPauseBegin = SystemClock.elapsedRealtime()
                    recordPaused = true
                }
                promise.resolve(recordingStatus())
            } catch (e: Exception) {
                promise.reject(OneNativeError(E_STATE, "Audio.pauseRecording: the audio operation is not ready"))
            }
        }
        return promise
    }

    override fun resumeRecording(): Promise<AudioRecordingStatus> {
        val promise = Promise<AudioRecordingStatus>()
        main.post {
            val current = recorder
            if (current == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.resumeRecording: the audio operation is not ready"))
                return@post
            }
            try {
                if (Build.VERSION.SDK_INT >= 24 && recordPaused) {
                    current.resume()
                    recordPausedTotal += SystemClock.elapsedRealtime() - recordPauseBegin
                    recordPauseBegin = 0
                    recordPaused = false
                    promise.resolve(recordingStatus())
                } else if (Build.VERSION.SDK_INT < 24) {
                    promise.resolve(recordingStatus())
                } else {
                    promise.reject(
                        OneNativeError(E_FAILED, "Audio.resumeRecording: recording could not start or produced an empty file")
                    )
                }
            } catch (e: OneNativeError) {
                promise.reject(e)
            } catch (e: Exception) {
                promise.reject(
                    OneNativeError(E_FAILED, "Audio.resumeRecording: recording could not start or produced an empty file")
                )
            }
        }
        return promise
    }

    override fun stopRecording(): Promise<AudioRecordingResult> {
        val promise = Promise<AudioRecordingResult>()
        main.post {
            val current = recorder
            val file = recordFile
            if (current == null || file == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.stopRecording: the audio operation is not ready"))
                return@post
            }
            val durationMs = recordingDurationMs()
            val uri = Uri.fromFile(file).toString()
            try {
                current.stop()
            } catch (e: Exception) {
            }
            try {
                current.release()
            } catch (e: Exception) {
            }
            recorder = null
            recordFile = null
            abandonFocus()
            val size = if (file.exists()) file.length().toDouble() else 0.0
            if (size <= 0) {
                file.delete()
                promise.reject(
                    OneNativeError(E_FAILED, "Audio.stopRecording: recording could not start or produced an empty file")
                )
                return@post
            }
            promise.resolve(AudioRecordingResult(uri, durationMs, size))
        }
        return promise
    }

    override fun addInterruptionListener(onEvent: (event: AudioInterruptionEvent) -> Unit): () -> Unit {
        val id = UUID.randomUUID().toString()
        main.post {
            synchronized(lock) { interruptionListeners[id] = onEvent }
        }
        return {
            main.post {
                synchronized(lock) { interruptionListeners.remove(id) }
            }
        }
    }

    override fun setNowPlayingInfo(info: AudioNowPlayingInfo): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            if (player == null) {
                promise.reject(OneNativeError(E_STATE, "Audio.setNowPlayingInfo: the audio operation is not ready"))
                return@post
            }
            try {
                val artworkPath = nowPlayingArtwork("setNowPlayingInfo", info)
                claimNowPlaying(NowPlayingOwner.Global, info, artworkPath)
                promise.resolve(Unit)
            } catch (e: OneNativeError) {
                promise.reject(e)
            }
        }
        return promise
    }

    override fun clearNowPlayingInfo(): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            if (nowPlayingOwner == NowPlayingOwner.Global) clearNowPlaying()
            promise.resolve(Unit)
        }
        return promise
    }

    override fun setPlayerNowPlayingInfo(playerId: String, info: AudioNowPlayingInfo): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            try {
                managedPlayer(playerId)
                val artworkPath = nowPlayingArtwork("setPlayerNowPlayingInfo", info)
                claimNowPlaying(NowPlayingOwner.Managed(playerId), info, artworkPath)
                promise.resolve(Unit)
            } catch (e: OneNativeError) {
                promise.reject(e)
            }
        }
        return promise
    }

    override fun clearPlayerNowPlayingInfo(playerId: String): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            if (nowPlayingOwner == NowPlayingOwner.Managed(playerId)) clearNowPlaying()
            promise.resolve(Unit)
        }
        return promise
    }

    override fun addRemoteCommandListener(onEvent: (event: AudioRemoteCommandEvent) -> Unit): () -> Unit {
        val id = UUID.randomUUID().toString()
        main.post {
            synchronized(lock) { remoteCommandListeners[id] = onEvent }
        }
        return {
            main.post {
                synchronized(lock) { remoteCommandListeners.remove(id) }
            }
        }
    }

    override fun createPlayer(sourceUri: String?, headers: Map<String, String>?): String =
        mainSync("createPlayer") {
            val managed = ManagedAudioPlayer()
            if (sourceUri != null) attachPlayerSource(managed, sourceUri, headers)
            val id = UUID.randomUUID().toString()
            managedPlayers[id] = managed
            id
        }

    override fun playerPlay(playerId: String) {
        mainSync("playerPlay") { startManaged(managedPlayer(playerId)) }
    }

    override fun playerPause(playerId: String) {
        mainSync("playerPause") {
            pauseManaged(managedPlayer(playerId))
        }
    }

    override fun playerSeek(
        playerId: String,
        seconds: Double,
        toleranceBeforeMs: Double?,
        toleranceAfterMs: Double?
    ): Promise<Unit> {
        val promise = Promise<Unit>()
        main.post {
            val managed = try {
                managedPlayer(playerId)
            } catch (e: OneNativeError) {
                promise.reject(e)
                return@post
            }
            if (!seconds.isFinite() || seconds < 0) {
                promise.reject(OneNativeError(E_POSITION, "Audio.playerSeek: the seek position must be finite and nonnegative"))
                return@post
            }
            val current = managed.player
            if (current == null || !managed.prepared) {
                promise.reject(OneNativeError(E_STATE, "Audio.playerSeek: the audio operation is not ready"))
                return@post
            }
            val generation = ++managed.seekGeneration
            try {
                current.setOnSeekCompleteListener { mp ->
                    if (generation != managed.seekGeneration || managed.player !== mp) return@setOnSeekCompleteListener
                    managed.ended = false
                    syncManaged(managed)
                    promise.resolve(Unit)
                }
                val ms = (seconds * 1000).toLong().coerceAtLeast(0L)
                if (Build.VERSION.SDK_INT >= 26) {
                    current.seekTo(ms, MediaPlayer.SEEK_CLOSEST_SYNC)
                } else {
                    current.seekTo(ms.coerceAtMost(Int.MAX_VALUE.toLong()).toInt())
                }
            } catch (e: Exception) {
                promise.reject(OneNativeError(E_STATE, "Audio.playerSeek: the audio operation is not ready"))
            }
        }
        return promise
    }

    override fun playerReplace(playerId: String, sourceUri: String?, headers: Map<String, String>?) {
        mainSync("playerReplace") {
            val managed = managedPlayer(playerId)
            releaseManagedPlayer(managed)
            if (sourceUri != null) attachPlayerSource(managed, sourceUri, headers)
            managed.paused = true
            managed.ended = false
            syncManaged(managed)
        }
    }

    override fun removePlayer(playerId: String) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            discardPlayer(playerId)
            return
        }
        val latch = CountDownLatch(1)
        main.post {
            discardPlayer(playerId)
            latch.countDown()
        }
        latch.await()
    }

    private fun discardPlayer(playerId: String) {
        val managed = managedPlayers.remove(playerId) ?: return
        if (nowPlayingOwner == NowPlayingOwner.Managed(playerId)) clearNowPlaying()
        releaseManagedPlayer(managed)
        syncService()
    }

    override fun getPlayerStatus(playerId: String): AudioPlayerStatus =
        mainSync("getPlayerStatus") { playerStatus(managedPlayer(playerId)) }

    override fun setPlayerRate(playerId: String, rate: Double, pitchQuality: PitchCorrectionQuality?) {
        mainSync("setPlayerRate") {
            val managed = managedPlayer(playerId)
            if (!rate.isFinite() || rate < 0.1 || rate > 2) {
                throw OneNativeError(E_RATE, "Audio.setPlayerRate: the playback rate must be within 0.1 to 2")
            }
            managed.rate = rate
            if (pitchQuality != null) managed.pitchQuality = pitchQuality
            val current = managed.player
            if (current != null && managed.prepared && !managed.paused) applyPlayerRate(managed, current)
        }
    }

    override fun setPlayerVolume(playerId: String, volume: Double) {
        mainSync("setPlayerVolume") {
            val managed = managedPlayer(playerId)
            managed.volume = volume.coerceIn(0.0, 1.0)
            applyPlayerVolume(managed)
        }
    }

    override fun setPlayerPan(playerId: String, pan: Double) {
        mainSync("setPlayerPan") {
            val managed = managedPlayer(playerId)
            managed.pan = pan.coerceIn(-1.0, 1.0)
            applyPlayerVolume(managed)
        }
    }

    override fun setPlayerEqualizer(playerId: String, enabled: Boolean, preamp: Double, gains: DoubleArray) {
        mainSync("setPlayerEqualizer") {
            require(gains.size == PlaybackEqualizer.frequencies.size)
            val managed = managedPlayer(playerId)
            val settings = EqualizerSettings(enabled, preamp, gains)
            val current = managed.player
            if (current != null) applyPlayerEqualizer(managed, current, settings)
            managed.equalizerSettings = settings
            applyPlayerVolume(managed)
        }
    }

    override fun supportsPlayerSampling(playerId: String): Boolean = false

    override fun setPlayerSamplingEnabled(playerId: String, enabled: Boolean) {}

    override fun readPlayerAudioSample(playerId: String): AudioSample? = null

    override fun setPlayerMuted(playerId: String, muted: Boolean) {
        mainSync("setPlayerMuted") {
            val managed = managedPlayer(playerId)
            managed.muted = muted
            applyPlayerVolume(managed)
        }
    }

    override fun setPlayerLoop(playerId: String, loop: Boolean) {
        mainSync("setPlayerLoop") {
            val managed = managedPlayer(playerId)
            managed.loop = loop
            try { managed.player?.isLooping = loop } catch (e: Exception) { }
        }
    }

    override fun setPlayerPitchCorrection(playerId: String, enabled: Boolean) {
        mainSync("setPlayerPitchCorrection") {
            val managed = managedPlayer(playerId)
            managed.pitchCorrection = enabled
            val current = managed.player
            if (current != null && managed.prepared) applyPlayerRate(managed, current)
        }
    }

    private class ManagedAudioPlayer {
        var player: MediaPlayer? = null
        var prepared = false
        var paused = true
        var ended = false
        var loop = false
        var muted = false
        var volume = 1.0
        var pan = 0.0
        var equalizerSettings: EqualizerSettings? = null
        var equalizer: PlaybackEqualizer? = null
        var rate = 1.0
        var pitchCorrection = true
        var pitchQuality: PitchCorrectionQuality = PitchCorrectionQuality.MEDIUM
        var error: String? = null
        var seekGeneration = 0
    }

    private class EqualizerSettings(val enabled: Boolean, val preamp: Double, val gains: DoubleArray)

    private class PlaybackEqualizer(private val session: Int) {
        companion object {
            val frequencies = doubleArrayOf(60.0, 170.0, 310.0, 600.0, 1000.0, 3000.0, 6000.0, 12000.0, 14000.0, 16000.0)
        }

        private val effect = Equalizer(0, session)
        private val range = effect.bandLevelRange
        private val centers = List(effect.numberOfBands.toInt()) { ln(effect.getCenterFreq(it.toShort()) / 1000.0) }
        private val bandForGain = frequencies.map { hz ->
            val center = ln(hz)
            centers.indices.minBy { abs(centers[it] - center) }
        }
        private val counts = IntArray(centers.size).apply { bandForGain.forEach { this[it]++ } }
        private val levels = DoubleArray(centers.size)
        private var booster: LoudnessEnhancer? = null

        fun apply(settings: EqualizerSettings) {
            levels.fill(0.0)
            bandForGain.forEachIndexed { index, band -> levels[band] += settings.gains[index] }
            for (band in levels.indices) {
                val gain = levels[band] * 100 / counts[band].coerceAtLeast(1)
                val level = gain.roundToInt().coerceIn(range[0].toInt(), range[1].toInt())
                effect.setBandLevel(band.toShort(), level.toShort())
            }
            check(effect.setEnabled(true) == AudioEffect.SUCCESS)
            if (settings.preamp > 0) {
                val loudness = booster ?: LoudnessEnhancer(session).also { booster = it }
                loudness.setTargetGain((settings.preamp * 100).roundToInt())
                check(loudness.setEnabled(true) == AudioEffect.SUCCESS)
            } else {
                booster?.setEnabled(false)
            }
        }

        fun release() {
            booster?.release()
            effect.release()
        }
    }

    private val managedPlayers = mutableMapOf<String, ManagedAudioPlayer>()

    private sealed class NowPlayingOwner {
        object Global : NowPlayingOwner()
        data class Managed(val id: String) : NowPlayingOwner()
    }

    // a singleton play with a position or paused flag: it resolves after the
    // player is prepared and the seek lands, before any sound.
    private class PendingLoad(val promise: Promise<AudioPlaybackStatus>, val positionMs: Double)

    private class OwnerState(val playing: Boolean, val positionMs: Double, val durationMs: Double?)

    private fun seekLoad(current: MediaPlayer, load: PendingLoad) {
        val duration = try { current.duration } catch (e: Exception) { -1 }
        val target = if (duration >= 0) minOf(load.positionMs.toLong(), duration.toLong()) else load.positionMs.toLong()
        val generation = ++seekGeneration
        try {
            current.setOnSeekCompleteListener { mp ->
                // replacement or stop rejects the load in clearPlayer, so a
                // late completion finds a different load and does nothing.
                if (generation != seekGeneration || player !== mp || pendingLoad !== load) {
                    return@setOnSeekCompleteListener
                }
                pendingLoad = null
                playbackEnded = false
                if (!playbackPaused) {
                    try { mp.start() } catch (e: Exception) { }
                }
                syncService()
                syncNowPlaying()
                load.promise.resolve(playbackStatus())
            }
            if (Build.VERSION.SDK_INT >= 26) {
                current.seekTo(target, MediaPlayer.SEEK_CLOSEST)
            } else {
                current.seekTo(target.coerceAtMost(Int.MAX_VALUE.toLong()).toInt())
            }
        } catch (e: Exception) {
            pendingLoad = null
            load.promise.reject(OneNativeError(E_FAILED, "Audio.play: ${e.message ?: "the seek failed"}"))
        }
    }

    private fun startManaged(managed: ManagedAudioPlayer) {
        requestFocus()
        val current = managed.player
        if (managed.ended && current != null && managed.prepared) {
            try { current.seekTo(0) } catch (e: Exception) { }
            managed.ended = false
        }
        managed.paused = false
        if (current != null && managed.prepared) {
            applyPlayerRate(managed, current)
            try {
                current.start()
                managed.error = null
            } catch (e: Exception) {
                throw OneNativeError(E_STATE, "Audio.playerPlay: the audio operation is not ready")
            }
        }
        syncManaged(managed)
    }

    private fun pauseManaged(managed: ManagedAudioPlayer) {
        try {
            if (managed.player?.isPlaying == true) managed.player?.pause()
        } catch (e: Exception) {
        }
        managed.paused = true
        syncManaged(managed)
    }

    private fun ownerManaged(): ManagedAudioPlayer? =
        (nowPlayingOwner as? NowPlayingOwner.Managed)?.let { managedPlayers[it.id] }

    private fun syncManaged(managed: ManagedAudioPlayer) {
        if (ownerManaged() !== managed) return
        syncService()
        syncNowPlaying()
    }

    private fun nowPlayingArtwork(verb: String, info: AudioNowPlayingInfo): String? {
        if (info.title.trim().isEmpty()) {
            throw OneNativeError(E_METADATA, "Audio.$verb: now playing title must not be empty")
        }
        val artworkUri = info.artworkUri ?: return null
        val parsed = try {
            Uri.parse(artworkUri)
        } catch (e: Exception) {
            null
        }
        val file = if (parsed?.scheme == "file") parsed.path?.let { File(it) } else null
        if (file == null || !file.exists() || file.isDirectory ||
            BitmapFactory.decodeFile(file.absolutePath) == null
        ) {
            throw OneNativeError(E_ARTWORK, "Audio.$verb: now playing artwork must be an existing image file")
        }
        return file.absolutePath
    }

    // a transfer keeps the media session and swaps the owner, so the system
    // controls stay up while ownership moves.
    private fun claimNowPlaying(owner: NowPlayingOwner, info: AudioNowPlayingInfo, artworkPath: String?) {
        if (mediaSession == null) {
            val session = MediaSession(context, "OneAudio")
            session.setCallback(
                object : MediaSession.Callback() {
                    override fun onPlay() {
                        handleRemoteCommand(AudioRemoteCommandType.PLAY, null)
                    }

                    override fun onPause() {
                        handleRemoteCommand(AudioRemoteCommandType.PAUSE, null)
                    }

                    override fun onSeekTo(pos: Long) {
                        handleRemoteCommand(AudioRemoteCommandType.SEEK, pos.toDouble())
                    }
                }
            )
            mediaSession = session
        }
        nowPlayingOwner = owner
        nowPlayingInfo = info
        nowPlayingArtworkPath = artworkPath
        mediaSession?.isActive = true
        syncService()
        syncNowPlaying()
    }

    private fun ownerState(): OwnerState? = when (val owner = nowPlayingOwner) {
        is NowPlayingOwner.Global -> if (player == null) null else playbackStatus().let {
            OwnerState(it.state == AudioPlaybackState.PLAYING, it.positionMs, it.durationMs)
        }
        is NowPlayingOwner.Managed -> managedPlayers[owner.id]?.let { playerStatus(it) }?.let {
            OwnerState(it.playing, it.currentTime * 1000, if (it.duration > 0) it.duration * 1000 else null)
        }
        null -> null
    }

    private fun <T> mainSync(verb: String, work: () -> T): T {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            try {
                return work()
            } catch (error: OneNativeError) {
                throw error
            } catch (error: Exception) {
                throw OneNativeError(E_FAILED, "Audio.$verb: ${error.message ?: "the audio operation failed"}")
            }
        }
        var result: Any? = null
        var failure: Exception? = null
        val latch = CountDownLatch(1)
        main.post {
            try {
                result = work()
            } catch (error: OneNativeError) {
                failure = error
            } catch (error: Exception) {
                failure = OneNativeError(E_FAILED, "Audio.$verb: ${error.message ?: "the audio operation failed"}")
            } finally {
                latch.countDown()
            }
        }
        latch.await()
        failure?.let { throw it }
        @Suppress("UNCHECKED_CAST")
        return result as T
    }

    private fun managedPlayer(playerId: String): ManagedAudioPlayer =
        managedPlayers[playerId]
            ?: throw OneNativeError(E_STATE, "Audio: the audio player id is not active")

    private fun attachPlayerSource(
        managed: ManagedAudioPlayer,
        sourceUri: String,
        headers: Map<String, String>?
    ) {
        val parsed = try {
            Uri.parse(sourceUri)
        } catch (e: Exception) {
            null
        }
        if (parsed == null || (parsed.scheme != "file" && parsed.scheme != "https") ||
            parsed.path.isNullOrEmpty() ||
            (parsed.scheme == "file" && (!parsed.query.isNullOrEmpty() || !parsed.fragment.isNullOrEmpty()))
        ) {
            throw OneNativeError(E_URI, "Audio.createPlayer: the audio URI must use file:// or https://")
        }
        if (parsed.scheme == "file" && !File(parsed.path!!).exists()) {
            throw OneNativeError(E_FILE, "Audio.createPlayer: the audio file does not exist")
        }
        try {
            val fresh = MediaPlayer()
            managed.player = fresh
            fresh.setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build()
            )
            if (parsed.scheme == "file") {
                fresh.setDataSource(parsed.path!!)
            } else if (headers.isNullOrEmpty()) {
                fresh.setDataSource(context, parsed)
            } else {
                fresh.setDataSource(context, parsed, headers)
            }
            fresh.isLooping = managed.loop
            managed.equalizerSettings?.let { applyPlayerEqualizer(managed, fresh, it) }
            applyPlayerVolume(managed, fresh)
            fresh.setOnPreparedListener { mp ->
                if (managed.player !== mp) return@setOnPreparedListener
                managed.prepared = true
                managed.error = null
                applyPlayerRate(managed, mp)
                if (!managed.paused && !managed.ended) {
                    try { mp.start() } catch (e: Exception) {
                        managed.error = e.message ?: "Audio playback could not start"
                        managed.paused = true
                    }
                    syncManaged(managed)
                } else {
                    // a freshly prepared MediaPlayer can report isPlaying on
                    // some emulators without ever being started; stop any
                    // phantom playback immediately while the position is ~0.
                    // healthy devices report false here and skip the pause.
                    try {
                        if (mp.isPlaying) mp.pause()
                    } catch (e: Exception) {
                    }
                }
            }
            fresh.setOnCompletionListener { mp ->
                if (managed.player !== mp) return@setOnCompletionListener
                managed.ended = true
                syncManaged(managed)
            }
            fresh.setOnErrorListener { mp, what, extra ->
                if (managed.player !== mp) return@setOnErrorListener true
                managed.error = "playback failed ($what/$extra)"
                syncManaged(managed)
                true
            }
            managed.prepared = false
            managed.error = null
            fresh.prepareAsync()
        } catch (e: OneNativeError) {
            throw e
        } catch (e: Exception) {
            releaseManagedPlayer(managed)
            throw OneNativeError(E_FAILED, "Audio.createPlayer: ${e.message ?: "playback could not start"}")
        }
    }

    private fun releaseManagedPlayer(managed: ManagedAudioPlayer) {
        managed.seekGeneration += 1
        val current = managed.player
        managed.player = null
        managed.prepared = false
        managed.equalizer?.release()
        managed.equalizer = null
        try {
            current?.reset()
            current?.release()
        } catch (e: Exception) {
        }
    }

    private fun playerStatus(managed: ManagedAudioPlayer): AudioPlayerStatus {
        val current = managed.player
        // paused is set only by explicit pause calls, so a paused player is
        // never reported playing even when the MediaPlayer self-reports
        // isPlaying without ever being started (emulator quirk, see
        // attachPlayerSource).
        val playing = try {
            current?.isPlaying == true && !managed.paused
        } catch (e: Exception) {
            false
        }
        val position = if (managed.prepared && current != null) {
            try { current.currentPosition / 1000.0 } catch (e: Exception) { 0.0 }
        } else 0.0
        val duration = if (managed.prepared && current != null) {
            try {
                val ms = current.duration
                if (ms > 0) ms / 1000.0 else 0.0
            } catch (e: Exception) { 0.0 }
        } else 0.0
        return AudioPlayerStatus(
            currentTime = position.coerceAtLeast(0.0),
            duration = duration,
            playing = playing,
            paused = managed.paused,
            isLoaded = managed.prepared && current != null,
            isBuffering = current != null && !managed.prepared,
            loop = managed.loop,
            muted = managed.muted,
            volume = managed.volume,
            playbackRate = managed.rate,
            shouldCorrectPitch = managed.pitchCorrection,
            error = managed.error,
            didJustFinish = managed.ended
        )
    }

    private fun applyPlayerRate(managed: ManagedAudioPlayer, current: MediaPlayer) {
        if (Build.VERSION.SDK_INT < 23) return
        try {
            val params = current.playbackParams
            params.speed = managed.rate.toFloat()
            params.pitch = if (managed.pitchCorrection) 1.0f else managed.rate.toFloat()
            current.playbackParams = params
        } catch (e: Exception) {
        }
    }

    private fun applyPlayerVolume(managed: ManagedAudioPlayer, current: MediaPlayer? = managed.player) {
        val preamp = managed.equalizerSettings?.takeIf { it.enabled }?.preamp ?: 0.0
        val attenuation = 10.0.pow(preamp.coerceAtMost(0.0) / 20)
        val effective = if (managed.muted) 0.0f else (managed.volume * attenuation).toFloat()
        // MediaPlayer only scales each channel, so the opposite side fades out.
        val left = if (managed.pan > 0) effective * (1 - managed.pan).toFloat() else effective
        val right = if (managed.pan < 0) effective * (1 + managed.pan).toFloat() else effective
        try { current?.setVolume(left, right) } catch (e: Exception) { }
    }

    private fun applyPlayerEqualizer(managed: ManagedAudioPlayer, player: MediaPlayer, settings: EqualizerSettings) {
        if (!settings.enabled) {
            managed.equalizer?.release()
            managed.equalizer = null
            return
        }
        val session = player.audioSessionId
        check(session > 0)
        val equalizer = managed.equalizer ?: PlaybackEqualizer(session).also { managed.equalizer = it }
        try {
            equalizer.apply(settings)
        } catch (error: RuntimeException) {
            equalizer.release()
            managed.equalizer = null
            managed.equalizerSettings = null
            applyPlayerVolume(managed, player)
            throw error
        }
    }

    private fun handleFocusChange(change: Int) {
        main.post {
            when (change) {
                AudioManager.AUDIOFOCUS_LOSS,
                AudioManager.AUDIOFOCUS_LOSS_TRANSIENT,
                AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> {
                    transientLoss = change != AudioManager.AUDIOFOCUS_LOSS
                    try {
                        if (player?.isPlaying == true) player?.pause()
                    } catch (e: Exception) {
                    }
                    if (player != null) playbackPaused = true
                    for (managed in managedPlayers.values) {
                        try {
                            if (managed.player?.isPlaying == true) managed.player?.pause()
                        } catch (e: Exception) {
                        }
                        managed.paused = true
                    }
                    if (Build.VERSION.SDK_INT >= 24 && recorder != null && !recordPaused) {
                        try {
                            recorder?.pause()
                            recordPauseBegin = SystemClock.elapsedRealtime()
                            recordPaused = true
                        } catch (e: Exception) {
                        }
                    }
                    syncService()
                    syncNowPlaying()
                    emitInterruption(AudioInterruptionEvent(AudioInterruptionType.BEGAN, false))
                }
                AudioManager.AUDIOFOCUS_GAIN -> {
                    val resume = transientLoss
                    transientLoss = false
                    syncNowPlaying()
                    emitInterruption(AudioInterruptionEvent(AudioInterruptionType.ENDED, resume))
                }
            }
        }
    }

    private fun emitInterruption(event: AudioInterruptionEvent) {
        val listeners = synchronized(lock) { interruptionListeners.values.toList() }
        for (listener in listeners) {
            try {
                listener(event)
            } catch (e: Exception) {
            }
        }
    }

    private fun handleRemoteCommand(type: AudioRemoteCommandType, positionMs: Double?) {
        main.post {
            if (mediaSession == null) return@post
            val owner = nowPlayingOwner ?: return@post
            if (type == AudioRemoteCommandType.SEEK &&
                (positionMs == null || !positionMs.isFinite() || positionMs < 0)
            ) return@post
            val seekMs = (positionMs ?: 0.0).toLong().coerceAtMost(Int.MAX_VALUE.toLong()).toInt()
            var playerId: String? = null
            when (owner) {
                is NowPlayingOwner.Global -> {
                    val current = player ?: return@post
                    when (type) {
                        AudioRemoteCommandType.PLAY -> {
                            try {
                                if (playbackEnded) {
                                    current.seekTo(0)
                                    playbackEnded = false
                                }
                                playbackPaused = false
                                if (playerPrepared && pendingLoad == null) current.start()
                            } catch (e: Exception) {
                                return@post
                            }
                        }
                        AudioRemoteCommandType.PAUSE -> {
                            try {
                                if (current.isPlaying) current.pause()
                            } catch (e: Exception) {
                            }
                            playbackPaused = true
                        }
                        AudioRemoteCommandType.SEEK -> {
                            if (pendingLoad != null) return@post
                            try {
                                current.seekTo(seekMs)
                            } catch (e: Exception) {
                                return@post
                            }
                            playbackEnded = false
                        }
                    }
                }
                is NowPlayingOwner.Managed -> {
                    val managed = managedPlayers[owner.id] ?: return@post
                    playerId = owner.id
                    when (type) {
                        AudioRemoteCommandType.PLAY -> try {
                            startManaged(managed)
                        } catch (e: Exception) {
                            return@post
                        }
                        AudioRemoteCommandType.PAUSE -> pauseManaged(managed)
                        AudioRemoteCommandType.SEEK -> {
                            val current = managed.player
                            if (current == null || !managed.prepared) return@post
                            // retire any pending playerSeek listener first.
                            managed.seekGeneration += 1
                            try {
                                current.seekTo(seekMs)
                            } catch (e: Exception) {
                                return@post
                            }
                            managed.ended = false
                        }
                    }
                }
            }
            syncService()
            syncNowPlaying()
            val event = AudioRemoteCommandEvent(type, positionMs, playerId)
            val listeners = synchronized(lock) { remoteCommandListeners.values.toList() }
            for (listener in listeners) {
                try {
                    listener(event)
                } catch (e: Exception) {
                }
            }
        }
    }

    private fun playbackStatus(): AudioPlaybackStatus {
        val current = player
        if (current == null) {
            return AudioPlaybackStatus(AudioPlaybackState.IDLE, null, 0.0, null, null)
        }
        // duration and position are unavailable until preparation completes.
        if (!playerPrepared || pendingLoad != null || playbackError != null) {
            return AudioPlaybackStatus(
                if (playbackError != null) AudioPlaybackState.FAILED else AudioPlaybackState.LOADING,
                playerUri,
                0.0,
                null,
                playbackError
            )
        }
        val state = when {
            playbackEnded -> AudioPlaybackState.ENDED
            playbackPaused -> AudioPlaybackState.PAUSED
            else -> try {
                if (current.isPlaying) AudioPlaybackState.PLAYING else AudioPlaybackState.PAUSED
            } catch (e: Exception) {
                AudioPlaybackState.PAUSED
            }
        }
        val position = try {
            current.currentPosition.toDouble()
        } catch (e: Exception) {
            0.0
        }
        val duration = try {
            current.duration
        } catch (e: Exception) {
            -1
        }
        return AudioPlaybackStatus(
            state,
            playerUri,
            if (position.isFinite()) maxOf(0.0, position) else 0.0,
            if (duration >= 0) duration.toDouble() else null,
            playbackError
        )
    }

    private fun recordingStatus(): AudioRecordingStatus {
        val current = recorder
        val file = recordFile
        if (current == null || file == null) {
            return AudioRecordingStatus(AudioRecordingState.IDLE, null, 0.0)
        }
        return AudioRecordingStatus(
            if (recordPaused) AudioRecordingState.PAUSED else AudioRecordingState.RECORDING,
            Uri.fromFile(file).toString(),
            recordingDurationMs()
        )
    }

    private fun recordingDurationMs(): Double {
        if (recorder == null) return 0.0
        val now = SystemClock.elapsedRealtime()
        var paused = recordPausedTotal
        if (recordPaused) paused += now - recordPauseBegin
        return maxOf(0L, now - recordBeginElapsed - paused).toDouble()
    }

    private fun syncNowPlaying() {
        val session = mediaSession
        val info = nowPlayingInfo
        val status = ownerState()
        if (session == null || info == null || status == null) return
        val metadata = MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, info.title)
        info.artist?.let { metadata.putString(MediaMetadata.METADATA_KEY_ARTIST, it) }
        info.albumTitle?.let { metadata.putString(MediaMetadata.METADATA_KEY_ALBUM, it) }
        nowPlayingArtworkPath?.let { path ->
            try {
                BitmapFactory.decodeFile(path)?.let { bitmap ->
                    metadata.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, bitmap)
                }
            } catch (e: Exception) {
            }
        }
        status.durationMs?.let { metadata.putLong(MediaMetadata.METADATA_KEY_DURATION, it.toLong()) }
        session.setMetadata(metadata.build())
        val position = status.positionMs.toLong()
        val playing = status.playing
        session.setPlaybackState(
            PlaybackState.Builder()
                .setActions(
                    PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or
                        PlaybackState.ACTION_SEEK_TO or PlaybackState.ACTION_PLAY_PAUSE
                )
                .setState(
                    if (playing) PlaybackState.STATE_PLAYING else PlaybackState.STATE_PAUSED,
                    position,
                    if (playing) 1.0f else 0.0f
                )
                .build()
        )
    }

    private fun clearNowPlaying() {
        mediaSession?.isActive = false
        try {
            mediaSession?.release()
        } catch (e: Exception) {
        }
        mediaSession = null
        nowPlayingInfo = null
        nowPlayingArtworkPath = null
        nowPlayingOwner = null
    }

    private fun clearPlayer() {
        if (nowPlayingOwner == NowPlayingOwner.Global) clearNowPlaying()
        pendingLoad?.let { load ->
            pendingLoad = null
            load.promise.reject(OneNativeError(E_STATE, "Audio.play: playback was replaced before it was ready"))
        }
        seekGeneration++
        try {
            player?.setOnSeekCompleteListener(null)
        } catch (e: Exception) {
        }
        try {
            player?.stop()
        } catch (e: Exception) {
        }
        try {
            player?.release()
        } catch (e: Exception) {
        }
        player = null
        playerUri = null
        playerPrepared = false
        playbackPaused = false
        playbackEnded = false
        playbackError = null
        syncService()
    }

    private fun teardownRecorder(deleteFile: Boolean) {
        val current = recorder
        val file = recordFile
        if (current != null) {
            try {
                current.stop()
            } catch (e: Exception) {
            }
            try {
                current.release()
            } catch (e: Exception) {
            }
        }
        recorder = null
        recordFile = null
        recordPaused = false
        if (deleteFile) file?.delete()
    }

    private fun requestFocus() {
        val manager = audioManager()
        if (Build.VERSION.SDK_INT >= 26) {
            val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                .setOnAudioFocusChangeListener(focusListener, main)
                .build()
            focusRequest = request
            manager.requestAudioFocus(request)
        } else {
            @Suppress("DEPRECATION")
            manager.requestAudioFocus(
                focusListener,
                AudioManager.STREAM_MUSIC,
                AudioManager.AUDIOFOCUS_GAIN
            )
        }
    }

    private fun requestTransientFocus() {
        val manager = audioManager()
        if (Build.VERSION.SDK_INT >= 26) {
            val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build()
                )
                .setOnAudioFocusChangeListener(focusListener, main)
                .build()
            focusRequest = request
            manager.requestAudioFocus(request)
        } else {
            @Suppress("DEPRECATION")
            manager.requestAudioFocus(
                focusListener,
                AudioManager.STREAM_MUSIC,
                AudioManager.AUDIOFOCUS_GAIN_TRANSIENT
            )
        }
    }

    private fun abandonFocus() {
        transientLoss = false
        val manager = audioManager()
        val request = focusRequest
        focusRequest = null
        if (Build.VERSION.SDK_INT >= 26 && request != null) {
            manager.abandonAudioFocusRequest(request)
        } else {
            @Suppress("DEPRECATION")
            manager.abandonAudioFocus(focusListener)
        }
    }

    private fun backgroundEnabled(): Boolean {
        return try {
            val info = if (Build.VERSION.SDK_INT >= 33) {
                context.packageManager.getApplicationInfo(
                    context.packageName,
                    PackageManager.ApplicationInfoFlags.of(PackageManager.GET_META_DATA.toLong())
                )
            } else {
                @Suppress("DEPRECATION")
                context.packageManager.getApplicationInfo(context.packageName, PackageManager.GET_META_DATA)
            }
            info.metaData?.getBoolean("one.audio.background", false) == true
        } catch (e: Exception) {
            false
        }
    }

    // the foreground service runs while the singleton or the managed now
    // playing owner is playing.
    private fun syncService() {
        if (!backgroundEnabled()) return
        val owner = ownerManaged()
        val playing = (player != null && playerPrepared && pendingLoad == null && !playbackPaused &&
            !playbackEnded && playbackError == null) ||
            (owner != null && owner.player != null && !owner.paused && !owner.ended && owner.error == null)
        if (playing) {
            OneAudioService.start(context, nowPlayingInfo?.title ?: "Audio playing")
            serviceRunning = true
        } else if (serviceRunning) {
            OneAudioService.stop(context)
            serviceRunning = false
        }
    }

    private fun permissionStatus(): AudioRecordingPermission {
        if (
            ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) ==
                PackageManager.PERMISSION_GRANTED
        ) {
            return AudioRecordingPermission.GRANTED
        }
        val activity = context.currentActivity
        if (activity != null &&
            ActivityCompat.shouldShowRequestPermissionRationale(activity, Manifest.permission.RECORD_AUDIO)
        ) {
            return AudioRecordingPermission.DENIED
        }
        return if (wasAsked()) AudioRecordingPermission.DENIED else AudioRecordingPermission.UNDETERMINED
    }

    private fun isMicrophoneDeclared(): Boolean {
        val info = try {
            if (Build.VERSION.SDK_INT >= 33) {
                context.packageManager.getPackageInfo(
                    context.packageName,
                    PackageManager.PackageInfoFlags.of(PackageManager.GET_PERMISSIONS.toLong())
                )
            } else {
                @Suppress("DEPRECATION")
                context.packageManager.getPackageInfo(context.packageName, PackageManager.GET_PERMISSIONS)
            }
        } catch (e: Exception) {
            return false
        }
        return info.requestedPermissions?.contains(Manifest.permission.RECORD_AUDIO) == true
    }

    private fun askedKey(): String = "one-native-audio.asked"

    private fun wasAsked(): Boolean =
        context.getSharedPreferences("one-native-audio", Activity.MODE_PRIVATE)
            .getBoolean(askedKey(), false)

    private fun markAsked() {
        context.getSharedPreferences("one-native-audio", Activity.MODE_PRIVATE)
            .edit().putBoolean(askedKey(), true).apply()
    }

    companion object {
        private const val E_MANIFEST = "E_AUDIO_MANIFEST"
        private const val E_PERMISSION = "E_AUDIO_PERMISSION"
        private const val E_URI = "E_AUDIO_URI"
        private const val E_FILE = "E_AUDIO_FILE"
        private const val E_BUSY = "E_AUDIO_BUSY"
        private const val E_STATE = "E_AUDIO_STATE"
        private const val E_POSITION = "E_AUDIO_POSITION"
        private const val E_METADATA = "E_AUDIO_METADATA"
        private const val E_ARTWORK = "E_AUDIO_ARTWORK"
        private const val E_RATE = "E_AUDIO_RATE"
        private const val E_FAILED = "E_AUDIO_FAILED"
        private const val REQUEST_PERMISSION = 0x2F01
    }
}
