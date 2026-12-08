package dev.peach.core;

import android.app.Activity;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachSpeechSynthesis {
  private final Activity activity;
  private final BiConsumer<String, String> emit;
  private final Map<String, JSONObject> waiting = new LinkedHashMap<>();
  private final Set<String> live = new HashSet<>();
  private final List<BiConsumer<String, String>> voiceRequests = new ArrayList<>();
  private TextToSpeech engine;
  private boolean initialized;
  private boolean ready;
  private boolean closed;

  PeachSpeechSynthesis(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.emit = emit;
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    switch (method) {
      case "speak":
        waiting.put(options.getString("id"), options);
        ensureEngine();
        drain();
        break;
      case "stop":
        stop();
        break;
      case "getAvailableVoices":
        voiceRequests.add(reply);
        ensureEngine();
        drain();
        return;
      case "isSpeaking":
        reply.accept(Boolean.toString(!waiting.isEmpty() || !live.isEmpty()), null);
        return;
      default:
        reply.accept(null, "E_SPEECH_SYNTHESIS: Unknown synthesis method " + method);
        return;
    }
    reply.accept("null", null);
  }

  private void ensureEngine() {
    if (engine != null) return;
    engine = new TextToSpeech(activity.getApplicationContext(), status ->
        new android.os.Handler(activity.getMainLooper()).post(() -> {
          if (closed) return;
          initialized = true;
          ready = status == TextToSpeech.SUCCESS;
          drain();
        }));
    engine.setOnUtteranceProgressListener(new UtteranceProgressListener() {
      @Override public void onStart(String id) { event(id, "start", null); }
      @Override public void onDone(String id) { event(id, "done", null); }
      @Override public void onStop(String id, boolean interrupted) { event(id, "stopped", null); }
      @Override public void onError(String id) { event(id, "error", "Synthesis failed"); }
      @Override public void onError(String id, int error) {
        event(id, "error", "Synthesis failed with code " + error);
      }
    });
  }

  private void drain() {
    if (!initialized) return;
    for (Map.Entry<String, JSONObject> entry : waiting.entrySet()) {
      String id = entry.getKey();
      if (!ready) send(id, "error", "The text-to-speech engine failed to start");
      else enqueue(id, entry.getValue());
    }
    waiting.clear();
    if (voiceRequests.isEmpty()) return;
    try {
      String voices = voiceList().toString();
      for (BiConsumer<String, String> request : voiceRequests) request.accept(voices, null);
    } catch (JSONException failure) {
      for (BiConsumer<String, String> request : voiceRequests)
        request.accept(null, "E_SPEECH_SYNTHESIS: " + failure.getMessage());
    }
    voiceRequests.clear();
  }

  private void enqueue(String id, JSONObject options) {
    try {
      String voiceName = options.optString("voice");
      String language = options.optString("language");
      int configured = TextToSpeech.SUCCESS;
      if (!voiceName.isEmpty()) {
        Voice selected = null;
        Set<Voice> voices = engine.getVoices();
        if (voices != null) {
          for (Voice voice : voices) {
            if (voice.getName().equals(voiceName)) {
              selected = voice;
              break;
            }
          }
        }
        configured = selected == null ? TextToSpeech.ERROR : engine.setVoice(selected);
      } else if (!language.isEmpty()) {
        configured = engine.setLanguage(Locale.forLanguageTag(language));
      } else if (engine.getDefaultVoice() != null) {
        configured = engine.setVoice(engine.getDefaultVoice());
      }
      if (configured < 0) {
        send(id, "error", "The selected voice or language is unavailable");
        return;
      }
      engine.setPitch((float) options.optDouble("pitch", 1));
      engine.setSpeechRate((float) options.optDouble("rate", 1));
      Bundle parameters = new Bundle();
      parameters.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, (float) options.optDouble("volume", 1));
      live.add(id);
      if (engine.speak(options.getString("text"), TextToSpeech.QUEUE_ADD, parameters, id) != TextToSpeech.SUCCESS) {
        live.remove(id);
        send(id, "error", "The text-to-speech engine rejected the utterance");
      }
    } catch (Exception failure) {
      live.remove(id);
      send(id, "error", failure.getMessage());
    }
  }

  private JSONArray voiceList() throws JSONException {
    JSONArray list = new JSONArray();
    Set<Voice> voices = ready ? engine.getVoices() : null;
    if (voices == null) return list;
    for (Voice voice : voices) {
      list.put(new JSONObject()
          .put("identifier", voice.getName())
          .put("language", voice.getLocale().toLanguageTag())
          .put("name", voice.getName())
          .put("quality", voice.getQuality() >= Voice.QUALITY_HIGH ? "enhanced" : "default"));
    }
    return list;
  }

  private void event(String id, String type, String message) {
    activity.runOnUiThread(() -> {
      boolean active = type.equals("start") ? live.contains(id) : live.remove(id);
      if (active) send(id, type, message);
    });
  }

  private void send(String id, String type, String message) {
    try {
      emit.accept("@one/tts/" + id, new JSONObject().put("type", type).put("message", message).toString());
    } catch (JSONException failure) {
      throw new IllegalStateException(failure);
    }
  }

  private void stop() {
    List<String> stopped = new ArrayList<>(live);
    stopped.addAll(waiting.keySet());
    waiting.clear();
    live.clear();
    if (engine != null) engine.stop();
    for (String id : stopped) send(id, "stopped", null);
  }

  void close() {
    closed = true;
    if (engine != null) engine.shutdown();
    waiting.clear();
    live.clear();
    voiceRequests.clear();
  }
}
