package dev.peach.core;

import android.app.Activity;
import android.media.MediaPlayer;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import org.json.JSONObject;

public class AudioFailureCheck {
  public static void main(String[] args) throws Exception {
    checkStart(true);
    checkStart(false);
    System.out.println("Android delayed start success and failure are reported correctly");
  }

  private static void checkStart(boolean fail) throws Exception {
    PeachAudio audio = new PeachAudio(new Activity(), (value, error) -> {});
    Class<?> managedClass = Class.forName("dev.peach.core.PeachAudio$ManagedPlayer");
    Constructor<?> constructor = managedClass.getDeclaredConstructor();
    constructor.setAccessible(true);
    Object managed = constructor.newInstance();
    Field paused = managedClass.getDeclaredField("paused");
    paused.setAccessible(true);
    paused.setBoolean(managed, false);

    MediaPlayer.failStart = fail;
    Method attach = PeachAudio.class.getDeclaredMethod(
        "attachSource", managedClass, String.class, java.util.Map.class);
    attach.setAccessible(true);
    attach.invoke(audio, managed, "https://example.com/tone.wav", null);
    MediaPlayer.last.prepared.onPrepared(MediaPlayer.last);

    Method getStatus = PeachAudio.class.getDeclaredMethod("playerStatus", managedClass);
    getStatus.setAccessible(true);
    JSONObject status = (JSONObject) getStatus.invoke(audio, managed);
    if (fail) {
      if (!status.has("error") || !"injected failure".equals(status.getString("error"))
          || !status.getBoolean("paused") || status.getBoolean("playing")) {
        throw new AssertionError("delayed start failure was not reported");
      }
    } else if (status.has("error") || status.getBoolean("paused") || !status.getBoolean("playing")) {
      throw new AssertionError("successful delayed start was not reported");
    }
  }
}
