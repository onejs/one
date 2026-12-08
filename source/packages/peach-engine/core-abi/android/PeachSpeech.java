package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import java.util.ArrayList;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachSpeech {
  private static final int MICROPHONE_PERMISSION = 0x6103;
  private static final String REQUESTED = "one.speech.requested";
  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private BiConsumer<String, String> permission;
  private Session current;

  PeachSpeech(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.emit = emit;
  }

  boolean isAvailable() { return SpeechRecognizer.isRecognitionAvailable(activity); }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws Exception {
    switch (method) {
      case "getPermissions":
        reply.accept(permission().toString(), null);
        return;
      case "requestPermissions":
        JSONObject state = permission();
        if (state.getBoolean("granted") || !state.getBoolean("canAskAgain")) {
          reply.accept(state.toString(), null);
        } else if (permission != null) {
          reply.accept(null, "E_SPEECH_BUSY: Microphone permission request is active");
        } else {
          activity.requestPermissions(new String[] {Manifest.permission.RECORD_AUDIO}, MICROPHONE_PERMISSION);
          permission = reply;
        }
        return;
      case "start":
        start(options.getInt("id"), options.optString("lang"));
        break;
      case "stop":
        if (current != null && current.id == options.getInt("id")) current.recognizer.stopListening();
        break;
      case "abort":
        if (current != null && current.id == options.getInt("id")) close();
        break;
      default:
        reply.accept(null, "E_SPEECH: Unknown recognition method " + method);
        return;
    }
    reply.accept("null", null);
  }

  private JSONObject permission() throws Exception {
    boolean granted =
        activity.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
    String[] declared = activity.getPackageManager()
        .getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions;
    boolean configured = declared != null && java.util.Arrays.asList(declared).contains(Manifest.permission.RECORD_AUDIO);
    boolean requested = activity.getPreferences(Activity.MODE_PRIVATE).getBoolean(REQUESTED, false);
    return new JSONObject()
        .put("status", granted ? "granted" : !configured || requested ? "denied" : "undetermined")
        .put("granted", granted)
        .put("canAskAgain", configured && (granted || !requested ||
            activity.shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO)));
  }

  boolean onPermission(int code) {
    if (code != MICROPHONE_PERMISSION || permission == null) return false;
    BiConsumer<String, String> reply = permission;
    permission = null;
    activity.getPreferences(Activity.MODE_PRIVATE).edit().putBoolean(REQUESTED, true).apply();
    try {
      reply.accept(permission().toString(), null);
    } catch (Exception failure) {
      reply.accept(null, "E_SPEECH: " + failure.getMessage());
    }
    return true;
  }

  private void start(int id, String language) {
    close();
    if (activity.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
      send(id, "error", "", "not-allowed");
      return;
    }
    if (!isAvailable()) {
      send(id, "error", "", "service-not-allowed");
      return;
    }
    Session session = new Session(id, SpeechRecognizer.createSpeechRecognizer(activity));
    current = session;
    Intent intent = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
        .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
        .putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true);
    if (!language.isEmpty()) intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE, language);
    session.recognizer.setRecognitionListener(session);
    try {
      session.recognizer.startListening(intent);
    } catch (RuntimeException failure) {
      session.finish("service-not-allowed");
    }
  }

  private void send(int id, String type, String transcript, String error) {
    try {
      emit.accept("@one/speech/" + id,
          new JSONObject().put("type", type).put("transcript", transcript).put("error", error).toString());
    } catch (JSONException failure) {
      throw new IllegalStateException(failure);
    }
  }

  void close() {
    if (current == null) return;
    Session stopped = current;
    current = null;
    stopped.recognizer.destroy();
  }

  private final class Session implements RecognitionListener {
    final int id;
    final SpeechRecognizer recognizer;
    String transcript = "";

    Session(int id, SpeechRecognizer recognizer) {
      this.id = id;
      this.recognizer = recognizer;
    }

    @Override public void onReadyForSpeech(Bundle params) {
      if (current == this) send(id, "start", transcript, null);
    }

    @Override public void onPartialResults(Bundle results) {
      if (current != this) return;
      update(results);
      send(id, "transcript", transcript, null);
    }

    @Override public void onResults(Bundle results) {
      if (current != this) return;
      update(results);
      finish(null);
    }

    @Override public void onError(int error) {
      switch (error) {
        case SpeechRecognizer.ERROR_NO_MATCH:
        case SpeechRecognizer.ERROR_SPEECH_TIMEOUT: finish(null); break;
        case SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS: finish("not-allowed"); break;
        case SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED:
        case SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE: finish("language-not-supported"); break;
        case SpeechRecognizer.ERROR_AUDIO: finish("audio-capture"); break;
        case SpeechRecognizer.ERROR_NETWORK:
        case SpeechRecognizer.ERROR_NETWORK_TIMEOUT: finish("network"); break;
        case SpeechRecognizer.ERROR_RECOGNIZER_BUSY:
        case SpeechRecognizer.ERROR_TOO_MANY_REQUESTS: finish("busy"); break;
        case SpeechRecognizer.ERROR_CLIENT: finish("interrupted"); break;
        case SpeechRecognizer.ERROR_SERVER_DISCONNECTED: finish("service-not-allowed"); break;
        default: finish("unknown");
      }
    }

    void update(Bundle results) {
      ArrayList<String> values = results.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION);
      if (values != null && !values.isEmpty()) transcript = values.get(0);
    }

    void finish(String error) {
      if (current != this) return;
      close();
      send(id, error == null ? "end" : "error", transcript, error);
    }

    @Override public void onBeginningOfSpeech() {}
    @Override public void onRmsChanged(float rmsdB) {}
    @Override public void onBufferReceived(byte[] buffer) {}
    @Override public void onEndOfSpeech() {}
    @Override public void onEvent(int type, Bundle params) {}
  }
}
