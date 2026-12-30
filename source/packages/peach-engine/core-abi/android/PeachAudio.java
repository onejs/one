package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.MediaPlayer;
import android.media.MediaRecorder;
import android.media.PlaybackParams;
import android.media.audiofx.AudioEffect;
import android.media.audiofx.Equalizer;
import android.media.audiofx.LoudnessEnhancer;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.net.Uri;
import android.os.Handler;
import android.os.SystemClock;
import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Iterator;
import java.util.Map;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.Audio on the One Android host: MediaPlayer playback, MediaRecorder
// recording, audio focus and a MediaSession, all on the main thread where the
// app's JavaScript runs. focus loss pauses playback and recording and emits
// began; focus gain emits ended. background playback starts PeachForegroundService
// only under native.app.audio.background.
final class PeachAudio {
  private static final String E_MANIFEST = "E_AUDIO_MANIFEST";
  private static final String E_PERMISSION = "E_AUDIO_PERMISSION";
  private static final String E_URI = "E_AUDIO_URI";
  private static final String E_FILE = "E_AUDIO_FILE";
  private static final String E_BUSY = "E_AUDIO_BUSY";
  private static final String E_STATE = "E_AUDIO_STATE";
  private static final String E_POSITION = "E_AUDIO_POSITION";
  private static final String E_METADATA = "E_AUDIO_METADATA";
  private static final String E_ARTWORK = "E_AUDIO_ARTWORK";
  private static final String E_RATE = "E_AUDIO_RATE";
  private static final String E_FAILED = "E_AUDIO_FAILED";
  private static final int MICROPHONE_PERMISSION = 0x2F01;
  private static final String ASKED = "one.audio.asked";
  private static final double[] FREQUENCIES =
      {60, 170, 310, 600, 1000, 3000, 6000, 12000, 14000, 16000};

  static final class Failure extends Exception {
    final String code;
    Failure(String code, String message) {
      super(message);
      this.code = code;
    }
  }

  private static final class PendingLoad {
    final BiConsumer<String, String> reply;
    final double positionMs;
    PendingLoad(BiConsumer<String, String> reply, double positionMs) {
      this.reply = reply;
      this.positionMs = positionMs;
    }
  }

  private static final class EqualizerSettings {
    final boolean enabled;
    final double preamp;
    final double[] gains;
    EqualizerSettings(boolean enabled, double preamp, double[] gains) {
      this.enabled = enabled;
      this.preamp = preamp;
      this.gains = gains;
    }
  }

  // maps the ten One bands onto the nearest of the device equalizer's bands
  private static final class PlaybackEqualizer {
    private final int session;
    private final Equalizer effect;
    private final short[] range;
    private final int[] bandForGain = new int[FREQUENCIES.length];
    private final int[] counts;
    private LoudnessEnhancer booster;

    PlaybackEqualizer(int session) {
      this.session = session;
      effect = new Equalizer(0, session);
      range = effect.getBandLevelRange();
      int bands = effect.getNumberOfBands();
      double[] centers = new double[bands];
      for (int band = 0; band < bands; band++)
        centers[band] = Math.log(effect.getCenterFreq((short) band) / 1000.0);
      counts = new int[bands];
      for (int index = 0; index < FREQUENCIES.length; index++) {
        double center = Math.log(FREQUENCIES[index]);
        int nearest = 0;
        for (int band = 1; band < bands; band++)
          if (Math.abs(centers[band] - center) < Math.abs(centers[nearest] - center)) nearest = band;
        bandForGain[index] = nearest;
        counts[nearest]++;
      }
    }

    void apply(EqualizerSettings settings) {
      double[] levels = new double[counts.length];
      for (int index = 0; index < FREQUENCIES.length; index++)
        levels[bandForGain[index]] += settings.gains[index];
      for (int band = 0; band < levels.length; band++) {
        long gain = Math.round(levels[band] * 100 / Math.max(1, counts[band]));
        long level = Math.max(range[0], Math.min(range[1], gain));
        effect.setBandLevel((short) band, (short) level);
      }
      if (effect.setEnabled(true) != AudioEffect.SUCCESS)
        throw new IllegalStateException("the equalizer could not start");
      if (settings.preamp > 0) {
        if (booster == null) booster = new LoudnessEnhancer(session);
        booster.setTargetGain((int) Math.round(settings.preamp * 100));
        if (booster.setEnabled(true) != AudioEffect.SUCCESS)
          throw new IllegalStateException("the preamp could not start");
      } else if (booster != null) {
        booster.setEnabled(false);
      }
    }

    void release() {
      if (booster != null) booster.release();
      effect.release();
    }
  }

  private static final class ManagedPlayer {
    MediaPlayer player;
    boolean prepared;
    boolean paused = true;
    boolean ended;
    boolean loop;
    boolean muted;
    double volume = 1;
    double pan;
    EqualizerSettings equalizerSettings;
    PlaybackEqualizer equalizer;
    double rate = 1;
    boolean pitchCorrection = true;
    String pitchQuality = "medium";
    String error;
    int seekGeneration;
  }

  private final Activity activity;
  private final Context context;
  private final BiConsumer<String, String> emit;
  private final Handler main;
  private BiConsumer<String, String> pendingPermission;

  private MediaPlayer player;
  private String playerUri;
  private boolean playerPrepared;
  private boolean playbackPaused;
  private boolean playbackEnded;
  private String playbackError;
  private int seekGeneration;
  private PendingLoad pendingLoad;

  private MediaRecorder recorder;
  private File recordFile;
  private long recordBeginElapsed;
  private long recordPausedTotal;
  private long recordPauseBegin;
  private boolean recordPaused;

  // kept after it stops, for the samples it still holds
  private PeachMicrophone microphone;
  private boolean microphoneOpen;
  private AudioFocusRequest microphoneFocus;

  private boolean transientLoss;
  private AudioFocusRequest focusRequest;
  private final AudioManager.OnAudioFocusChangeListener focusListener = this::handleFocusChange;

  private MediaSession mediaSession;
  private JSONObject nowPlayingInfo;
  private String nowPlayingArtworkPath;
  // the singleton (empty string) or one managed player owns the media session;
  // owners clear only their own claim, so an old owner never clears a newer one
  private String nowPlayingOwner;
  private boolean serviceRunning;
  private final Map<String, ManagedPlayer> managedPlayers = new HashMap<>();

  PeachAudio(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.context = activity.getApplicationContext();
    this.emit = emit;
    this.main = new Handler(activity.getMainLooper());
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    try {
      switch (method) {
        case "getRecordingPermissionStatus":
          reply.accept(JSONObject.quote(permissionStatus()), null);
          return;
        case "requestRecordingPermission":
          requestPermission(reply);
          return;
        case "play":
          play(options, reply);
          return;
        case "getPlaybackStatus":
          reply.accept(playbackStatus().toString(), null);
          return;
        case "pause":
          pause(reply);
          return;
        case "resume":
          resume(reply);
          return;
        case "seek":
          seek(options.getDouble("positionMs"), reply);
          return;
        case "stop":
          clearPlayer();
          abandonFocus();
          reply.accept("null", null);
          return;
        case "startRecording":
          reply.accept(startRecording().toString(), null);
          return;
        case "getRecordingStatus":
          reply.accept(recordingStatus().toString(), null);
          return;
        case "pauseRecording":
          reply.accept(pauseRecording().toString(), null);
          return;
        case "resumeRecording":
          reply.accept(resumeRecording().toString(), null);
          return;
        case "stopRecording":
          reply.accept(stopRecording().toString(), null);
          return;
        case "startMicrophone":
          startMicrophone();
          reply.accept("null", null);
          return;
        case "stopMicrophone":
          stopMicrophone();
          reply.accept("null", null);
          return;
        case "setNowPlayingInfo": {
          if (player == null) throw new Failure(E_STATE, "Audio.setNowPlayingInfo: the audio operation is not ready");
          JSONObject info = options.getJSONObject("info");
          claimNowPlaying("", info, nowPlayingArtwork("setNowPlayingInfo", info));
          reply.accept("null", null);
          return;
        }
        case "clearNowPlayingInfo":
          if ("".equals(nowPlayingOwner)) clearNowPlaying();
          reply.accept("null", null);
          return;
        case "setPlayerNowPlayingInfo": {
          String id = options.getString("playerId");
          managed(id);
          JSONObject info = options.getJSONObject("info");
          claimNowPlaying(id, info, nowPlayingArtwork("setPlayerNowPlayingInfo", info));
          reply.accept("null", null);
          return;
        }
        case "clearPlayerNowPlayingInfo":
          if (options.getString("playerId").equals(nowPlayingOwner)) clearNowPlaying();
          reply.accept("null", null);
          return;
        case "playerSeek":
          playerSeek(options.getString("playerId"), options.getDouble("seconds"), reply);
          return;
        default:
          reply.accept(null, E_FAILED + ": Audio: unknown method " + method);
      }
    } catch (Failure failure) {
      reply.accept(null, failure.code + ": " + failure.getMessage());
    } catch (Exception failure) {
      reply.accept(null, E_FAILED + ": Audio." + method + ": " + message(failure, "the audio operation failed"));
    }
  }

  // player calls the app makes synchronously; the reply is {"value"} or {"error"}
  String sync(String method, String input) {
    try {
      JSONObject options = new JSONObject(input == null ? "{}" : input);
      Object value = JSONObject.NULL;
      switch (method) {
        case "createPlayer": {
          ManagedPlayer managed = new ManagedPlayer();
          if (options.has("uri")) attachSource(managed, options.getString("uri"), headers(options));
          String id = UUID.randomUUID().toString();
          managedPlayers.put(id, managed);
          value = id;
          break;
        }
        case "readMicrophone":
          value = microphone.read();
          break;
        case "playerPlay":
          startManaged(managed(options.getString("playerId")));
          break;
        case "playerPause":
          pauseManaged(managed(options.getString("playerId")));
          break;
        case "playerReplace": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          releaseManaged(managed);
          if (options.has("uri")) attachSource(managed, options.getString("uri"), headers(options));
          managed.paused = true;
          managed.ended = false;
          syncManaged(managed);
          break;
        }
        case "removePlayer": {
          String id = options.getString("playerId");
          ManagedPlayer managed = managedPlayers.remove(id);
          if (managed != null) {
            if (id.equals(nowPlayingOwner)) clearNowPlaying();
            releaseManaged(managed);
            syncService();
          }
          break;
        }
        case "getPlayerStatus":
          value = playerStatus(managed(options.getString("playerId")));
          break;
        case "setPlayerRate": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          double rate = options.getDouble("rate");
          if (Double.isNaN(rate) || rate < 0.1 || rate > 2)
            throw new Failure(E_RATE, "Audio.setPlayerRate: the playback rate must be within 0.1 to 2");
          managed.rate = rate;
          if (options.has("pitchQuality")) managed.pitchQuality = options.getString("pitchQuality");
          if (managed.player != null && managed.prepared && !managed.paused) applyRate(managed, managed.player);
          break;
        }
        case "setPlayerVolume": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          managed.volume = Math.max(0, Math.min(1, options.getDouble("volume")));
          applyVolume(managed, managed.player);
          break;
        }
        case "setPlayerPan": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          managed.pan = Math.max(-1, Math.min(1, options.getDouble("pan")));
          applyVolume(managed, managed.player);
          break;
        }
        case "setPlayerEqualizer": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          JSONArray list = options.getJSONArray("gains");
          if (list.length() != FREQUENCIES.length)
            throw new Failure(E_FAILED, "Audio.setPlayerEqualizer: expected " + FREQUENCIES.length + " gains");
          double[] gains = new double[list.length()];
          for (int index = 0; index < gains.length; index++) gains[index] = list.getDouble(index);
          EqualizerSettings settings = new EqualizerSettings(
              options.getBoolean("enabled"), options.getDouble("preamp"), gains);
          if (managed.player != null) applyEqualizer(managed, managed.player, settings);
          managed.equalizerSettings = settings;
          applyVolume(managed, managed.player);
          break;
        }
        case "setPlayerMuted": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          managed.muted = options.getBoolean("muted");
          applyVolume(managed, managed.player);
          break;
        }
        case "setPlayerLoop": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          managed.loop = options.getBoolean("loop");
          try {
            if (managed.player != null) managed.player.setLooping(managed.loop);
          } catch (Exception ignored) {
          }
          break;
        }
        case "setPlayerPitchCorrection": {
          ManagedPlayer managed = managed(options.getString("playerId"));
          managed.pitchCorrection = options.getBoolean("enabled");
          if (managed.player != null && managed.prepared) applyRate(managed, managed.player);
          break;
        }
        default:
          throw new Failure(E_FAILED, "Audio: unknown method " + method);
      }
      return new JSONObject().put("value", value).toString();
    } catch (Failure failure) {
      return error(failure.code + ": " + failure.getMessage());
    } catch (Exception failure) {
      return error(E_FAILED + ": Audio." + method + ": " + message(failure, "the audio operation failed"));
    }
  }

  boolean onPermission(int code) {
    if (code != MICROPHONE_PERMISSION || pendingPermission == null) return false;
    BiConsumer<String, String> reply = pendingPermission;
    pendingPermission = null;
    reply.accept(JSONObject.quote(permissionStatus()), null);
    return true;
  }

  void close() {
    if (pendingPermission != null) {
      pendingPermission.accept(null, E_PERMISSION + ": Audio.requestRecordingPermission: torn down mid-request");
      pendingPermission = null;
    }
    clearPlayer();
    clearNowPlaying();
    for (ManagedPlayer managed : managedPlayers.values()) releaseManaged(managed);
    managedPlayers.clear();
    teardownRecorder();
    stopMicrophone();
    abandonFocus();
    syncService();
  }

  private static String message(Exception failure, String fallback) {
    String message = failure.getMessage();
    return message == null || message.isEmpty() ? fallback : message;
  }

  private static String error(String message) {
    try {
      return new JSONObject().put("error", message).toString();
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private static Map<String, String> headers(JSONObject options) throws JSONException {
    JSONObject object = options.optJSONObject("headers");
    if (object == null || object.length() == 0) return null;
    Map<String, String> headers = new HashMap<>();
    for (Iterator<String> keys = object.keys(); keys.hasNext(); ) {
      String key = keys.next();
      headers.put(key, object.getString(key));
    }
    return headers;
  }

  private ManagedPlayer managed(String id) throws Failure {
    ManagedPlayer managed = managedPlayers.get(id);
    if (managed == null) throw new Failure(E_STATE, "Audio: the audio player id is not active");
    return managed;
  }

  private static AudioAttributes musicAttributes() {
    return new AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_MEDIA)
        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
        .build();
  }

  private static Uri audioUri(String verb, String uri) throws Failure {
    Uri parsed = Uri.parse(uri);
    String scheme = parsed.getScheme();
    String path = parsed.getPath();
    if ((!"file".equals(scheme) && !"https".equals(scheme)) || path == null || path.isEmpty()
        || ("file".equals(scheme) && (parsed.getQuery() != null || parsed.getFragment() != null)))
      throw new Failure(E_URI, "Audio." + verb + ": the audio URI must use file:// or https://");
    if ("file".equals(scheme) && !new File(path).exists())
      throw new Failure(E_FILE, "Audio." + verb + ": the audio file does not exist");
    return parsed;
  }

  // the singleton player

  private void play(JSONObject options, BiConsumer<String, String> reply) throws Exception {
    boolean prepare = options.has("positionMs") || options.has("paused");
    double positionMs = options.optDouble("positionMs", 0);
    if (recorder != null) throw new Failure(E_BUSY, "Audio.play: stop the current audio operation first");
    Uri parsed = audioUri("play", options.getString("uri"));
    if (Double.isNaN(positionMs) || Double.isInfinite(positionMs) || positionMs < 0)
      throw new Failure(E_POSITION, "Audio.play: the seek position must be finite and nonnegative");
    try {
      requestFocus(AudioManager.AUDIOFOCUS_GAIN, musicAttributes());
      clearPlayer();
      MediaPlayer fresh = new MediaPlayer();
      fresh.setAudioAttributes(musicAttributes());
      if ("file".equals(parsed.getScheme())) fresh.setDataSource(parsed.getPath());
      else fresh.setDataSource(context, parsed);
      player = fresh;
      playerUri = parsed.toString();
      playerPrepared = false;
      playbackPaused = options.optBoolean("paused", false);
      playbackEnded = false;
      playbackError = null;
      fresh.setOnPreparedListener(prepared -> {
        if (player != prepared) return;
        playerPrepared = true;
        if (pendingLoad != null) {
          seekLoad(prepared, pendingLoad);
          return;
        }
        // a pause while loading holds; resume starts it later
        if (!playbackPaused) prepared.start();
        syncService();
        syncNowPlaying();
      });
      fresh.setOnCompletionListener(completed -> {
        if (player != completed) return;
        playbackEnded = true;
        syncService();
        syncNowPlaying();
      });
      fresh.setOnErrorListener((failed, what, extra) -> {
        if (player != failed) return true;
        playbackError = "playback failed (" + what + "/" + extra + ")";
        if (pendingLoad != null) {
          PendingLoad load = pendingLoad;
          pendingLoad = null;
          load.reply.accept(null, E_FAILED + ": Audio.play: " + playbackError);
        }
        syncService();
        syncNowPlaying();
        return true;
      });
      fresh.prepareAsync();
      if (prepare) pendingLoad = new PendingLoad(reply, positionMs);
      else reply.accept(playbackStatus().toString(), null);
    } catch (Exception failure) {
      clearPlayer();
      abandonFocus();
      throw new Failure(E_FAILED, "Audio.play: " + message(failure, "playback could not start"));
    }
  }

  // a play with a position or paused flag resolves after the player is
  // prepared and the seek lands, before any sound
  private void seekLoad(MediaPlayer current, PendingLoad load) {
    long duration = current.getDuration();
    long target = duration >= 0 ? Math.min((long) load.positionMs, duration) : (long) load.positionMs;
    int generation = ++seekGeneration;
    try {
      current.setOnSeekCompleteListener(seeked -> {
        if (generation != seekGeneration || player != seeked || pendingLoad != load) return;
        pendingLoad = null;
        playbackEnded = false;
        if (!playbackPaused) seeked.start();
        syncService();
        syncNowPlaying();
        try {
          load.reply.accept(playbackStatus().toString(), null);
        } catch (JSONException impossible) {
          load.reply.accept(null, E_FAILED + ": Audio.play: " + impossible.getMessage());
        }
      });
      current.seekTo(target, MediaPlayer.SEEK_CLOSEST);
    } catch (Exception failure) {
      pendingLoad = null;
      load.reply.accept(null, E_FAILED + ": Audio.play: " + message(failure, "the seek failed"));
    }
  }

  private void pause(BiConsumer<String, String> reply) throws Exception {
    if (player == null) throw new Failure(E_STATE, "Audio.pause: the audio operation is not ready");
    try {
      if (player.isPlaying()) player.pause();
    } catch (Exception ignored) {
    }
    playbackPaused = true;
    syncService();
    syncNowPlaying();
    reply.accept(playbackStatus().toString(), null);
  }

  private void resume(BiConsumer<String, String> reply) throws Exception {
    if (player == null) throw new Failure(E_STATE, "Audio.resume: the audio operation is not ready");
    try {
      if (playbackEnded) {
        player.seekTo(0);
        playbackEnded = false;
      }
      playbackPaused = false;
      // a prepared load starts itself once its seek lands
      if (playerPrepared && pendingLoad == null) player.start();
    } catch (Exception failure) {
      throw new Failure(E_STATE, "Audio.resume: the audio operation is not ready");
    }
    syncService();
    syncNowPlaying();
    reply.accept(playbackStatus().toString(), null);
  }

  private void seek(double positionMs, BiConsumer<String, String> reply) throws Failure {
    if (Double.isNaN(positionMs) || Double.isInfinite(positionMs) || positionMs < 0)
      throw new Failure(E_POSITION, "Audio.seek: the seek position must be finite and nonnegative");
    MediaPlayer current = player;
    if (current == null || !playerPrepared || pendingLoad != null)
      throw new Failure(E_STATE, "Audio.seek: the audio operation is not ready");
    int generation = ++seekGeneration;
    current.setOnSeekCompleteListener(seeked -> {
      if (generation != seekGeneration || player != seeked) {
        if (generation == seekGeneration)
          reply.accept(null, E_STATE + ": Audio.seek: the audio operation is not ready");
        return;
      }
      playbackEnded = false;
      syncNowPlaying();
      try {
        reply.accept(playbackStatus().toString(), null);
      } catch (JSONException impossible) {
        reply.accept(null, E_FAILED + ": Audio.seek: " + impossible.getMessage());
      }
    });
    try {
      current.seekTo((int) Math.min(positionMs, Integer.MAX_VALUE));
    } catch (Exception failure) {
      throw new Failure(E_STATE, "Audio.seek: the audio operation is not ready");
    }
  }

  private JSONObject playbackStatus() throws JSONException {
    JSONObject status = new JSONObject();
    if (player == null) return status.put("state", "idle").put("positionMs", 0);
    // duration and position are unavailable until preparation completes
    if (!playerPrepared || pendingLoad != null || playbackError != null) {
      status.put("state", playbackError != null ? "failed" : "loading")
          .put("uri", playerUri).put("positionMs", 0);
      if (playbackError != null) status.put("error", playbackError);
      return status;
    }
    String state;
    if (playbackEnded) state = "ended";
    else if (playbackPaused) state = "paused";
    else {
      boolean playing;
      try {
        playing = player.isPlaying();
      } catch (Exception failure) {
        playing = false;
      }
      state = playing ? "playing" : "paused";
    }
    status.put("state", state).put("uri", playerUri)
        .put("positionMs", Math.max(0, player.getCurrentPosition()));
    int duration = player.getDuration();
    if (duration >= 0) status.put("durationMs", duration);
    return status;
  }

  private void clearPlayer() {
    if ("".equals(nowPlayingOwner)) clearNowPlaying();
    if (pendingLoad != null) {
      PendingLoad load = pendingLoad;
      pendingLoad = null;
      load.reply.accept(null, E_STATE + ": Audio.play: playback was replaced before it was ready");
    }
    seekGeneration++;
    if (player != null) {
      try {
        player.setOnSeekCompleteListener(null);
        player.stop();
      } catch (Exception ignored) {
      }
      try {
        player.release();
      } catch (Exception ignored) {
      }
    }
    player = null;
    playerUri = null;
    playerPrepared = false;
    playbackPaused = false;
    playbackEnded = false;
    playbackError = null;
    syncService();
  }

  // recording

  private JSONObject startRecording() throws Exception {
    if (!isMicrophoneDeclared())
      throw new Failure(E_MANIFEST, "Audio.startRecording: set native.app.audio.microphone");
    if (!"granted".equals(permissionStatus()))
      throw new Failure(E_PERMISSION, "Audio.startRecording: microphone permission is required");
    if (playbackEnded || playbackError != null) {
      clearPlayer();
      abandonFocus();
    }
    if (player != null || recorder != null || microphoneOpen)
      throw new Failure(E_BUSY, "Audio.startRecording: stop the current audio operation first");
    File directory = new File(context.getCacheDir(), "one-native-audio");
    directory.mkdirs();
    File file = new File(directory, UUID.randomUUID() + ".m4a");
    requestFocus(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT, speechAttributes());
    MediaRecorder fresh = new MediaRecorder(context);
    try {
      fresh.setAudioSource(MediaRecorder.AudioSource.MIC);
      fresh.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4);
      fresh.setAudioEncoder(MediaRecorder.AudioEncoder.AAC);
      fresh.setAudioSamplingRate(44100);
      fresh.setAudioChannels(1);
      fresh.setOutputFile(file.getAbsolutePath());
      fresh.prepare();
      fresh.start();
    } catch (Exception failure) {
      fresh.release();
      abandonFocus();
      file.delete();
      throw new Failure(E_FAILED, "Audio.startRecording: recording could not start or produced an empty file");
    }
    recorder = fresh;
    recordFile = file;
    recordBeginElapsed = SystemClock.elapsedRealtime();
    recordPausedTotal = 0;
    recordPauseBegin = 0;
    recordPaused = false;
    return recordingStatus();
  }

  private void startMicrophone() throws Exception {
    if (!isMicrophoneDeclared())
      throw new Failure(E_MANIFEST, "Audio.startMicrophone: set native.app.audio.microphone");
    if (!"granted".equals(permissionStatus()))
      throw new Failure(E_PERMISSION, "Audio.startMicrophone: microphone permission is required");
    if (recorder != null || microphoneOpen)
      throw new Failure(E_BUSY, "Audio.startMicrophone: the microphone is already in use");
    try {
      microphone = new PeachMicrophone(main, event ->
          emit.accept("@one/audio/microphone", JSONObject.quote(event)));
    } catch (Exception failure) {
      throw new Failure(E_FAILED, "Audio.startMicrophone: " + message(failure, "the microphone could not start"));
    }
    microphoneOpen = true;
    // the app's own playback already holds the focus
    if (focusRequest == null) {
      requestFocus(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT, speechAttributes());
      microphoneFocus = focusRequest;
    }
  }

  private void stopMicrophone() {
    if (!microphoneOpen) return;
    microphoneOpen = false;
    microphone.stop();
    if (microphoneFocus != null && focusRequest == microphoneFocus) abandonFocus();
    microphoneFocus = null;
  }

  private JSONObject pauseRecording() throws Exception {
    if (recorder == null) throw new Failure(E_STATE, "Audio.pauseRecording: the audio operation is not ready");
    if (!recordPaused) {
      try {
        recorder.pause();
      } catch (Exception failure) {
        throw new Failure(E_STATE, "Audio.pauseRecording: the audio operation is not ready");
      }
      recordPauseBegin = SystemClock.elapsedRealtime();
      recordPaused = true;
    }
    return recordingStatus();
  }

  private JSONObject resumeRecording() throws Exception {
    if (recorder == null) throw new Failure(E_STATE, "Audio.resumeRecording: the audio operation is not ready");
    if (!recordPaused)
      throw new Failure(E_FAILED, "Audio.resumeRecording: recording could not start or produced an empty file");
    try {
      recorder.resume();
    } catch (Exception failure) {
      throw new Failure(E_FAILED, "Audio.resumeRecording: recording could not start or produced an empty file");
    }
    recordPausedTotal += SystemClock.elapsedRealtime() - recordPauseBegin;
    recordPauseBegin = 0;
    recordPaused = false;
    return recordingStatus();
  }

  private JSONObject stopRecording() throws Exception {
    MediaRecorder current = recorder;
    File file = recordFile;
    if (current == null || file == null)
      throw new Failure(E_STATE, "Audio.stopRecording: the audio operation is not ready");
    double durationMs = recordingDurationMs();
    teardownRecorder();
    abandonFocus();
    long size = file.exists() ? file.length() : 0;
    if (size <= 0) {
      file.delete();
      throw new Failure(E_FAILED, "Audio.stopRecording: recording could not start or produced an empty file");
    }
    return new JSONObject().put("uri", Uri.fromFile(file).toString())
        .put("durationMs", durationMs).put("size", size);
  }

  private JSONObject recordingStatus() throws JSONException {
    if (recorder == null || recordFile == null)
      return new JSONObject().put("state", "idle").put("durationMs", 0);
    return new JSONObject().put("state", recordPaused ? "paused" : "recording")
        .put("uri", Uri.fromFile(recordFile).toString()).put("durationMs", recordingDurationMs());
  }

  private double recordingDurationMs() {
    if (recorder == null) return 0;
    long now = SystemClock.elapsedRealtime();
    long paused = recordPausedTotal + (recordPaused ? now - recordPauseBegin : 0);
    return Math.max(0, now - recordBeginElapsed - paused);
  }

  private static AudioAttributes speechAttributes() {
    return new AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
        .build();
  }

  private void teardownRecorder() {
    if (recorder != null) {
      try {
        recorder.stop();
      } catch (Exception ignored) {
      }
      try {
        recorder.release();
      } catch (Exception ignored) {
      }
    }
    recorder = null;
    recordFile = null;
    recordPaused = false;
  }

  // permission

  private void requestPermission(BiConsumer<String, String> reply) throws Failure {
    if (!isMicrophoneDeclared())
      throw new Failure(E_MANIFEST, "Audio.requestRecordingPermission: set native.app.audio.microphone");
    if ("granted".equals(permissionStatus())) {
      reply.accept(JSONObject.quote("granted"), null);
      return;
    }
    if (pendingPermission != null)
      throw new Failure(E_PERMISSION, "Audio.requestRecordingPermission: another request is already in flight");
    pendingPermission = reply;
    activity.getPreferences(Activity.MODE_PRIVATE).edit().putBoolean(ASKED, true).apply();
    activity.requestPermissions(new String[] {Manifest.permission.RECORD_AUDIO}, MICROPHONE_PERMISSION);
  }

  private String permissionStatus() {
    if (activity.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
      return "granted";
    if (activity.shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO)) return "denied";
    return activity.getPreferences(Activity.MODE_PRIVATE).getBoolean(ASKED, false) ? "denied" : "undetermined";
  }

  private boolean isMicrophoneDeclared() {
    try {
      String[] declared = context.getPackageManager()
          .getPackageInfo(context.getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions;
      return declared != null && Arrays.asList(declared).contains(Manifest.permission.RECORD_AUDIO);
    } catch (PackageManager.NameNotFoundException failure) {
      return false;
    }
  }

  // managed players

  private void attachSource(ManagedPlayer managed, String uri, Map<String, String> headers) throws Failure {
    Uri parsed = audioUri("createPlayer", uri);
    try {
      MediaPlayer fresh = new MediaPlayer();
      managed.player = fresh;
      fresh.setAudioAttributes(musicAttributes());
      if ("file".equals(parsed.getScheme())) fresh.setDataSource(parsed.getPath());
      else if (headers == null) fresh.setDataSource(context, parsed);
      else fresh.setDataSource(context, parsed, headers);
      fresh.setLooping(managed.loop);
      if (managed.equalizerSettings != null) applyEqualizer(managed, fresh, managed.equalizerSettings);
      applyVolume(managed, fresh);
      fresh.setOnPreparedListener(prepared -> {
        if (managed.player != prepared) return;
        managed.prepared = true;
        managed.error = null;
        applyRate(managed, prepared);
        if (!managed.paused && !managed.ended) {
          try {
            prepared.start();
          } catch (Exception failure) {
            managed.error = message(failure, "Audio playback could not start");
            managed.paused = true;
          }
          syncManaged(managed);
        } else {
          // some emulators report a freshly prepared player as playing
          // without a start; stop that phantom playback while it is near 0
          try {
            if (prepared.isPlaying()) prepared.pause();
          } catch (Exception ignored) {
          }
        }
      });
      fresh.setOnCompletionListener(completed -> {
        if (managed.player != completed) return;
        managed.ended = true;
        syncManaged(managed);
      });
      fresh.setOnErrorListener((failed, what, extra) -> {
        if (managed.player != failed) return true;
        managed.error = "playback failed (" + what + "/" + extra + ")";
        syncManaged(managed);
        return true;
      });
      managed.prepared = false;
      managed.error = null;
      fresh.prepareAsync();
    } catch (Exception failure) {
      releaseManaged(managed);
      throw new Failure(E_FAILED, "Audio.createPlayer: " + message(failure, "playback could not start"));
    }
  }

  private void releaseManaged(ManagedPlayer managed) {
    managed.seekGeneration++;
    MediaPlayer current = managed.player;
    managed.player = null;
    managed.prepared = false;
    if (managed.equalizer != null) managed.equalizer.release();
    managed.equalizer = null;
    if (current == null) return;
    try {
      current.reset();
      current.release();
    } catch (Exception ignored) {
    }
  }

  private void startManaged(ManagedPlayer managed) throws Failure {
    requestFocus(AudioManager.AUDIOFOCUS_GAIN, musicAttributes());
    MediaPlayer current = managed.player;
    if (managed.ended && current != null && managed.prepared) {
      try {
        current.seekTo(0);
      } catch (Exception ignored) {
      }
      managed.ended = false;
    }
    managed.paused = false;
    if (current != null && managed.prepared) {
      applyRate(managed, current);
      try {
        current.start();
        managed.error = null;
      } catch (Exception failure) {
        throw new Failure(E_STATE, "Audio.playerPlay: the audio operation is not ready");
      }
    }
    syncManaged(managed);
  }

  private void pauseManaged(ManagedPlayer managed) {
    try {
      if (managed.player != null && managed.player.isPlaying()) managed.player.pause();
    } catch (Exception ignored) {
    }
    managed.paused = true;
    syncManaged(managed);
  }

  private void playerSeek(String id, double seconds, BiConsumer<String, String> reply) throws Failure {
    ManagedPlayer managed = managed(id);
    if (Double.isNaN(seconds) || Double.isInfinite(seconds) || seconds < 0)
      throw new Failure(E_POSITION, "Audio.playerSeek: the seek position must be finite and nonnegative");
    MediaPlayer current = managed.player;
    if (current == null || !managed.prepared)
      throw new Failure(E_STATE, "Audio.playerSeek: the audio operation is not ready");
    int generation = ++managed.seekGeneration;
    current.setOnSeekCompleteListener(seeked -> {
      if (generation != managed.seekGeneration || managed.player != seeked) return;
      managed.ended = false;
      syncManaged(managed);
      reply.accept("null", null);
    });
    try {
      current.seekTo((long) Math.max(0, seconds * 1000), MediaPlayer.SEEK_CLOSEST_SYNC);
    } catch (Exception failure) {
      throw new Failure(E_STATE, "Audio.playerSeek: the audio operation is not ready");
    }
  }

  private JSONObject playerStatus(ManagedPlayer managed) throws JSONException {
    MediaPlayer current = managed.player;
    // paused is set only by explicit pauses, so a paused player never reports
    // playing even when the MediaPlayer reports it without a start
    boolean playing = false;
    double position = 0;
    double duration = 0;
    try {
      playing = current != null && current.isPlaying() && !managed.paused;
      if (managed.prepared && current != null) {
        position = current.getCurrentPosition() / 1000.0;
        int ms = current.getDuration();
        if (ms > 0) duration = ms / 1000.0;
      }
    } catch (Exception ignored) {
    }
    JSONObject status = new JSONObject()
        .put("currentTime", Math.max(0, position))
        .put("duration", duration)
        .put("playing", playing)
        .put("paused", managed.paused)
        .put("isLoaded", managed.prepared && current != null)
        .put("isBuffering", current != null && !managed.prepared)
        .put("loop", managed.loop)
        .put("muted", managed.muted)
        .put("volume", managed.volume)
        .put("playbackRate", managed.rate)
        .put("shouldCorrectPitch", managed.pitchCorrection)
        .put("didJustFinish", managed.ended);
    if (managed.error != null) status.put("error", managed.error);
    return status;
  }

  private static void applyRate(ManagedPlayer managed, MediaPlayer current) {
    try {
      PlaybackParams params = current.getPlaybackParams();
      params.setSpeed((float) managed.rate);
      params.setPitch(managed.pitchCorrection ? 1f : (float) managed.rate);
      current.setPlaybackParams(params);
    } catch (Exception ignored) {
    }
  }

  private static void applyVolume(ManagedPlayer managed, MediaPlayer current) {
    if (current == null) return;
    double preamp = managed.equalizerSettings != null && managed.equalizerSettings.enabled
        ? managed.equalizerSettings.preamp : 0;
    double attenuation = Math.pow(10, Math.min(preamp, 0) / 20);
    float effective = managed.muted ? 0f : (float) (managed.volume * attenuation);
    // MediaPlayer only scales each channel, so the opposite side fades out
    float left = managed.pan > 0 ? effective * (float) (1 - managed.pan) : effective;
    float right = managed.pan < 0 ? effective * (float) (1 + managed.pan) : effective;
    try {
      current.setVolume(left, right);
    } catch (Exception ignored) {
    }
  }

  private static void applyEqualizer(ManagedPlayer managed, MediaPlayer current, EqualizerSettings settings) {
    if (!settings.enabled) {
      if (managed.equalizer != null) managed.equalizer.release();
      managed.equalizer = null;
      return;
    }
    int session = current.getAudioSessionId();
    if (session <= 0) throw new IllegalStateException("the player has no audio session");
    if (managed.equalizer == null) managed.equalizer = new PlaybackEqualizer(session);
    try {
      managed.equalizer.apply(settings);
    } catch (RuntimeException failure) {
      managed.equalizer.release();
      managed.equalizer = null;
      managed.equalizerSettings = null;
      applyVolume(managed, current);
      throw failure;
    }
  }

  private ManagedPlayer ownerManaged() {
    return nowPlayingOwner == null || nowPlayingOwner.isEmpty() ? null : managedPlayers.get(nowPlayingOwner);
  }

  private void syncManaged(ManagedPlayer managed) {
    if (ownerManaged() != managed) return;
    syncService();
    syncNowPlaying();
  }

  // focus and interruptions

  private void requestFocus(int gain, AudioAttributes attributes) {
    AudioFocusRequest request = new AudioFocusRequest.Builder(gain)
        .setAudioAttributes(attributes)
        .setOnAudioFocusChangeListener(focusListener, main)
        .build();
    focusRequest = request;
    audioManager().requestAudioFocus(request);
  }

  private void abandonFocus() {
    transientLoss = false;
    AudioFocusRequest request = focusRequest;
    focusRequest = null;
    if (request != null) audioManager().abandonAudioFocusRequest(request);
  }

  private AudioManager audioManager() {
    return (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
  }

  private void handleFocusChange(int change) {
    if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT
        || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK) {
      transientLoss = change != AudioManager.AUDIOFOCUS_LOSS;
      try {
        if (player != null && player.isPlaying()) player.pause();
      } catch (Exception ignored) {
      }
      if (player != null) playbackPaused = true;
      for (ManagedPlayer managed : managedPlayers.values()) {
        try {
          if (managed.player != null && managed.player.isPlaying()) managed.player.pause();
        } catch (Exception ignored) {
        }
        managed.paused = true;
      }
      if (recorder != null && !recordPaused) {
        try {
          recorder.pause();
          recordPauseBegin = SystemClock.elapsedRealtime();
          recordPaused = true;
        } catch (Exception ignored) {
        }
      }
      if (microphoneOpen && change != AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK)
        emit.accept("@one/audio/microphone", JSONObject.quote("interrupted"));
      syncService();
      syncNowPlaying();
      emitEvent("interruption", "began", false);
    } else if (change == AudioManager.AUDIOFOCUS_GAIN) {
      boolean resume = transientLoss;
      transientLoss = false;
      syncNowPlaying();
      emitEvent("interruption", "ended", resume);
    }
  }

  private void emitEvent(String channel, String type, boolean shouldResume) {
    try {
      emit.accept("@one/audio/" + channel,
          new JSONObject().put("type", type).put("shouldResume", shouldResume).toString());
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  // now playing

  private String nowPlayingArtwork(String verb, JSONObject info) throws Failure, JSONException {
    if (info.getString("title").trim().isEmpty())
      throw new Failure(E_METADATA, "Audio." + verb + ": now playing title must not be empty");
    String artwork = info.optString("artworkUri", null);
    if (artwork == null) return null;
    Uri parsed = Uri.parse(artwork);
    File file = "file".equals(parsed.getScheme()) && parsed.getPath() != null ? new File(parsed.getPath()) : null;
    if (file == null || !file.isFile() || BitmapFactory.decodeFile(file.getAbsolutePath()) == null)
      throw new Failure(E_ARTWORK, "Audio." + verb + ": now playing artwork must be an existing image file");
    return file.getAbsolutePath();
  }

  // a transfer keeps the media session and swaps the owner, so the system
  // controls stay up while ownership moves
  private void claimNowPlaying(String owner, JSONObject info, String artworkPath) {
    if (mediaSession == null) {
      mediaSession = new MediaSession(context, "OneAudio");
      mediaSession.setCallback(new MediaSession.Callback() {
        @Override public void onPlay() { remoteCommand("play", null); }
        @Override public void onPause() { remoteCommand("pause", null); }
        @Override public void onSeekTo(long position) { remoteCommand("seek", (double) position); }
      }, main);
    }
    nowPlayingOwner = owner;
    nowPlayingInfo = info;
    nowPlayingArtworkPath = artworkPath;
    mediaSession.setActive(true);
    syncService();
    syncNowPlaying();
  }

  private void remoteCommand(String type, Double positionMs) {
    if (mediaSession == null || nowPlayingOwner == null) return;
    if ("seek".equals(type) && (positionMs == null || positionMs.isNaN() || positionMs < 0)) return;
    int seekMs = positionMs == null ? 0 : (int) Math.min(positionMs, Integer.MAX_VALUE);
    String playerId = null;
    if (nowPlayingOwner.isEmpty()) {
      MediaPlayer current = player;
      if (current == null) return;
      try {
        if ("play".equals(type)) {
          if (playbackEnded) {
            current.seekTo(0);
            playbackEnded = false;
          }
          playbackPaused = false;
          if (playerPrepared && pendingLoad == null) current.start();
        } else if ("pause".equals(type)) {
          if (current.isPlaying()) current.pause();
          playbackPaused = true;
        } else {
          if (pendingLoad != null) return;
          current.seekTo(seekMs);
          playbackEnded = false;
        }
      } catch (Exception failure) {
        return;
      }
    } else {
      ManagedPlayer managed = managedPlayers.get(nowPlayingOwner);
      if (managed == null) return;
      playerId = nowPlayingOwner;
      try {
        if ("play".equals(type)) startManaged(managed);
        else if ("pause".equals(type)) pauseManaged(managed);
        else {
          if (managed.player == null || !managed.prepared) return;
          // retires any pending playerSeek listener first
          managed.seekGeneration++;
          managed.player.seekTo(seekMs);
          managed.ended = false;
        }
      } catch (Exception failure) {
        return;
      }
    }
    syncService();
    syncNowPlaying();
    try {
      JSONObject event = new JSONObject().put("type", type);
      if (positionMs != null) event.put("positionMs", positionMs);
      if (playerId != null) event.put("playerId", playerId);
      emit.accept("@one/audio/remoteCommand", event.toString());
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private void syncNowPlaying() {
    if (mediaSession == null || nowPlayingInfo == null || nowPlayingOwner == null) return;
    boolean playing;
    double positionMs;
    double durationMs;
    if (nowPlayingOwner.isEmpty()) {
      if (player == null) return;
      try {
        JSONObject status = playbackStatus();
        playing = "playing".equals(status.getString("state"));
        positionMs = status.getDouble("positionMs");
        durationMs = status.optDouble("durationMs", -1);
      } catch (JSONException impossible) {
        return;
      }
    } else {
      ManagedPlayer managed = managedPlayers.get(nowPlayingOwner);
      if (managed == null) return;
      try {
        JSONObject status = playerStatus(managed);
        playing = status.getBoolean("playing");
        positionMs = status.getDouble("currentTime") * 1000;
        double duration = status.getDouble("duration");
        durationMs = duration > 0 ? duration * 1000 : -1;
      } catch (JSONException impossible) {
        return;
      }
    }
    MediaMetadata.Builder metadata = new MediaMetadata.Builder()
        .putString(MediaMetadata.METADATA_KEY_TITLE, nowPlayingInfo.optString("title"));
    if (nowPlayingInfo.has("artist"))
      metadata.putString(MediaMetadata.METADATA_KEY_ARTIST, nowPlayingInfo.optString("artist"));
    if (nowPlayingInfo.has("albumTitle"))
      metadata.putString(MediaMetadata.METADATA_KEY_ALBUM, nowPlayingInfo.optString("albumTitle"));
    if (nowPlayingArtworkPath != null) {
      Bitmap artwork = BitmapFactory.decodeFile(nowPlayingArtworkPath);
      if (artwork != null) metadata.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, artwork);
    }
    if (durationMs >= 0) metadata.putLong(MediaMetadata.METADATA_KEY_DURATION, (long) durationMs);
    mediaSession.setMetadata(metadata.build());
    mediaSession.setPlaybackState(new PlaybackState.Builder()
        .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE
            | PlaybackState.ACTION_SEEK_TO | PlaybackState.ACTION_PLAY_PAUSE)
        .setState(playing ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED,
            (long) positionMs, playing ? 1f : 0f)
        .build());
  }

  private void clearNowPlaying() {
    if (mediaSession != null) {
      mediaSession.setActive(false);
      mediaSession.release();
    }
    mediaSession = null;
    nowPlayingInfo = null;
    nowPlayingArtworkPath = null;
    nowPlayingOwner = null;
  }

  // background playback

  private boolean backgroundEnabled() {
    try {
      ApplicationInfo info = context.getPackageManager()
          .getApplicationInfo(context.getPackageName(), PackageManager.GET_META_DATA);
      return info.metaData != null && info.metaData.getBoolean("one.audio.background", false);
    } catch (PackageManager.NameNotFoundException failure) {
      return false;
    }
  }

  // the foreground service runs while the singleton or the managed now
  // playing owner is playing
  private void syncService() {
    if (!backgroundEnabled()) return;
    ManagedPlayer owner = ownerManaged();
    boolean playing = (player != null && playerPrepared && pendingLoad == null && !playbackPaused
        && !playbackEnded && playbackError == null)
        || (owner != null && owner.player != null && !owner.paused && !owner.ended && owner.error == null);
    if (playing) {
      PeachForegroundService.start(context, PeachForegroundService.AUDIO,
          nowPlayingInfo != null ? nowPlayingInfo.optString("title", "Audio playing") : "Audio playing");
      serviceRunning = true;
    } else if (serviceRunning) {
      PeachForegroundService.stop(context, PeachForegroundService.AUDIO);
      serviceRunning = false;
    }
  }
}
