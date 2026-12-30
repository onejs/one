package dev.peach.core;

import android.os.Build;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.MotionEvent;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/**
 * Plays a test's touches. `one test` starts it from the installed app as adb's shell user, since
 * an app may not send input, not even to itself. The argument lists action,milliseconds,x,y in
 * screen pixels, separated by semicolons.
 */
public final class PeachTestInput {
  private PeachTestInput() {}

  public static void main(String[] args) {
    try {
      play(args[0]);
    } catch (InvocationTargetException error) {
      fail(error.getCause());
    } catch (ReflectiveOperationException | RuntimeException error) {
      fail(error);
    }
  }

  private static void fail(Throwable error) {
    System.err.println(error);
    System.exit(1);
  }

  private static void play(String steps) throws ReflectiveOperationException {
    // `adb shell input` reaches the input system through the same class, one event per process
    Class<?> manager = Class.forName(Build.VERSION.SDK_INT >= 34
        ? "android.hardware.input.InputManagerGlobal" : "android.hardware.input.InputManager");
    Object input = manager.getMethod("getInstance").invoke(null);
    Method inject = manager.getMethod("injectInputEvent", InputEvent.class, int.class);
    int waitForFinish = 2;
    long start = SystemClock.uptimeMillis(), down = start, moved = 0;
    for (String step : steps.split(";")) {
      String[] values = step.split(",");
      int action = Integer.parseInt(values[0]);
      long time = start + Long.parseLong(values[1]);
      float x = Float.parseFloat(values[2]), y = Float.parseFloat(values[3]);
      // android draws a moving finger where it expects it up to 8 ms ahead, and keeps it there for
      // a lift that comes sooner or at the very same place. this makes it lift on its own point
      if (action == MotionEvent.ACTION_UP && moved > 0) {
        time = Math.max(time, moved + 10);
        x += 0.01f;
      }
      if (action == MotionEvent.ACTION_MOVE) moved = time;
      SystemClock.sleep(Math.max(0, time - SystemClock.uptimeMillis()));
      if (action == MotionEvent.ACTION_DOWN) {
        down = time;
        moved = 0;
      }
      MotionEvent event = MotionEvent.obtain(down, time, action, x, y, 0);
      event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
      if (!Boolean.TRUE.equals(inject.invoke(input, event, waitForFinish)))
        throw new IllegalStateException("Android rejected the touch");
      event.recycle();
    }
  }
}
